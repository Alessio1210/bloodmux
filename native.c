#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vterm.h>

#define MAX 128
typedef struct {
  int fd;
  VTerm *vt;
  VTermScreen *screen;
} Pane;
static Pane panes[MAX];
static int active = -1, listener = -1, client = -1;
static struct winsize size;
static struct termios cooked;
static struct sockaddr_un addr = {.sun_family = AF_UNIX};

static void sendall(int fd, const char *s, size_t n) {
  while (n) {
    ssize_t k = write(fd, s, n);
    if (k < 0 && errno == EINTR)
      continue;
    if (k <= 0)
      return;
    s += k;
    n -= k;
  }
}
void bm_output(const char *s, size_t n) {
  if (client >= 0)
    sendall(1, s, n);
}
static void out(const char *s) { bm_output(s, strlen(s)); }

// Client owns terminal restoration. The server borrows its tty until detach.
static int transfer(int sock, int sending) {
  char buf[CMSG_SPACE(sizeof(int))] = {0}, byte = 0;
  struct iovec io = {&byte, 1};
  struct msghdr m = {.msg_iov = &io,
                     .msg_iovlen = 1,
                     .msg_control = buf,
                     .msg_controllen = sizeof buf};
  struct cmsghdr *c = CMSG_FIRSTHDR(&m);
  if (sending) {
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    int tty = open("/dev/tty", O_RDWR);
    if (tty < 0)
      return -1;
    memcpy(CMSG_DATA(c), &tty, sizeof tty);
    int r = sendmsg(sock, &m, 0);
    close(tty);
    return r;
  }
  if (recvmsg(sock, &m, 0) != 1 || m.msg_controllen < CMSG_LEN(sizeof(int)) ||
      c->cmsg_type != SCM_RIGHTS)
    return -1;
  int tty;
  memcpy(&tty, CMSG_DATA(c), sizeof tty);
  return tty;
}
static int attach(int s) {
  int tty = transfer(s, 0);
  if (tty < 0) {
    close(s);
    return -1;
  }
  dup2(tty, 0);
  dup2(tty, 1);
  dup2(tty, 2);
  close(tty);
  client = s;
  out("\033[?1049h\033[?25l");
  return 0;
}
static void detach(void) {
  if (client < 0)
    return;
  int fd = open("/dev/null", O_RDWR);
  for (int i = 0; i < 3; i++)
    dup2(fd, i);
  close(fd);
  close(client);
  client = -1;
  active = -1;
}
static int wait_client(int s) {
  struct termios raw = cooked;
  cfmakeraw(&raw);
  if (tcsetattr(0, TCSANOW, &raw) < 0)
    return -1;
  char b = 0;
  if (transfer(s, 1) > 0)
    while (read(s, &b, 1) < 0 && errno == EINTR) {
    }
  tcsetattr(0, TCSANOW, &cooked);
  if (b == '!') {
    fprintf(stderr, "Bloodmux already attached. Detach with leader d first.\n");
    return -1;
  }
  printf("\033[0m\033[?25h\033[?1l\033[?2004l\033[?1000l\033[?1002l\033[?"
         "1006l\033[?1049l");
  fflush(stdout);
  return 0;
}
int bm_start(const char *path, size_t n) {
  if (tcgetattr(0, &cooked) || !isatty(1) || n >= sizeof addr.sun_path)
    return -1;
  memcpy(addr.sun_path, path, n);
  signal(SIGPIPE, SIG_IGN);
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (!connect(s, (void *)&addr, sizeof addr))
    return wait_client(s);
  struct stat st;
  if (errno == ECONNREFUSED && !lstat(addr.sun_path, &st) &&
      S_ISSOCK(st.st_mode) && st.st_uid == getuid())
    unlink(addr.sun_path);
  close(s);
  listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  mode_t mask = umask(077);
  int err = bind(listener, (void *)&addr, sizeof addr) || listen(listener, 4);
  umask(mask);
  if (err)
    return -1;
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair))
    return -1;
  pid_t pid = fork();
  if (pid < 0)
    return -1;
  if (pid) {
    close(listener);
    close(pair[1]);
    return wait_client(pair[0]);
  }
  close(pair[0]);
  setsid();
  signal(SIGCHLD, SIG_IGN);
  if (attach(pair[1]))
    _exit(1);
  return 1;
}
void bm_finish(void) {
  unlink(addr.sun_path);
  detach();
  _exit(0);
}
void bm_detach(void) { detach(); }
uint64_t bm_size(void) {
  struct winsize w;
  if (client >= 0 && !ioctl(0, TIOCGWINSZ, &w) && w.ws_row && w.ws_col)
    size = w;
  if (!size.ws_row)
    size = (struct winsize){24, 80, 0, 0};
  return size.ws_row * 65536ULL + size.ws_col;
}
int bm_dir(const char *p, size_t n, int create) {
  char *path = strndup(p, n);
  struct stat st;
  int ok =
      strlen(path) == n && (create ? mkdir(path, 0755) == 0
                                   : (!stat(path, &st) && S_ISDIR(st.st_mode)));
  free(path);
  return ok;
}
// Refuse ambiguous paths and folders containing Bloodmux's own files.
static int contains_path(const char *dir, const char *path) {
  size_t len = strlen(dir);
  return !strncmp(dir, path, len) && (!path[len] || path[len] == '/');
}

