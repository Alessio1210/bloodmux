#define _GNU_SOURCE
#include "git_agents.h"
#include "screen.h"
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

typedef struct {
  int vertical, pos, from, span, origin, length;
} Divider;
static int mouse_enabled, context_enabled, ctrl_resize;
static int drag = -1, selecting = -1, start_x, start_y, clicked;
void bm_controls(int enabled, int context, int resize) {
  ctrl_resize = resize;
  if (!enabled) drag = selecting = -1;
  mouse_enabled = enabled;
  context_enabled = context;
}

typedef struct {
  Divider divider;
  int ratio;
  int fd;
  VTerm *vt;
  Screen *screen;
  int paste, dirty;
  int scrolling; // keys move through history instead of reaching the program
  int visible, x, y;
  struct winsize area;
  GaAgent agent;
  char *unsent, *held; // queued input, and a draft waiting for paste mode
  size_t unsent_len;
} Pane;
void agent_selection(const char *text); // see context.inc
static Pane *panes;
static struct pollfd *fds;
static int capacity;
static int active = -1, listener = -1, client = -1;
// Set once the attached client reports size changes itself.
static int notified;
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
  notified = 0;
  // Ask the client to report size changes, so that the server need not poll.
  write(s, "R", 1);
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
static int report_to = -1;
static void resized(int signal) {
  int saved = errno;
  write(report_to, "W", 1);
  errno = saved;
}
static int wait_client(int s) {
  struct termios raw = cooked;
  cfmakeraw(&raw);
  if (tcsetattr(0, TCSANOW, &raw) < 0)
    return -1;
  char b = 0;
  if (transfer(s, 1) > 0)
    for (;;) {
      char next;
      ssize_t k = read(s, &next, 1);
      if (k < 0 && errno == EINTR)
        continue;
      if (k != 1)
        break;
      b = next;
      if (next != 'R')
        break;
      report_to = s;
      struct sigaction action = {.sa_handler = resized};
      sigaction(SIGWINCH, &action, NULL);
      write(s, "W", 1);
    }
  tcsetattr(0, TCSANOW, &cooked);
  if (b == '!') {
    fprintf(stderr, "Bloodmux already attached. Detach with leader d first.\n");
    return -1;
  }
  printf("\033[0m\033[?25h\033[?1l\033[?2004l\033[?1000l\033[?1002l\033[?"
         "1006l\033[0 q\033[?1049l");
  fflush(stdout);
  return 0;
}
// Most one-second ticks have no config changes.
int bm_config_changed(const char *path, size_t n) {
  static struct stat previous;
  struct stat st;
  char file[PATH_MAX];
  if (n >= sizeof file) return 0;
  memcpy(file, path, n);
  file[n] = 0;
  if (stat(file, &st) || !st.st_size) return 0;
  if (st.st_ino == previous.st_ino && st.st_size == previous.st_size &&
      st.st_mtim.tv_sec == previous.st_mtim.tv_sec &&
      st.st_mtim.tv_nsec == previous.st_mtim.tv_nsec) return 0;
  previous = st;
  return 1;
}
static char executable[PATH_MAX];
static int resume_server(int fd);
#include "context.inc"
int bm_start(const char *path, size_t n) {
  if (tcgetattr(0, &cooked) || !isatty(1) || n >= sizeof addr.sun_path)
    return -1;
  memcpy(addr.sun_path, path, n);
  signal(SIGPIPE, SIG_IGN);
  // One write per frame rather than one per 4 KiB.
  static char frames[1 << 16];
  setvbuf(stdout, frames, _IOFBF, sizeof frames);
  // Read at startup: after an install this path names the new binary.
  if (readlink("/proc/self/exe", executable, sizeof executable - 1) < 0)
    executable[0] = 0;
  const char *resume = getenv("BLOODMUX_RESUME_V2");
  if (resume)
    return resume_server(atoi(resume));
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
  // The event loop reaps children so that it can report agent exit codes.
  signal(SIGCHLD, SIG_DFL);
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

// Row one belongs to Bloodmux, even when the child clears its alternate screen.
static struct winsize content_size(void) {
  struct winsize w = size;
  if (w.ws_row > 1) {
    w.ws_ypixel -= w.ws_ypixel / w.ws_row;
    w.ws_row--;
  }
  return w;
}

// A tab is a prefix tree: -1 divides columns, -2 divides rows, leaves are PTYs.
// Measure from leaves to root, then assign rectangles from root to leaves.
typedef struct {
  int x, y, w, h, right, end, minw, minh;
} Box;

static void place(Pane *a, Box box) {
  struct winsize w = content_size();
  a->visible = 1;
  a->x = box.x;
  a->y = box.y;
  w.ws_xpixel = (unsigned)w.ws_xpixel * box.w / w.ws_col;
  w.ws_ypixel = (unsigned)w.ws_ypixel * box.h / w.ws_row;
  w.ws_col = box.w;
  w.ws_row = box.h;
  if (!memcmp(&a->area, &w, sizeof w))
    return;
  a->area = w;
  ioctl(a->fd, TIOCSWINSZ, &w);
  screen_resize(a->screen, w.ws_row, w.ws_col);
}

static int maximum(int x, int y) { return x > y ? x : y; }
static int minimum(int x, int y) { return x < y ? x : y; }

static int arrange(const int32_t *tree, int n, int id) {
  struct winsize w = content_size();
  Box full = {.w = w.ws_col, .h = w.ws_row};
  if (n <= 1) {
    place(&panes[id], full);
    return 1;
  }
  Box *boxes = calloc(n, sizeof *boxes);
  if (!boxes)
    goto zoom;
  for (int i = n - 1; i >= 0; i--) {
    Box *p = boxes + i;
    if (tree[i] >= 0) {
      p->minw = 4;
      p->minh = 2;
      p->end = i + 1;
      continue;
    }
    if (i + 1 >= n || boxes[i + 1].end >= n)
      goto zoom;
    p->right = boxes[i + 1].end;
    Box l = boxes[i + 1], r = boxes[p->right];
    p->end = r.end;
    p->minw = tree[i] == -1 ? l.minw + 1 + r.minw : maximum(l.minw, r.minw);
    p->minh = tree[i] == -2 ? l.minh + 1 + r.minh : maximum(l.minh, r.minh);
  }
  if (boxes->end != n || boxes->minw > full.w || boxes->minh > full.h)
    goto zoom;
  boxes->w = full.w;
  boxes->h = full.h;
  for (int i = 0; i < n; i++) {
    Box p = boxes[i];
    if (tree[i] >= 0) {
      place(&panes[tree[i]], p);
      continue;
    }
    Box *l = boxes + i + 1, *r = boxes + p.right;
    // Each split has a unique first leaf in its right subtree.
    int leaf = p.right;
    while (tree[leaf] < 0) leaf++;
    Pane *owner = &panes[tree[leaf]];
    int length = (tree[i] == -1 ? p.w : p.h) - 1;
    int desired = owner->ratio ? (length * owner->ratio + 5000) / 10000
                               : length / 2;
    l->x = r->x = p.x;
    l->y = r->y = p.y;
    l->w = r->w = p.w;
    l->h = r->h = p.h;
    printf("\033[38;5;245m");
    if (tree[i] == -1) {
      l->w = maximum(l->minw, minimum(desired, p.w - 1 - r->minw));
      r->x += l->w + 1;
      r->w -= l->w + 1;
      owner->divider = (Divider){1, r->x - 1, p.y, p.h, p.x, p.w - 1};
      for (int j = 0; j < p.h; j++)
        printf("\033[%d;%dH│", p.y + 2 + j, r->x);
    } else {
      l->h = maximum(l->minh, minimum(desired, p.h - 1 - r->minh));
      r->y += l->h + 1;
      r->h -= l->h + 1;
      owner->divider = (Divider){0, r->y - 1, p.x, p.w, p.y, p.h - 1};
      printf("\033[%d;%dH", r->y + 1, p.x + 1);
      for (int j = 0; j < p.w; j++)
        printf("─");
    }
  }
  // Mark the focused rectangle on its bordering dividers.
  Pane *a = &panes[id];
  printf("\033[38;5;111m");
  for (int side = 0; side < 2; side++) {
    int x = side ? a->x + a->area.ws_col : a->x - 1;
    int y = side ? a->y + a->area.ws_row : a->y - 1;
    if (x >= 0 && x < full.w)
      for (int j = 0; j < a->area.ws_row; j++)
        printf("\033[%d;%dH│", a->y + 2 + j, x + 1);
    if (y >= 0 && y < full.h) {
      printf("\033[%d;%dH", y + 2, a->x + 1);
      for (int j = 0; j < a->area.ws_col; j++)
        printf("─");
    }
  }
  printf("\033[0m");
  free(boxes);
  return 1;
zoom:
  free(boxes);
  place(&panes[id], full);
  return 0;
}

// Adjacent panes share one divider. Prefer greatest overlap, then nearest
// center.
int bm_neighbor(int direction) {
  if (active < 0)
    return -1;
  Pane *a = &panes[active];
  int best = active, overlap = 0, distance = INT_MAX;
  for (int i = 0; i < capacity; i++) {
    Pane *b = &panes[i];
    if (!b->visible || i == active)
      continue;
    int dy = direction == 'A' || direction == 'B';
    if ((direction == 'A' && b->y + b->area.ws_row + 1 != a->y) ||
        (direction == 'B' && a->y + a->area.ws_row + 1 != b->y) ||
        (direction == 'C' && a->x + a->area.ws_col + 1 != b->x) ||
        (direction == 'D' && b->x + b->area.ws_col + 1 != a->x))
      continue;
    int x = dy ? a->x : a->y, y = dy ? b->x : b->y;
    int w = dy ? a->area.ws_col : a->area.ws_row,
        h = dy ? b->area.ws_col : b->area.ws_row;
    int common = minimum(x + w, y + h) - maximum(x, y),
        d = abs(2 * x + w - 2 * y - h);
    if (common > 0 &&
        (common > overlap || (common == overlap && d < distance))) {
      best = i;
      overlap = common;
      distance = d;
    }
  }
  return best;
}
// libvterm borrows the address of the agent, which moves when panes grow.
static void hook(Pane *a) {
  ga_hook(vterm_obtain_state(a->vt), &a->agent);
}

#include "update.inc"
// NUL separates arguments, so none of them passes through a shell.
static void exec_with_args(char *exe, const char *arg, size_t alen) {
  char *copy = malloc(alen + 1);
  char **argv = calloc(alen + 3, sizeof *argv);
  if (!copy || !argv)
    return;
  memcpy(copy, arg, alen);
  copy[alen] = 0;
  int argc = 0;
  argv[argc++] = exe;
  for (size_t i = 0; i < alen; i += strlen(copy + i) + 1)
    argv[argc++] = copy + i;
  execvp(exe, argv);
}

int bm_spawn(const char *p, size_t n, const char *cmd, size_t len,
             const char *arg, size_t alen) {
  int i = 0;
  while (i < capacity && panes[i].vt)
    i++;
  if (i == capacity) {
    if (capacity > (INT_MAX - 300) / 2)
      return -1;
    int next = capacity ? capacity * 2 : 8;
    struct pollfd *f = reallocarray(fds, next + 3, sizeof *f);
    if (!f)
      return -1;
    fds = f;
    Pane *grown = reallocarray(panes, next, sizeof *panes);
    if (!grown)
      return -1;
    panes = grown;
    memset(panes + capacity, 0, (next - capacity) * sizeof *panes);
    for (int j = 0; j < capacity; j++)
      if (panes[j].vt)
        hook(&panes[j]);
    capacity = next;
  }
  Pane *a = &panes[i];
  struct winsize w = content_size();
  *a = (Pane){.area = w};
  pid_t pid = forkpty(&a->fd, NULL, &cooked, &w);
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
    // Agent hooks can write status escape sequences to their own terminal.
    char *tty = ttyname(0);
    if (tty)
      setenv("BLOODMUX_TTY", tty, 1);
    setenv("TERM", "xterm-256color", 1);
    if (!strcmp(exe, "@update")) download_update();
    if (!strcmp(exe, "@git-action")) {
      // The script is constant. Pass every user value as a separate argument.
      char *copy = malloc(alen + 1);
      if (!copy) _exit(126);
      memcpy(copy, arg, alen);
      copy[alen] = 0;
      char *argv[24] = {
          "sh", "-c",
          "git --no-pager --literal-pathspecs \"$@\"; "
          "printf '\\n[exit %s] Press Enter to return' \"$?\"; read -r answer",
          "bloodmux"};
      int argc = 4;
      for (size_t i = 0; i < alen; i += strlen(copy + i) + 1) {
        if (argc >= 23) _exit(126);
        argv[argc++] = copy + i;
      }
      unsetenv("GIT_DIR");
      unsetenv("GIT_WORK_TREE");
      unsetenv("GIT_INDEX_FILE");
      unsetenv("GIT_COMMON_DIR");
      execv("/bin/sh", argv);
      _exit(127);
    }
    if (!strcmp(exe, "@private"))
      execl("/bin/sh", "sh", "-c",
            "git init && gh repo create \"$1\" --private --source=. "
            "--remote=origin; printf \"\\nPress Enter to return\"; read -r "
            "answer",
            "bloodmux", strndup(arg, alen), NULL);
    if (!strncmp(exe, "@run:", 5))
      execl("/bin/sh", "sh", "-c",
            "\"$0\" ${1:+\"$1\"}; printf '\\n[exit %s] Press Enter to close' "
            "\"$?\"; read -r answer",
            exe + 5, strndup(arg, alen), NULL);
    if (!strcmp(exe, "@login"))
      execlp("gh", "gh", "auth", "login", NULL);
    if (!strcmp(exe, "@git-commit-all")) {
      char *message = strndup(arg, alen);
      unsetenv("GIT_DIR");
      unsetenv("GIT_WORK_TREE");
      unsetenv("GIT_INDEX_FILE");
      unsetenv("GIT_COMMON_DIR");
      execl("/bin/sh", "sh", "-c",
            "git add --all && git --no-pager commit -m \"$1\"; "
            "printf '\\n[exit %s] Press Enter to return' \"$?\"; read -r answer",
            "bloodmux", message, NULL);
      _exit(127);
    }
    exec_with_args(exe, arg, alen);
    perror(exe);
    sleep(2);
    _exit(127);
  }
  a->agent.pid = pid;
  a->vt = vterm_new(w.ws_row, w.ws_col);
  vterm_set_utf8(a->vt, 1);
  a->screen = screen_new(a->vt, w.ws_row, w.ws_col);
  hook(a);
  return i;
}
static void release_pane(int id) {
  Pane *a = &panes[id];
  close(a->fd);
  vterm_free(a->vt);
  screen_free(a->screen);
  free(a->unsent);
  free(a->held);
  *a = (Pane){0};
  if (active == id)
    active = -1;
}

