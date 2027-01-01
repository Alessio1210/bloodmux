# Git, worktrees and agents

## Git view and diffs

The dashboard shows the selected project's branch, ahead and behind counts and
number of changes. Press **v** there, **Ctrl+b g** in a shell, or run `:git`.

| Key | Git view | Diff viewer |
| --- | --- | --- |
| **j/k**, arrows, wheel | Select a file | Scroll |
| **Enter** | Open the diff | |
| **space** / **b** | | Page down or up (also **d/u**, PageDown/PageUp) |
| **g** / **G** | | Top or bottom |
| **h/l**, left/right | | Scroll sideways |
| **n** / **p** | | Next or previous hunk |
| **]** / **[** | | Next or previous file |
| **t** | | All changes, staged only, unstaged only |
| **r** | Refresh | |
| **w** | Worktrees | |
| **q** or **Esc** | Back | Back to the file list |

The view is a snapshot. Press **r** after an agent changes files. Ahead and
behind compare with the last fetched upstream; Bloodmux never fetches. Diffs
stop at 1 MiB.

## Worktrees for parallel agents

| Command | Action |
| --- | --- |
| `:wt` or `:wt list` | List worktrees. **Enter** opens, **c** creates |
| `:wt new BRANCH` | Create a worktree and open a shell in it |
| `:wt open BRANCH` | Open an existing worktree |

`worktree` works as an alias, and `create` as an alias for `new`.

A new worktree goes to `<root>/<repository>-worktrees/<branch>`, with slashes in
the branch shown as dashes. An existing local branch is checked out. Otherwise
the branch starts at the current `HEAD` of the selected project. Bloodmux never
passes `--force`, never removes worktrees and refuses to reuse an existing
folder. The worktree appears on the dashboard as `repository@branch`. Run
`:agent` in each to work in parallel. To remove one, use the dashboard's **dd**
followed by `git worktree prune`, or `git worktree remove`.

## Untrusted repositories

Bloodmux runs git with an argument list, never a shell. For every call it
disables hooks (including `hook.<name>.command` from repository configuration),
the filesystem monitor, filters defined in the repository's own configuration,
external diff and textconv programs, submodule recursion and network access.
File names, contents and messages are stripped of control sequences before they
reach the terminal.

Consequences:

* A worktree created here does not run `post-checkout` hooks. Run any setup
  yourself.
* Filters from your user or system configuration, such as a global Git LFS
  install, still run. Filters configured only in the repository
  (`git lfs install --local`) do not.
* Submodule changes are not listed.

This covers git calls made by Bloodmux. It does not sandbox the shells, editors
or agents you start.

## Agent status

Tabs started with `:agent` are tracked. Open the list with **a** on the
dashboard, **Ctrl+b a** in a shell, or `:agents`. **Enter** jumps to an agent.

| Status | Meaning |
| --- | --- |
| running | The process is alive and has not asked for anything |
| running, no output for Ns | Quiet. It may be thinking, or waiting without saying so |
| waiting | The agent sent a signal described below |
| completed / failed / killed | The process exited, with its exit code |

Bloodmux does not read the screen text to guess whether an agent needs input.
It reports **waiting** only for an explicit signal:

* the terminal bell,
* a notification escape sequence (OSC 9, OSC 99 or OSC 777 `notify`),
* `OSC 777;bloodmux;waiting`.

Typing into the pane, or `OSC 777;bloodmux;running`, clears it. Other panes are
flagged only by notification sequences, so shell completion bells stay quiet.

Agents differ in what they emit by default. Turn on notifications in the agent,
for example Claude Code's `preferredNotifChannel` set to `terminal_bell`, or
`notifications = true` under `[tui]` in Codex's `config.toml`. Check your
agent's documentation for the current names. Without a signal, an agent that is
waiting shows as running.

Hooks that cannot write to the terminal directly can use `BLOODMUX_TTY`, which
is set in every pane:

```sh
printf '\033]777;bloodmux;waiting\007' > "$BLOODMUX_TTY"
```

## Notifications

When an agent starts waiting or exits, the tab bar shows a notice until the next
key press. Waiting tabs are marked `!`. Finished agents stay listed in `:agents`
(the last 50, until the server stops). An agent that you close with **Ctrl+b k**
is not reported.

Settings in `~/.config/bloodmux/config`:

| Setting | Default | Effect |
| --- | --- | --- |
| `notify` | `true` | Send BEL and OSC 9 to your terminal, which may raise a notification |
| `desktop_notify` | `false` | Also run `notify-send`, which works while detached |
| `git_summary` | `true` | Show the Git line on the dashboard |

Git commands run while you wait, and terminal output pauses meanwhile: at most
half a second for the dashboard line, ten seconds for the view and one minute
for creating a worktree.

## Memory and idle CPU compared with tmux

```sh
blood build --release -o bloodmux
python3 benchmarks/resources.py
python3 benchmarks/resources.py --panes 16 --lines 2000 --idle 30 --repeat 5 --json
```

Linux and tmux are required. Each run uses a temporary `HOME`, a private tmux
socket and live `/bin/sh` panes on a pseudo terminal, and stops only processes
carrying that `HOME`. It reports PSS and private memory of the multiplexer
server and attached client, CPU time from `/proc/PID/task/*/schedstat` and
voluntary context switches per second, attached and detached. Pane shells are
excluded.

The comparison is not feature for feature: tmux keeps scrollback and Bloodmux
does not, which affects memory as `--lines` grows. Idle CPU values are close to
the measurement floor, so compare several runs on a quiet machine.

Sample on one machine, 8 panes with 500 lines each, tmux 3.8a:

| Measure | Bloodmux | tmux |
| --- | --- | --- |
| Attached server PSS | 2.2 MiB | 3.0 MiB |
| Detached server PSS | 2.5 MiB | 3.5 MiB |
| Attached idle CPU | 0.021% | 0.004% |
| Detached idle CPU | 0.009% | 0.000% |
| Attached wakeups per second | 6.7 | 0.1 |

Bloodmux wakes more often because an attached server polls for terminal size
changes every 150 ms. A detached one wakes once a second to save the layout.

## Tests

`python3 tests/git_agents.py` after a release build. It needs Git 2.31 or later.
