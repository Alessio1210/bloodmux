"""Session restoration, templates, finder, live config and seamless upgrades."""
import os
from pathlib import Path
import shutil
import signal
import time

import git_agents
from git_agents import Terminal, sandbox, server_pids


def project(home, name):
    path = home / 'projects' / name
    (path / 'sub dir').mkdir(parents=True)
    return path


def open_shell(term, path):
    term.send(f'o{path}\r')
    term.expect(' 1 sh ')


def kill_server(home):
    for pid in server_pids(home):
        os.kill(pid, signal.SIGKILL)
    time.sleep(.5)


def wait_for(predicate, what):
    deadline = time.monotonic() + 5
    while not predicate():
        assert time.monotonic() < deadline, what
        time.sleep(.05)


def command_bar(home):
    term = Terminal(home)
    open_shell(term, project(home, 'command-demo'))
    term.send('\x02+')
    term.expect(' 1 ▶ sh ')
    term.send("export KEEP=41; (sleep .5; echo live-$((KEEP+1))) &\r")
    term.drain(.1)
    term.send('\x02:op\t')
    frame = term.expect('opws▏')
    assert b'\x1b[1;31H' in frame  # 60 columns centered in a 120-column tty
    assert b'\x1b[2J' not in frame and b'New Project' not in frame
    term.expect('live-42')
    term.send('\t')
    term.expect('openworkspace▏')
    term.send('\x1b')
    frame = term.expect(' 1 ▶ sh ')
    assert b'\x1b[2J' not in frame
    term.send('echo kept-$((KEEP+2))\r')
    term.expect('kept-43')
    term.send('\x02:' + 'x'*65 + '末尾')
    term.expect('末尾▏')
    term.send('\x03\x02:newt\t\r')
    term.expect(' 2 sh ')


def restoration(home):
    path = project(home, 'alpha')
    state = home / '.local/share/bloodmux'
    term = Terminal(home)
    open_shell(term, path)
    term.send('cd "sub dir"\r')
    term.send('\x02.Build\r')
    term.expect(' 1 Build ')
    term.send('\x02+')
    term.expect(' 1 ▶ Build ')
    term.send('\x02:save\r')
    term.expect('Session saved')
    wait_for(lambda: (state / 'last').exists() and str(path / 'sub dir') in (state / 'last').read_text(),
             'autosave')
    kill_server(home)                             # stands in for a reboot
    term = Terminal(home)
    term.expect('Run :restore')
    term.send(':restore\r')
    term.expect(' 1 ▶ Build ')
    term.send('\x02\x1b[D')
    term.expect(' 1 ◀ Build ')
    term.send('pwd\r')
    term.expect(str(path / 'sub dir'))
    term.send('\x02:restore\r')
    term.expect('Restore requires an empty session')
    kill_server(home)
    term = Terminal(home)
    term.send(':restore saved\r')
    term.expect(' 1 ▶ Build ')


def templates(home):
    path = project(home, 'beta')
    stub = home / 'bin/codex'
    stub.write_text('#!/bin/sh\necho agent-up\nexec sleep 60\n')
    stub.chmod(0o700)
    runner = home / 'bin/runner'
    runner.write_text('#!/bin/sh\necho "ran:$#:$1"\nexit 4\n')
    runner.chmod(0o700)
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    config.write_text('editor = sh\ntemplate.work = shell + agent - test, shell\n'
                      'template.bad = shell + rm\ntest_runner = runner\ntest_arg = all\n')
    term = Terminal(home)
    open_shell(term, path)
    term.send('\x02:template bad\r')
    term.expect('Invalid template: bad')
    term.send('\r\x02:template nothing\r')
    term.expect('Unknown template')
    term.send('\r\x02:template work\r')
    term.expect(' 3 shell ')
    term.send('\x022')
    frame = term.drain(1.5)
    assert b'agent-up' in frame and b'ran:1:all' in frame and b'[exit 4]' in frame, frame[-2000:]
    term.send('\x02a')
    term.expect('beta · shell · running')


def finder(home):
    first = project(home, 'apple')
    second = project(home, 'banana')
    term = Terminal(home)
    open_shell(term, first)
    term.send('export WHO=apple\r')
    term.send('\x02h')
    term.expect('↑↓ select')
    open_shell(term, second)
    term.send('export WHO=banana\r')
    term.send('\x02f')
    term.expect('Find')
    term.send('aple')
    term.expect('project  apple')
    term.send('\x1b[B\x1b[A\r')                   # arrows move, they do not cancel
    term.expect(' 1 sh ')
    term.send('echo "in-$WHO"\r')
    term.expect('in-apple')
    term.send('\x02h')
    term.expect('↑↓ select')
    term.send('/bana\r')
    term.expect(' 1 sh ')
    term.send('echo "in-$WHO"\r')
    term.expect('in-banana')
    term.send('\x02f')
    term.expect('Find')
    term.send('\x1b')                             # a lone Esc closes the finder
    term.expect(' 1 sh ')
    term.send('echo "still-$WHO"\r')
    term.expect('still-banana')


