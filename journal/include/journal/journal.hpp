#pragma once

#include <chrono>
#include <concepts>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>

// A file with one line for each thing that happened, and numbers about it. Never what someone
// wrote, copied, saw or ran, so that it can be given to others.
namespace journal {

struct Field {
  Field(std::string_view called, std::string_view text) : name{called}, value{text} {}
  Field(std::string_view called, const char* text) : name{called}, value{text} {}
  Field(std::string_view called, bool is) : name{called}, value{is ? "yes" : "no"} {}
  Field(std::string_view called, std::integral auto number)
      : name{called}, value{std::to_string(number)} {}
  // In milliseconds, as everywhere here.
  template <typename Rep, typename Period>
  Field(std::string_view called, std::chrono::duration<Rep, Period> time)
      : Field{called, std::chrono::round<std::chrono::milliseconds>(time).count()} {}

  std::string_view name;
  std::string value;
};

// Until then, and if the file cannot be written, nothing is kept. Two files of this size are,
// which is enough for some days.
void open(const std::filesystem::path& file, std::size_t largest = 20'000'000);
// Once everything is in the file.
void close();

// From any thread. Another one writes it, so that nobody waits for the disk.
void write(std::string_view what, std::initializer_list<Field> fields = {});

// Also what only helps to find out why something was slow, about once a second.
void setDetailed(bool on);
[[nodiscard]] bool isDetailed();

// In UTC, as in ISO 8601.
[[nodiscard]] std::string toText(std::chrono::system_clock::time_point time);

} // namespace journal
