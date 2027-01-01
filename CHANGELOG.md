# Changelog

## 0.2.0 (unreleased)

- `:launch` and `:agent NAME` choose among installed agents.
- `:task "description"` runs agents in parallel on their own branches and
  worktrees.
- `bmux send` and `:send` draft text, files or Neovim selections into an agent.
- `:health` project check and `:log` branch graph.
- **C** in the Git view stages everything, including new files, and commits.
- Click to focus, drag dividers to resize and scroll with the wheel.
- Opt in to mouse selection for agent drafts with `mouse_context = true`.
- `:update` checks GitHub and installs a verified Linux archive after confirmation.
- Windows x64 launcher and WinGet manifest for WSL via `make package`.
- Reduced idle snapshot work and on-demand allocation for scrollback.

## 0.1.0

- Projects, tabs, split panes, notes and detach.
- Scrollback: **Ctrl+b [**, 2000 lines per pane by default.
- Git view, diff viewer and worktrees for parallel agents.
- Agent status and notifications.
- Session restore, templates, fuzzy finder and live config reload.
- `:upgrade` loads a new build while programs keep running.
- New screen engine with much faster colored and Unicode output.
- Fixed a server crash when shrinking a pane that had a scroll region.
- MIT license.
