"""Integration test with a real tty, Bash and Neovim. No network access needed."""
import fcntl
import os
from pathlib import Path
import pty
import select
import subprocess
import struct
import tempfile
import termios
import time

binary = Path(__file__).resolve().parents[1] / 'bloodmux'


def start(home):
    global pid, fd, buf
    buf = b""
    pid, fd = pty.fork()
    if pid == 0:
        fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack('HHHH', 26, 100, 0, 0))
        os.environ.update(HOME=str(home), SHELL='/bin/bash', TERM='xterm-256color',
                          PATH=f'{home}:{os.environ["PATH"]}', XDG_CONFIG_HOME=str(home / '.config'),
                          XDG_DATA_HOME=str(home / '.local/share'))
        os.execv(binary, ['bmux'])
    expect('Bloodmux')


def send(keys):
    os.write(fd, keys.encode())


def expect(text, timeout=5):
    global buf
    deadline = time.monotonic() + timeout
    while text.encode() not in buf:
        if not select.select([fd], [], [], max(0, deadline - time.monotonic()))[0]:
            raise AssertionError((text, buf[-300:]))
        buf += os.read(fd, 65536)
    before, buf = buf.split(text.encode(), 1)
    return before


def stop(key):
    send(key)
    expect('\x1b[?1049l')
    assert os.waitpid(pid, 0)[1] == 0
    os.close(fd)


