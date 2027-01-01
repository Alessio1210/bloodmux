#define _GNU_SOURCE
#include "git_agents.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>

// Only absolute PATH entries count, so a repository cannot supply a program.
static int find_program(const char *name, char *out, size_t n) {
  const char *path = getenv("PATH");
  if (!path)
    path = "/usr/bin:/bin";
  while (*path) {
    size_t len = strcspn(path, ":");
    if (*path == '/' &&
        (size_t)snprintf(out, n, "%.*s/%s", (int)len, path, name) < n &&
        !access(out, X_OK))
      return 1;
    path += len;
    if (*path)
      path++;
  }
  return 0;
}

// Whether a configured program can be started, by name or by path.
int bm_ga_which(const char *s, size_t n) {
  char path[PATH_MAX], *name = strndup(s, n);
  int found = name && n && strlen(name) == n &&
              (strchr(name, '/') ? !access(name, X_OK)
                                 : find_program(name, path, sizeof path));
  free(name);
  return found;
}

static long long milliseconds(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

typedef struct {
  char *key, *value;
} Setting;
typedef struct {
  Setting *item;
  int count, capacity;
} Settings;

static int add(Settings *s, const char *prefix, const char *name, size_t len,
               const char *suffix, const char *value) {
  if (s->count == s->capacity) {
    int next = s->capacity ? s->capacity * 2 : 32;
    Setting *grown = reallocarray(s->item, next, sizeof *grown);
    if (!grown)
      return -1;
    s->item = grown;
    s->capacity = next;
  }
  Setting *x = &s->item[s->count];
  if (asprintf(&x->key, "%s%.*s%s", prefix, (int)len, name, suffix) < 0)
    return -1;
  x->value = strdup(value);
  if (!x->value)
    return -1;
  s->count++;
  return 0;
}

// Runs one git process. Returns the byte count. Failures yield stderr.
static size_t run(const char *git, const char *dir, char *const *argv,
                  const Settings *config, char *out, size_t cap, int timeout,
                  int *status) {
  int o[2], e[2];
  *status = -1;
  if (pipe2(o, O_CLOEXEC))
    return 0;
  if (pipe2(e, O_CLOEXEC)) {
    close(o[0]);
    close(o[1]);
    return 0;
  }
  pid_t pid = fork();
  if (!pid) {
    setpgid(0, 0);
    signal(SIGCHLD, SIG_DFL);
    signal(SIGPIPE, SIG_DFL);
    int null = open("/dev/null", O_RDONLY);
    dup2(null, 0);
    dup2(o[1], 1);
    dup2(e[1], 2);
    close_range(3, ~0U, 0);
    static const char *drop[] = {
        "GIT_DIR",           "GIT_WORK_TREE",
        "GIT_INDEX_FILE",    "GIT_COMMON_DIR",
        "GIT_NAMESPACE",     "GIT_OBJECT_DIRECTORY",
        "GIT_EXTERNAL_DIFF", "GIT_CONFIG_PARAMETERS"};
    for (size_t i = 0; i < sizeof drop / sizeof *drop; i++)
      unsetenv(drop[i]);
    setenv("GIT_OPTIONAL_LOCKS", "0", 1);
    setenv("GIT_TERMINAL_PROMPT", "0", 1);
    setenv("GIT_NO_LAZY_FETCH", "1", 1);
    setenv("GIT_PAGER", "cat", 1);
    setenv("LC_ALL", "C", 1);
    char name[48], number[16];
    snprintf(number, sizeof number, "%d", config->count);
    setenv("GIT_CONFIG_COUNT", number, 1);
    for (int i = 0; i < config->count; i++) {
      snprintf(name, sizeof name, "GIT_CONFIG_KEY_%d", i);
      setenv(name, config->item[i].key, 1);
      snprintf(name, sizeof name, "GIT_CONFIG_VALUE_%d", i);
      setenv(name, config->item[i].value, 1);
    }
    if (chdir(dir)) {
      perror("project");
      _exit(126);
    }
    execv(git, argv);
    perror("git");
    _exit(127);
  }
  close(o[1]);
  close(e[1]);
  if (pid < 0) {
    close(o[0]);
    close(e[0]);
    return 0;
  }
  setpgid(pid, pid);
  char error[4096];
  size_t used = 0, errors = 0;
  struct pollfd f[2] = {{o[0], POLLIN, 0}, {e[0], POLLIN, 0}};
  long long deadline = milliseconds() + timeout;
  int stopped = 0;
  while ((f[0].fd >= 0 || f[1].fd >= 0) && !stopped) {
    long long left = deadline - milliseconds();
    if (left <= 0) {
      stopped = -2;
      break;
    }
    if (poll(f, 2, left) < 0)
      continue;
    for (int i = 0; i < 2; i++) {
      if (!f[i].revents)
        continue;
      char buf[16384];
      ssize_t n = read(f[i].fd, buf, sizeof buf);
      if (n < 0 && errno == EINTR)
        continue;
      if (n <= 0) {
        f[i].fd = -1;
        continue;
      }
      if (i) {
        size_t k = sizeof error - errors;
        k = (size_t)n < k ? (size_t)n : k;
        memcpy(error + errors, buf, k);
        errors += k;
      } else {
        size_t k = cap - used;
        if ((size_t)n > k)
          stopped = -3;
        else
          k = n;
        memcpy(out + used, buf, k);
        used += k;
      }
    }
  }
  if (stopped)
    kill(-pid, SIGKILL);
  close(o[0]);
  close(e[0]);
  int result = 0;
  pid_t waited;
  do
    waited = waitpid(pid, &result, 0);
  while (waited < 0 && errno == EINTR);
  if (stopped) {
    *status = stopped;
    return used;
  }
  *status = waited == pid && WIFEXITED(result) ? WEXITSTATUS(result) : -1;
  if (*status && !used) {
    used = errors < cap ? errors : cap;
    memcpy(out, error, used);
  }
  return used;
}

// Same-length replacement keeps NUL separators and offsets intact.
static void valid_utf8(unsigned char *s, size_t n) {
  for (size_t i = 0; i < n;) {
    unsigned c = s[i];
    size_t k = c < 128                ? 1
               : c >= 194 && c <= 223 ? 2
               : c >= 224 && c <= 239 ? 3
               : c >= 240 && c <= 244 ? 4
                                      : 0;
    int ok = k && i + k <= n;
    for (size_t j = 1; ok && j < k; j++)
      ok = (s[i + j] & 192) == 128;
    if (ok && k > 2)
      ok = !((c == 224 && s[i + 1] < 160) || (c == 237 && s[i + 1] > 159) ||
             (c == 240 && s[i + 1] < 144) || (c == 244 && s[i + 1] > 143));
    if (ok)
      i += k;
    else
      s[i++] = '?';
  }
}

// Repository configuration must never start programs. User and system settings
// such as Git LFS remain in force.
static int harden(const char *git, const char *dir, Settings *s) {
  static const char *fixed[][2] = {{"core.hooksPath", "/dev/null"},
                                   {"core.fsmonitor", "false"},
                                   {"submodule.recurse", "false"},
                                   {"protocol.allow", "never"},
                                   {"color.ui", "false"}};
  for (size_t i = 0; i < sizeof fixed / sizeof *fixed; i++)
    if (add(s, fixed[i][0], "", 0, "", fixed[i][1]))
      return -1;
  size_t cap = 1 << 16;
  char *buf = malloc(cap + 1);
  if (!buf)
    return -1;
  char *argv[] = {"git",  "config",       "--show-scope",      "-z",
                  "--name-only", "--get-regexp", "^(filter|hook)\\.", NULL};
  int status;
  size_t n = run(git, dir, argv, s, buf, cap, 2000, &status);
  int result = 0;
  if (status == 1)
    n = 0;
  else if (status)
    result = -1;
  buf[n] = 0;
  for (char *p = buf; !result && p < buf + n;) {
    char *scope = p;
    p += strlen(p) + 1;
    if (p >= buf + n)
      break;
    char *key = p;
    p += strlen(p) + 1;
    if (strcmp(scope, "local") && strcmp(scope, "worktree"))
      continue;
    char *first = strchr(key, '.'), *last = strrchr(key, '.');
    if (!first || first == last)
      continue;
    size_t len = last - first - 1;
    if (!strncmp(key, "filter.", 7)) {
      result |= add(s, "filter.", first + 1, len, ".clean", "");
      result |= add(s, "filter.", first + 1, len, ".smudge", "");
      result |= add(s, "filter.", first + 1, len, ".process", "");
      result |= add(s, "filter.", first + 1, len, ".required", "false");
    } else {
      result |= add(s, "hook.", first + 1, len, ".command", "true");
      result |= add(s, "hook.", first + 1, len, ".enabled", "false");
    }
    if (s->count > 1024)
      result = -1;
  }
  free(buf);
  return result;
}

// args holds NUL-terminated git arguments. status is the exit code, -1 when git
// cannot run, -2 on timeout, or -3 when output exceeds the buffer.
int64_t bm_ga_git(const char *p, size_t n, const char *args, size_t alen,
                  char *out, size_t cap, int32_t *status, int32_t timeout) {
  char git[PATH_MAX], *dir = strndup(p, n), *copy = malloc(alen + 1);
  *status = -1;
  size_t used = 0;
  Settings config = {0};
  char **argv = calloc(alen + 5, sizeof *argv);
  if (dir && copy && argv && strlen(dir) == n && n && dir[0] == '/' &&
      find_program("git", git, sizeof git) &&
      !harden(git, dir, &config)) {
    memcpy(copy, args, alen);
    copy[alen] = 0;
    int argc = 0;
    argv[argc++] = "git";
    argv[argc++] = "--no-pager";
    argv[argc++] = "--literal-pathspecs";
    for (size_t i = 0; i < alen; i += strlen(copy + i) + 1)
      argv[argc++] = copy + i;
    used = run(git, dir, argv, &config, out, cap, timeout, status);
    valid_utf8((unsigned char *)out, used);
  }
  for (int i = 0; i < config.count; i++) {
    free(config.item[i].key);
    free(config.item[i].value);
  }
  free(config.item);
  free(argv);
  free(copy);
  free(dir);
  return used;
}

// Makes untrusted text safe for one terminal row: no control sequences, tabs
// expanded, scrolled by skip columns and clipped to cols columns.
int64_t bm_ga_line(const char *s, size_t n, char *out, size_t cap, int32_t cols,
                   int32_t skip) {
  static locale_t utf8;
  if (!utf8)
    utf8 = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
  locale_t old = utf8 ? uselocale(utf8) : (locale_t)0;
  size_t used = 0;
  int column = 0, end = cols + skip;
  mbstate_t state = {0};
  for (size_t i = 0; i < n && column < end;) {
    wchar_t c;
    size_t k = mbrtowc(&c, s + i, n - i, &state);
    if (k == 0 || k > n - i) {
      memset(&state, 0, sizeof state);
      k = 1;
      c = (unsigned char)s[i] < 128 ? s[i] : L'?';
    }
    const char *bytes = s + i;
    size_t len = k;
    int width = wcwidth(c), repeat = 1;
    i += k;
    if (c == L'\t') {
      bytes = " ";
      len = width = 1;
      repeat = 4 - column % 4;
    } else if (c < 32 || (c >= 127 && c < 160) || width < 0 ||
               (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) {
      bytes = "?";
      len = width = 1;
    }
    for (; repeat && column + width <= end; repeat--, column += width)
      if (column >= skip && used + len <= cap) {
        memcpy(out + used, bytes, len);
        used += len;
      }
    if (repeat)
      break;
  }
  if (old)
    uselocale(old);
  return used;
}

// Desktop notifications receive the text as one argument. No shell runs.
void bm_ga_desktop(const char *s, size_t n) {
  char path[PATH_MAX], *text = strndup(s, n);
  if (text && find_program("notify-send", path, sizeof path) && !fork()) {
    signal(SIGCHLD, SIG_DFL);
    int null = open("/dev/null", O_RDWR);
    for (int i = 0; i < 3; i++)
      dup2(null, i);
    close_range(3, ~0U, 0);
    execl(path, "notify-send", "--app-name=Bloodmux", "--", "Bloodmux", text,
          NULL);
    _exit(127);
  }
  free(text);
}

// Agent state comes only from what a pane reports: output, bell, notification
// escape sequences, keyboard input and process exit. Screen text is not parsed.
static int changed;
int ga_take_change(void) {
  int result = changed;
  changed = 0;
  return result;
}
static void attention(GaAgent *a, const char *note) {
  snprintf(a->note, sizeof a->note, "%s", note);
  for (unsigned char *p = (unsigned char *)a->note; *p; p++)
    if (*p < 32 || *p == 127)
      *p = ' ';
  valid_utf8((unsigned char *)a->note, strlen(a->note));
  // Announce a transition once, not every repeated bell.
  if (!a->attention)
    a->announce = changed = 1;
  a->attention = 1;
}
static void resume(GaAgent *a) {
  if (!a->attention)
    return;
  a->attention = a->announce = 0;
  a->note[0] = 0;
  changed = 1;
}
void ga_bell(GaAgent *a) {
  if (a->tracked && !a->attention)
    attention(a, "");
}
void ga_input(GaAgent *a) { resume(a); }
void ga_output(GaAgent *a) { a->output = time(NULL); }

static void report(GaAgent *a, int command, char *text) {
  if (command == 777 && !strcmp(text, "bloodmux;waiting"))
    attention(a, "");
  else if (command == 777 && !strcmp(text, "bloodmux;running"))
    resume(a);
  else if (command == 777 && !strncmp(text, "notify;", 7)) {
    for (char *p = text + 7; *p; p++)
      if (*p == ';')
        *p = ' ';
    attention(a, text + 7);
  } else if (command == 9) {
    // OSC 9;4 reports progress rather than a notification.
    if (*text && strncmp(text, "4;", 2) && strcmp(text, "4"))
      attention(a, text);
  } else if (command == 99) {
    char *payload = strchr(text, ';');
    if (payload && payload[1])
      attention(a, payload + 1);
  }
}
static int osc(int command, VTermStringFragment frag, void *user) {
  GaAgent *a = user;
  if (command != 9 && command != 99 && command != 777)
    return 0;
  if (frag.initial)
    a->len = 0;
  size_t room = sizeof a->partial - 1 - a->len;
  size_t n = frag.len < room ? frag.len : room;
  memcpy(a->partial + a->len, frag.str, n);
  a->len += n;
  if (frag.final) {
    a->partial[a->len] = 0;
    report(a, command, a->partial);
    a->len = 0;
  }
  return 1;
}
static const VTermStateFallbacks fallbacks = {.osc = osc};
void ga_hook(VTermState *state, GaAgent *a) {
  vterm_state_set_unrecognised_fallbacks(state, &fallbacks, a);
}
void ga_exit_status(GaAgent *a, int status) {
  a->exited = 1;
  a->code = WIFEXITED(status)     ? WEXITSTATUS(status)
            : WIFSIGNALED(status) ? 256 + WTERMSIG(status)
                                  : -1;
  if (a->tracked)
    changed = 1;
}
// The terminal can close a moment before the process becomes waitable.
void ga_wait(GaAgent *a) {
  for (int i = 0; !a->exited && i < 50; i++) {
    int status;
    pid_t result = waitpid(a->pid, &status, WNOHANG);
    if (result == a->pid)
      ga_exit_status(a, status);
    else if (result < 0)
      return;
    else
      usleep(4000);
  }
}
// 0 untracked, 1 running, 2 waiting, 3 process exited with its terminal open.
int ga_state(const GaAgent *a, char *note, size_t n, int *quiet) {
  size_t len = strlen(a->note);
  if (n) {
    memset(note, 0, n);
    memcpy(note, a->note, len < n ? len : n);
  }
  *quiet = a->output ? (int)(time(NULL) - a->output) : 0;
  return a->tracked && a->exited ? 3 : a->attention ? 2 : a->tracked;
}
