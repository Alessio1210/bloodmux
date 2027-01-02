<img src="assets/bloodmux-logo.svg" width="112" height="112" alt="Bloodmux logo">

# Bloodmux

[Try the interactive demo](https://alessio1210.github.io/bloodmux/#demo) · [Install on Linux](#install-on-linux-x86-64) · [Compare tools](docs/comparison.md)

A fast Linux terminal multiplexer for running coding agents side by side.
Projects, panes, Git worktrees, diffs and agent notifications in one place,
written in [Blood](https://blood-lang.org/) and C.

[![Bloodmux terminal demo showing a project opening in Neovim, split panes, tests, the agent launcher and a Git diff](assets/bloodmux-demo.gif)](assets/bloodmux-demo.mp4)

[Download the 26-second demo (MP4)](assets/bloodmux-demo.mp4?raw=true) · Keyboard shortcuts appear below the terminal.

- **Fast:** in [our benchmarks](docs/benchmarks.md) against tmux 3.8a, 3.5x
  faster on colored output and 7x on Unicode. Plain text is about equal.
- **Light:** about a third of tmux's server memory with eight panes and full
  scrollback.
- **Built for agents:** one Git worktree per agent, a status overview, and a
  notification when one is waiting for you.
- **Updates in place:** `:upgrade` loads a new build while programs keep running.

Bloodmux is young. It runs on Linux only, serves one attached terminal, and has
no search or copy mode in scrollback yet.

See [mouse controls and updates](docs/workspaces.md#mouse-controls) and the [Windows launcher for WSL](docs/windows.md).

## Install on Linux x86-64

Requires Bash, glibc 2.38+ and libvterm.so.0 (`libvterm0` on Ubuntu 24.04 or `libvterm` on Arch).

```sh
curl -fsSL https://raw.githubusercontent.com/Alessio1210/bloodmux/master/install.sh | sh
```

The [installer](install.sh) checks the v0.2.0 archive against a pinned SHA-256 digest and installs without sudo. Start with `~/.local/bin/bmux`. Existing configurations and different binaries are left untouched.

[Compare with tmux, Zellij, Claude Squad and cmux](docs/comparison.md) · [Try without an agent account](docs/try.md)

## Try it and give feedback

[Download v0.2.0](https://github.com/Alessio1210/bloodmux/releases/tag/v0.2.0) · [Try a disposable project](docs/try.md) · [Tell us where you got stuck](https://github.com/Alessio1210/bloodmux/discussions/4)

The walkthrough uses a temporary home and a local stand-in for an agent. No account or API key needed. You can also [report a bug](https://github.com/Alessio1210/bloodmux/issues/new?template=bug.md) or [pick a first issue](https://github.com/Alessio1210/bloodmux/issues?q=is%3Aissue%20is%3Aopen%20label%3A%22good%20first%20issue%22). See the [contribution guide](CONTRIBUTING.md) and [roadmap](docs/roadmap.md).

## Install on Arch Linux (x86-64)

The [PKGBUILD](packaging/aur/PKGBUILD) downloads the Linux release and checks its SHA-256 checksum. With Git and `base-devel` installed, run these commands as a regular user.

```sh
git clone https://github.com/Alessio1210/bloodmux
cd bloodmux/packaging/aur
makepkg -si
/usr/bin/bmux
```

To update, run `git pull --ff-only` and `makepkg -si` in the same directory. If you previously ran `make install`, use `type -a bmux` to check which copy your shell starts.

## Build from source

Install [Blood](https://blood-lang.org/) 0.0.29, Clang, LLD, Make and the
libvterm development files, then:

```sh
git clone https://github.com/Alessio1210/bloodmux
cd bloodmux
make install      # installs bloodmux and bmux in ~/.local/bin
bmux
```

Use at least 80 x 18 for the two-column dashboard. The compact view needs 40 x 12.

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
Projects appear below **New Project**, most recently added first.
Use the mouse wheel, arrows or **j/k** to select a project, then **Enter**
to open its first tab. The wheel stops at either end. Keyboard navigation wraps.
Press **r**, type a new display name and press **Enter** to rename a project.
The folder and GitHub repository keep their names. Press **dd** to review the folder path.
Press **y** to move the entire folder to the system Trash and remove its
card. Any other key cancels. Close project tabs first. This also applies
to existing folders. Notes and remote repositories stay intact. Restore
the folder from Trash and reopen its original path to recover the notes.
Removal requires `/usr/bin/gio` and a filesystem with Trash support.

Inside a project, press **Ctrl+b** then **:** to type in a small command bar
centered above the live panes. **Esc** returns to the same pane.
On the dashboard, press **:** directly. Press **Tab** to
complete a command or a project name after `opws ` or `openworkspace `.
Press **Tab** again to cycle through matches, then **Enter** to run.

## Agents, Git and workspaces

| Where | Key or command | Action |
| --- | --- | --- |
| Dashboard / shell | **v** / **Ctrl+b g**, `:git` | Stage, commit, fetch, pull, push, merge and review diffs |
| Dashboard / shell | **a** / **Ctrl+b a**, `:agents` | Agent status: running, waiting, completed |
| Anywhere | `:launch`, `:agent NAME` | Choose an installed agent |
| Anywhere | `:task "description"` | Run an agent on a new branch and worktree |
| Neovim / shell | `bmux send` | Draft text or files into an agent without submitting |
| Anywhere | `:health`, `:log` | Project health and the branch graph |
| Dashboard / shell | **/** / **Ctrl+b f**, `:find` | Fuzzy finder |
| Anywhere | `:wt`, `:wt new BRANCH` | Git worktrees for parallel agents |
| Anywhere | `:template [NAME]` | Open a predefined layout |
| Anywhere | `:save`, `:restore [saved]` | Restore layouts after a restart |
| Shell | **Ctrl+b [** | Scrollback |
| Anywhere | `:update` | Check GitHub for a newer Linux build and confirm installation |
| Anywhere | `:upgrade` | Load an installed update, keeping programs running |

Details: [launcher, tasks and context](docs/agents.md),
[Git, worktrees and agents](docs/git-agents.md) and
[sessions, templates, finder, config and updates](docs/workspaces.md).

## Commands

| Command | Action |
| --- | --- |
| `openworkspace` or `opws` | Show the project list |
| `opws api` | Open the first project named api. Use its full path to disambiguate |
| `new`, `open` | Create or register a folder |
| `tab` or `newtab` | Start another shell at the project root |
| `tabs`, `next`, `prev` | List or switch tabs |
| `nvim`, `agent` | Start the configured editor or coding agent |
| `launch`, `task` | Choose an agent, or give one its own worktree |
| `send` | Draft text into a running agent |
| `health`, `log` | Check the project or browse its history |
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
| Arrow keys | Focus the neighboring pane in that direction |
| **Ctrl+Arrow** (without leader) | Move the nearest matching divider one cell. Hold to repeat. Set `ctrl_resize = false` for shell or editor shortcuts. |
| `o` | Cycle through panes in layout order |
| `m` | Move the focused pane, keeping its program running |
| `k` | Kill the focused pane immediately. Unsaved work can be lost |
| `1`–`9` | Select a tab by its current number |
| `n` / `p` | Select the next or previous tab |
| `h` or `w` | Go home without closing any tabs or panes |
| **Ctrl+b** | Send the literal leader to the program |

**Esc** cancels an edit. Moving a tab shifts the intervening tabs and keeps
your current program in focus. Names and order survive detaching and
reattaching to the running server. The global config buffer has its own label.

## Nested panes

Press **Ctrl+b +** or **Ctrl+b -** to split the focused pane again. The new
shell starts in the project root. Blue dividers mark focus. With three or
more panes, the tab shows the focused pane number and total count.

Press **Ctrl+b m**, type a destination, then press **Enter**. **Esc** cancels.

| Input | Destination |
| --- | --- |
| `new` or empty | A new tab in the current project |
| `2` | Right side of tab 2 |
| `2 up` | Top of tab 2 |
| `left`, `right`, `up`, `down` | That edge of the current tab |

Moving the last pane out of a tab removes the empty tab. Closing a pane
expands its sibling. When the layout cannot fit, Bloodmux shows the
focused pane at full size and displays `zoom`. Use **Ctrl+b o** to cycle
through hidden panes. Enlarge the terminal to restore the layout.

When you type `exit` or close the last pane of a tab, Bloodmux selects
the next tab in the same project, or the previous tab if you were at the
right edge. Only closing the project's last tab returns you home. **q** on the
dashboard stops an empty server or detaches when tabs remain.

## Loading an update

Running `bmux` after installing an update reconnects to the existing server.
Run `:upgrade` to load the new build while programs keep running. A server older
than that command cannot do this: save your work and exit all shells and programs
in every project. Press **q** on the empty dashboard, then run `bmux` again.
Detaching keeps the previous server and its key bindings running.

## Configuration and state

Copy [config.example](config.example) to `~/.config/bloodmux/config` or
edit the file created by `make install`. Use `:config` to edit it in Neovim.
Set `agent = claude`, save, and run `:agent` to launch Claude Code. Changes
apply within a second. Existing agent processes keep running.
To remap splits, set `split_vertical = v`, `split_horizontal = s` and
`switch_pane = f`, for example. Use three distinct printable ASCII keys.
Existing leader shortcuts, spaces and `=` are reserved.

Set `codex_yolo = true` to launch `codex --yolo` from `:agent`. This disables
Codex command approvals and sandboxing. It defaults to `false` and only
applies to executables named `codex`. Bloodmux provides no isolation.

Use executable names or paths without arguments. The shell defaults to
`$SHELL`, then Bash. Set `shell = zsh` or `shell = pwsh` if installed on
Linux. Native Windows and ConPTY are unsupported.

One server per home directory accepts one attached terminal. The pane list grows
dynamically, subject to available memory, processes and file descriptors. Programs keep running while detached, until they exit
or the server stops. A reboot ends live sessions; `:restore` reopens the layout
with fresh shells. Project paths and Markdown
files persist under `~/.local/share/bloodmux/`. Keep the project list in
order because numbered note directories correspond to registration order.

For GitHub, install Git and GitHub CLI, then press **g** on the dashboard.
The opt-in flow runs `git init` and `gh repo create NAME --private --source=. --remote=origin`
in the new directory. No commit or push runs. If GitHub fails, the local folder
remains. Existing folders skip this flow. Bloodmux provides no sandboxing.
Agents inherit your account permissions and environment.

## Build and test

Run `make test` with Python 3, Bash, Git, gio and Neovim available. The integration
tests use a temporary home and a local stand-in for GitHub CLI.

[main.blood](main.blood) manages the dashboard, commands, tabs and persistence.
[git_agents.blood](git_agents.blood) and [workspaces.blood](workspaces.blood)
hold the Git and session
features, and [agents.blood](agents.blood) the launcher, tasks and context. [screen.c](screen.c) keeps each pane's screen on top of
libvterm's parser.
[native.c](native.c) uses Linux PTYs, a Unix socket and libvterm. Bloodmux
reserves the first row for tabs and renders changed terminal rows below it.
The virtual screen handles terminal queries and replays tabs on focus changes.
Some terminal modes, mouse input and graphics are limited.

## Contributing and license

See [CONTRIBUTING.md](CONTRIBUTING.md). Bloodmux is released under the
[MIT license](LICENSE).