with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    state = home / '.local/share/bloodmux'
    editor = subprocess.check_output(["nvim", "--clean", "--headless", "+echo v:progpath", "+qa"], stderr=subprocess.STDOUT, text=True).strip()
    (home / "nvim").symlink_to(editor)
    gh = home / 'gh'
    gh.write_text('#!/bin/sh\necho "$@" >> "$HOME/gh.log"\n')
    gh.chmod(0o700)
    start(home)
    config = home / '.config/bloodmux/config'
    send(':con\t\r')
    expect('config    ')
    send('i# test config\x1b:wq\r')
    expect('↑↓ select')
    assert config.read_text() == '# test config\n'
    assert not (state / 'projects').exists()
    send('calpha\r')
    expect('GitHub?')
    send('n')
    expect('\x1b[?2004h')
    assert not (home / 'gh.log').exists()
    send('export MARK=kept\r')
    expect('\x1b[?2004h')
    send('\x02:config\r')
    expect('# test config')
    send(':q\r')
    expect('MARK=kept')
    send('\x02c')
    expect('\x1b[?2004h')
    send('\x02.Build logs\r')
    expect(' 2 Build logs ')
    send('\x02,3\r')
    expect('Choose 1–2')
    send('\x7f1\r')
    expect(' 1 Build logs ')
    expect(' 2 bash ')
    send('\x02.Wrong\x1b')
    expect(' 1 Build logs ')
    send('stty size\r')
    expect('25 100')
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 30, 110, 0, 0))
    expect(' 1 Build logs ')
    send('stty size\r')
    expect('29 110')
    send("printf '\\033[2J\\033[Htop-%s' row\r")
    cleared = expect('top-row')
    assert b'\x1b[2J' not in cleared and b'\x1b[1;1H' not in cleared
    assert b'\x1b[2;1H' in cleared
    send('\x022')
    expect('MARK=kept')
    send('\x021')
    expect(' 1 Build logs ')
    send('\x02,2\r')
    expect(' 1 bash ')
    expect(' 2 Build logs ')
    send('echo "second-${MARK:-empty}"\r')
    expect('second-empty')
    send('\x02p')
    expect('MARK=kept')
    stop('\x02d')
    start(home)
    send('\recho "resume-$MARK"\r')
    expect(' 2 Build logs ')
    expect('resume-kept')
    send('\x02:notes\r')
    expect('notes.md')
    send('ihello\x1b')
    expect('hello')
    send('\x02+')
    expect(' 3 ▶ notes ')
    send('echo "pane-$((3+4))"\r')
    expect('pane-7')
    send('\x02o')
    expect(' 3 ◀ notes ')
    send(':wq\r')
    expect(' 3 notes ')
    send('exit\r')
    expect(' 2 Build logs ')
    assert (state / '1/notes.md').read_text() == 'hello\n'
    send('\x02:worksheet review\r')
    expect('worksheet-review.md')
    send('itodo\x1b:wq\r')
    expect(' 2 Build logs ')
    assert (state / '1/worksheet-review.md').read_text() == 'todo\n'
    send('\x02hcbeta\ry')
    expect('Press Enter to return')
    assert (home / 'gh.log').read_text().strip() == 'repo create beta --private --source=. --remote=origin'
    send('\r')
    expect(' 1 bash ')
    send('\x02:openworkspace alpha\r')
    expect('resume-kept')
    send('exit\r')
    expect(' 1 Build logs ')
    for key in ['exit\r', 'k\rexit\r']:
        send(key)
        expect('exit')
        expect('↑↓ select')
    stop('q')
    assert not (state / 'session.sock').exists()
    start(home)
    (home / 'existing repo').mkdir()
    (home / 'existing file').touch()
    (home / 'existing other').mkdir()
    send('o~/exi\t')
    expect('1/2  existing other')
    send('\t')
    expect('2/2  existing repo')
    send('\r')
    expect('\x1b[?2004h')
    send('pwd\r')
    expect(str(home / 'existing repo'))
    send('exit\r')
    expect('↑↓ select')
    assert len((home / 'gh.log').read_text().splitlines()) == 1
    stop('q')
    start(home)
    send('jjjrAlpha App\r')
    expect('Project renamed')
    send('kd')
    expect('Press d again')
    send('d')
    expect('Trash? [y/N]')
    send('\r')
    expect('↑↓ select')
    assert (home / 'projects/beta').is_dir()
    send('ddy')
    expect('Folder moved to Trash')
    assert not (home / 'projects/beta').exists()
    trash = home / '.local/share/Trash/files'
    assert (trash / 'beta/.git').is_dir()
    stop('q')
    start(home)
    send(':op\t\t')
    expect('2/3')
    send(' A\t')
    expect('1/1  openworkspace Alpha App')
    send('\r')
    expect('\x1b[?2004h')
    send('exit\r')
    expect('↑↓ select')
    send(':opws beta\r')
    expect('Unknown project')
    send('dd')
    expect('Trash? [y/N]')
    send('y')
    expect('Folder moved to Trash')
    (trash / 'alpha').rename(home / 'projects/alpha')
    send(f'o{home}/pro\t')
    expect('1/1  projects')
    send('\t')
    expect('1/1  alpha')
    send('\r')
    expect('\x1b[?2004h')
    send('\x02wdd')
    expect('Close project tabs')
    assert (home / 'projects/alpha').is_dir()
    send('\r\x02:no\t\r')
    assert b'hello' in expect('notes.md')         # one frame, text above status
    send(':q\r')
    expect(' 1 bash ')
    send('exit\r')
    expect('exit')
    expect('↑↓ select')
    send('o~/projects\r')
    expect('\x1b[?2004h')
    send('exit\r')
    expect('↑↓ select')
    send('ddy')
    expect('Protected, missing or linked folder')
    assert (home / 'projects').is_dir()
    stop('q')
    assert (state / '1/notes.md').read_text() == 'hello\n'
    print('Session integration passed')

with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    state = home / '.local/share/bloodmux'
    state.mkdir(parents=True)
    (state / 'projects').write_text(''.join(f'{home}/demo{i:02}\n' for i in range(1, 15)))
    start(home)
    expect('\x1b[?2026l')
    wheel_down = '\x1b[<65;10;12M'
    wheel_up = '\x1b[<64;10;12M'

    def scroll(keys, position):
        send(keys)
        frame = expect('\x1b[?2026l')
        assert b'\x1b[2J' not in frame and b'\x1b[?1049h' not in frame
        marker = f'{position}/14' if position else 'New'
        assert f'\x1b[38;5;111m{marker}\x1b[0m'.encode() in frame
        if position:
            assert f'{home}/demo{15-position:02}'.encode() in frame

    for pos in range(1, 15):
        scroll('j' if pos == 1 else '\x1b[B' if pos == 2 else wheel_down, pos)
    scroll(wheel_down, 14)
    for pos in range(13, -1, -1):
        scroll(wheel_up, pos)
    scroll(wheel_up, 0)
    scroll('k', 14)
    scroll('j', 0)
    stop('q')
    print('Overview scrolling passed')

