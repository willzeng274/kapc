# Benchmark results

26 December 2026, inside one MacBook Pro (M3 Max), macOS 26.4, release build. Half of the screen scrolls through text at 60 pictures a second. The delay is from the moment there is a new picture until it is decoded on the other side.

| Size | Pictures a second | Delay, usual (ms) | 95% | 99% | Rate (Mbps) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1920 x 1080 | 59 | 14.9 | 22.4 | 32.7 | 31.2 |
| 3840 x 2160 | 50 | 26.9 | 40.3 | 53.8 | 76.3 |

Encoding takes most of it. See [the numbers for that](../../video/bench/results.md).
