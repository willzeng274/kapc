#include "formats.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// Long enough per sample that reading the clock does not matter, and enough
// samples for a steady median. The whole run takes about half a minute.
constexpr auto kSampleTime = std::chrono::milliseconds{20};
constexpr std::size_t kSamples = 31;

// Printed at the end, so the compiler cannot skip the work.
std::uint64_t total = 0;

double nanosecondsPer(const std::function<std::uint64_t()>& work) {
  const auto run = [&](const std::size_t rounds) {
    const auto start = Clock::now();
    for (std::size_t round = 0; round < rounds; ++round) {
      total += work();
    }
    return Clock::now() - start;
  };
  std::size_t rounds = 1;
  while (run(rounds) < kSampleTime) {
    rounds *= 2;
  }
  std::vector<double> samples;
  for (std::size_t sample = 0; sample < kSamples; ++sample) {
    const std::chrono::duration<double, std::nano> time = run(rounds);
    samples.push_back(time.count() / static_cast<double>(rounds));
  }
  std::ranges::nth_element(samples, samples.begin() + kSamples / 2);
  return samples[kSamples / 2];
}

struct Case {
  std::string name;
  std::function<std::span<const std::byte>(Format&)> write;
  std::function<std::optional<std::uint64_t>(Format&, std::span<const std::byte>)> read;
};

} // namespace

int main() {
  const auto device = samples::bytes(16);
  const auto key = samples::bytes(32);
  const auto video = samples::bytes(1000);

  std::vector<Case> cases;
  std::vector<std::vector<samples::Event>> batches;
  for (const std::size_t count : {std::size_t{1}, std::size_t{16}, std::size_t{64}}) {
    batches.push_back(samples::events(count));
  }
  for (const auto& batch : batches) {
    cases.push_back({"Input, events: " + std::to_string(batch.size()),
                     [&batch](Format& format) { return format.writeInput(batch); },
                     [](Format& format, const auto message) { return format.readInput(message); }});
  }
  cases.push_back({"Video, bytes: 1000", [&](Format& format) { return format.writeVideo(video); },
                   [](Format& format, const auto message) { return format.readVideo(message); }});
  cases.push_back(
      {"Introduction", [&](Format& format) { return format.writeIntroduction(device, key); },
       [](Format& format, const auto message) { return format.readIntroduction(message); }});

  struct Entry {
    const char* name;
    std::unique_ptr<Format> format;
  };
  std::vector<Entry> formats;
  formats.push_back({"kapb", makeKapb()});
  formats.push_back({"FlatBuffers", makeFlatBuffers()});
  formats.push_back({"Cap'n Proto", makeCapnProto()});

  std::printf("| Message | Format | Bytes | Write (ns) | Check and read (ns) |\n");
  std::printf("| --- | --- | ---: | ---: | ---: |\n");
  for (const auto& test : cases) {
    std::uint64_t expected = 0;
    for (const auto& [name, format] : formats) {
      const auto written = test.write(*format);
      // Aligned like a buffer from the network would be in the best case, which
      // Cap'n Proto needs and the others do not.
      std::vector<std::uint64_t> storage(written.size() / sizeof(std::uint64_t) + 1);
      std::memcpy(storage.data(), written.data(), written.size());
      const auto message = std::as_bytes(std::span{storage}).first(written.size());

      const auto sum = test.read(*format, message);
      if (!sum || (expected != 0 && *sum != expected)) {
        std::fprintf(stderr, "%s read %s differently\n", name, test.name.c_str());
        return EXIT_FAILURE;
      }
      expected = *sum;

      const auto write = nanosecondsPer([&] { return test.write(*format).size(); });
      const auto read = nanosecondsPer([&] { return *test.read(*format, message); });
      std::printf("| %s | %s | %zu | %.1f | %.1f |\n", test.name.c_str(), name, message.size(),
                  write, read);
      std::fflush(stdout);
    }
  }
  std::fprintf(stderr, "%llu\n", static_cast<unsigned long long>(total));
  return EXIT_SUCCESS;
}
