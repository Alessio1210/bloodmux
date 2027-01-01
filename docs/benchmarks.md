# Benchmarks against tmux

Measured on one 12-thread Linux machine with kernel 7.3 and tmux 3.8a, using a
release build, a 100 by 30 terminal and isolated temporary homes and sockets.
Rerun them on your own machine before quoting them.

## Output throughput

Time until the attached client shows the end of a `cat`, median of 5 runs.

| Output | Bloodmux | tmux | Ratio |
| --- | --- | --- | --- |
| Colored words, like build and test logs | 53 MiB/s | 14 MiB/s | 3.8x |
| Box drawing, accents and CJK | 49 MiB/s | 6 MiB/s | 8x |
| Plain 70 column lines | 44 MiB/s | 39 MiB/s | 1.1x |
| Very short lines | 10 MiB/s | 10 MiB/s | 1.0x |

**Why:** during a flood, Bloodmux draws at most about 120 frames a second and
skips text that scrolled past in between. For 16 MiB of input it wrote 0.1 to
0.3 MiB to the terminal, where tmux wrote 8 to 21 MiB. Every byte is still
parsed, so the final screen is the same. Bloodmux has no scrollback, so skipped
text cannot be read later.

## Echo latency

1000 keystrokes, median of 5 runs, plain shell pane.

| | Bloodmux | tmux |
| --- | --- | --- |
| Median | 0.08 ms | 0.12 ms |
| 95th percentile | 0.11 ms | 0.17 ms |

Both are far below what a person can notice. Values this small vary by tens of
percent between sessions.

## Memory and idle CPU

Server PSS with tmux set to `history-limit 0`, so that neither keeps scrollback.
Pane shells are excluded.

| Setup | Bloodmux | tmux | Ratio |
| --- | --- | --- | --- |
| 1 pane, attached | 0.47 MiB | 2.40 MiB | 5x |
| 8 panes with output, attached | 0.98 MiB | 2.40 MiB | 2.5x |
| 8 panes with output, detached | 1.35 MiB | 2.81 MiB | 2x |

The attached client uses 0.34 MiB against 1.23 MiB. With tmux's default 2000
lines of history its server used 3.1 MiB in the 8 pane test.

tmux idles better: Bloodmux wakes once a second to save the layout and reread
the configuration, tmux 0 to 0.2 times. Both use about 0.01% of a core or less.

## What this does not show

tmux has scrollback, copy mode, many clients, portability and years of testing
that Bloodmux does not. Only one terminal size and one machine were measured.
The benchmark reads output with Python; a real terminal emulator adds its own
drawing time.

## Reproduce

```sh
blood build --release -o bloodmux
python3 benchmarks/throughput.py --payload color   # plain, color, unicode, short
python3 benchmarks/throughput.py --samples 1000 --repeat 5
python3 benchmarks/resources.py --tmux-history 0
python3 benchmarks/resources.py --tmux-history 0 --panes 1 --lines 0
```

Each script accepts `--json`, `--repeat`, `--tmux` and `--bloodmux`. They stop
only processes that carry their temporary `HOME`.