int bm_trash(const char *p, size_t n, const char *r, size_t m) {
  char path[PATH_MAX], root[PATH_MAX], resolved[PATH_MAX], config[PATH_MAX];
  const char *home = getenv("HOME");
  if (!home || n < 2 || n >= sizeof path || m >= sizeof root)
    return -1;
  memcpy(path, p, n);
  path[n] = 0;
  memcpy(root, r, m);
  root[m] = 0;
  struct stat st;
  snprintf(config, sizeof config, "%s/.config/bloodmux", home);
  if (strlen(path) != n || !realpath(path, resolved) ||
      strcmp(path, resolved) || stat(path, &st) || !S_ISDIR(st.st_mode) ||
      st.st_uid != getuid() || contains_path(path, home) ||
      contains_path(path, config) || contains_path(path, addr.sun_path) ||
      contains_path(path, root) ||
      (realpath(root, resolved) && contains_path(path, resolved)))
    return -1;

  // PTYs normally auto-reap. Collect the helper's status before hiding the
  // card.
  struct sigaction old, action = {.sa_handler = SIG_DFL};
  sigemptyset(&action.sa_mask);
  if (sigaction(SIGCHLD, &action, &old))
    return 0;
  pid_t pid = fork();
  if (pid == 0) {
    close_range(3, ~0U, 0);
    int fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
      for (int i = 0; i < 3; i++)
        dup2(fd, i);
      close(fd);
    }
    execl("/usr/bin/gio", "gio", "trash", "--", path, NULL);
    _exit(127);
  }
  int status = 0;
  pid_t result = -1;
  if (pid > 0)
    do {
      result = waitpid(pid, &status, 0);
    } while (result < 0 && errno == EINTR);
  sigaction(SIGCHLD, &old, NULL);
  while (waitpid(-1, NULL, WNOHANG) > 0) {
  }
  return result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int bm_spawn(const char *p, size_t n, const char *cmd, size_t len,
             const char *arg, size_t alen) {
  int i = 0;
  while (i < MAX && panes[i].vt)
    i++;
  if (i == MAX)
    return -1;
  Pane *a = &panes[i];
  pid_t pid = forkpty(&a->fd, NULL, &cooked, &size);
  if (pid < 0)
    return -1;
  if (!pid) {
    signal(SIGCHLD, SIG_DFL);
    signal(SIGPIPE, SIG_DFL);
    close_range(3, ~0U, 0);
    if (chdir(strndup(p, n))) {
      perror("project");
      _exit(1);
    }
    char *exe = strndup(cmd, len);
    setenv("TERM", "xterm-256color", 1);
    if (!strcmp(exe, "@private"))
      execl("/bin/sh", "sh", "-c",
            "git init && gh repo create \"$1\" --private --source=. "
            "--remote=origin; printf \"\\nPress Enter to return\"; read -r "
            "answer",
            "bloodmux", strndup(arg, alen), NULL);
    if (!strcmp(exe, "@login"))
      execlp("gh", "gh", "auth", "login", NULL);
    execlp(exe, exe, alen ? strndup(arg, alen) : NULL, NULL);
    perror(exe);
    sleep(2);
    _exit(127);
  }
  a->vt = vterm_new(size.ws_row, size.ws_col);
  vterm_set_utf8(a->vt, 1);
  a->screen = vterm_obtain_screen(a->vt);
  vterm_screen_enable_altscreen(a->screen, 1);
  vterm_screen_reset(a->screen, 1);
  return i;
}
void bm_input(int id, const char *s, size_t n) {
  if (id >= 0 && id < MAX && panes[id].vt)
    sendall(panes[id].fd, s, n);
}
static void color(VTermScreen *s, VTermColor c, int bg) {
  if (bg ? VTERM_COLOR_IS_DEFAULT_BG(&c) : VTERM_COLOR_IS_DEFAULT_FG(&c))
    return;
  vterm_screen_convert_color_to_rgb(s, &c);
  printf("\033[%d;2;%d;%d;%dm", bg ? 48 : 38, c.rgb.red, c.rgb.green,
         c.rgb.blue);
}
static void rune(unsigned u) {
  if (u < 128)
    putchar(u);
  else {
    int k = u < 2048 ? 1 : u < 65536 ? 2 : 3;
    putchar((k == 1 ? 192 : k == 2 ? 224 : 240) | (u >> (6 * k)));
    while (k) {
      --k;
      putchar(128 | ((u >> (6 * k)) & 63));
    }
  }
}
// Replay only on focus changes. Foreground output normally passes through
// directly.
void bm_focus(int id) {
  if (client < 0)
    return;
  active = id;
  out("\033[?1049h\033[?25l\033[?1l\033[?2004l\033[?1000l\033[?1002l\033[?"
      "1006l\033[0m\033[r\033[H\033[2J");
  if (id < 0)
    return;
  Pane *a = &panes[id];
  for (int r = 0; r < size.ws_row; r++) {
    printf("\033[%d;1H", r + 1);
    VTermScreenCell prev = {0};
    for (int c = 0; c < size.ws_col; c++) {
      VTermScreenCell x = {0};
      vterm_screen_get_cell(a->screen, (VTermPos){r, c}, &x);
      if (x.chars[0] == UINT32_MAX)
        continue;
      if (!c || memcmp(&prev.attrs, &x.attrs, sizeof x.attrs) ||
          !vterm_color_is_equal(&prev.fg, &x.fg) ||
          !vterm_color_is_equal(&prev.bg, &x.bg)) {
        printf("\033[0%s%s%s%s%s%sm", x.attrs.bold ? ";1" : "",
               x.attrs.italic ? ";3" : "", x.attrs.underline ? ";4" : "",
               x.attrs.reverse ? ";7" : "", x.attrs.strike ? ";9" : "",
               x.attrs.blink ? ";5" : "");
        color(a->screen, x.fg, 0);
        color(a->screen, x.bg, 1);
        prev = x;
      }
      if (!x.chars[0])
        putchar(' ');
      else
        for (int j = 0; j < VTERM_MAX_CHARS_PER_CELL && x.chars[j]; j++)
          rune(x.chars[j]);
    }
  }
  VTermPos pos;
  vterm_state_get_cursorpos(vterm_obtain_state(a->vt), &pos);
  printf("\033[0m\033[%d;%dH\033[?25h", pos.row + 1, pos.col + 1);
  fflush(stdout);
}
// Positive events above 255 represent resize, reconnect or a closed PTY.
int bm_event(int pass) {
  static unsigned char pending[4096];
  static size_t off, end;
  for (;;) {
    if (client < 0)
      off = end = 0;
    if (off < end) {
      if (pass < 0 || pending[off] == pass)
        return pending[off++];
      size_t from = off;
      while (off < end && pending[off] != pass)
        off++;
      bm_input(active, (char *)pending + from, off - from);
      continue;
    }
    struct pollfd f[MAX + 3] = {{listener, POLLIN, 0},
                                {client, POLLIN, 0},
                                {client < 0 ? -1 : 0, POLLIN, 0}};
    for (int i = 0; i < MAX; i++)
      f[i + 3] = (struct pollfd){panes[i].vt ? panes[i].fd : -1, POLLIN, 0};
    if (poll(f, MAX + 3, client < 0 ? -1 : 150) < 0)
      continue;
    int joined = 0;
    if (f[1].revents)
      detach();
    if (f[0].revents) {
      int s = accept4(listener, NULL, NULL, SOCK_CLOEXEC);
      if (s >= 0) {
        if (client >= 0) {
          int tty = transfer(s, 0);
          if (tty >= 0)
            close(tty);
          write(s, "!", 1);
          close(s);
        } else
          joined = !attach(s);
      }
    }
    struct winsize old = size;
    bm_size();
    if (joined || memcmp(&old, &size, sizeof size)) {
      for (int i = 0; i < MAX; i++)
        if (panes[i].vt) {
          ioctl(panes[i].fd, TIOCSWINSZ, &size);
          vterm_set_size(panes[i].vt, size.ws_row, size.ws_col);
        }
      return 256;
    }
    for (int i = 0; i < MAX; i++)
      if (f[i + 3].revents) {
        Pane *a = &panes[i];
        char buf[32768];
        ssize_t n = read(a->fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
          continue;
        if (n <= 0) {
          close(a->fd);
          vterm_free(a->vt);
          a->vt = NULL;
          if (active == i)
            active = -1;
          return 300 + i;
        }
        vterm_input_write(a->vt, buf, n);
        if (active == i)
          bm_output(buf, n);
        size_t k;
        while ((k = vterm_output_read(a->vt, buf, sizeof buf)))
          if (active != i)
            bm_input(i, buf, k);
      }
    if (client >= 0 && f[2].revents) {
      ssize_t n = read(0, pending, sizeof pending);
      if (n > 0) {
        off = 0;
        end = n;
      } else if (n == 0 || errno != EINTR)
        detach();
    }
  }
}
