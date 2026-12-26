#include "formats.hpp"

#include <messages.hpp>

#include <algorithm>

namespace {

using namespace bench_kapb;

class Kapb final : public Format {
public:
  std::span<const std::byte> writeInput(const std::vector<samples::Event>& events) override {
    events_.clear();
    for (const auto& event : events) {
      events_.push_back({.time = event.time,
                         .kind = static_cast<Kind>(event.kind),
                         .code = event.code,
                         .x = event.x,
                         .y = event.y});
    }
    return write(Input{.session = samples::kSession, .events = events_});
  }

  std::span<const std::byte> writeVideo(const std::vector<std::uint8_t>& data) override {
    return write(Video{.session = samples::kSession,
                       .frame = samples::kFrame,
                       .index = samples::kIndex,
                       .count = samples::kCount,
                       .keyframe = true,
                       .data = std::as_bytes(std::span{data})});
  }

  std::span<const std::byte> writeIntroduction(const std::vector<std::uint8_t>& device,
                                               const std::vector<std::uint8_t>& key) override {
    Introduction message{
        .version = samples::kVersion, .name = samples::kName, .system = samples::kSystem};
    std::ranges::copy(device, message.device.begin());
    std::ranges::copy(key, message.key.begin());
    return write(message);
  }

  std::optional<std::uint64_t> readInput(const std::span<const std::byte> message) override {
    const auto input = kapb::decode<Input>(message);
    if (!input) {
      return std::nullopt;
    }
    auto sum = input->session;
    for (const auto event : input->events) {
      sum += event.time + static_cast<std::uint64_t>(event.kind) + event.code +
             static_cast<std::uint64_t>(event.x) + static_cast<std::uint64_t>(event.y);
    }
    return sum;
  }

  std::optional<std::uint64_t> readVideo(const std::span<const std::byte> message) override {
    const auto video = kapb::decode<Video>(message);
    if (!video) {
      return std::nullopt;
    }
    return video->session + video->frame + video->index + video->count +
           (video->keyframe ? 1U : 0U) + ends(video->data);
  }

  std::optional<std::uint64_t> readIntroduction(const std::span<const std::byte> message) override {
    const auto introduction = kapb::decode<Introduction>(message);
    if (!introduction) {
      return std::nullopt;
    }
    return introduction->version + ends(introduction->device) + ends(introduction->key) +
           ends(introduction->name) + ends(introduction->system);
  }

private:
  template <typename Message> std::span<const std::byte> write(const Message& message) {
    return kapb::encode(message, out_) ? std::span<const std::byte>{out_}
                                       : std::span<const std::byte>{};
  }

  std::vector<Event> events_;
  std::vector<std::byte> out_;
};

} // namespace

std::unique_ptr<Format> makeKapb() {
  return std::make_unique<Kapb>();
}
