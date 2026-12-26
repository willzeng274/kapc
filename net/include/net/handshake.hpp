#pragma once

#include <net/crypto.hpp>

#include <cstdint>
#include <optional>
#include <utility>

namespace net {

// How two computers agree on keys. This is Noise_XX_25519_ChaChaPoly_BLAKE2b
// from https://noiseprotocol.org/noise.html, three messages long:
//
//   caller    ->  answerer   a one-time key
//   caller   <-   answerer   a one-time key, and who the answerer is
//   caller    ->  answerer   who the caller is
//
// Afterwards each knows the other owns the public key it gave, but not whether
// that key is one it trusts.
class Handshake {
public:
  enum class Role { caller, answerer };

  // Both have to use the same prologue, so that different versions or purposes
  // cannot be mixed up. Give a one-time key only to test.
  Handshake(Role role, const KeyPair& own, ByteView prologue,
            const KeyPair& oneTime = makeKeyPair());

  // The next message, when it is our turn. Only the first payload can be read
  // by others.
  [[nodiscard]] Bytes write(ByteView payload = {});
  // The payload of the next message, when it is the other's turn. Nothing if
  // the message is wrong, and then the handshake has failed.
  [[nodiscard]] std::optional<Bytes> read(ByteView message);

  [[nodiscard]] bool isFinished() const { return step_ == kSteps; }
  [[nodiscard]] bool isOurTurn() const {
    return !isFinished() && (step_ % 2 == 0) == (role_ == Role::caller);
  }

  // Once finished.
  struct Ciphers {
    Cipher send;
    Cipher receive;
  };
  [[nodiscard]] Ciphers ciphers() const;
  // The other's lasting public key.
  [[nodiscard]] const Key& other() const { return otherKey_; }
  // The same on both sides only if nobody is in between.
  [[nodiscard]] const Hash& transcript() const { return transcript_; }

private:
  static constexpr int kSteps = 3;

  void mix(ByteView bytes);
  void mixSecret(const Key& secret, const Key& open);
  void seal(ByteView text, Bytes& out);
  [[nodiscard]] std::optional<Bytes> open(ByteView sealed);

  Role role_;
  KeyPair own_;
  KeyPair oneTime_;
  Key otherKey_{};
  Key otherOneTime_{};

  Hash transcript_{};
  Hash chain_{};
  std::optional<Cipher> cipher_;
  std::uint64_t number_{};
  int step_{};
};

} // namespace net
