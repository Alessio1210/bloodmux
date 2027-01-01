# Sessions, templates, finder, live config and updates

## Restore a layout after a restart

While the server runs it saves tab names, pane layouts and each pane's working
directory once a second. After a reboot or crash, start `bmux` and run
`:restore`. It opens **fresh shells** in those directories. Editors, agents,
running programs, shell history and screen contents are not restored.

`:save` keeps a separate copy of the current layout, reopened with
`:restore saved`. Restoring needs an empty session. The previous layout stays
available even if you open new tabs first, until the server restarts again.
Layouts are stored under `~/.local/share/bloodmux/` and contain folder paths.

## Workspace templates

`:template` or `:template dev` opens Neovim beside an agent, plus a shell tab, in
the selected project. Define your own in `~/.config/bloodmux/config`:

```
template.work = nvim + agent - shell, test
test_runner = cargo
test_arg = test
```

Commas separate tabs. Items are `shell`, `nvim`, `agent` and `test`. `+` places
the next pane to the right of the last one, `-` below it. Put spaces around both.

`test` runs `test_runner` with the one optional argument `test_arg`, then waits
for Enter so that you can read the result. Without `test_runner` it opens a
shell. Templates and the runner come only from your own configuration, never
from a repository. The runner itself executes project code, such as a Makefile.

## Fuzzy finder

Press **/** on the dashboard, **Ctrl+b f** in a shell, or run `:find`. Type some
letters of a project, pane or command, in order. **↑/↓** or **Tab** select,
**Enter** opens and **Esc** closes.

## Live configuration

The server rereads the configuration within a second of a change. Invalid
settings are rejected and the previous ones stay in force. New `shell` and
`editor` values apply to panes opened afterwards.

## Update without closing programs

Install the new build, then run `:upgrade` in Bloodmux. The running server hands
its terminals to the new binary, and programs keep running. If the new binary
does not take over within ten seconds, the old server continues.

Limits:

* A server started by a version without `:upgrade` must be restarted once.
* Close the `:config` editor first.
* Colors and visible text are carried over. Mouse modes, scroll regions and the
  screen hidden behind a full screen program return when that program redraws.
* Agents started before an upgrade report "exit status unknown" when they end.
* Input typed during the handover may be lost.

## Throughput and latency compared with tmux

```sh
blood build --release -o bloodmux
python3 benchmarks/throughput.py
python3 benchmarks/throughput.py --megabytes 64 --samples 1000 --repeat 5 --json
```

Each run uses a temporary `HOME`, a private tmux socket, one live `/bin/sh` pane
and a 100 by 30 pseudo terminal. Throughput is the time until the client shows
the end of a `cat`. Latency is the time from writing a key to its echo.

Sample on one machine, tmux 3.8a:

| Measure | Bloodmux | tmux |
| --- | --- | --- |
| Output throughput | 18 MiB/s | 41 MiB/s |
| Echo latency, median | 0.06 ms | 0.08 ms |
| Echo latency, 95th percentile | 0.09 ms | 0.29 ms |

Bloodmux repaints after every read, which costs throughput on large output.
Memory and idle CPU are covered in [git-agents.md](git-agents.md).
