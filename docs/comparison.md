# Which terminal setup fits your workflow?

Bloodmux runs inside a Linux terminal. Its main shortcut is `:task`. It creates a branch and Git worktree from HEAD, opens the project there and starts the chosen coding agent. You can keep editing the original checkout while the task runs.

| Tool | When to choose it | What changes with Bloodmux |
| --- | --- | --- |
| [tmux](https://github.com/tmux/tmux/wiki/Getting-Started) | You share terminal sessions, rely on copy mode or already have a shell workflow you like. | Bloodmux adds a project picker, task worktrees, agent status and Git review. It currently allows only one attached client and lacks scrollback search and copy mode. |
| [Zellij](https://zellij.dev/documentation/session-resurrection.html) | You want to recover a layout and choose which saved commands to rerun after a restart. | Bloodmux restores the layout and directories with fresh shells. While its server stays alive, returning home keeps existing programs running. |
| [Claude Squad](https://github.com/smtg-ai/claude-squad) | You want parallel agent sessions in Git worktrees backed by tmux. | Bloodmux runs its own terminal server. Neovim, shell panes, project notes and agent tasks share the same controls. |
| [cmux](https://github.com/manaflow-ai/cmux) | You prefer a graphical macOS terminal with vertical tabs and agent notifications. | Bloodmux runs inside your existing terminal on Linux, including WSL. It has no native macOS build. |

## Try a two-task review

Start in a trusted repository with at least one commit. Install and authenticate the agents first. Each command below starts real work and may use your provider credits.

1. Press **Ctrl+b**, then **:** and enter `task claude "Fix the parser error"`.
2. Press **Ctrl+b h**, reopen the original project and run `:task codex "Test invalid parser input"`.
3. Press **Ctrl+b a** to switch between tasks. A waiting status requires a [notification from the agent](git-agents.md#notifications).
4. Press **Ctrl+b g**, then **Enter** on a changed file to review its diff. Check committed changes in the history with `:log`.

The worktrees start from committed files. Neither task sees the other task's edits automatically. Review both branches and run the tests together before merging. Worktrees separate files, not permissions. Agents still run as your user.

[Try without an agent account](try.md) · [Read the scoped tmux benchmarks](benchmarks.md)