with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    start(home)
    send('cone\rn')
    expect('\x1b[?2004h')
    send('export LEFT=alive\r')
    expect('\x1b[?2004h')
    send('\x02c')
    expect('\x1b[?2004h')
    send("sh -c 'echo $$ > child.pid; echo ready-$1; exec sleep 60' sh now\r")
    expect('ready-now')
    send('\x02c')
    expect('\x1b[?2004h')
    send('\x02.Right\r')
    expect(' 3 Right ')
    send('\x02wctwo\rn')
    expect('\x1b[?2004h')
    send('export OTHER=alive\r')
    expect('\x1b[?2004h')
    send('\x02:opws one\r\x022')
    expect('ready-now')
    child = int((home / 'projects/one/child.pid').read_text())
    send('\x02k')
    expect('\x1b[1;48;5;111;38;5;232m 2 Right ')
    for _ in range(50):
        if not Path(f'/proc/{child}').exists():
            break
        time.sleep(.02)
    assert not Path(f'/proc/{child}').exists()
    send('\x02kecho "left-$LEFT"\r')
    expect('left-alive')
    send('\x02k')
    expect('↑↓ select')
    send(':opws two\recho "other-$OTHER"\r')
    expect('other-alive')
    send('\x02k')
    expect('↑↓ select')
    stop('q')
    print('Kill tab passed')

# Verify argv without launching an unrestricted agent.
with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    for agent, setting, expected in [('codex', '', '0:'),
                                     ('codex', 'true', '1:--yolo'),
                                     ('other', 'true', '0:')]:
        stub = home / agent
        stub.write_text('#!/bin/sh\necho "$#:$1" > "$HOME/argv"\n')
        stub.chmod(0o700)
        config.write_text(f'agent = {stub}\ncodex_yolo = {setting}\n')
        start(home)
        send('o~/projects\r')
        expect('\x1b[?2004h')
        send('\x02:agent\r')
        expect(f' 2 {agent} ')
        expect(' 1 bash ')
        assert (home / 'argv').read_text().strip() == expected
        (home / 'argv').unlink()
        send('exit\r')
        expect('exit')
        expect('↑↓ select')
        stop('q')
    print('Agent arguments passed')

# Pane dimensions exclude the tab bar and the one-cell divider.
for vertical, horizontal, switch in [('+', '-', 'o'), ('v', 's', 'f')]:
    with tempfile.TemporaryDirectory() as tmp:
        home = Path(tmp)
        if vertical != '+':
            config = home / '.config/bloodmux/config'
            config.parent.mkdir(parents=True)
            config.write_text(f'split_vertical = {vertical}\nsplit_horizontal = {horizontal}\nswitch_pane = {switch}\n')
        start(home)
        send('csplit\rn')
        expect('\x1b[?2004h')
        send('export SIDE=original\r')
        expect('\x1b[?2004h')
        send('\x02' + vertical)
        expect(' 1 ▶ bash ')
        send('echo "right-${SIDE:-new}"; stty size\r')
        expect('right-new')
        expect('25 50')
        send('\x02' + switch)
        expect(' 1 ◀ bash ')
        send('echo "left-$SIDE"; stty size\r')
        expect('left-original')
        expect('25 49')
        send('\x02' + horizontal)
        expect(' 1 2/3 bash ')
        send('stty size\r')
        expect('12 49')
        send('\x02\x1b[A')
        expect(' 1 1/3 bash ')
        send('\x02\x1b[C')
        expect(' 1 3/3 bash ')
        send('\x02k')
        expect(' 1 ▼ bash ')
        send('\x02\x1b[A')
        expect(' 1 ▲ bash ')
        send('\x02c')
        expect(' 2 bash ')
        send('\x02p')
        expect(' 1 ▲ bash ')
        stop('\x02d')
        start(home)
        send('\r')
        expect(' 1 ▲ bash ')
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 31, 110, 0, 0))
        expect(' 1 ▲ bash ')
        send('\x02' + switch)
        expect(' 1 ▼ bash ')
        send('stty size\r')
        expect('15 110')
        send('\x02k')
        expect(' 1 bash ')
        send('echo "still-$SIDE"; stty size\r')
        expect('still-original')
        expect('30 110')
        send('\x02' + horizontal)
        expect(' 1 ▼ bash ')
        send('exit\r')
        expect(' 1 bash ')
        send('\x02k')
        expect(' 1 bash ')
        send('\x02k')
        expect('↑↓ select')
        stop('q')