void bm_kill_tab(int id) {
  if (id < 0 || id >= capacity || active != id || !panes[id].vt)
    return;
  // Resolve the groups from this PTY, never from a cached, reusable PID.
  int fd = panes[id].fd;
  pid_t session = tcgetsid(fd);
  pid_t foreground = tcgetpgrp(fd);
  if (session > 1 && session != getsid(0)) {
    if (foreground > 1 && foreground != session)
      kill(-foreground, SIGKILL);
    kill(-session, SIGKILL);
  }
  release_pane(id);
}

static int live(int id) { return id >= 0 && id < capacity && panes[id].vt; }
static void write_pane(int id, const char *s, size_t n) {
  if (!live(id))
    return;
  // Keys and replies must not land inside a draft that is still being written.
  if (panes[id].unsent)
    queue_input(&panes[id], s, n);
  else
    sendall(panes[id].fd, s, n);
}
// Keyboard input, as opposed to terminal replies, answers a waiting agent.
void bm_input(int id, const char *s, size_t n) {
  if (live(id))
    ga_input(&panes[id].agent);
  write_pane(id, s, n);
}

// Last pane closed by its program, kept for the completion notice.
static struct {
  int id, code;
} closed = {.id = -1};
static void reap(void) {
  int status;
  pid_t pid;
  while ((pid = waitpid(-1, &status, WNOHANG)) > 0)
    for (int i = 0; i < capacity; i++)
      if (panes[i].vt && panes[i].agent.pid == pid)
        ga_exit_status(&panes[i].agent, status);
}
void bm_ga_track(int id) {
  if (live(id))
    panes[id].agent.tracked = 1;
}
int bm_ga_state(int id, char *note, size_t n, int32_t *quiet) {
  *quiet = 0;
  return live(id) ? ga_state(&panes[id].agent, note, n, quiet) : 0;
}
// Returns each pane that newly needs attention once, then -1.
int bm_ga_next(char *note, size_t n) {
  for (int i = 0; i < capacity; i++)
    if (panes[i].vt && panes[i].agent.announce) {
      int quiet;
      panes[i].agent.announce = 0;
      ga_state(&panes[i].agent, note, n, &quiet);
      return i;
    }
  return -1;
}
int bm_ga_closed(int id, int32_t *code) {
  if (id != closed.id)
    return 0;
  *code = closed.code;
  closed.id = -1;
  return 1;
}
// Lets views tell a lone Esc key from the start of an arrow key sequence.
static size_t queued;
int bm_pending(void) { return queued != 0; }
// Paint only modified rows, with all cursor addresses relative to the pane.
static void paint(Pane *a) {
  struct winsize w = a->area;
  Screen *s = a->screen;
  a->dirty = 0;
  if (size.ws_row < 2)
    return;
  printf("\033[?2026h\033[?25l");
  // New output moves every row of a scrolled view.
  if (s->view) {
    s->top = 0;
    s->bottom = s->rows;
  }
  for (int r = s->top; r < s->bottom && r < w.ws_row; r++) {
    printf("\033[%d;%dH", r + 2 + a->y, 1 + a->x);
    screen_emit(s, r);
  }
  s->top = s->rows;
  s->bottom = 0;
  if (a->scrolling) {
    char where[48];
    int n = snprintf(where, sizeof where, " [%d/%d  q] ", s->view, s->count);
    if (n <= w.ws_col)
      printf("\033[%d;%dH\033[0;7m%s", a->y + 2, a->x + w.ws_col - n + 1, where);
    // Repaint the row under the label next time.
    s->top = 0;
    s->bottom = 1;
  }
  // Background output must leave the cursor in the focused pane.
  a = &panes[active];
  VTermPos pos;
  vterm_state_get_cursorpos(vterm_obtain_state(a->vt), &pos);
  pos.row = minimum(pos.row, a->screen->rows - 1);
  pos.col = minimum(pos.col, a->screen->cols - 1);
  printf("\033[0m\033[%d;%dH\033[%d q%s\033[?2026l", pos.row + 2 + a->y,
         pos.col + 1 + a->x,
         a->screen->shape == VTERM_PROP_CURSORSHAPE_BAR_LEFT    ? 6
         : a->screen->shape == VTERM_PROP_CURSORSHAPE_UNDERLINE ? 4
                                                                : 2,
         a->screen->cursor && !a->screen->view ? "\033[?25h" : "");
  fflush(stdout);
}

