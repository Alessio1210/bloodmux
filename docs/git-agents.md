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
| **l** | [History graph](agents.md#history) | |
| **q** or **Esc** | Back | Back to the file list |

The view is a snapshot. Press **r** after an agent changes files. Ahead and
behind compare with the last fetched upstream. Diffs stop at 1 MiB.

## Git actions

| Key | Action |
| --- | --- |
| **s** / **u** | Stage or unstage the selected file immediately |
| **c** | Enter a message and commit the staged changes |
| **C** | [Stage everything and commit](agents.md#commit-everything) |
| **f** | Fetch from the default remote |
| **p** | Pull the upstream branch with fast-forward only |
| **P** | Push to the upstream branch, or set one on origin |
| **m** | Type a local branch name to merge into the current branch |
| **A** | Abort a conflicted merge, discarding conflict resolutions |

For commit and merge, press **Enter** to review. Confirm with **y** or
cancel with any other key. Fetch, pull, push and abort also require **y**.
Confirmed operations run normal Git in a terminal, including configured
hooks, signing and authentication. Only confirm in repositories you trust.
Press **Enter** after Git exits to return to the refreshed panel.

If a merge conflicts, review the affected files, resolve them in your editor,
then stage them and commit. To cancel the merge instead, use **A**.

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

For inspection, staging and worktree creation, Bloodmux runs Git directly with an argument list. It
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

These restrictions exclude the confirmed interactive actions above. It does not sandbox the shells, editors
or agents you start.

## Agent status

Tabs started with `:agent`, `:launch` or `:task` are tracked. Open the list with **a** on the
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

Confirmed actions run in their own terminal. Other Git operations pause output for up to
half a second for the dashboard line, ten seconds for the view and one minute
for creating a worktree.

## Performance

See [benchmarks.md](benchmarks.md).

## Tests

`python3 tests/git_agents.py` after a release build. It needs Git 2.31 or later.
