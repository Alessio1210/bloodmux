"""Launcher, task, send, health, history and commit-all tests with stub agents."""
import os
from pathlib import Path
import subprocess
import time

import git_agents as base
from git_agents import Terminal, binary, git, make_repo, open_project, sandbox

# Logs its arguments, then records raw input as the agent would receive it.
STUB = '''#!/usr/bin/env python3
import os, sys, tty
name = os.path.basename(sys.argv[0])
home = os.environ['HOME']
with open(f'{home}/{name}.args', 'a') as f:
    f.write(repr((os.getcwd(), sys.argv[1:])) + '\\n')
tty.setraw(0)
if name != 'plain':
    os.write(1, b'\\x1b[?2004h')
os.write(1, f'{name}-ready\\r\\n'.encode())
with open(f'{home}/{name}.{os.getpid()}.input', 'ab', 0) as f:
    while True:
        data = os.read(0, 65536)
        if not data:
            break
        f.write(data)
'''


def stubs(home, *names):
    for name in names:
        path = home / 'bin' / name
        path.write_text(STUB)
        path.chmod(0o700)


def received(home, name):
    return [p.read_bytes() for p in sorted(home.glob(f'{name}.*.input'), key=os.path.getmtime)]


def until(check, timeout=8):
    deadline = time.monotonic() + timeout
    while not check():
        assert time.monotonic() < deadline, 'condition not met'
        time.sleep(0.05)


def send(home, *args, cwd=None, stdin=None):
    env = {'HOME': str(home), 'PATH': os.environ['PATH']}
    return subprocess.run([str(binary), 'send', *args], cwd=cwd or home, env=env, input=stdin or b'',
                          capture_output=True, timeout=20)


def drafts(home):
    repo = make_repo(home)
    stubs(home, 'codex', 'claude')
    result = send(home, 'hello')
    assert result.returncode == 1 and b'not running' in result.stderr
    term = Terminal(home)
    open_project(term, repo)
    result = send(home, 'hello', cwd=repo)
    assert result.returncode == 1 and b'No agent running in demo' in result.stderr, result

    term.send('\r\x02:agent\r')
    term.expect('codex-ready')
    result = send(home, 'explain', cwd=repo, stdin=b'line one\nline\x1b[201~two\r\x03\xc2\x9b\n')
    assert result.returncode == 0 and b'Draft added to codex in demo' in result.stdout, result
    # Pasted as one block: no carriage return, and no way out of the paste.
    expected = '\x1b[200~explain\n\nline one\nline[201~two\x1b[201~'.encode()
    until(lambda: received(home, 'codex') == [expected])

    (home / 'snippet.py').write_text('print("ümlaut")\n')
    assert send(home, '--file', 'snippet.py').returncode == 0
    until(lambda: 'snippet.py:\nprint("ümlaut")\x1b[201~'.encode() in received(home, 'codex')[0])
    assert send(home, '--file', 'missing').returncode == 1
    assert send(home).returncode == 2
    assert b'256 KiB' in send(home, stdin=b'x' * 300000).stderr

    # The documented Neovim commands, which feed the client in two ways.
    (home / 'note.txt').write_text('from nvim\n')
    # Resolve the real editor: version manager shims need the real home.
    editor = subprocess.check_output(['nvim', '--clean', '--headless', '+echo v:progpath', '+qa'],
                                     stderr=subprocess.STDOUT, text=True).strip()
    for command in [f'w !{binary} send Review', f'!{binary} send --file %']:
        done = subprocess.run([editor, '--clean', '--headless', 'note.txt', '-c', command, '-c', 'qa!'], cwd=home,
                       env={'HOME': str(home), 'PATH': os.environ['PATH'], 'SHELL': '/bin/sh'},
                       capture_output=True, timeout=20)
        output = done.stdout + done.stderr
        assert done.returncode == 0 and b'Draft added' in output, (done.returncode, output)
    until(lambda: received(home, 'codex')[0].endswith(
        b'\x1b[200~Review\n\nfrom nvim\x1b[201~\x1b[200~note.txt:\nfrom nvim\x1b[201~'))

    # A large draft reaches a program that reads it slowly, without a deadlock.
    big = b'y' * 200000 + b'END'
    assert send(home, stdin=big, cwd=repo).returncode == 0
    until(lambda: received(home, 'codex')[0].endswith(b'END\x1b[201~'))

    # Two agents: Bloodmux asks, and cancelling sends nothing.
    term.send('\x02:agent claude\r')
    term.expect('claude-ready')
    before = received(home, 'codex')
    result = send(home, 'pick-me', cwd=repo)
    assert result.returncode == 0 and b'Choose an agent' in result.stdout, result
    term.expect('Send to which agent?')
    term.send('q')
    term.expect(' 3 claude ')
    assert received(home, 'codex') == before and received(home, 'claude') == [b'']

    assert send(home, 'second-choice', cwd=repo).returncode == 0
    term.expect('Send to which agent?')
    term.send('j\r')
    until(lambda: received(home, 'claude') == [b'\x1b[200~second-choice\x1b[201~'])
    assert send(home, '--to', 'codex', 'named', cwd=repo).returncode == 0
    until(lambda: received(home, 'codex')[0].endswith(b'\x1b[200~named\x1b[201~'))
    assert send(home, '--to', 'nobody', 'x', cwd=repo).returncode == 1

    # Detached: the request is still handled.
    term.send('\x02d')
    term.expect('\x1b[?1049l')
    os.waitpid(term.pid, 0)
    assert send(home, '--to', 'claude', 'while-away', cwd=repo).returncode == 0
    until(lambda: received(home, 'claude')[0].endswith(b'\x1b[200~while-away\x1b[201~'))
    term = Terminal(home)
    term.send('\x02:send typed in palette\r')
    term.expect('Send to which agent?')
    term.send('\r')
    until(lambda: received(home, 'codex')[0].endswith(b'\x1b[200~typed in palette\x1b[201~'))


