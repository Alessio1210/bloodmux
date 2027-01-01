"""Git view, worktree and agent status tests on a real tty with isolated homes."""
import fcntl
import os
from pathlib import Path
import pty
import select
import signal
import struct
import subprocess
import tempfile
import termios
import time

binary = Path(__file__).resolve().parents[1] / 'bloodmux'


class Terminal:
    def __init__(self, home):
        self.buf = b''
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack('HHHH', 30, 120, 0, 0))
            env = {'HOME': str(home), 'SHELL': '/bin/sh', 'TERM': 'xterm-256color',
                   'PATH': f'{home}/bin:{os.environ["PATH"]}',
                   'XDG_CONFIG_HOME': str(home / '.config'), 'PS1': '$ '}
            os.execve(binary, ['bmux'], env)
        self.expect('Bloodmux')

    def send(self, keys):
        os.write(self.fd, keys.encode())

    def expect(self, text, timeout=8):
        deadline = time.monotonic() + timeout
        while text.encode() not in self.buf:
            if not select.select([self.fd], [], [], max(0, deadline - time.monotonic()))[0]:
                raise AssertionError((text, self.buf[-1500:]))
            self.buf += os.read(self.fd, 65536)
        before, self.buf = self.buf.split(text.encode(), 1)
        return before

    def drain(self, seconds=0.4):
        deadline = time.monotonic() + seconds
        while select.select([self.fd], [], [], max(0, deadline - time.monotonic()))[0]:
            self.buf += os.read(self.fd, 65536)
        data, self.buf = self.buf, b''
        return data


def git(directory, *args):
    return subprocess.check_output(['git', '-C', str(directory), *args], text=True,
                                   stderr=subprocess.STDOUT, env=clean_env)


def server_pids(home):
    result = []
    for entry in Path('/proc').iterdir():
        if not entry.name.isdigit():
            continue
        try:
            if (os.readlink(entry / 'exe') == str(binary)
                    and f'HOME={home}'.encode() in (entry / 'environ').read_bytes().split(b'\0')):
                result.append(int(entry.name))
        except OSError:
            pass
    return result


def sandbox(test):
    global clean_env
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        home = Path(tmp).resolve()
        (home / 'bin').mkdir()
        clean_env = {'HOME': str(home), 'PATH': os.environ['PATH'], 'GIT_CONFIG_NOSYSTEM': '1'}
        (home / '.gitconfig').write_text('[user]\n name = Test\n email = test@example.invalid\n'
                                         '[init]\n defaultBranch = main\n')
        try:
            test(home)
        finally:
            for pid in server_pids(home):
                os.kill(pid, signal.SIGKILL)


def make_repo(home):
    remote = home / 'remote.git'
    subprocess.check_call(['git', 'init', '-q', '--bare', str(remote)], env=clean_env)
    repo = home / 'projects/demo'
    repo.mkdir(parents=True)
    git(repo, 'init', '-q')
    (repo / 'code.txt').write_text('one\ntwo\nthree\n')
    git(repo, 'add', '.')
    git(repo, 'commit', '-qm', 'first')
    git(repo, 'remote', 'add', 'origin', str(remote))
    git(repo, 'push', '-qu', 'origin', 'main')
    (repo / 'ahead').write_text('x\n')
    git(repo, 'add', '.')
    git(repo, 'commit', '-qm', 'second')
    return repo


def open_project(term, path):
    term.send(f'o{path}\r')
    term.expect(' 1 sh ')
    term.send('\x02h')
    return term.expect('↑↓ select')


