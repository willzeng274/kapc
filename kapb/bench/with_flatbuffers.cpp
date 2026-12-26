#include "formats.hpp"

#include <messages_generated.h>

namespace {

using namespace bench_flatbuffers;

class FlatBuffers final : public Format {
public:
  std::span<const std::byte> writeInput(const std::vector<samples::Event>& events) override {
    builder_.Clear();
    Event* items{};
    const auto list = builder_.CreateUninitializedVectorOfStructs(events.size(), &items);
    for (std::size_t at = 0; at < events.size(); ++at) {
      const auto& event = events[at];
      items[at] = Event{event.time, static_cast<Kind>(event.kind), event.code, event.x, event.y};
    }
    return finish(CreateInput(builder_, samples::kSession, list));
  }

  std::span<const std::byte> writeVideo(const std::vector<std::uint8_t>& data) override {
    builder_.Clear();
    const auto bytes = builder_.CreateVector(data);
    return finish(CreateVideo(builder_, samples::kSession, samples::kFrame, samples::kIndex,
                              samples::kCount, true, bytes));
  }

  std::span<const std::byte> writeIntroduction(const std::vector<std::uint8_t>& device,
                                               const std::vector<std::uint8_t>& key) override {
    builder_.Clear();
    const auto deviceBytes = builder_.CreateVector(device);
    const auto keyBytes = builder_.CreateVector(key);
    const auto name = builder_.CreateString(samples::kName);
    const auto system = builder_.CreateString(samples::kSystem);
    return finish(
        CreateIntroduction(builder_, samples::kVersion, deviceBytes, keyBytes, name, system));
  }

  std::optional<std::uint64_t> readInput(const std::span<const std::byte> message) override {
    const auto* input = check<Input>(message);
    if (input == nullptr || input->events() == nullptr) {
      return std::nullopt;
    }
    auto sum = input->session();
    for (const auto* event : *input->events()) {
      sum += event->time() + static_cast<std::uint64_t>(event->kind()) + event->code() +
             static_cast<std::uint64_t>(event->x()) + static_cast<std::uint64_t>(event->y());
    }
    return sum;
  }

  std::optional<std::uint64_t> readVideo(const std::span<const std::byte> message) override {
    const auto* video = check<Video>(message);
    if (video == nullptr || video->data() == nullptr) {
      return std::nullopt;
    }
    return video->session() + video->frame() + video->index() + video->count() +
           (video->keyframe() ? 1U : 0U) + sumOfEnds(*video->data());
  }

  std::optional<std::uint64_t> readIntroduction(const std::span<const std::byte> message) override {
    const auto* introduction = check<Introduction>(message);
    if (introduction == nullptr || introduction->device() == nullptr ||
        introduction->key() == nullptr || introduction->name() == nullptr ||
        introduction->system() == nullptr) {
      return std::nullopt;
    }
    return introduction->version() + sumOfEnds(*introduction->device()) +
           sumOfEnds(*introduction->key()) + ends(introduction->name()->string_view()) +
           ends(introduction->system()->string_view());
  }

private:
  template <typename Root> std::span<const std::byte> finish(const Root root) {
    builder_.Finish(root);
    return {reinterpret_cast<const std::byte*>(builder_.GetBufferPointer()), builder_.GetSize()};
  }

  template <typename Message> const Message* check(const std::span<const std::byte> message) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(message.data());
    flatbuffers::Verifier verifier{bytes, message.size()};
    return verifier.VerifyBuffer<Message>(nullptr) ? flatbuffers::GetRoot<Message>(bytes) : nullptr;
  }

  static std::uint64_t sumOfEnds(const flatbuffers::Vector<std::uint8_t>& bytes) {
    return ends(std::span{bytes.data(), bytes.size()});
  }

  flatbuffers::FlatBufferBuilder builder_;
};

} // namespace

std::unique_ptr<Format> makeFlatBuffers() {
  return std::make_unique<FlatBuffers>();
}
