// Git integration and agent tracking. See docs/git-agents.md.
#ifndef BLOODMUX_GIT_AGENTS_H
#define BLOODMUX_GIT_AGENTS_H
#include <sys/types.h>
#include <time.h>
#include <vterm.h>

typedef struct {
  pid_t pid;
  int tracked, attention, announce, exited, code;
  time_t output;
  size_t len;
  char note[160], partial[160];
} GaAgent;

// Exit codes are 0-255, 256 + signal, or -1 when unknown.
void ga_hook(VTermScreen *screen, GaAgent *agent);
void ga_bell(GaAgent *agent);
void ga_output(GaAgent *agent);
void ga_input(GaAgent *agent);
void ga_exit_status(GaAgent *agent, int status);
void ga_wait(GaAgent *agent);
int ga_take_change(void);
int ga_state(const GaAgent *agent, char *note, size_t n, int *quiet);
#endif