def panel_actions(home):
    repo = make_repo(home)
    term = Terminal(home)
    open_project(term, repo)
    (repo / '-file [1]').write_text('content')
    term.send('v')
    term.expect('?  -file [1]')
    term.send('s')
    term.expect('Staged')
    assert git(repo, 'diff', '--cached', '--name-only').strip() == '-file [1]'
    term.send('u')
    term.expect('Unstaged')
    assert not git(repo, 'diff', '--cached', '--name-only')
    term.send('s')
    term.expect('Staged')

    def confirm(keys, label, status=0):
        term.send(keys)
        term.expect(label)
        term.send('y')
        term.expect(f'[exit {status}] Press Enter to return')
        term.send('\r')
        term.expect('Git · demo')

    message = 'Änderung $(touch injected) "quoted"'
    confirm('c' + message + '\r', 'Commit staged changes')
    assert git(repo, 'log', '-1', '--format=%s').strip() == message
    assert not (repo / 'injected').exists()
    term.send('P')
    term.expect('Push main to origin/main')
    term.send('n')
    term.expect('Git · demo')
    assert git(repo, 'rev-parse', 'origin/main') != git(repo, 'rev-parse', 'HEAD')
    confirm('P', 'Push main to origin/main')
    assert git(repo, 'rev-parse', 'origin/main') == git(repo, 'rev-parse', 'HEAD')
    peer = home / 'peer'
    git(home, 'clone', '-q', str(home / 'remote.git'), str(peer))
    (peer / 'incoming').write_text('new data')
    git(peer, 'add', '.')
    git(peer, 'commit', '-qm', 'remote change')
    git(peer, 'push')
    confirm('f', 'Fetch from default remote')
    term.expect('↓1')
    confirm('p', 'Pull origin/main into main')
    assert (repo / 'incoming').read_text() == 'new data'
    git(repo, 'switch', '-qc', 'feature')
    (repo / 'code.txt').write_text('feature')
    git(repo, 'commit', '-qam', 'feature')
    git(repo, 'switch', '-q', 'main')
    term.send('m--abort\r')
    term.expect('Enter a local branch name')
    term.send('\x03')
    confirm('mfeature\r', 'Merge feature into main')
    assert (repo / 'code.txt').read_text() == 'feature'
    git(repo, 'switch', '-qc', 'conflict')
    (repo / 'code.txt').write_text('other')
    git(repo, 'commit', '-qam', 'other')
    git(repo, 'switch', '-q', 'main')
    (repo / 'code.txt').write_text('ours')
    git(repo, 'commit', '-qam', 'ours')
    confirm('mconflict\r', 'Merge conflict into main', 1)
    term.expect('UU  code.txt')
    confirm('A', 'Abort merge')
    assert (repo / 'code.txt').read_text() == 'ours'
    assert not git(repo, 'status', '--porcelain')


def view_and_diff(home):
    repo = make_repo(home)
    (repo / 'code.txt').write_text('one\nTWO changed\nthree\n\x1b]0;owned\x07\n')
    (repo / 'new file.txt').write_text('fresh content\n')
    term = Terminal(home)
    frame = open_project(term, repo)              # dashboard summary
    assert 'main ↑1 ↓0 · 2 changed'.encode() in frame, frame
    term.send('v')
    term.expect('main → origin/main  ↑1 ↓0 · 2 changed')
    term.expect('code.txt')
    term.expect('?  new file.txt')
    term.send('\r')
    term.expect('Diff · code.txt')
    shown = term.expect('TWO changed')
    shown += term.drain()
    assert b'\x1b]0;owned' not in shown, 'file content reached the terminal unescaped'
    assert b'?]0;owned?' in shown
    term.send('t')                                # staged only: nothing is staged
    term.expect('No differences in this comparison')
    term.send('t')
    term.expect('TWO changed')
    term.send(']')                                # next file: the untracked one
    term.expect('untracked file')
    term.expect('+fresh content')
    term.send('q')
    term.expect('Git · demo')
    term.send('\x1b')                             # a lone Esc goes back
    term.expect('v git  a agents')                # help shown only on the dashboard

    term.send('\r\x02g')                          # from a shell and back again
    term.expect('Git · demo')
    term.send('\x1b[B\r')
    term.expect('+fresh content')
    term.send('qq')
    term.expect(' 1 sh ')
    term.send('echo back-$((6*7))\r')
    term.expect('back-42')


def worktrees(home):
    repo = make_repo(home)
    term = Terminal(home)
    open_project(term, repo)
    term.send(':wt new ../escape\r')
    term.expect('Branch: letters')
    term.send(':wt new main\r')                   # already checked out
    term.expect('fatal:')
    term.send(':wt new feat/agent\r')
    term.expect(' 1 sh ')
    tree = home / 'projects/demo-worktrees/feat-agent'
    assert git(tree, 'branch', '--show-current').strip() == 'feat/agent'
    term.send('pwd\r')
    term.expect(str(tree))
    term.send('\x02h')
    term.expect('demo@feat/agent')
    term.send(':wt new feat/agent\r')
    term.expect('Folder already exists')
    # The failed command left the new worktree selected. It shares the repository.
    term.send(':wt\r')
    term.expect('Worktrees · demo@feat/agent')
    term.expect('feat/agent')
    term.send('c')
    term.expect('Branch')
    term.send('second\r')
    term.expect(' 1 sh ')
    assert (home / 'projects/demo-worktrees/second/code.txt').is_file()
    term.send('\x02:wt open main\r')
    term.expect(' 1 sh ')
    term.send('pwd\r')
    term.expect(str(repo))
    term.send('\x02:wt open missing\r')
    term.expect('Unknown worktree')


