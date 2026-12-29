#include <session/sound_share.hpp>

#include "send.hpp"

#include <deque>
#include <mutex>
#include <utility>

namespace session {
namespace {

// While the network is busy sound gets old. More than this is not worth sending.
constexpr std::size_t kMostWaiting = 10;

} // namespace

struct SoundShare::Outgoing {
  sound::Encoder encoder; // Only used by the thread of the device.
  std::mutex mutex;
  std::deque<sound::Packet> packets;
  sound::Device device; // Last, because it uses the others.

  template <typename Open> Outgoing(const Open& open, const std::function<void()>& wake) {
    device = open([this, wake](const std::span<const float> samples) {
      encoder.give(samples);
      while (auto packet = encoder.take()) {
        const std::scoped_lock lock{mutex};
        packets.push_back(std::move(*packet));
        if (packets.size() > kMostWaiting) {
          packets.pop_front();
        }
      }
      wake();
    });
  }

  void send(const Source source, net::Link& link) {
    const std::scoped_lock lock{mutex};
    for (const auto& packet : std::exchange(packets, {})) {
      net::Bytes data;
      const Sound sound{.source = source,
                        .number = packet.number,
                        .sound = packet.sound,
                        .before = packet.before};
      if (kapb::encode(sound, data)) {
        link.sendDatagram(std::move(data));
      }
    }
  }
};

struct SoundShare::Incoming {
  sound::Player player;
  sound::Device device; // Last, because it uses the other.

  template <typename Open> explicit Incoming(const Open& open) {
    device = open([this](const std::span<float> samples) { player.play(samples); });
  }
};

SoundShare::Devices SoundShare::realDevices() {
  return {.system = sound::recordSystem,
          .microphone = sound::recordMicrophone,
          .speaker = sound::play,
          .voice = sound::playAsMicrophone};
}

SoundShare::SoundShare(std::function<void()> wake, Devices devices)
    : wake_{std::move(wake)}, devices_{std::move(devices)} {}
SoundShare::~SoundShare() = default;

void SoundShare::listen(const bool on, net::Link& link) {
  listens_ = on;
  if (!on) {
    fromSystem_.reset();
  }
  send(WantSound{.on = on}, net::Stream::control, link);
}

void SoundShare::stopForThem() {
  isWanted_ = false;
  applySystem();
  fromMicrophone_.reset();
}

void SoundShare::pauseForThem(const bool on) {
  isPaused_ = on;
  applySystem();
  if (on) {
    fromMicrophone_.reset();
  }
}

void SoundShare::allowSystem(const bool on) {
  allowsSystem_ = on;
  applySystem();
}

void SoundShare::setInCall(const bool on) {
  isInCall_ = on;
  applySystem();
}

void SoundShare::applySystem() {
  const bool wouldEcho = isInCall_ && sound::kSystemHasOurs;
  if (const bool on = isWanted_ && allowsSystem_ && !isPaused_ && !wouldEcho;
      on != (system_ != nullptr)) {
    system_ = on ? std::make_unique<Outgoing>(devices_.system, wake_) : nullptr;
  }
}

void SoundShare::speak(const bool on) {
  microphone_ = on ? std::make_unique<Outgoing>(devices_.microphone, wake_) : nullptr;
}

bool SoundShare::on(const net::ByteView message) {
  const auto want = kapb::decode<WantSound>(message);
  if (!want) {
    return false;
  }
  isWanted_ = want->on;
  applySystem();
  return true;
}

void SoundShare::onDatagram(const net::ByteView data, const bool mayUseUs) {
  const auto message = kapb::decode<Sound>(data);
  if (!message || message->source == Source::call ||
      !(message->source == Source::system ? listens_ : mayUseUs && !isPaused_)) {
    return;
  }
  auto& incoming = message->source == Source::system ? fromSystem_ : fromMicrophone_;
  if (!incoming) {
    incoming = std::make_unique<Incoming>(message->source == Source::system ? devices_.speaker
                                                                            : devices_.voice);
  }
  incoming->player.give({.number = message->number,
                         .sound = {message->sound.begin(), message->sound.end()},
                         .before = {message->before.begin(), message->before.end()}});
}

void SoundShare::update(net::Link& link) {
  if (system_) {
    system_->send(Source::system, link);
  }
  if (microphone_) {
    microphone_->send(Source::microphone, link);
  }
}

} // namespace session
