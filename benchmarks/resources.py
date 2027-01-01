#!/usr/bin/env python3
"""Compare resident memory and idle CPU of Bloodmux and tmux with live PTYs.

Both run with a temporary HOME, a private socket and /bin/sh panes on an
attached pseudo terminal. Existing sessions and configuration are not touched.
"""
import argparse
import fcntl
import json
import os
from pathlib import Path
import pty
import select
import shutil
import signal
import statistics
import struct
import subprocess
import tempfile
import termios
import time

ROOT = Path(__file__).resolve().parents[1]
ROWS, COLS = 30, 100


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--bloodmux', default=str(ROOT / 'bloodmux'))
    parser.add_argument('--tmux', default=shutil.which('tmux'))
    parser.add_argument('--panes', type=int, default=8, help='live shells per multiplexer')
    parser.add_argument('--lines', type=int, default=500, help='lines printed into each pane first')
    parser.add_argument('--idle', type=float, default=10.0, help='seconds of CPU sampling')
    parser.add_argument('--settle', type=float, default=2.0)
    parser.add_argument('--repeat', type=int, default=3)
    parser.add_argument('--tmux-history', type=int, default=2000,
                        help='tmux history-limit; 0 matches Bloodmux, which keeps none')
    parser.add_argument('--json', action='store_true', help='print machine readable results')
    args = parser.parse_args()
    if args.panes < 1 or args.repeat < 1 or args.idle <= 0 or args.lines < 0:
        parser.error('panes, repeat and idle must be positive')
    return args


