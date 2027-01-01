# Contributing

Bug reports, fixes and features are welcome. For a larger change, open an issue
first so that we can agree on the approach.

## Set up

You need Linux, [Blood](https://blood-lang.org/) 0.0.29, Clang, LLD, Make and
the libvterm development files. The tests also use Python 3, Git, gio and Neovim.

```sh
make build   # ./bloodmux
make test    # lint, unit tests, screen fuzzers and end-to-end tests
```

The tests run with a temporary home directory. They do not touch your sessions.

## Where things are

| File | Contents |
| --- | --- |
| `main.blood` | Dashboard, commands, tabs, panes and persistence |
| `git_agents.blood`, `git_agents.c` | Git view, worktrees and agent status |
| `agents.blood`, `context.inc` | Launcher, tasks, drafts, health and history |
| `workspaces.blood` | Restore, templates, finder and live config |
| `native.c`, `runtime.inc` | PTYs, the server, painting and live upgrades |
| `screen.c` | Screen cells and scrollback on top of libvterm's parser |

## Pull requests

- Keep each pull request to one change, and say how you checked it.
- Add a test that fails without your change.
- A change to `screen.c` must pass `tests/screen.c`, which compares it with
  libvterm over random input.
- For a performance claim, include the output of the scripts in `benchmarks/`
  before and after.
- Opening a project must never run commands from files inside it.

By contributing, you agree to release your work under the [MIT license](LICENSE).
