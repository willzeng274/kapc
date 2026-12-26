# Benchmark results

26 December 2026, inside one MacBook Pro (M3 Max), macOS 26.4, release build. Half of the screen scrolls through text at 60 pictures a second. The delay is from the moment there is a new picture until it is decoded on the other side.

| Size | Pictures a second | Delay, usual (ms) | 95% | 99% | Rate (Mbps) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1920 x 1080 | 60 | 17.5 | 20.3 | 23.2 | 31.2 |
| 3840 x 2160 | 47 | 30.9 | 42.2 | 49.1 | 149.0 |

From it to a Mac mini, over 5 GHz Wi-Fi:

| Size | Pictures a second | Delay, usual (ms) | 95% | 99% | Rate (Mbps) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1920 x 1080 | 53 | 20.7 | 32.7 | 78.0 | 39.1 |
| 3840 x 2160 | 41 | 36.7 | 57.7 | 87.0 | 186.3 |

Encoding takes most of it. See [the numbers for that](../../video/bench/results.md).
