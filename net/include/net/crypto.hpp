#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace net {

using Bytes = std::vector<std::byte>;
using ByteView = std::span<const std::byte>;

// X25519 keys and shared secrets, and ChaCha20-Poly1305 keys.
inline constexpr std::size_t kKeySize = 32;
using Key = std::array<std::byte, kKeySize>;

// What ChaCha20-Poly1305 adds to a message, so a changed one is noticed.
inline constexpr std::size_t kTagSize = 16;

// BLAKE2b.
inline constexpr std::size_t kHashSize = 64;
using Hash = std::array<std::byte, kHashSize>;

struct KeyPair {
  Key secret{};
  Key open{}; // The public key.
};

void fillRandom(std::span<std::byte> bytes);
[[nodiscard]] KeyPair makeKeyPair();
[[nodiscard]] KeyPair keyPairFrom(const Key& secret);
[[nodiscard]] Key sharedSecret(const Key& secret, const Key& open);

[[nodiscard]] Hash hash(ByteView first, ByteView second = {});
// The same for what comes in parts.
class Hasher {
public:
  Hasher();
  ~Hasher();
  void add(ByteView part);
  // Only once.
  [[nodiscard]] Hash finish();

private:
  struct State;
  std::unique_ptr<State> state_;
};

// Ed25519, which most programs that sign files use.
[[nodiscard]] bool isSignedBy(const Key& signer, ByteView text, ByteView signature);

// Encrypts and checks messages in one direction. A number may only be used once
// with the same key.
class Cipher {
public:
  explicit Cipher(const Key& key) : key_{key} {}

  // Adds the encrypted text and its tag to out. The header is not encrypted, but
  // changing it is noticed too.
  void seal(std::uint64_t number, ByteView header, ByteView text, Bytes& out) const;
  [[nodiscard]] std::optional<Bytes> open(std::uint64_t number, ByteView header,
                                          ByteView sealed) const;

private:
  Key key_;
};

} // namespace net
