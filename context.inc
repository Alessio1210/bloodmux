// Context for agents: text drafted into a pane without submitting it, and the
// requests behind it from `bmux send` or a mouse selection.

#define DRAFT_LIMIT (256 * 1024)

// One request waits at a time. Blood picks the agent and answers the sender.
static struct {
  char *data; // cwd, agent name and text, separated by NUL
  size_t len;
  int ready, reply;
} request = {.reply = -1};

static void queue_input(Pane *a, const char *s, size_t n) {
  // A stuck program must not grow the server without bound.
  if (a->unsent_len + n > 2 * DRAFT_LIMIT)
    return;
  char *grown = realloc(a->unsent, a->unsent_len + n);
  if (!grown)
    return;
  memcpy(grown + a->unsent_len, s, n);
  a->unsent = grown;
  a->unsent_len += n;
}

// Large drafts go out as the program reads them, so the server never blocks.
static void drain_input(Pane *a) {
  if (!a->vt || !a->unsent)
    return;
  int flags = fcntl(a->fd, F_GETFL);
  fcntl(a->fd, F_SETFL, flags | O_NONBLOCK);
  ssize_t n = write(a->fd, a->unsent, a->unsent_len);
  fcntl(a->fd, F_SETFL, flags);
  if (n < 0 && (errno == EAGAIN || errno == EINTR))
    return;
  if (n < 0 || (size_t)n == a->unsent_len) {
    free(a->unsent);
    a->unsent = NULL;
    a->unsent_len = 0;
    return;
  }
  a->unsent_len -= n;
  memmove(a->unsent, a->unsent + n, a->unsent_len);
}

// Control characters could end the paste early or submit the draft. Newlines
// survive only inside a bracketed paste. With hold, wait for paste mode.
void bm_ga_draft(int id, const char *s, size_t n, int hold) {
  if (id < 0 || id >= capacity || !panes[id].vt || n > DRAFT_LIMIT)
    return;
  Pane *a = &panes[id];
  if (hold && !a->paste) {
    free(a->held);
    a->held = strndup(s, n);
    return;
  }
  while (n && (s[n - 1] == '\n' || s[n - 1] == '\r'))
    n--;
  char *text = malloc(n + 13);
  if (!text)
    return;
  size_t used = 0;
  if (a->paste) {
    memcpy(text, "\033[200~", 6);
    used = 6;
  }
  for (size_t i = 0; i < n; i++) {
    unsigned char c = s[i];
    // C1 controls are U+0080 to U+009F, encoded as C2 80 to C2 9F.
    if (c == 0xc2 && i + 1 < n && (unsigned char)s[i + 1] < 0xa0) {
      i++;
      continue;
    }
    if (c == '\n' || c == '\t')
      text[used++] = a->paste ? c : ' ';
    else if (c >= 32 && c != 127)
      text[used++] = c;
  }
  if (a->paste) {
    memcpy(text + used, "\033[201~", 6);
    used += 6;
  }
  queue_input(a, text, used);
  free(text);
  drain_input(a);
}

static void answer(int fd, const char *s, size_t n) {
  sendall(fd, s, n);
  close(fd);
}
void bm_ga_reply(const char *s, size_t n) {
  if (request.reply >= 0)
    answer(request.reply, s, n);
  request.reply = -1;
}

// Takes ownership of data and replaces any request still waiting.
static void queue_request(char *data, size_t len, int reply) {
  static const char replaced[] = "no: replaced by a newer request";
  bm_ga_reply(replaced, sizeof replaced - 1);
  free(request.data);
  request.data = data;
  request.len = len;
  request.reply = reply;
  request.ready = 1;
}

// Drafts text into the agent of the focused project without submitting it.
// Bloodmux asks which agent to use when several are running.
void agent_selection(const char *text) {
  size_t n = text ? strnlen(text, DRAFT_LIMIT) : 0;
  if (!n)
    return;
  char *data = calloc(1, n + 2);
  if (!data)
    return;
  memcpy(data + 2, text, n);
  queue_request(data, n + 2, -1);
}

int64_t bm_ga_request(char *out, size_t cap) {
  size_t n = request.len < cap ? request.len : cap;
  if (n)
    memcpy(out, request.data, n);
  free(request.data);
  request.data = NULL;
  request.len = 0;
  return n;
}

static int exact_read(int fd, void *buf, size_t n) {
  while (n) {
    ssize_t k = read(fd, buf, n);
    if (k < 0 && errno == EINTR)
      continue;
    if (k <= 0)
      return 0;
    buf = (char *)buf + k;
    n -= k;
  }
  return 1;
}

static void receive_timeout(int fd, int seconds) {
  struct timeval t = {.tv_sec = seconds};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
}

