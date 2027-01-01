# Benchmarks against tmux

Measured on one 12-thread Linux machine with kernel 7.3 and tmux 3.8a, using a
release build, a 100 by 30 terminal and isolated temporary homes and sockets.
Rerun them on your own machine before quoting them.

## Output throughput

Time until the attached client shows the end of a `cat` of 16 MiB, median of 5
runs. Both keep 2000 lines of scrollback.

| Output | Bloodmux | tmux | Ratio |
| --- | --- | --- | --- |
| Colored words, like build and test logs | 50 MiB/s | 14 MiB/s | 3.5x |
| Box drawing, accents and CJK | 46 MiB/s | 6 MiB/s | 7x |
| Plain 70 column lines | 43 MiB/s | 41 MiB/s | about equal |
| Very short lines | 9.7 MiB/s | 10.4 MiB/s | tmux 8% faster |

**Why:** during a flood, Bloodmux draws at most about 120 frames a second and
does not send the terminal text that scrolled past in between. tmux sends far
more of it. Every byte is still parsed and the lines are kept in scrollback.

## Echo latency

200 keystrokes, median of 5 runs, plain shell pane: Bloodmux 0.06 ms, tmux
0.08 ms. Both are far below what a person can notice. Values this small, and the
95th percentile in particular, vary widely between sessions.

## Memory and idle CPU

Server PSS after 3000 lines of output in every pane, so that both histories are
full with 2000 lines each. Pane shells are excluded.

| Setup | Bloodmux | tmux | Ratio |
| --- | --- | --- | --- |
| 1 pane, attached | 0.58 MiB | 2.59 MiB | 4.5x |
| 8 panes, attached | 1.60 MiB | 5.10 MiB | 3.2x |
| 8 panes, detached | 2.01 MiB | 5.61 MiB | 2.8x |

The attached client uses 0.35 MiB against 1.26 MiB. The test lines are short;
longer and more colorful lines take more history memory in both.

tmux idles better: Bloodmux wakes once a second to save the layout and reread
the configuration, tmux 0 to 0.4 times. Both use about 0.01% of a core or less.

## What this does not show

tmux has copy mode, search, many clients, portability and years of testing that
Bloodmux does not. Only one terminal size and one machine were measured. The
benchmark reads output with Python; a real terminal emulator adds its own
drawing time.

## Reproduce

```sh
blood build --release -o bloodmux
python3 benchmarks/throughput.py --payload color   # plain, color, unicode, short
python3 benchmarks/throughput.py --samples 1000 --repeat 5
python3 benchmarks/resources.py --lines 3000
python3 benchmarks/resources.py --lines 3000 --panes 1
```

Each script accepts `--json`, `--repeat`, `--tmux` and `--bloodmux`. They stop
only processes that carry their temporary `HOME`.

## Idle sessions

For an idle comparison, start 16 shell tabs, run `seq 40` in each and wait for
output to settle. Sum the first field of `/proc/PID/schedstat` for the server
and attached client before and after 12 seconds. The difference is CPU time
in nanoseconds. Sum `Private_Dirty` from their `/proc/PID/smaps_rollup` for
private dirty memory. Exclude shell processes.

One local run went from 1.77 to 0.81 ms of CPU time and from 1,748 to
1,500 KiB of private dirty memory. Both CPU times are small enough that
scheduler noise matters. The build grows history storage as needed, checks
config metadata before reading it and skips repeated session snapshots
during idle periods. After input or a pane exit the next tick still saves
the layout. Background-only directory changes can take up to ten seconds.