int bm_focus(int id, const int32_t *tree, size_t n) {
  if (client < 0)
    return 1;
  if (id != selecting) selecting = -1;
  active = id;
  for (int i = 0; i < capacity; i++) {
    panes[i].divider.span = 0;
    panes[i].visible = 0;
    if (i != id && panes[i].scrolling) {
      panes[i].scrolling = 0;
      panes[i].screen->view = 0;
    }
  }
  out("\033[?25l\033[?1l\033[?2004l\033[?1000l\033[?1002l\033[?1006l\033["
      "0m\033[r\033[H\033[2J");
  if (id < 0)
    return 1;
  if (mouse_enabled) out("\033[?1002h\033[?1006h");
  int fit = arrange(tree, n, id);
  for (int i = 0; i < capacity; i++)
    if (panes[i].visible) {
      panes[i].screen->top = 0;
      panes[i].screen->bottom = panes[i].area.ws_row;
      paint(&panes[i]);
    }
  if (panes[id].paste)
    out("\033[?2004h");
  return fit;
}
static void redraw(int id) {
  Pane *a = &panes[id];
  a->screen->top = 0;
  a->screen->bottom = a->screen->rows;
  a->dirty = 1;
}
static int flush(int immediately);
void bm_scroll(int id) {
  if (!live(id))
    return;
  panes[id].scrolling = 1;
  redraw(id);
  flush(1);
}
void bm_history(const char *s, size_t n) {
  char text[16] = {0};
  memcpy(text, s, n < sizeof text - 1 ? n : sizeof text - 1);
  char *end;
  long lines = strtol(text, &end, 10);
  if (end != text && !*end)
    screen_set_history(lines > 100000 ? 100000 : (int)lines);
}
// Handles one key of the history view and returns the bytes it used. Terminals
// send arrows for the mouse wheel here, so the wheel scrolls as well.
static size_t scroll_key(int id, const unsigned char *p, size_t n) {
  Pane *a = &panes[id];
  Screen *s = a->screen;
  int page = s->rows > 1 ? s->rows - 1 : 1, move = 0, leave = 0;
  size_t used = 1;
  if (p[0] == 27 && n > 2 && (p[1] == '[' || p[1] == 'O')) {
    used = 2;
    while (used + 1 < n && (p[used] < 0x40 || p[used] > 0x7e))
      used++;
    int last = p[used++];
    if (last == 'A')
      move = 1;
    else if (last == 'B')
      move = -1;
    else if (last == '~' && p[2] == '5')
      move = page;
    else if (last == '~' && p[2] == '6')
      move = -page;
    else if (last == 'H')
      move = s->count;
    else if (last == 'F')
      move = -s->count;
  } else if (p[0] == 'k')
    move = 1;
  else if (p[0] == 'j')
    move = -1;
  else if (p[0] == 'b' || p[0] == 21)
    move = page;
  else if (p[0] == ' ' || p[0] == 'f' || p[0] == 4)
    move = -page;
  else if (p[0] == 'g')
    move = s->count;
  else if (p[0] == 'G')
    move = -s->count;
  else if (p[0] == 'q' || p[0] == 27 || p[0] == 13 || p[0] == 3)
    leave = 1;
  // Scrolling down past the newest line returns to the program.
  if (move < 0 && !s->view)
    leave = 1;
  int view = s->view + move;
  s->view = leave ? 0 : maximum(0, minimum(view, s->count));
  a->scrolling = !leave;
  redraw(id);
  return used;
}
#include "mouse.inc"
#include "runtime.inc"
static long long now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