// Senders start with 'S'. Anything else is a terminal attaching.
static int context_request(int s) {
  char kind = 0;
  receive_timeout(s, 2);
  if (recv(s, &kind, 1, MSG_PEEK) != 1 || kind != 'S') {
    receive_timeout(s, 0);
    return 0;
  }
  uint32_t len;
  char *data = NULL;
  if (exact_read(s, &kind, 1) && exact_read(s, &len, sizeof len) &&
      len <= DRAFT_LIMIT + PATH_MAX + 256 && (data = malloc(len + 1)) &&
      exact_read(s, data, len))
    queue_request(data, len, s);
  else {
    free(data);
    close(s);
  }
  return 1;
}

typedef struct {
  char *data;
  size_t len;
} Draft;

static int append(Draft *d, const char *s, size_t n) {
  if (d->len + n > DRAFT_LIMIT || memchr(s, 0, n))
    return 0;
  memcpy(d->data + d->len, s, n);
  d->len += n;
  return 1;
}

static int append_stream(Draft *d, FILE *f) {
  char buf[8192];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)))
    if (!append(d, buf, n))
      return 0;
  return !ferror(f);
}

// The `bmux send` client. args holds its NUL-terminated arguments.
int bm_cli_send(const char *path, size_t plen, const char *args, size_t alen) {
  static const char usage[] =
      "Usage: bmux send [--to AGENT] [--file PATH]... [TEXT...]\n"
      "Reads standard input as well when it is not a terminal.\n";
  const char *to = "";
  Draft text = {malloc(DRAFT_LIMIT), 0};
  Draft files = {malloc(DRAFT_LIMIT), 0};
  char *copy = malloc(alen + 1);
  if (!text.data || !files.data || !copy || plen >= sizeof addr.sun_path)
    return 1;
  memcpy(copy, args, alen);
  copy[alen] = 0;
  int fits = 1, options = 1;
  for (size_t i = 0; i < alen && fits; i += strlen(copy + i) + 1) {
    char *arg = copy + i;
    size_t next = i + strlen(arg) + 1;
    if (options && !strcmp(arg, "--")) {
      options = 0;
    } else if (options && (!strcmp(arg, "--to") || !strcmp(arg, "--file"))) {
      if (next >= alen) {
        fputs(usage, stderr);
        return 2;
      }
      i = next;
      if (arg[2] == 't') {
        to = copy + i;
        continue;
      }
      FILE *f = fopen(copy + i, "r");
      if (!f) {
        perror(copy + i);
        return 1;
      }
      fits = append(&files, copy + i, strlen(copy + i)) &&
             append(&files, ":\n", 2) && append_stream(&files, f) &&
             append(&files, "\n", 1);
      fclose(f);
    } else if (options && arg[0] == '-' && arg[1]) {
      fputs(usage, strcmp(arg, "--help") ? stderr : stdout);
      return strcmp(arg, "--help") ? 2 : 0;
    } else {
      fits = (!text.len || append(&text, " ", 1)) &&
             append(&text, arg, strlen(arg));
    }
  }
  if (fits && files.len)
    fits = (!text.len || append(&text, "\n\n", 2)) &&
           append(&text, files.data, files.len);
  if (fits && !isatty(0)) {
    Draft input = {files.data, 0};
    fits = append_stream(&input, stdin) &&
           (!input.len || ((!text.len || append(&text, "\n\n", 2)) &&
                           append(&text, input.data, input.len)));
  }
  if (!fits) {
    fputs("bmux send: only text up to 256 KiB can be sent\n", stderr);
    return 1;
  }
  if (!text.len) {
    fputs(usage, stderr);
    return 2;
  }
  memcpy(addr.sun_path, path, plen);
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (connect(s, (void *)&addr, sizeof addr)) {
    fputs("bmux send: Bloodmux is not running\n", stderr);
    return 1;
  }
  signal(SIGPIPE, SIG_IGN);
  char cwd[PATH_MAX];
  if (!getcwd(cwd, sizeof cwd))
    cwd[0] = 0;
  uint32_t len = strlen(cwd) + strlen(to) + 2 + text.len;
  sendall(s, "S", 1);
  sendall(s, (char *)&len, sizeof len);
  sendall(s, cwd, strlen(cwd) + 1);
  sendall(s, to, strlen(to) + 1);
  sendall(s, text.data, text.len);
  char reply[512];
  size_t used = 0;
  receive_timeout(s, 10);
  ssize_t k;
  while (used < sizeof reply - 1 &&
         (k = read(s, reply + used, sizeof reply - 1 - used)) > 0)
    used += k;
  reply[used] = 0;
  if (!strncmp(reply, "ok: ", 4)) {
    puts(reply + 4);
    return 0;
  }
  fprintf(stderr, "bmux send: %s\n",
          !strncmp(reply, "no: ", 4)
              ? reply + 4
              : "no answer. An older server needs :upgrade first.");
  return 1;
}
