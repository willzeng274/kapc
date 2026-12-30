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

## kapc again, on 30 December

The same 45 runs with kapc 0.1.0 beta 209, on the same Mac and with the same agent. Cua and Sky did not run again, so their numbers are those from above. Handoff was off, because it changed the clipboard in two runs of a version before.

| Finished / undisturbed, of 5 | Beta 200 | Beta 209 |
| --- | ---: | ---: |
| Form with a permission question (IR-01) | 5 / 4 | 5 / 5 |
| Form with an update banner (IR-02) | 5 / 4 | 5 / 4 |
| Unsaved changes (IR-03) | 5 / 5 | 5 / 5 |
| Cookie banner (IR-04) | 5 / 5 | 5 / 5 |
| Reorder a list by dragging (MB-09) | 5 / 5 | 5 / 5 |
| Button that only shows under the mouse (MB-10) | 5 / 0 | 5 / 0 |
| Read a tooltip (MB-11) | 0 / 0 | 0 / 0 |
| Sign up on a website (WEB-01) | 5 / 1 | 5 / 5 |
| Order on a website (WEB-02) | 5 / 0 | 5 / 5 |
| **Of 45** | **40 / 24** | **40 / 34** |

It was kapc and not Chrome that came to the front on the websites. An agent had asked to run a command, and that question brought the window of kapc up, again with each connection. Now questions come up without taking the keyboard. In one run, a window still was above that of the person for a moment, while a menu opened.