def hostile_repository(home):
    repo = make_repo(home)
    proof = home / 'executed'
    evil = home / 'evil'
    evil.write_text(f'#!/bin/sh\necho "$0 $*" >> {proof}\ncat 2>/dev/null\n')
    evil.chmod(0o700)
    hooks = repo / 'hooks'
    hooks.mkdir()
    (hooks / 'post-checkout').write_text(evil.read_text())
    (hooks / 'post-checkout').chmod(0o700)
    (repo / '.gitattributes').write_text('code.txt filter=evil diff=evil\n')
    for key, value in [('core.fsmonitor', str(evil)), ('core.hooksPath', str(hooks)),
                       ('filter.evil.clean', str(evil)), ('filter.evil.smudge', str(evil)),
                       ('filter.evil.process', str(evil)), ('filter.evil.required', 'true'),
                       ('diff.external', str(evil)), ('diff.evil.command', str(evil)),
                       ('diff.evil.textconv', str(evil)), ('core.pager', str(evil)),
                       ('hook.evil.command', str(evil)), ('hook.evil.event', 'post-checkout'),
                       ('hook.evil2.command', str(evil)), ('hook.evil2.event', 'reference-transaction'),
                       ('hook.evil3.command', str(evil)), ('hook.evil3.event', 'post-index-change')]:
        git(repo, 'config', key, value)
    (repo / 'code.txt').write_text('one\nchanged\nthree\n')
    proof.unlink(missing_ok=True)
    term = Terminal(home)
    open_project(term, repo)
    term.send('v')
    term.expect('code.txt')
    term.send('\r')
    term.expect('Diff · ')
    term.send(']]]q')
    term.expect('Git · demo')
    term.send('q:wt new safe\r')
    term.expect(' 1 sh ')
    assert (home / 'projects/demo-worktrees/safe/code.txt').read_text() == 'one\ntwo\nthree\n'
    assert not proof.exists(), proof.read_text()


def agents(home):
    stub = home / 'bin/codex'
    stub.write_text('#!/bin/sh\necho ready\nread a\nprintf "\\033]9;approve the edit?\\007"\n'
                    'read b\necho "answered-$b"\nread c\nprintf "\\a"\nread d\n'
                    'printf "\\033]777;bloodmux;waiting\\007" > "$BLOODMUX_TTY"\n'
                    'read e\nprintf "\\033]9;4;1;50\\007"\necho progress-seen\nread f\nexit 3\n')
    stub.chmod(0o700)
    (home / 'projects/work').mkdir(parents=True)
    term = Terminal(home)
    open_project(term, home / 'projects/work')
    term.send('\r\x02:agent\r')
    term.expect('ready')
    assert b'\x1b]9;Bloodmux' not in term.drain(1.0)
    term.send('go\r')
    term.expect('\x1b]9;Bloodmux: codex in work waiting: approve the edit?\x07')
    term.expect(' 2 ! codex ')
    term.send('\x02a')
    term.expect('work · codex · waiting: approve the edit?')
    term.send('\r')                               # jump back to the agent
    term.expect(' 2 ! codex ')
    term.send('yes\r')                            # typing answers it
    term.expect('answered-yes')
    term.send('\x02a')
    term.expect('work · codex · running')
    term.send('q')
    term.expect(' 2 codex ')
    term.send('bell\r')
    term.expect('\x1b]9;Bloodmux: codex in work waiting for you\x07')
    term.send('next\r')                           # explicit report through the tty
    term.expect('\x1b]9;Bloodmux: codex in work waiting for you\x07')
    term.send('next\r')
    term.expect('progress-seen')                  # progress reports are not alerts
    assert b'\x1b]9;Bloodmux' not in term.drain(0.6)
    term.send('end\r')
    term.expect('\x1b]9;Bloodmux: codex in work failed with exit code 3\x07')
    term.expect(' 1 sh ')
    term.send('\x02a')
    term.expect('done  codex in work failed with exit code 3')
    term.send('q')

    # A background agent that finishes while detached is still recorded.
    stub.write_text('#!/bin/sh\nsleep 1\n')
    term.send('\x02:agent\r')
    term.expect(' 2 codex ')
    term.send('\x02d')
    term.expect('\x1b[?1049l')
    os.waitpid(term.pid, 0)
    time.sleep(1.6)
    term = Terminal(home)
    term.send('\x02a')
    term.expect('done  codex in work completed')


if __name__ == '__main__':
    for test in [view_and_diff, panel_actions, worktrees, hostile_repository, agents]:
        sandbox(test)
        print(f'{test.__name__} passed')
