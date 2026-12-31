# Benchmark results

26 December 2026, macOS 26.4, Apple clang 21, release build. 125 times a second a mouse message goes to the other computer and back. Then video joins it, as fast as the connection allows. Each test takes 10 seconds. Run `net_bench answer` on one computer and `net_bench call <host>` on the other.

Inside one MacBook Pro (M3 Max), where only the processor is the limit:

| | Mbps | Mouse, usual (ms) | 95% | 99% | Processor |
| --- | ---: | ---: | ---: | ---: | ---: |
| Only the mouse | 0.0 | 0.4 | 0.6 | 1.1 | 4.4% |
| With video | 249.0 | 2.9 | 5.9 | 6.1 | 60.4% |

From it to a Mac mini, over 5 GHz Wi-Fi. 2.2% of the packets were lost.

| | Mbps | Mouse, usual (ms) | 95% | 99% | Processor |
| --- | ---: | ---: | ---: | ---: | ---: |
| Only the mouse | 0.0 | 6.0 | 76.9 | 94.6 | 1.1% |
| With video | 79.4 | 28.1 | 116.2 | 145.1 | 18.8% |

The same with an earlier version, over Wi-Fi that is close to unusable: 2.4 GHz, a link rate of 25 Mbps and pauses of up to 0.3 seconds. No packet was lost.

| | Mbps | Mouse, usual (ms) | 95% | 99% | Processor |
| --- | ---: | ---: | ---: | ---: | ---: |
| Only the mouse | 0.0 | 8.2 | 78.3 | 101.6 | 4.2% |
| With video | 1.6 | 17.8 | 109.5 | 198.1 | 5.1% |

## What the numbers are good for

31 December 2026. `tools/constants.py try` halved and doubled each number in `rate.cpp`, `link.cpp`, `trial.cpp`, `paths.cpp`, `endpoint.cpp`, `repair.cpp` and `stream.cpp`, on 72 networks like each of those in `numbers.cpp`. The first number says how much everything got better or worse on average, where the delay of the mouse counts twice as much as how much of the network the video used. The other two say how many of 122 measurements got worse or better by more than chance. For a number close to 1, such as 1.25, only what is above or below 1 was changed.

