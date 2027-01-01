# Agent launcher, tasks and context

Added in 0.2.0. Status and notifications are described in
[git-agents.md](git-agents.md).

## Starting agents

| Command | Action |
| --- | --- |
| `:agent` | Start the configured agent in a new tab |
| `:agent NAME` | Start a specific installed agent |
| `:launch` | Choose from the installed agents |

The list shows the configured `agent` first, then names from `agents` in the
config, then any of `codex`, `claude`, `gemini`, `opencode`, `aider`, `amp`,
`cursor-agent`, `copilot`, `crush` and `qwen` found on `PATH`. Bloodmux only
checks that the executable exists. It does not run it to find out.

```
agent = codex
agents = my-agent, /opt/tools/other-agent
```

## Parallel tasks

```
:task "Fix the login redirect"
:task claude "Add tests for the parser"
```

Each task gets a new branch `task/<words>` and a worktree at
`<root>/<repository>-worktrees/task-<words>`, then starts the agent there with
the description. Repeating a task adds `-2`, `-3` and so on, so tasks never
share a folder or branch. The first word names the agent only if it is installed
and the description after it is quoted.

The branch starts at the `HEAD` of the selected project. **Uncommitted changes
are not carried over.** Commit them first if the task needs them.

`codex`, `claude` and `cursor-agent` take the description as their prompt.
`gemini`, `qwen` and `copilot` receive it with `-i`, `opencode` with
`--prompt`. These agents start working at once. Other agents get it as a draft
once they accept pasted text, so press **Enter** to start. A one word
description, or one starting with a dash, is passed as `Task: ...`.

Review and merge a finished task like any other branch, for example with **m**
in the Git view. To clean up, close its tabs, then run
`git worktree remove PATH` and `git branch -d task/NAME`.

## Sending context

Context is added to the agent's input as a draft. **Bloodmux never submits it.**
Read it, add your question and press **Enter** yourself.

```sh
bmux send "Why does this fail?"
bmux send --file src/parser.c "Review this"
make 2>&1 | bmux send "Fix these errors"
```

| Option | Meaning |
| --- | --- |
| `--file PATH` | Include the file's name and content. May repeat |
| `--to NAME` | Choose the agent by its tab name |
| `--` | Treat everything after it as text |

Text arguments come first, then files, then standard input, which is read
whenever it is not a terminal. The limit is 256 KiB of text. Binary data is
refused.

From Neovim, in a Bloodmux pane or any other terminal:

| Neovim command | Sends |
| --- | --- |
| `:'<,'>w !bmux send` | The lines of the visual selection |
| `:'<,'>w !bmux send "Explain this"` | The same with a question |
| `:w !bmux send` | The buffer, including unsaved changes |
| `:!bmux send --file %` | The saved file with its name |

A mapping for the visual selection:

```lua
vim.keymap.set("x", "<leader>a", ":w !bmux send<CR>", { desc = "Send to agent" })
```

Inside Bloodmux, `:send TEXT` and `:send --file PATH` do the same. Relative
paths start at the project folder.

### Which agent receives it

The project is the one containing the sender's working directory. A sender
outside every project can reach any agent. With one running agent the draft goes
straight to it. With several, Bloodmux shows a list and waits. **q** cancels.
Only tabs started with `:agent`, `:launch` or `:task` count, not an agent you
typed into a shell.

Control characters are removed. Agents with bracketed paste, which includes the
common ones, keep the line breaks. For others, line breaks become spaces,
because a line break would submit the draft.

## Project health

`:health` checks the selected project: folder, branch, upstream, changes,
conflicts, an unfinished merge or rebase, last commit, stashes, missing
worktrees, agents, and whether the agent, editor and shell are installed. Rows
marked `!!` need attention. **r** refreshes. Nothing is fetched or changed.

## History

`:log`, or **l** in the Git view, shows the last 1000 commits of all branches
with the branch graph. Arrows or **j/k** move, **h/l** scroll sideways,
**space/b** page, **r** refreshes and **q** goes back.

## Commit everything

**C** in the Git view stages every change, including new files that
`.gitignore` does not exclude, and commits. Enter a message, check the counts and
press **y**. If the list of files changed in the meantime, nothing happens and
you are asked to review again. Unresolved conflicts must be staged first.

Like the other confirmed actions, this runs normal Git with your hooks and
filters. If the commit fails, the changes stay staged.

## Tests

`python3 tests/agents.py` after a release build. It needs Neovim.
