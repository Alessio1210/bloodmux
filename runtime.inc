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
  int sock, tty, slots, ack, notified, history;
  struct termios mode;
  struct winsize window;
} Transfer;
#define BM_VERSION 0x424d555800000004ULL
static int ack_fd = -1;

static int resume_server(int fd) {
  Transfer h;
  if (!exact_read(fd, &h, sizeof h) || h.magic != BM_VERSION || h.slots < 0)
    _exit(2);
  listener = h.sock;
  client = h.tty;
  capacity = h.slots;
  ack_fd = h.ack;
  notified = h.notified;
  screen_set_history(h.history);
  size = h.window;
  cooked = h.mode;
  signal(SIGCHLD, SIG_DFL);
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
    p->screen = screen_new(p->vt, p->area.ws_row, p->area.ws_col);
    if (!exact_read(fd, &p->agent, sizeof p->agent))
      _exit(2);
    hook(p);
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
    int lines;
    if (!exact_read(fd, &lines, sizeof lines) || lines < 0)
      _exit(2);
    while (lines--) {
      int size;
      if (!exact_read(fd, &size, sizeof size) || size < 0)
        _exit(2);
      unsigned char *line = malloc(size + 1);
      if (!line || !exact_read(fd, line, size))
        _exit(2);
      screen_history_add(p->screen, line, size);
      free(line);
    }
  }
  int state;
  if (!exact_read(fd, &state, sizeof state))
    _exit(2);
  close(fd);
  unsetenv("BLOODMUX_RESUME_V2");
  return state + 2;
}

void bm_ready(int state) {
  close(state);
  if (write(ack_fd, "Y", 1) != 1)
    _exit(2);
  close(ack_fd);
  for (int i = 0; i < capacity; i++)
    if (panes[i].vt) {
      // Programs redraw fully only when the size really changes.
      struct winsize smaller = panes[i].area;
      if (smaller.ws_row > 1) {
        smaller.ws_row--;
        ioctl(panes[i].fd, TIOCSWINSZ, &smaller);
      }
    }
  usleep(100000);
  for (int i = 0; i < capacity; i++)
    if (panes[i].vt)
      ioctl(panes[i].fd, TIOCSWINSZ, &panes[i].area);
}

static void inherit(int fd) {
  if (fcntl(fd, F_SETFD, 0) < 0)
    _exit(2);
}

// Serializes visible cells with their colors. Scroll regions, mouse modes and
// the hidden main screen are rebuilt only when the program redraws.
static void export_screen(int fd, Pane *p) {
  off_t pos = lseek(fd, 0, SEEK_CUR);
  int len = 0;
  sendall(fd, (char *)&len, sizeof len);
  int terminal = dup(1);
  fflush(stdout);
  if (terminal < 0 || dup2(fd, 1) < 0)
    _exit(2);
  p->screen->view = 0;
  if (p->screen->alternate)
    printf("\033[?1049h");
  for (int r = 0; r < p->screen->rows; r++) {
    printf("\033[%d;1H", r + 1);
    screen_emit(p->screen, r);
  }
  VTermPos cur;
  vterm_state_get_cursorpos(vterm_obtain_state(p->vt), &cur);
  printf("\033[0m\033[%d;%dH%s%s", cur.row + 1, cur.col + 1,
         p->screen->cursor ? "" : "\033[?25l", p->paste ? "\033[?2004h" : "");
  fflush(stdout);
  dup2(terminal, 1);
  close(terminal);
  len = lseek(fd, 0, SEEK_CUR) - pos - sizeof len;
  if (pwrite(fd, &len, sizeof len, pos) != sizeof len)
    _exit(2);
  sendall(fd, (char *)&p->screen->count, sizeof p->screen->count);
  for (int i = 0; i < p->screen->count; i++) {
    int size;
    const unsigned char *line = screen_history_get(p->screen, i, &size);
    sendall(fd, (char *)&size, sizeof size);
    sendall(fd, (const char *)line, size);
  }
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
                  pipefd[1],  notified, screen_history(), cooked, size};
    inherit(listener);
    inherit(client);
    inherit(pipefd[1]);
    sendall(fd, (char *)&h, sizeof h);
    for (int i = 0; i < capacity; i++) {
      int master = panes[i].vt ? panes[i].fd : -1;
      sendall(fd, (char *)&master, sizeof master);
      if (master >= 0) {
        inherit(master);
        sendall(fd, (char *)&panes[i].agent, sizeof panes[i].agent);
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
    setenv("BLOODMUX_RESUME_V2", number, 1);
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
  // A replacement that never answered must not linger and grab the terminal.
  if (pid > 0) {
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
  }
  return 0;
}

// 1 while the pane runs a program that Bloodmux started as an agent.
int bm_ga_agent(int id) {
  return id >= 0 && id < capacity && panes[id].vt && panes[id].agent.tracked &&
         !panes[id].agent.exited;
}
