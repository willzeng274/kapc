#pragma once

#include <net/crypto.hpp>

#include <cstdint>
#include <optional>
#include <string>

namespace net {

// How two people make sure that their computers talk to each other, and not both
// to someone in between: both computers show the same six digits.
//
// The digits come from the handshake and a random number from each side. The
// caller promises its number before it sees the other one, so nobody can try
// numbers until the digits match. An attacker has one chance in a million. This
// is numeric comparison from the Bluetooth specification, volume 3, part H, 2.3.5.6.
inline constexpr std::size_t kNonceSize = 16;
using Nonce = std::array<std::byte, kNonceSize>;

[[nodiscard]] Nonce makeNonce();
[[nodiscard]] Hash promiseOf(const Nonce& callers);
[[nodiscard]] std::string pairingCode(const Hash& transcript, const Nonce& callers,
                                      const Nonce& answerers);

} // namespace net
