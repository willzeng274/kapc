#include "formats.hpp"

#include <messages.capnp.h>

#include <capnp/message.h>
#include <capnp/serialize.h>
#include <kj/exception.h>
#include <kj/io.h>

#include <array>

namespace {

using namespace bench_capnp;

// Large enough that no sample needs a second segment, so writing never allocates.
constexpr std::size_t kScratchWords = 512;

class CapnProto final : public Format {
public:
  std::span<const std::byte> writeInput(const std::vector<samples::Event>& events) override {
    return write([&](capnp::MessageBuilder& message) {
      auto input = message.initRoot<Input>();
      input.setSession(samples::kSession);
      auto list = input.initEvents(static_cast<unsigned>(events.size()));
      for (unsigned at = 0; at < events.size(); ++at) {
        auto event = list[at];
        event.setTime(events[at].time);
        event.setKind(static_cast<Kind>(events[at].kind));
        event.setCode(events[at].code);
        event.setX(events[at].x);
        event.setY(events[at].y);
      }
    });
  }

  std::span<const std::byte> writeVideo(const std::vector<std::uint8_t>& data) override {
    return write([&](capnp::MessageBuilder& message) {
      auto video = message.initRoot<Video>();
      video.setSession(samples::kSession);
      video.setFrame(samples::kFrame);
      video.setIndex(samples::kIndex);
      video.setCount(samples::kCount);
      video.setKeyframe(true);
      video.setData(kj::arrayPtr(data.data(), data.size()));
    });
  }

  std::span<const std::byte> writeIntroduction(const std::vector<std::uint8_t>& device,
                                               const std::vector<std::uint8_t>& key) override {
    return write([&](capnp::MessageBuilder& message) {
      auto introduction = message.initRoot<Introduction>();
      introduction.setVersion(samples::kVersion);
      introduction.setDevice(kj::arrayPtr(device.data(), device.size()));
      introduction.setKey(kj::arrayPtr(key.data(), key.size()));
      introduction.setName(capnp::Text::Reader{samples::kName.data(), samples::kName.size()});
      introduction.setSystem(capnp::Text::Reader{samples::kSystem.data(), samples::kSystem.size()});
    });
  }

  std::optional<std::uint64_t> readInput(const std::span<const std::byte> message) override {
    return read<Input>(message, [](const Input::Reader input) {
      auto sum = input.getSession();
      for (const auto event : input.getEvents()) {
        sum += event.getTime() + static_cast<std::uint64_t>(event.getKind()) + event.getCode() +
               static_cast<std::uint64_t>(event.getX()) + static_cast<std::uint64_t>(event.getY());
      }
      return sum;
    });
  }

  std::optional<std::uint64_t> readVideo(const std::span<const std::byte> message) override {
    return read<Video>(message, [](const Video::Reader video) {
      return video.getSession() + video.getFrame() + video.getIndex() + video.getCount() +
             (video.getKeyframe() ? 1U : 0U) + ends(video.getData());
    });
  }

  std::optional<std::uint64_t> readIntroduction(const std::span<const std::byte> message) override {
    return read<Introduction>(message, [](const Introduction::Reader introduction) {
      return introduction.getVersion() + ends(introduction.getDevice()) +
             ends(introduction.getKey()) + ends(introduction.getName()) +
             ends(introduction.getSystem());
    });
  }

private:
  template <typename Fill> std::span<const std::byte> write(const Fill& fill) {
    // The builder needs zeroed memory, and zeroes what it used when it is done.
    capnp::MallocMessageBuilder message{kj::arrayPtr(scratch_.data(), scratch_.size())};
    fill(message);
    kj::ArrayOutputStream stream{
        kj::arrayPtr(reinterpret_cast<kj::byte*>(out_.data()), sizeof(out_))};
    capnp::writeMessage(stream, message);
    const auto written = stream.getArray();
    return {reinterpret_cast<const std::byte*>(written.begin()), written.size()};
  }

  template <typename Message, typename Use>
  static std::optional<std::uint64_t> read(const std::span<const std::byte> message,
                                           const Use& use) {
    std::optional<std::uint64_t> result;
    // Checks happen as each field is read, and a bad message throws.
    try {
      capnp::FlatArrayMessageReader reader{
          kj::arrayPtr(reinterpret_cast<const capnp::word*>(message.data()),
                       message.size() / sizeof(capnp::word))};
      result = use(reader.getRoot<Message>());
    } catch (const kj::Exception&) {
      return std::nullopt;
    }
    return result;
  }

  std::array<capnp::word, kScratchWords> scratch_{};
  std::array<capnp::word, kScratchWords> out_{};
};

} // namespace

std::unique_ptr<Format> makeCapnProto() {
  return std::make_unique<CapnProto>();
}