print('Split panes passed')

with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    for name in ['codex', 'claude']:
        stub = home / name
        stub.write_text('#!/bin/sh\necho "${0##*/}:$#:$1" >> "$HOME/agents"\necho "${0##*/}-recorded"\n')
        stub.chmod(0o700)
    config.write_text('agent = codex\ncodex_yolo = true\n')
    start(home)
    send('cnested\rn')
    expect(' 1 bash ')
    send('\x02:agent\r')
    expect(' 2 codex ')
    expect('codex-recorded')
    expect(' 1 bash ')
    config.write_text('agent = claude\ncodex_yolo = true\n')
    send('\x02:agent\r')
    expect(' 2 claude ')
    expect('claude-recorded')
    expect(' 1 bash ')
    assert (home/'agents').read_text() == 'codex:1:--yolo\nclaude:0:\n'
    send('\x02+\x02-')
    expect(' 1 3/3 bash ')
    send('export TESTPANE=alive\r')
    expect('TESTPANE=alive')
    send('\x02\x1b[D')
    expect(' 1 1/3 bash ')
    send('\x02\x1bOC')
    expect(' 1 2/3 bash ')
    send('\x02\x1b[B')
    expect(' 1 3/3 bash ')
    send('\x02m')
    expect('Move pane')
    send('new\r')
    expect(' 2 bash ')
    send('echo "kept-$TESTPANE"\r')
    expect('kept-alive')
    send('\x02m1 left\r')
    expect(' 1 1/3 bash ')
    send('\x02mdown\r')
    expect(' 1 3/3 bash ')
    send('echo "again-$TESTPANE"\r')
    expect('again-alive')
    send('\x02m999\r')
    expect('Use new')
    send('\x1b')
    expect(' 1 3/3 bash ')
    for count in range(4, 11):
        send('\x02+')
        expect(f' 1 {count}/{count} bash ')
    for count in range(9, 2, -1):
        send('\x02k')
        expect(f' 1 {count}/{count} bash ')
    send('\x02k\x02k\x02k')
    expect('↑↓ select')
    stop('q')
print('Live agent reload, nested splits, arrow focus and pane moves passed')

with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    start(home)
    send('chome-test\rn')
    expect(' 1 bash ')
    for name in ['first', 'middle', 'last']:
        if name != 'first':
            send('\x02c')
        expect('\x1b[?2004h')
        send(f'export TAB={name}\r')
        expect('\x1b[?2004h')
    send('\x02h')
    expect('↑↓ select')
    send('\r\x022echo "back-$TAB"\r')
    expect('back-middle')
    send('exit\r')
    assert '↑↓ select'.encode() not in expect(' 2 bash ')
    send('echo "next-$TAB"\r')
    expect('next-last')
    send('exit\r')
    assert '↑↓ select'.encode() not in expect(' 1 bash ')
    send('echo "previous-$TAB"\r')
    expect('previous-first')
    send('exit\r')
    expect('↑↓ select')
    stop('q')
print('Home and normal tab exit passed')
