# Benchmark results

26 December 2026, Apple M3 Max, macOS 26.4, release build. A page of text scrolls up and down at 60 pictures a second for 5 seconds. Quality compares the last picture with the original. Text looks clean from about 40 dB.

| Codec | Size | Asked (Mbps) | Got (Mbps) | Encode, usual (ms) | 99% | Decode, usual (ms) | 99% | First frame (kB) | Left out | Quality (dB) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| H.264 | 1920 x 1080 | 5 | 1.4 | 8.4 | 14.3 | 1.5 | 2.6 | 115 | 0 | 42 |
| H.264 | 1920 x 1080 | 20 | 1.8 | 8.8 | 14.7 | 1.6 | 2.5 | 156 | 0 | 43 |
| H.264 | 1920 x 1080 | 60 | 3.6 | 9.0 | 14.2 | 1.8 | 2.5 | 190 | 0 | 44 |
| H.264 | 3840 x 2160 | 5 | 3.0 | 20.5 | 33.2 | 2.6 | 4.8 | 327 | 0 | 33 |
| H.264 | 3840 x 2160 | 20 | 3.1 | 20.1 | 30.9 | 2.3 | 4.7 | 467 | 0 | 42 |
| H.264 | 3840 x 2160 | 60 | 3.3 | 21.4 | 34.0 | 3.1 | 5.0 | 619 | 0 | 43 |
| H.265 | 1920 x 1080 | 5 | 1.4 | 9.6 | 15.1 | 1.8 | 2.6 | 215 | 0 | 41 |
| H.265 | 1920 x 1080 | 20 | 1.7 | 9.1 | 15.4 | 1.7 | 2.8 | 313 | 0 | 43 |
| H.265 | 1920 x 1080 | 60 | 5.3 | 9.5 | 15.4 | 2.0 | 3.1 | 443 | 0 | 44 |
| H.265 | 3840 x 2160 | 5 | 3.0 | 14.6 | 25.0 | 2.6 | 3.7 | 374 | 0 | 25 |
| H.265 | 3840 x 2160 | 20 | 6.4 | 15.1 | 24.1 | 2.3 | 3.9 | 1047 | 0 | 39 |
| H.265 | 3840 x 2160 | 60 | 7.2 | 14.9 | 22.3 | 2.3 | 4.5 | 1530 | 0 | 41 |

A 4K screen needs about 20 Mbps. Below that, a smaller picture looks better.
