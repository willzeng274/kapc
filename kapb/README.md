# kapb

The format of every message kapc sends. A schema says what is in each message, and `kapbc` turns it into a C++ header.

```
schema hello = 7

enum System : u8 {
  macos = 1
  windows = 2
}

struct Screen {
  width: u16
  height: u16
}

message Hello = 2 {
  system: System
  key: u8[32]
  name: string<255>
  screens: list<Screen, 16>
  added battery: u8
}
```

```cpp
std::vector<std::byte> out;
if (kapb::encode(hello::Hello{.system = hello::System::macos, .name = "laptop", .battery = 80}, out)) {
  send(out);
}

if (const auto message = kapb::decode<hello::Hello>(received)) {
  use(message->name);
}
```

In CMake, `kapb_schema_library(hello_schema hello.kapb)` makes a library to link to, and the header is `<hello.hpp>`.

## Rules

- Every string, bytes and list has a limit. Encoding refuses to go over it, and decoding refuses a message that does.
- `decode` checks the whole message first. What it returns obeys the schema, whoever sent it.
- Strings, bytes and lists are not copied. They point into the received message, so keep it for as long as you use them.
- `Hello::kLargestSize` is known when compiling, so a message that has to fit in one packet can be checked with `static_assert`.
- There is only one way to write a message, so equal messages have equal bytes.

## Types

| Schema | C++ |
| --- | --- |
| `u8` `u16` `u32` `u64` `i16` `i32` `i64` `bool` | the same |
| `u8[32]` | `std::array<std::uint8_t, 32>` |
| `string<255>` | `std::string_view`, always valid UTF-8 |
| `bytes<1200>` | `std::span<const std::byte>` |
| `list<Screen, 16>` | `kapb::List<Screen>`, of a struct |
| a field marked `added` | `std::optional` of its type |

## Changing a schema

Two computers can have different versions. A new field goes at the end of its message and is marked `added`. An older computer skips it. When an older computer sends the message, the field is empty.

New messages and new enum values are fine too. An older computer refuses a message with an enum value it does not know, so only send one to a computer that has it. Everything else breaks older computers, and this finds it:

```sh
kapbc compare released.kapb hello.kapb
```

## Compared with FlatBuffers and Cap'n Proto

Both ideas in this format come from them. Fields at fixed positions, with new ones only at the end, are from [Cap'n Proto](https://capnproto.org/encoding.html). Checking a message once and then reading it in place is from [FlatBuffers](https://flatbuffers.dev/internals/).

It is its own format because our messages are small and simple. It has no padding, tables or pointers, and limits, required fields, enum values and text are part of the check. With the others that is code to write by hand for each message. The price is that it is ours to maintain, it only makes C++, and messages cannot contain other messages.

[results.md](bench/results.md) has the numbers. kapb is the smallest for every message, and the fastest for video packets and single input events. FlatBuffers is faster for large batches of input, and for reading text, which it does not check. To run it again:

```sh
cmake --preset benchmark
cmake --build --preset benchmark --target kapb_bench
build/benchmark/kapb/bench/kapb_bench
```