def launcher_and_tasks(home):
    repo = make_repo(home)
    stubs(home, 'codex', 'claude', 'plain')
    (home / '.config/bloodmux').mkdir(parents=True)
    (home / '.config/bloodmux/config').write_text('agents = plain, absent\n')
    term = Terminal(home)
    open_project(term, repo)
    term.send(':launch\r')
    frame = term.expect('Installed agents')
    frame += term.drain()
    assert b'codex' in frame and b'claude' in frame and b'plain' in frame
    assert b'absent' not in frame
    term.send('j\r')                              # configured first, then extras
    term.expect('plain-ready')
    term.send('\x02:agent absent\r')
    term.expect('Agent is not installed')

    term.send(':task "Fix the löwen bug"\r')
    term.expect('codex-ready')
    term.send('\x02:task "Fix the löwen bug"\r')  # parallel: a second branch
    term.expect('codex-ready')
    first = home / 'projects/demo-worktrees/task-fix-the-l-wen-bug'
    second = home / 'projects/demo-worktrees/task-fix-the-l-wen-bug-2'
    until(lambda: (home / 'codex.args').exists() and len((home / 'codex.args').read_text().splitlines()) == 2)
    assert (home / 'codex.args').read_text().splitlines() == [
        repr((str(p), ['Fix the löwen bug'])) for p in (first, second)]
    assert git(first, 'branch', '--show-current').strip() == 'task/fix-the-l-wen-bug'
    assert git(second, 'branch', '--show-current').strip() == 'task/fix-the-l-wen-bug-2'

    term.send('\x02h')
    term.expect('demo@task/fix-the-l-wen-bug-2')
    term.send(':task claude "$(touch pwned); x"\r')
    term.expect('claude-ready')
    until(lambda: (home / 'claude.args').exists())
    assert "['$(touch pwned); x']" in (home / 'claude.args').read_text()
    assert not list(home.rglob('pwned'))

    # An agent without a prompt argument gets the task as an unsent draft.
    (home / 'bin/aider').write_text(STUB)
    (home / 'bin/aider').chmod(0o700)
    term.send('\x02:task aider "write docs"\r')
    term.expect('aider-ready')
    until(lambda: received(home, 'aider') == [b'\x1b[200~write docs\x1b[201~'])
    assert "[])" in (home / 'aider.args').read_text()

    branches = git(repo, 'branch', '--list', 'task/*')
    term.send('\x02:task absent "nothing"\r')     # not an agent name: part of the text
    term.expect('codex-ready')
    assert git(repo, 'branch', '--list', 'task/*') != branches
    term.send('\x02:task\r')
    term.expect('Use :task')


def health_history_commit(home):
    repo = make_repo(home)
    stubs(home, 'codex')
    git(repo, 'switch', '-qc', 'side', 'HEAD~1')
    (repo / 'side.txt').write_text('side')
    git(repo, 'add', '.')
    git(repo, 'commit', '-qm', 'side work')
    git(repo, 'switch', '-q', 'main')
    git(repo, 'merge', '-q', '--no-ff', '-m', 'merge side', 'side')
    git(repo, 'config', 'log.showSignature', 'true')
    term = Terminal(home)
    open_project(term, repo)
    term.send(':health\r')
    term.expect('Health · demo')
    frame = term.expect('refresh')
    for text in ['ok  Branch: main', 'ok  Upstream: origin/main', 'ok  Changes: 0 staged', 'ok  In progress: nothing',
                 'merge side', 'ok  Agent: codex']:
        assert text.encode() in frame, (text, frame)
    term.send('q:log\r')
    term.expect('History · demo')
    frame = term.expect('refresh')
    for text in ['*   ', '|\\', 'merge side', 'side work', '(side)', 'first']:
        assert text.encode() in frame, (text, frame)
    term.send('q')
    term.expect('v git  a agents')

    (repo / '.gitignore').write_text('secret\n')
    (repo / 'secret').write_text('keep out')
    (repo / 'new dir').mkdir()
    (repo / 'new dir/-new file').write_text('new')
    (repo / 'code.txt').write_text('changed')
    (repo / 'side.txt').unlink()
    head = git(repo, 'rev-parse', 'HEAD')
    term.send('v')
    term.expect('C commit all')
    term.send('Cadd everything\r')
    term.expect('Stage all 4 changes (2 new files) and commit on main? [y/N]')
    term.send('n')
    term.drain()
    assert git(repo, 'rev-parse', 'HEAD') == head and not git(repo, 'diff', '--cached', '--name-only')
    term.send('Cadd everything\r')
    term.expect('Stage all 4')
    (repo / 'late').write_text('appeared after the question')
    term.send('y')
    term.expect('Changes differ')
    assert git(repo, 'rev-parse', 'HEAD') == head
    term.send('Cadd everything\r')
    term.expect('Stage all 5 changes (3 new files)')
    term.send('y')
    term.expect('[exit 0] Press Enter to return')
    term.send('\r')
    term.expect('Working tree clean')
    assert git(repo, 'log', '-1', '--format=%s').strip() == 'add everything'
    files = git(repo, 'ls-files').splitlines()
    assert 'new dir/-new file' in files and 'late' in files
    assert 'secret' not in files and 'side.txt' not in files
    term.send('l')                                # history from the Git view and back
    term.expect('add everything')
    term.send('q')
    term.expect('Git · demo')
    term.send('Cnothing\r')
    term.expect('Nothing to commit')


if __name__ == '__main__':
    for test in [drafts, launcher_and_tasks, health_history_commit]:
        sandbox(test)
        print(f'{test.__name__} passed')
