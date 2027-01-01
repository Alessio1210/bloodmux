<img src="assets/icon.svg" width="64" height="64" alt="">

# Bloodmux

A Linux terminal multiplexer for project shells, Neovim and coding agents.
Run `bmux` or `bloodmux` in an interactive terminal. Use at least 80 × 18
for the two-column dashboard. The compact view needs 40 × 12.

## First project

1. Press **c**, type a folder name and press **Enter**.
2. Press **Enter** again for a local project. Press **y** only if you also
   want to create a private GitHub repository.
3. In the shell, press **Ctrl+b**, release, then press **:**. Type `nvim`
   and press **Enter**. Repeat with `agent` for a separate agent tab.
4. Use **Ctrl+b**, then **p** or **n** to switch tabs. Use **Ctrl+b**,
   then **d** to detach. Run `bmux` again and select the project.

Press **o** for an existing folder. Type part of an absolute path or `~/folder`
and press **Tab** to complete it. Tab cycles through matches. A single match
adds a slash so you can continue into the next directory. Press **Enter** to open.
Use the mouse wheel, arrows or **j/k** to select a project, then **Enter**
to open its first tab. The wheel stops at either end. Keyboard navigation wraps.
Press **r**, type a new display name and press **Enter** to rename a project.
The folder and GitHub repository keep their names. Press **dd** to review the folder path.
Press **y** to move the entire folder to the system Trash and remove its
card. Any other key cancels. Close project tabs first. This also applies
to existing folders. Notes and remote repositories stay intact. Restore
the folder from Trash and reopen its original path to recover the notes.
Removal requires `/usr/bin/gio` and a filesystem with Trash support.

Press **:** on the dashboard to run a command directly. Press **Tab** to
complete a command or a project name after `opws ` or `openworkspace `.
Press **Tab** again to cycle through matches, then **Enter** to run.

## Commands

| Command | Action |
| --- | --- |
| `openworkspace` or `opws` | Show the project list |
| `opws api` | Open the first project named api. Use its full path to disambiguate |
| `new`, `open` | Create or register a folder |
| `tab` or `newtab` | Start another shell at the project root |
| `tabs`, `next`, `prev` | List or switch tabs |
| `nvim`, `agent` | Start the configured editor or coding agent |
| `notes` | Edit the project's notes in Markdown |
| `worksheet review` | Edit a named Markdown worksheet. The default name is main |
| `config` | Open `~/.config/bloodmux/config` in Neovim without a project. Close with `:wq` to return |
| `github` | Run GitHub CLI login |
| `detach` | Leave tabs running |

## Tab bar

The top row shows numbered tabs for the current project. Blue marks the
active tab. Press **Ctrl+b**, release, then press a key.

| Key | Action |
| --- | --- |
| `.` | Type a new tab name and press Enter |
| `,` | Type a new position, starting at 1, and press Enter |
| `c` | Open another shell |
| `+` | Split vertically, with a new shell on the right |
| `-` | Split horizontally, with a new shell below |
| `o` | Switch focus between panes |
| `k` | Kill the focused pane immediately. Unsaved work can be lost |
| `1`–`9` | Select a tab by its current number |
| `n` / `p` | Select the next or previous tab |
| `w` | Return to the dashboard |
| **Ctrl+b** | Send the literal leader to the program |

**Esc** cancels an edit. Moving a tab shifts the intervening tabs and keeps
your current program in focus. Names and order survive detaching and
reattaching to the running server. The global config buffer has its own label.

Each project tab supports two panes. The arrow beside its name points to
the focused pane. The new shell starts in the project root. With two panes
open, **Ctrl+b +** and **Ctrl+b -** change the layout in place. Exiting one
pane expands the other to fill the tab.

When the only pane is killed, focus moves right, then left if needed. Killing the last
tab in a project returns to the dashboard. Exit normally to save work. **q** on the
dashboard stops an empty server or detaches when tabs remain.

## Loading an update

Running `bmux` after installing an update reconnects to the existing server.
If new shortcuts do not work, save your work and exit all shells and programs
in every project. Press **q** on the empty dashboard, then run `bmux` again.
Detaching keeps the previous server and its key bindings running.

## Configuration and state

Copy [config.example](config.example) to `~/.config/bloodmux/config` or
edit the file created by `make install`. Changes apply on server restart.
To remap splits, set `split_vertical = v`, `split_horizontal = s` and
`switch_pane = f`, for example. Use three distinct printable ASCII keys.
Existing leader shortcuts, spaces and `=` are reserved.

Set `codex_yolo = true` to launch `codex --yolo` from `:agent`. This disables
Codex command approvals and sandboxing. It defaults to `false` and only
applies to executables named `codex`. Bloodmux provides no isolation.

Use executable names or paths without arguments. The shell defaults to
`$SHELL`, then Bash. Set `shell = zsh` or `shell = pwsh` if installed on
Linux. Native Windows and ConPTY are unsupported.

One server per home directory accepts one attached terminal. Up to 128
tabs share the server. Programs keep running while detached, until they exit
or the server stops. A reboot ends live sessions. Project paths and Markdown
files persist under `~/.local/share/bloodmux/`. Keep the project list in
order because numbered note directories correspond to registration order.

For GitHub, install Git and GitHub CLI, then press **g** on the dashboard.
The opt-in flow runs `git init` and `gh repo create NAME --private --source=. --remote=origin`
in the new directory. No commit or push runs. If GitHub fails, the local folder
remains. Existing folders skip this flow. Bloodmux provides no sandboxing.
Agents inherit your account permissions and environment.

## Build and test

Install [Blood](https://blood-lang.org/) (tested with 0.0.29), Clang,
Make and libvterm development files on Linux. Run `make install` and put
`~/.local/bin` on PATH. The installer preserves existing configuration.

Run `make test` with Python 3, Bash, Git, gio and Neovim available. The integration
test uses a temporary home and a local stand-in for GitHub CLI.

[main.blood](main.blood) manages the dashboard, commands, tabs and persistence.
[native.c](native.c) uses Linux PTYs, a Unix socket and libvterm. Bloodmux
reserves the first row for tabs and renders changed terminal rows below it.
The virtual screen handles terminal queries and replays tabs on focus changes.
Some terminal modes, mouse input, graphics and scrollback are limited. Performance has not been compared with tmux.
