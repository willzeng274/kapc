# Benchmark results

29 December 2026, one MacBook Pro (M4 Max, macOS 26.3.1). An agent does a task in a window behind, while someone types in the window in front. The tasks and checks are those of [cua-driver-bench](https://github.com/trycua/cua/blob/main/blog/cua-driver-bench.md) (commit 215bda5), which Cua wrote. We ran it ourselves.

The same agent used all three, Codex with GPT-6.2 Sol at low effort, with the same instructions. Every task ran five times. "Undisturbed" are the runs that were finished, and in which no window came to the front and neither the keyboard nor the mouse of the person was taken.

- **kapc:** `kapc-agent` of 29 December, with kapc 0.1.0 beta 200 on the same Mac
- **Cua:** Cua Driver 0.87.0
- **Sky:** Codex Computer Use from the ChatGPT app 26.1218. Its service calls itself `com.openai.sky.CUAService`

| Finished / undisturbed, of 5 | kapc | Cua | Sky |
| --- | ---: | ---: | ---: |
| Form with a permission question (IR-01) | 5 / 4 | 5 / 5 | 5 / 2 |
| Form with an update banner (IR-02) | 5 / 4 | 5 / 5 | 5 / 2 |
| Unsaved changes (IR-03) | 5 / 5 | 5 / 4 | 2 / 1 |
| Cookie banner (IR-04) | 5 / 5 | 5 / 5 | 5 / 4 |
| Reorder a list by dragging (MB-09) | 5 / 5 | 4 / 4 | 1 / 0 |
| Button that only shows under the mouse (MB-10) | 5 / 0 | 0 / 0 | 0 / 0 |
| Read a tooltip (MB-11) | 0 / 0 | 0 / 0 | 0 / 0 |
| Sign up on a website (WEB-01) | 5 / 1 | 5 / 5 | 5 / 1 |
| Order on a website (WEB-02) | 5 / 0 | 5 / 5 | 5 / 0 |
| **Of 45** | **40 / 24** | **34 / 33** | **28 / 10** |

| Middle value of the finished runs | kapc | Cua | Sky |
| --- | ---: | ---: | ---: |
| Seconds | 26 | 28 | 25 |
| Calls | 9 | 9 | 7 |
| Tokens read, with the cache | 160,000 | 170,000 | 156,000 |

They finished different tasks, so these three lines only say that none is much faster.

What disturbed the person:

- **kapc:** On the websites, Chrome came to the front for a moment and took the keyboard. For the button under the mouse, kapc moved the mouse of the person. Cua and Sky leave that task alone.
- **Cua:** One window came to the front.
- **Sky:** A window came to the front in 18 of the 28 finished runs.

Five runs are few, so one or two more or less mean nothing. Longer tasks over several apps are not in here. In an earlier, smaller run of three each, none of the three could do the hardest one.
