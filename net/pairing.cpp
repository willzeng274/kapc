#include <net/pairing.hpp>

#include <kapb/bytes.hpp>

namespace net {

Nonce makeNonce() {
  Nonce nonce;
  fillRandom(nonce);
  return nonce;
}

Hash promiseOf(const Nonce& callers) {
  return hash(callers);
}

std::string pairingCode(const Hash& transcript, const Nonce& callers, const Nonce& answerers) {
  constexpr std::uint64_t kCodes = 1'000'000; // Six digits.
  Bytes nonces{callers.begin(), callers.end()};
  nonces.insert(nonces.end(), answerers.begin(), answerers.end());
  const auto mixed = hash(transcript, nonces);
  // Adding a one in front keeps the zeros.
  return std::to_string(kCodes + kapb::load<std::uint64_t>(mixed.data()) % kCodes).substr(1);
}

} // namespace net