class Client:
    """A terminal client on its own pseudo terminal, drained while we wait."""

    def __init__(self, argv, env):
        self.output = b''
        self.alive = True
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            try:
                fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack('HHHH', ROWS, COLS, 0, 0))
                os.execve(argv[0], argv, env)
            finally:
                os._exit(127)

    def pump(self, seconds):
        deadline = time.monotonic() + seconds
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                return
            if not self.alive:
                time.sleep(left)
                return
            if select.select([self.fd], [], [], left)[0]:
                try:
                    data = os.read(self.fd, 65536)
                except OSError:
                    data = b''
                if not data:
                    self.alive = False
                self.output = (self.output + data)[-65536:]

    def send(self, keys, wait=0.25):
        os.write(self.fd, keys.encode())
        self.pump(wait)

    def until(self, predicate, what, timeout=15):
        deadline = time.monotonic() + timeout
        while not predicate():
            if time.monotonic() > deadline:
                raise RuntimeError(f'timed out waiting for {what}: {self.output[-600:]!r}')
            self.pump(0.05)

    def close(self):
        try:
            os.kill(self.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        os.waitpid(self.pid, 0)
        os.close(self.fd)


def processes(home):
    """PIDs whose HOME is the sandbox, mapped to (parent, executable)."""
    found = {}
    marker = f'HOME={home}'.encode()
    for entry in Path('/proc').iterdir():
        if not entry.name.isdigit():
            continue
        try:
            if marker not in (entry / 'environ').read_bytes().split(b'\0'):
                continue
            stat = (entry / 'stat').read_text()
            parent = int(stat[stat.rindex(')') + 2:].split()[1])
            found[int(entry.name)] = (parent, os.readlink(entry / 'exe'))
        except (OSError, ValueError):
            pass
    return found


def memory(pids):
    """Total PSS and private memory in KiB. PSS splits shared pages fairly."""
    total = {'pss': 0, 'private': 0, 'rss': 0}
    for pid in pids:
        for line in Path(f'/proc/{pid}/smaps_rollup').read_text().splitlines():
            field, _, rest = line.partition(':')
            if field == 'Pss':
                total['pss'] += int(rest.split()[0])
            elif field == 'Rss':
                total['rss'] += int(rest.split()[0])
            elif field in ('Private_Clean', 'Private_Dirty'):
                total['private'] += int(rest.split()[0])
    return total


def activity(pids):
    """CPU nanoseconds and voluntary context switches over all threads."""
    cpu = switches = 0
    for pid in pids:
        for task in Path(f'/proc/{pid}/task').iterdir():
            cpu += int((task / 'schedstat').read_text().split()[0])
            for line in (task / 'status').read_text().splitlines():
                if line.startswith('voluntary_ctxt_switches'):
                    switches += int(line.split()[1])
    return cpu, switches


def sample(client, pids, seconds):
    cpu, switches = activity(pids)
    start = time.monotonic()
    client.pump(seconds)
    after_cpu, after_switches = activity(pids)
    elapsed = time.monotonic() - start
    return {'cpu_percent': (after_cpu - cpu) / 1e9 / elapsed * 100,
            'wakeups_per_second': (after_switches - switches) / elapsed}


def shells(home, server):
    return sum(parent == server for parent, _ in processes(home).values())


def fill(lines):
    # The marker is assembled by the shell so the echoed command cannot match it.
    return f'i=0; while [ $i -lt {lines} ]; do echo "line $i of {lines}"; i=$((i+1)); done; echo FI""LLED\r'


def start_bloodmux(args, home, env):
    binary = str(Path(args.bloodmux).resolve())
    client = Client([binary], env)
    client.until(lambda: b'Bloodmux' in client.output, 'the dashboard')
    client.send('cbench\r', 0.5)
    client.send('n', 0.5)
    for pane in range(args.panes):
        if pane:
            client.send('\x02c')
        if args.lines:
            client.output = b''
            client.send(fill(args.lines), 0)
            client.until(lambda: b'FILLED' in client.output, 'pane output')
    ours = {p: v for p, v in processes(home).items() if v[1] == binary}
    servers = [p for p in ours if p != client.pid]
    if len(servers) != 1:
        raise RuntimeError(f'expected one Bloodmux server, found {ours}')
    return client, servers[0], lambda: client.send('\x02d', 0.5)


def start_tmux(args, home, env):
    socket = str(home / 'tmux.sock')
    config = home / 'tmux.conf'
    history = getattr(args, 'tmux_history', 2000)
    config.write_text('set -g default-shell /bin/sh\nset -g default-command /bin/sh\n'
                      f'set -g history-limit {history}\n')
    base = [args.tmux, '-S', socket, '-f', str(config)]

    def tmux(*command):
        return subprocess.check_output(base + list(command), env=env, text=True)

    tmux('new-session', '-d', '-s', 'bench', '-x', str(COLS), '-y', str(ROWS))
    client = Client(base + ['attach-session', '-t', 'bench'], env)
    client.pump(0.5)
    for pane in range(args.panes):
        if pane:
            tmux('new-window', '-t', 'bench')
            client.pump(0.25)
        if args.lines:
            tmux('send-keys', '-t', 'bench', '-l', fill(args.lines))
            client.until(lambda: any(line == 'FILLED' for line in
                                     tmux('capture-pane', '-p', '-t', 'bench').splitlines()),
                         'pane output')
    server = int(tmux('display-message', '-p', '#{pid}'))
    return client, server, lambda: (tmux('detach-client', '-s', 'bench'), client.pump(0.5))


def measure(name, args):
    with tempfile.TemporaryDirectory(prefix=f'bench-{name}-', ignore_cleanup_errors=True) as tmp:
        home = Path(tmp).resolve()
        env = {'HOME': str(home), 'SHELL': '/bin/sh', 'TERM': 'xterm-256color',
               'PATH': os.environ.get('PATH', '/usr/bin:/bin'), 'LANG': 'C.UTF-8',
               'XDG_CONFIG_HOME': str(home / '.config'), 'PS1': '$ '}
        client = None
        try:
            start = start_bloodmux if name == 'bloodmux' else start_tmux
            client, server, detach = start(args, home, env)
            client.pump(args.settle)
            live = shells(home, server)
            if live != args.panes:
                raise RuntimeError(f'{name}: {live} live shells, expected {args.panes}')
            result = {}
            pids = [server, client.pid]
            result['attached'] = {'server': memory([server]), 'client': memory([client.pid]),
                                  **sample(client, pids, args.idle)}
            detach()
            client.pump(args.settle)
            result['detached'] = {'server': memory([server]), **sample(client, [server], args.idle)}
            return result
        finally:
            # Kill only processes that carry this sandbox's HOME.
            for pid in processes(home):
                try:
                    os.kill(pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            if client:
                client.close()


def median(runs):
    if isinstance(runs[0], dict):
        return {key: median([run[key] for run in runs]) for key in runs[0]}
    return statistics.median(runs)


def main():
    args = parse_args()
    if not os.access(args.bloodmux, os.X_OK):
        raise SystemExit(f'Build Bloodmux first: {args.bloodmux} is not executable')
    if not args.tmux:
        raise SystemExit('tmux is not installed')
    names = ['bloodmux', 'tmux']
    runs = {name: [] for name in names}
    for index in range(args.repeat):
        # Alternate the order so that drift does not favor one side.
        for name in names if index % 2 == 0 else names[::-1]:
            runs[name].append(measure(name, args))
    results = {name: median(runs[name]) for name in names}
    report = {'panes': args.panes, 'lines_per_pane': args.lines, 'idle_seconds': args.idle,
              'tmux_history': args.tmux_history,
              'repeat': args.repeat, 'size': f'{COLS}x{ROWS}', 'kernel': os.uname().release,
              'tmux': subprocess.check_output([args.tmux, '-V'], text=True).strip(),
              'results': results}
    if args.json:
        print(json.dumps(report, indent=2))
        return
    print(f'{args.panes} live panes, {args.lines} lines each, {COLS}x{ROWS}, '
          f'median of {args.repeat}, {report["tmux"]} with history-limit {args.tmux_history}')
    print('Multiplexer processes only; the pane shells are excluded.\n')
    print(f'{"":34}{"bloodmux":>12}{"tmux":>12}')
    rows = []
    for state in ('attached', 'detached'):
        for who in ('server', 'client'):
            if who in results['bloodmux'][state]:
                for key, label in (('pss', 'PSS'), ('private', 'private')):
                    rows.append((f'{state} {who} {label} (MiB)',
                                 lambda r, s=state, w=who, k=key: r[s][w][k] / 1024))
        rows.append((f'{state} idle CPU (% of one core)', lambda r, s=state: r[s]['cpu_percent']))
        rows.append((f'{state} wakeups per second', lambda r, s=state: r[s]['wakeups_per_second']))
    for label, get in rows:
        print(f'{label:34}{get(results["bloodmux"]):12.3f}{get(results["tmux"]):12.3f}')


if __name__ == '__main__':
    main()