def live_config(home):
    path = project(home, 'gamma')
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    config.write_text('leader = b\n')
    term = Terminal(home)
    open_shell(term, path)
    config.write_text('leader = a\n')
    time.sleep(1.5)
    term.send('\x01c')
    term.expect(' 2 sh ')
    config.write_text('leader = nonsense\n')
    time.sleep(1.5)
    term.send('\x01h')                            # the previous leader still works
    term.expect('↑↓ select')


def shrink_scroll_region(home):
    # A scroll region left below a shrunken pane used to crash the server.
    path = project(home, 'epsilon')
    term = Terminal(home)
    open_shell(term, path)
    term.send("printf '\\033[20r\\033[H'; export KEPT=yes\r")
    term.drain()
    term.send('\x02-')
    term.expect(' 1 \u25bc sh ')
    term.send('\x02o')
    term.expect(' 1 \u25b2 sh ')
    term.send('\r' * 30 + 'echo "alive-$KEPT"\r')
    term.expect('alive-yes')


def scrollback(home):
    path = project(home, 'zeta')
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    config.write_text('scrollback = 500\n')
    term = Terminal(home)
    open_shell(term, path)
    rows = 'i=0; while [ $i -lt %d ]; do echo "%s-$i-end"; i=$((i+1)); done\r'
    term.send(rows % (200, 'row'))
    term.expect('row-199-end')
    # Output that arrives while scrolled back must not move the view.
    term.send('(sleep 1; ' + rows.rstrip('\r') % (40, 'late') + ') &\r')
    term.drain()
    term.send('\x02[')
    term.expect(' [0/')
    term.send('g')
    term.expect('row-0-end')
    time.sleep(1.5)
    frame = term.drain()
    assert b'row-0-end' in frame and b'late-' not in frame, frame[-1500:]
    term.send('\x1b[B')                           # one line down, as the wheel does
    term.expect('row-1-end')
    term.send('G')
    term.expect('late-39-end')
    term.send('q')
    term.drain()
    term.send('echo "typed-$((6*7))"\r')            # keys reach the shell again
    term.expect('typed-42')
    term.send('\x02:upgrade\r')                     # history survives an update
    term.expect(' 1 sh ')
    term.drain(1.0)
    term.send('\x02[')
    term.expect(' [0/')
    term.send('g')
    term.expect('row-0-end')
    term.send('q')
    term.drain()
    term.send("printf '\\033[H\\033[2J\\033[3J'\r")     # clear drops history
    term.drain()
    term.send('\x02[')
    term.expect(' [0/0  q] ')
    term.send('q')
    config.write_text('scrollback = 0\n')
    time.sleep(1.5)
    term.send(rows % (100, 'gone'))
    term.expect('gone-99-end')
    term.send('\x02[')
    term.expect(' [0/0  q] ')


def upgrade(home):
    path = project(home, 'delta')
    # Run from a private copy so that it can be replaced, as an install would.
    original = git_agents.binary
    installed = home / 'bin/bloodmux'
    shutil.copy2(original, installed)
    git_agents.binary = installed
    try:
        stub = home / 'bin/codex'
        stub.write_text('#!/bin/sh\necho ready\nread a\nprintf "\\a"\nread b\necho "agent-got-$b"\nexec sleep 60\n')
        stub.chmod(0o700)
        term = Terminal(home)
        open_shell(term, path)
        term.send("printf '\\033[31mred-text\\033[0m\\n'\r")
        term.expect('red-text')
        term.send('\x02+')
        term.expect(' 1 ▶ sh ')
        term.send('export KEPT=$$\r')
        term.send('\x02:agent\r')
        term.expect('ready')
        term.send('go\r')
        term.expect('\x1b]9;Bloodmux: codex in delta waiting for you\x07')
        term.send('\x021')
        term.expect(' 2 ! codex ')
        term.drain()
        before = server_pids(home)
        fresh = home / 'bin/new'
        shutil.copy2(original, fresh)
        fresh.rename(installed)
        term.send('\x02:upgrade\r')
        frame = term.expect(' 2 ! codex ')        # layout and agent state carry over
        assert b'38;2;' in frame + term.drain(1.0)  # so do colors
        after = [pid for pid in server_pids(home) if pid != term.pid]
        assert len(after) == 1 and after[0] not in before, (before, after)
        term.send('echo "same-$((KEPT == $$))"\r')
        term.expect('same-1')
        term.send('\x022yes\r')
        term.expect('agent-got-yes')

        # A replacement that cannot take over leaves the old server in charge.
        broken = home / 'bin/broken'
        broken.write_text('#!/bin/sh\nexit 1\n')
        broken.chmod(0o700)
        broken.rename(installed)
        term.send('\x021\x02:upgrade\r')
        term.expect('Upgrade failed')
        term.send('\r\x021echo "alive-$((KEPT == $$))"\r')
        term.expect('alive-1')
    finally:
        # server_pids matches on the installed path; the broken stub replaced it.
        for entry in Path('/proc').iterdir():
            if entry.name.isdigit():
                try:
                    if f'HOME={home}'.encode() in (entry / 'environ').read_bytes().split(b'\0'):
                        os.kill(int(entry.name), signal.SIGKILL)
                except OSError:
                    pass
        git_agents.binary = original


for test in [command_bar, restoration, templates, finder, live_config, shrink_scroll_region, scrollback, upgrade]:
    sandbox(test)
    print(f'{test.__name__} passed')
