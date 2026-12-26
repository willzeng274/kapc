# Benchmark results

26 December 2026, macOS 26.4, Apple clang 21, release build. 125 times a second a mouse message goes to the other computer and back. Then video joins it, as fast as the connection allows. Each test takes 10 seconds. Run `net_bench answer` on one computer and `net_bench call <host>` on the other.

Inside one MacBook Pro (M3 Max), where only the processor is the limit:

| | Mbps | Mouse, usual (ms) | 95% | 99% | Processor |
| --- | ---: | ---: | ---: | ---: | ---: |
| Only the mouse | 0.0 | 0.4 | 0.6 | 1.1 | 4.4% |
| With video | 249.0 | 2.9 | 5.9 | 6.1 | 60.4% |

From it to a Mac mini, over Wi-Fi that is close to unusable: 2.4 GHz, a link rate of 25 Mbps and pauses of up to 0.3 seconds. No packet was lost.

| | Mbps | Mouse, usual (ms) | 95% | 99% | Processor |
| --- | ---: | ---: | ---: | ---: | ---: |
| Only the mouse | 0.0 | 8.2 | 78.3 | 101.6 | 4.2% |
| With video | 1.6 | 17.8 | 109.5 | 198.1 | 5.1% |
