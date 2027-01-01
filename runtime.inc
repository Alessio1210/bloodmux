// Server-only helpers. No command history or screen data is written to disk.
#include <sys/mman.h>
#include <time.h>

uint64_t bm_cwd(int id, char *dst, size_t cap) {
  if (id < 0 || id >= capacity || !panes[id].vt)
    return 0;
  char proc[80];
  pid_t fg = tcgetpgrp(panes[id].fd);
  snprintf(proc, sizeof proc, "/proc/%d/cwd", fg);
  ssize_t n = readlink(proc, dst, cap);
  return n > 0 && (size_t)n < cap ? (uint64_t)n : 0;
}

void bm_discard(int id) {
  if (id >= 0 && id < capacity && panes[id].vt)
    release_pane(id);
}

// Keep the old server alive until the new binary acknowledges all inherited
// PTYs, socket descriptors and tab metadata. A failed exec leaves it in charge.
typedef struct {
  uint64_t magic;
  int sock, tty, slots, ack;
  struct termios mode;
  struct winsize window;
} Transfer;
#define BM_VERSION 0x424d555800000001ULL
static int ack_fd = -1;
static int exact_read(int fd, void *buf, size_t n) {
  while (n) {
    ssize_t k = read(fd, buf, n);
    if (k <= 0)
      return 0;
    buf = (char *)buf + k;
    n -= k;
  }
  return 1;
}

static int resume_server(int fd) {
  Transfer h;
  if (!exact_read(fd, &h, sizeof h) || h.magic != BM_VERSION || h.slots < 0)
    _exit(2);
  listener = h.sock;
  client = h.tty;
  capacity = h.slots;
  ack_fd = h.ack;
  size = h.window;
  cooked = h.mode;
  signal(SIGCHLD, SIG_IGN);
  fcntl(listener, F_SETFD, FD_CLOEXEC);
  fcntl(client, F_SETFD, FD_CLOEXEC);
  panes = calloc(capacity, sizeof *panes);
  fds = calloc(capacity + 3, sizeof *fds);
  if ((capacity && !panes) || !fds)
    _exit(2);
  for (int i = 0; i < capacity; i++) {
    int master;
    if (!exact_read(fd, &master, sizeof master))
      _exit(2);
    if (master < 0)
      continue;
    Pane *p = &panes[i];
    p->fd = master;
    if (ioctl(master, TIOCGWINSZ, &p->area))
      _exit(2);
    p->vt = vterm_new(p->area.ws_row, p->area.ws_col);
    if (!p->vt)
      _exit(2);
    vterm_set_utf8(p->vt, 1);
    p->screen = vterm_obtain_screen(p->vt);
    vterm_screen_set_callbacks(p->screen, &callbacks, p);
    vterm_screen_set_damage_merge(p->screen, VTERM_DAMAGE_SCREEN);
    vterm_screen_enable_altscreen(p->screen, 1);
    vterm_screen_reset(p->screen, 1);
    int len;
    if (!exact_read(fd, &len, sizeof len) || len < 0)
      _exit(2);
    while (len) {
      char buf[8192];
      int chunk = minimum(len, sizeof buf);
      if (!exact_read(fd, buf, chunk))
        _exit(2);
      vterm_input_write(p->vt, buf, chunk);
      len -= chunk;
    }
  }
  int state;
  if (!exact_read(fd, &state, sizeof state))
    _exit(2);
  close(fd);
  unsetenv("BLOODMUX_RESUME_V1");
  return state + 2;
}

void bm_ready(int state) {
  close(state);
  if (write(ack_fd, "Y", 1) != 1)
    _exit(2);
  close(ack_fd);
  for (int i = 0; i < capacity; i++)
    if (panes[i].vt) {
      pid_t fg = tcgetpgrp(panes[i].fd);
      if (fg > 1)
        kill(-fg, SIGWINCH);
    }
}

static void inherit(int fd) {
  if (fcntl(fd, F_SETFD, 0) < 0)
    _exit(2);
}

static void export_screen(int fd, Pane *p) {
  off_t pos = lseek(fd, 0, SEEK_CUR);
  int len = 0;
  if (write(fd, &len, sizeof len) != sizeof len)
    _exit(2);
  int cols = p->area.ws_col;
  char *row = malloc(cols * 32 + 16);
  if (!row)
    _exit(2);
  for (int r = 0; r < p->area.ws_row; r++) {
    size_t n = vterm_screen_get_text(p->screen, row, cols * 32,
                                     (VTermRect){r, r + 1, 0, cols});
    if (n) {
      dprintf(fd, "\033[%d;1H", r + 1);
      sendall(fd, row, n);
    }
  }
  free(row);
  VTermPos cur;
  vterm_state_get_cursorpos(vterm_obtain_state(p->vt), &cur);
  dprintf(fd, "\033[%d;%dH%s", cur.row + 1, cur.col + 1,
          p->paste ? "\033[?2004h" : "");
  len = lseek(fd, 0, SEEK_CUR) - pos - sizeof len;
  if (pwrite(fd, &len, sizeof len, pos) != sizeof len)
    _exit(2);
}

int bm_upgrade(const char *data, size_t n) {
  int pipefd[2];
  if (client < 0 || !executable[0] || pipe2(pipefd, O_CLOEXEC))
    return 0;
  pid_t pid = fork();
  if (!pid) {
    close(pipefd[0]);
    int fd = memfd_create("bloodmux-v1", 0), state = memfd_create("tabs", 0);
    if (fd < 0 || state < 0)
      _exit(2);
    Transfer h = {BM_VERSION, listener, client, capacity,
                  pipefd[1],  cooked,   size};
    inherit(listener);
    inherit(client);
    inherit(pipefd[1]);
    sendall(fd, (char *)&h, sizeof h);
    for (int i = 0; i < capacity; i++) {
      int master = panes[i].vt ? panes[i].fd : -1;
      sendall(fd, (char *)&master, sizeof master);
      if (master >= 0) {
        inherit(master);
        export_screen(fd, &panes[i]);
      }
    }
    sendall(fd, (char *)&state, sizeof state);
    if (write(state, data, n) != (ssize_t)n)
      _exit(2);
    lseek(state, 0, SEEK_SET);
    lseek(fd, 0, SEEK_SET);
    char number[32];
    snprintf(number, sizeof number, "%d", fd);
    setenv("BLOODMUX_RESUME_V1", number, 1);
    execl(executable, executable, NULL);
    _exit(2);
  }
  close(pipefd[1]);
  struct pollfd ready = {pipefd[0], POLLIN, 0};
  char reply;
  if (pid > 0 && poll(&ready, 1, 10000) > 0 &&
      read(pipefd[0], &reply, 1) == 1 && reply == 'Y')
    _exit(0);
  close(pipefd[0]);
  return 0;
}