| File | Number | Half | Worse | Better | Double | Worse | Better |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| rate | `kFirst` | +1.1% | 6 | 9 | -2.9% | 11 | 7 |
| rate | `kLeast` | -0.5% | 0 | 0 | -1.1% | 5 | 3 |
| rate | `kWindow` | -0.6% | 3 | 4 | -1.1% | 6 | 6 |
| rate | `kArrivingWindow` | -0.4% | 4 | 1 | +1.5% | 3 | 10 |
| rate | `kStandingFor` | +3.0% | 5 | 23 | -2.7% | 20 | 6 |
| rate | `kStanding` | +0.5% | 2 | 14 | -2.0% | 15 | 3 |
| rate | `kLongWait` | -0.7% | 1 | 0 | -0.0% | 3 | 1 |
| rate | `kLongStandingFor` | +2.6% | 12 | 28 | -11.1% | 29 | 8 |
| rate | `kMostlyStanding` | +1.3% | 6 | 13 | -2.4% | 15 | 4 |
| rate | `kPause` | -0.6% | 3 | 1 | +1.0% | 2 | 4 |
| rate | `kLess` | +0.7% | 5 | 10 | -20.0% | 39 | 9 |
| rate | `kKeepsUp` | -0.1% | 2 | 3 | -0.7% | 0 | 0 |
| rate | `kCarriedPeriod` | +0.8% | 3 | 8 | -2.5% | 6 | 1 |
| rate | `kCarried` | +0.4% | 3 | 5 | -4.7% | 10 | 4 |
| rate | `kTryEvery` | -0.5% | 5 | 5 | -2.7% | 10 | 2 |
| rate | `kTryFor` | -2.2% | 2 | 1 | -0.3% | 3 | 4 |
| rate | `kAfterQueue` | -3.6% | 20 | 2 | +1.9% | 15 | 26 |
| rate | `kMostAtOnce` | +0.9% | 2 | 5 | -33.8% | 49 | 19 |
| rate | `kOfLately` | +0.1% | 1 | 1 | -10.4% | 32 | 13 |
| rate | `kSomeLost` | +0.1% | 1 | 2 | -0.2% | 2 | 0 |
| rate | `kManyLost` | +0.0% | 0 | 1 | -0.3% | 2 | 0 |
| rate | `kMostUsual` | +1.0% | 1 | 2 | -0.5% | 1 | 0 |
| rate | `kEnoughToCountLosses` | +1.1% | 1 | 7 | -1.9% | 10 | 1 |
| rate | `kStep` | -9.0% | 43 | 11 | +5.5% | 22 | 36 |
| rate | `kStepUnknown` | +2.6% | 9 | 18 | -5.0% | 18 | 5 |
| rate | `kStepBelow` | +2.2% | 4 | 20 | -6.9% | 34 | 6 |
| rate | `kStepNear` | -0.8% | 3 | 7 | -1.8% | 11 | 2 |
| rate | `kStepAbove` | -0.2% | 0 | 0 | +0.1% | 1 | 2 |
| rate | `kNear` | -1.7% | 16 | 3 | +1.2% | 12 | 20 |
| rate | `kUsed` | -0.2% | 1 | 1 | -0.5% | 5 | 4 |
| rate | `kPeriod` | -2.4% | 13 | 3 | -0.2% | 6 | 8 |
| rate | `kMostBurst` | -0.3% | 1 | 3 | -0.7% | 2 | 1 |
| rate | `kLeastBurst` | +0.0% | 0 | 1 | -0.8% | 1 | 0 |
| rate | `kBurstStep` | +0.4% | 0 | 1 | -0.8% | 4 | 0 |
| rate | `kExtraOnTheWay` | +3.1% | 17 | 26 | -9.1% | 39 | 13 |
| link | `kRepeatedInput` | +0.9% | 15 | 7 | -9.5% | 10 | 10 |
| link | `kReportDelay` | +0.3% | 2 | 2 | +0.4% | 7 | 6 |
| link | `kReportsPerPing` | -0.0% | 0 | 1 | -0.7% | 2 | 0 |
| link | `kBurst` | -0.1% | 0 | 0 | -1.2% | 3 | 0 |
| trial | `kEnough` | -0.1% | 0 | 0 | -1.0% | 2 | 1 |
| trial | `kFaster` | +0.0% | 1 | 0 | -1.1% | 2 | 3 |
| trial | `kPackets` | -1.3% | 1 | 1 | +0.1% | 0 | 0 |
| trial | `kCarried` | +0.1% | 0 | 0 | -2.4% | 4 | 6 |
| trial | `kGiveUp` | -0.6% | 3 | 1 | +0.0% | 0 | 0 |
| paths | `kFirstWait` | +0.2% | 0 | 1 | -0.3% | 0 | 0 |
| paths | `kKeepEvery` | -0.4% | 1 | 0 | -1.8% | 3 | 0 |
| paths | `kSlowest` | +0.3% | 0 | 3 | -1.0% | 3 | 0 |

Some look better at half or double, because the mouse gets faster while the video gets less. `kStep`, `kExtraOnTheWay` and `kLongStandingFor` are such ones. `kStandingFor` seemed to be better at 80 ms, but then a far Wi-Fi carried 54% of what it could, and a sudden drop was noticed too late. `rate_test.cpp` checks both.

These made no difference that is larger than chance. Most of them are limits, or for something that these networks do not do: `kMost` (rate), `kEnoughForUsual` (rate), `kAfterFull` (rate), `kNewShare` (rate), `kLossMemory` (link), `kNoQueue` (link), `kShareMemory` (link), `kSmallestPiece` (link), `kClockPrecision` (link), `kFirstRoundTrip` (link), `kPatienceLasts` (link), `kForgetLost` (link), `kPacketsPerReport` (link), `kQuiet` (link), `kSilentTooLong` (link), `kAskAtLeast` (link), `kMayBeLost` (trial), `kOfWhatArrived` (trial), `kFirstWait` (trial), `kLongestWait` (trial), `kTryAgainEvery` (paths), `kSilence` (paths), `kMostPaths` (paths), `kMostAsked` (paths), `kFirstRepeat` (endpoint), `kGiveUp` (endpoint), `kMostAnswering` (endpoint), `kHardlyAny` (repair), `kTogether` (repair), `kTooFew` (repair).
