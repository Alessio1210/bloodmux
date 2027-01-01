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
