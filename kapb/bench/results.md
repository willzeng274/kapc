# Benchmark results

26 December 2026, Apple M3 Max, macOS 26.4, Apple clang 21, release build. The middle of 31 samples. A second and third run were within 10%.

Reading includes checking a message that is not trusted. kapb also checks limits, enum values and UTF-8, which the other two leave to the application.

| Message | Format | Bytes | Write (ns) | Check and read (ns) |
| --- | --- | ---: | ---: | ---: |
| Input, events: 1 | kapb | 37 | 10.5 | 4.3 |
| Input, events: 1 | FlatBuffers | 64 | 20.9 | 8.2 |
| Input, events: 1 | Cap'n Proto | 64 | 41.8 | 32.2 |
| Input, events: 16 | kapb | 322 | 34.2 | 17.4 |
| Input, events: 16 | FlatBuffers | 424 | 34.6 | 14.3 |
| Input, events: 16 | Cap'n Proto | 424 | 71.5 | 62.1 |
| Input, events: 64 | kapb | 1234 | 118.8 | 58.8 |
| Input, events: 64 | FlatBuffers | 1576 | 85.0 | 32.3 |
| Input, events: 64 | Cap'n Proto | 1576 | 173.4 | 161.1 |
| Video, bytes: 1000 | kapb | 1031 | 26.8 | 3.6 |
| Video, bytes: 1000 | FlatBuffers | 1064 | 43.8 | 10.1 |
| Video, bytes: 1000 | Cap'n Proto | 1048 | 64.7 | 25.7 |
| Introduction | kapb | 92 | 32.5 | 23.5 |
| Introduction | FlatBuffers | 140 | 54.6 | 14.2 |
| Introduction | Cap'n Proto | 144 | 45.2 | 38.0 |
