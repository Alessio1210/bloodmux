#!/usr/bin/env python3
"""Compare output throughput and keystroke echo latency of Bloodmux and tmux.

Uses the same isolated setup as resources.py: a temporary HOME, a private
socket, one live /bin/sh pane and an attached pseudo terminal.
"""
import argparse
import json
import os
from pathlib import Path
import select
import shutil
import signal
import statistics
import subprocess
import tempfile
import time

from resources import ROOT, processes, start_bloodmux, start_tmux

# Characters that do not occur in terminal control sequences or status lines.
KEYS = '@%&^'

PAYLOADS = {
    'plain': b'0123456789 abcdefghijklmnopqrstuvwxyz the quick brown fox jumps over\n',
    # Compiler and test output: frequent color changes.
    'color': b''.join(b'\x1b[%dmword%d\x1b[0m ' % (31 + i % 6, i) for i in range(10)) + b'\n',
    'short': b'ok\n',
    'unicode': '│ Ünïcode 漢字テキスト ✓ ── done\n'.encode(),
}


def wait_for(client, needle, timeout=120):
    deadline = time.monotonic() + timeout
    while needle not in client.output:
        if not select.select([client.fd], [], [], max(0, deadline - time.monotonic()))[0]:
            raise RuntimeError(f'timed out waiting for {needle!r}: {client.output[-400:]!r}')
        data = os.read(client.fd, 65536)
        if not data:
            raise RuntimeError('multiplexer client exited')
        client.output = (client.output + data)[-65536:]


def throughput(client, path, size):
    client.pump(0.3)
    client.output = b''
    start = time.perf_counter()
    # The marker is split so that the echoed command cannot match it.
    os.write(client.fd, f'cat {path}; echo FIN""ISHED\r'.encode())
    wait_for(client, b'FINISHED')
    return size / (1 << 20) / (time.perf_counter() - start)


def latency(client, samples):
    client.send('cat\r', 0.5)
    values = []
    for index in range(samples):
        key = KEYS[index % len(KEYS)]
        client.output = b''
        start = time.perf_counter()
        os.write(client.fd, key.encode())
        wait_for(client, key.encode(), 10)
        values.append((time.perf_counter() - start) * 1000)
        client.send('\x15', 0.03)                 # erase the line
    client.send('\x04', 0.3)
    values.sort()
    return {'median_ms': statistics.median(values),
            'p95_ms': values[min(len(values) - 1, int(len(values) * .95))]}


def measure(name, args):
    with tempfile.TemporaryDirectory(prefix=f'bench-{name}-', ignore_cleanup_errors=True) as tmp:
        home = Path(tmp).resolve()
        env = {'HOME': str(home), 'SHELL': '/bin/sh', 'TERM': 'xterm-256color',
               'PATH': os.environ.get('PATH', '/usr/bin:/bin'), 'LANG': 'C.UTF-8',
               'XDG_CONFIG_HOME': str(home / '.config'), 'PS1': '$ '}
        payload = home / 'payload'
        line = PAYLOADS[args.payload]
        payload.write_bytes(line * (args.megabytes * (1 << 20) // len(line)))
        client = None
        try:
            start = start_bloodmux if name == 'bloodmux' else start_tmux
            client, _, _ = start(args, home, env)
            client.pump(1.0)
            speed = throughput(client, payload, payload.stat().st_size)
            return {'throughput_mib_s': speed, **latency(client, args.samples)}
        finally:
            for pid in processes(home):
                try:
                    os.kill(pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            if client:
                client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--bloodmux', default=str(ROOT / 'bloodmux'))
    parser.add_argument('--tmux', default=shutil.which('tmux'))
    parser.add_argument('--megabytes', type=int, default=16, help='output size for throughput')
    parser.add_argument('--samples', type=int, default=200, help='keystrokes for latency')
    parser.add_argument('--repeat', type=int, default=3)
    parser.add_argument('--payload', choices=sorted(PAYLOADS), default='plain')
    parser.add_argument('--json', action='store_true')
    args = parser.parse_args()
    if min(args.megabytes, args.samples, args.repeat) < 1:
        parser.error('sizes and counts must be positive')
    if not os.access(args.bloodmux, os.X_OK) or not args.tmux:
        raise SystemExit('Build Bloodmux and install tmux first')
    args.panes, args.lines = 1, 0
    names = ['bloodmux', 'tmux']
    runs = {name: [] for name in names}
    for index in range(args.repeat):
        for name in names if index % 2 == 0 else names[::-1]:
            runs[name].append(measure(name, args))
    results = {name: {key: statistics.median(run[key] for run in runs[name])
                      for key in runs[name][0]} for name in names}
    version = subprocess.check_output([args.tmux, '-V'], text=True).strip()
    if args.json:
        print(json.dumps({'payload': args.payload, 'megabytes': args.megabytes, 'samples': args.samples,
                          'repeat': args.repeat, 'tmux': version, 'results': results}, indent=2))
        return
    print(f'{args.megabytes} MiB {args.payload} output, {args.samples} keystrokes, '
          f'median of {args.repeat}, {version}\n')
    print(f'{"":30}{"bloodmux":>12}{"tmux":>12}')
    for key, label in [('throughput_mib_s', 'output throughput (MiB/s)'),
                       ('median_ms', 'echo latency median (ms)'),
                       ('p95_ms', 'echo latency p95 (ms)')]:
        print(f'{label:30}{results["bloodmux"][key]:12.3f}{results["tmux"][key]:12.3f}')


if __name__ == '__main__':
    main()
