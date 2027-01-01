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

## Scrollback

Press **Ctrl+b [** in a shell to look back. A label at the top right shows how
far back you are.

| Key | Action |
| --- | --- |
| **↑/↓**, **k/j**, mouse wheel | One line |
| **PgUp/PgDn**, **b**/space | One page |
| **g** / **G** | Oldest / newest line |
| **q**, **Esc**, **Enter** | Return to the program |

Scrolling down past the newest line also returns. The view stays on the same
text while new output arrives. The wheel works in terminals that send arrow keys
in full-screen mode, which most do by default. Select text with your terminal as
usual.

Each pane keeps 2000 lines. Set `scrollback = 10000`, for example, or `0` to
turn it off. History survives `:upgrade`, and `clear` erases it. It is not
written to disk by autosave. Lines are not reflowed when the width changes, and
there is no search or keyboard copy mode yet.

## Live configuration

The server rereads the configuration within a second of a change. Invalid
settings are rejected and the previous ones stay in force. An empty file is
ignored, because it usually means a save is still in progress. New `shell` and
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

## Performance

See [benchmarks.md](benchmarks.md).

## Mouse controls

In a terminal tab, click a pane to focus it or drag a divider to resize both
sides. Nested splits keep their minimum size. The wheel scrolls the focused
pane's history. Use **q** to leave scrollback. Dragged sizes last for the live
layout and reset on restore or upgrade.

To keep the terminal's own text selection, hold **Shift** while dragging if
your terminal supports it, or set `mouse = false` in `:config`. Bloodmux
does not capture the mouse in the global config editor.

Enable `mouse_context = true` to select text for an agent. This is off by
default because terminal output can contain private data. Drag within one
pane. Bloodmux joins selected rows with spaces, filters control characters
and leaves the draft unsent. Keep selections under 8 KiB.

## Download a release

Run `:update` in a writable Linux x86-64 installation. Review the version
and path and press **y** to install. The updater uses curl, GNU coreutils and
tar. It checks SHA-256 against the same GitHub release, tests the binary's
version and atomically replaces the executable. It trusts the GitHub release
publisher. It skips older or equal versions. Close the update tab with
**Enter**, then run `:upgrade` to switch the server without closing shells.
