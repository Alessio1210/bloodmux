"""Exercise SGR reporting and PTY sizes through an actual Bloodmux client."""
from git_agents import Terminal, sandbox


def drag(t, x, y, end_x, end_y):
    t.send(f'\x1b[<0;{x};{y}M\x1b[<32;{end_x};{end_y}M\x1b[<0;{end_x};{end_y}m')


def resize(home):
    path = home / 'demo'
    path.mkdir()
    t = Terminal(home)
    t.send(f'o{path}\r')
    t.expect(' 1 sh ')
    t.send('\x02+')
    t.expect(' 1 ▶ sh ')
    drag(t, 60, 10, 78, 10)
    t.send('stty size\r')
    t.expect('29 42')
    t.send('\x02-')
    t.expect('3/3')
    drag(t, 92, 16, 92, 20)
    t.send('stty size\r')
    t.expect('10 42')
    drag(t, 6, 8, 6, 8)
    t.send('stty size\r')
    t.expect('29 77')
    t.send('\x02d')


sandbox(resize)
print('Mouse focus and nested resizing passed')


def disabled(home):
    path = home / 'demo'
    path.mkdir()
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    config.write_text('mouse = false\n')
    t = Terminal(home)
    t.send(f'o{path}\r')
    assert b'\x1b[?1002h' not in t.expect(' 1 sh ')
    config.write_text('mouse = true\n')
    t.expect('\x1b[?1002h')
    t.send('seq 100\r')
    t.expect('100')
    t.drain(.1)
    t.send('\x1b[<64;10;10M')
    t.expect('  q] ')
    t.send('qecho "back-$((20+22))"\r')
    t.expect('back-42')
    t.send('\x02d')


sandbox(disabled)
print('Mouse config reload and wheel passed')


def selection(home):
    from agents import received, stubs, until
    from git_agents import make_repo
    repo = make_repo(home)
    stubs(home, 'codex', 'claude')
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    config.write_text('mouse_context = true\n')
    t = Terminal(home)
    t.send(f'o{repo}\r')
    t.expect(' 1 sh ')
    t.send('\x02:agent\r')
    t.expect('codex-ready')
    t.send('\x021')
    t.send("printf '\\033[2J\\033[Hhello world\\n'\r")
    t.expect('hello world')
    t.drain(.15)
    drag(t, 11, 2, 1, 2)
    t.expect('Draft added to codex')
    expected = [b'\x1b[200~hello world\x1b[201~']
    until(lambda: received(home, 'codex') == expected)
    t.send('\x02:agent claude\r')
    t.expect('claude-ready')
    t.send('\x021')
    t.expect('hello world')
    drag(t, 1, 2, 5, 2)
    t.expect('Send to which agent?')
    t.send('\x1b')
    t.drain(.15)
    assert received(home, 'codex') == expected
    assert received(home, 'claude') == [b'']


sandbox(selection)
print('Mouse selection drafts and agent picker passed')


def keyboard_resize(home):
    path = home / 'demo'
    path.mkdir()
    config = home / '.config/bloodmux/config'
    config.parent.mkdir(parents=True)
    config.write_text('mouse = false\n')
    t = Terminal(home)
    t.send(f'o{path}\r')
    t.expect(' 1 sh ')
    t.send('\x02+\x02-')
    t.expect('3/3')
    ctrl = '\x1b[1;5'
    t.send((ctrl + 'D') * 3 + ctrl + 'A' + 'stty size\r')
    t.expect('15 63')
    t.send(ctrl + 'C' + ctrl + 'B' + 'stty size\r')
    t.expect('14 62')
    t.send('\x02\x1b[D')
    t.expect('1/3')
    t.send(ctrl + 'C' + 'stty size\r')
    t.expect('29 58')
    # A missing divider and a disabled binding both pass through unchanged.
    for key in ['A', 'C']:
        if key == 'C':
            config.write_text('mouse = false\nctrl_resize = false\n')
            t.expect('1/3')
        t.send('stty raw -echo; echo READY-$((20+22)); dd bs=1 count=6 2>/dev/null | od -An -tx1; stty sane\r')
        t.expect('READY-42')
        t.send(ctrl + key)
        t.expect('1b 5b 31 3b 35 ' + format(ord(key), 'x'))


sandbox(keyboard_resize)
print('Ctrl+Arrow resize, repeat, focus and passthrough passed')