// A flood repaints at most every FRAME milliseconds. Returns the wait until a
// deferred frame is due, or -1 when nothing is waiting.
#define FRAME 8
static long long painted;
static int flush(int immediately) {
  int waiting = 0;
  for (int i = 0; i < capacity; i++)
    waiting |= panes[i].vt && panes[i].dirty;
  if (!waiting || active < 0)
    return -1;
  long long left = painted + FRAME - now_ms();
  if (!immediately && left > 0)
    return (int)left;
  for (int i = 0; i < capacity; i++)
    if (panes[i].vt && panes[i].dirty && panes[i].visible)
      paint(&panes[i]);
    else if (panes[i].vt)
      panes[i].dirty = 0;
  painted = now_ms();
  return -1;
}

// Positive events above 255 represent resize, reconnect or a closed PTY.
// Refresh working directories periodically even for background cd commands.
static int idle_ticks;
int bm_save_due(void) {
  if (idle_ticks > 0) { idle_ticks--; return 0; }
  idle_ticks = 9;
  return 1;
}
int bm_event(int pass) {
  static unsigned char pending[4096];
  static size_t off, end;
  for (;;) {
    if (client < 0)
      off = end = 0;
    reap();
    // Code 257 means that an agent's status changed.
    if (ga_take_change())
      return 257;
    int resize = ctrl_resize && pass >= 0 && live(active) && !panes[active].scrolling;
    if ((mouse_enabled || resize) && live(active) && off < end && pending[off] == 27) {
      int event = 0;
      int used = pane_report(pending, &end, off, &event, pass >= 0, resize);
      if (used) {
        off += used;
        if (event) return event;
        continue;
      }
    }
    // Code 259 means that text is waiting to be drafted into an agent.
    if (request.ready) {
      request.ready = 0;
      return 259;
    }
    // Only plain terminal input scrolls, not a command or rename prompt.
    if (off < end && pass >= 0 && live(active) && panes[active].scrolling) {
      if (off < end && pending[off] != pass && panes[active].scrolling)
        off += scroll_key(active, pending + off, end - off);
      flush(1);
      if (off < end && pending[off] != pass) continue;
    }
    if (off < end) {
      if (pass < 0 || pending[off] == pass) {
        queued = end - off - 1;
        return pending[off++];
      }
      size_t from = off;
      while (off < end && pending[off] != pass &&
             (!(mouse_enabled || resize) || off == from || pending[off] != 27))
        off++;
      bm_input(active, (char *)pending + from, off - from);
      continue;
    }
    // Code 258 ticks once a second for autosave and config reload.
    static time_t last;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (last != now.tv_sec) {
      last = now.tv_sec;
      return 258;
    }
    struct pollfd empty[3], *f = fds ? fds : empty;
    f[0] = (struct pollfd){listener, POLLIN, 0};
    f[1] = (struct pollfd){client, POLLIN, 0};
    f[2] = (struct pollfd){client < 0 ? -1 : 0, POLLIN, 0};
    for (int i = 0; i < capacity; i++)
      f[i + 3] = (struct pollfd){panes[i].vt ? panes[i].fd : -1,
                                 POLLIN | (panes[i].unsent ? POLLOUT : 0), 0};
    // Sleep until the next tick, unless an older client needs size polling.
    int wait = client < 0 || notified ? 1000 : 150;
    int frame = flush(0);
    if (frame >= 0 && frame < wait)
      wait = frame;
    if (poll(f, capacity + 3, wait) < 0)
      continue;
    int joined = 0;
    if (f[1].revents) {
      char buf[64];
      ssize_t n = read(client, buf, sizeof buf);
      if (n > 0)
        notified = 1;
      else if (n == 0 || errno != EINTR)
        detach();
    }
    if (f[0].revents) {
      int s = accept4(listener, NULL, NULL, SOCK_CLOEXEC);
      if (s >= 0) {
        if (context_request(s)) {
        } else if (client >= 0) {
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
      return 256;
    }
    for (int i = 0; i < capacity; i++)
      if (f[i + 3].revents & POLLOUT)
        drain_input(&panes[i]);
    for (int i = 0; i < capacity; i++)
      if (f[i + 3].revents & ~POLLOUT) {
        Pane *a = &panes[i];
        char buf[32768];
        ssize_t n = read(a->fd, buf, sizeof buf);
        // A terminal read returns at most 4 KiB, so gather what is queued. The
        // limit keeps keyboard input and other panes responsive.
        struct pollfd more = {a->fd, POLLIN, 0};
        while (n > 0 && n < (ssize_t)sizeof buf && poll(&more, 1, 0) > 0) {
          ssize_t k = read(a->fd, buf + n, sizeof buf - n);
          if (k <= 0)
            break;
          n += k;
        }
        if (n < 0 && errno == EINTR)
          continue;
        if (n <= 0) {
          if (a->agent.tracked) {
            ga_wait(&a->agent);
            closed.id = i;
            closed.code = a->agent.exited ? a->agent.code : -1;
          }
          idle_ticks = 0;
          release_pane(i);
          return 300 + i;
        }
        ga_output(&a->agent);
        size_t burst = n;
        vterm_input_write(a->vt, buf, n);
        if (a->screen->bells) {
          a->screen->bells = 0;
          ga_bell(&a->agent);
        }
        size_t k;
        while ((k = vterm_output_read(a->vt, buf, sizeof buf)))
          write_pane(i, buf, k);
        // Query libvterm's paste mode after draining terminal replies.
        vterm_keyboard_start_paste(a->vt);
        int paste = vterm_output_read(a->vt, buf, sizeof buf) != 0;
        if (active >= 0 && a->visible) {
          a->dirty = 1;
          // Small bursts such as key echo never wait for a frame.
          if (burst < 512)
            flush(1);
          if (active == i && paste != a->paste)
            out(paste ? "\033[?2004h" : "\033[?2004l");
        }
        a->paste = paste;
        if (paste && a->held) {
          char *held = a->held;
          a->held = NULL;
          bm_ga_draft(i, held, strlen(held), 0);
          free(held);
        }
      }
    flush(0);
    if (client >= 0 && f[2].revents) {
      ssize_t n = read(0, pending, sizeof pending);
      if (n > 0) {
        idle_ticks = 0;
        off = 0;
        end = n;
      } else if (n == 0 || errno != EINTR)
        detach();
    }
  }
}
