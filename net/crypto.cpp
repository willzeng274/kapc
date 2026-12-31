#include <net/crypto.hpp>

#include <kapb/bytes.hpp>

#include <monocypher-ed25519.h>
#include <monocypher.h>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <type_traits>

#ifdef _WIN32
#include <windows.h>

#include <bcrypt.h>
#else
#include <unistd.h>
#ifdef __APPLE__
#include <sys/random.h>
#endif
#endif

namespace net {
namespace {

// Monocypher takes uint8_t pointers.
template <typename Range> auto* raw(Range&& bytes) {
  using Byte = std::remove_reference_t<decltype(*std::data(bytes))>;
  using Raw = std::conditional_t<std::is_const_v<Byte>, const std::uint8_t, std::uint8_t>;
  return reinterpret_cast<Raw*>(std::data(bytes));
}

crypto_aead_ctx start(const Key& key, const std::uint64_t number) {
  // Noise puts the number in the last 8 of the 12 bytes.
  constexpr std::size_t kNonceSize = 12;
  std::array<std::byte, kNonceSize> nonce{};
  kapb::store(nonce.data() + (kNonceSize - sizeof(number)), number);
  crypto_aead_ctx context;
  crypto_aead_init_ietf(&context, raw(key), raw(nonce));
  return context;
}

} // namespace

void fillRandom(std::span<std::byte> bytes) {
  if (bytes.empty()) {
    return; // Windows calls this a mistake.
  }
#ifdef _WIN32
  const auto failed = BCryptGenRandom(nullptr, raw(bytes), static_cast<ULONG>(bytes.size()),
                                      BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0;
#else
  constexpr std::size_t kMostAtOnce = 256; // getentropy refuses more
  bool failed = false;
  while (!bytes.empty() && !failed) {
    const auto part = bytes.first(std::min(bytes.size(), kMostAtOnce));
    failed = getentropy(part.data(), part.size()) != 0;
    bytes = bytes.subspan(part.size());
  }
#endif
  if (failed) {
    std::abort(); // Nothing after this could be secure.
  }
}

KeyPair keyPairFrom(const Key& secret) {
  KeyPair pair{.secret = secret, .open = {}};
  crypto_x25519_public_key(raw(pair.open), raw(pair.secret));
  return pair;
}

KeyPair makeKeyPair() {
  Key secret;
  fillRandom(secret);
  return keyPairFrom(secret);
}

Key sharedSecret(const Key& secret, const Key& open) {
  Key shared;
  crypto_x25519(raw(shared), raw(secret), raw(open));
  return shared;
}

Hash hash(const ByteView first, const ByteView second) {
  Hash result;
  crypto_blake2b_ctx context;
  crypto_blake2b_init(&context, result.size());
  crypto_blake2b_update(&context, raw(first), first.size());
  crypto_blake2b_update(&context, raw(second), second.size());
  crypto_blake2b_final(&context, raw(result));
  return result;
}

struct Hasher::State {
  crypto_blake2b_ctx context;
};
Hasher::Hasher() : state_{std::make_unique<State>()} {
  crypto_blake2b_init(&state_->context, kHashSize);
}
Hasher::~Hasher() = default;
void Hasher::add(const ByteView part) {
  crypto_blake2b_update(&state_->context, raw(part), part.size());
}
Hash Hasher::finish() {
  Hash result;
  crypto_blake2b_final(&state_->context, raw(result));
  return result;
}

bool isSignedBy(const Key& signer, const ByteView text, const ByteView signature) {
  constexpr std::size_t kSignatureSize = 64; // Of Ed25519.
  return signature.size() == kSignatureSize &&
         crypto_ed25519_check(raw(signature), raw(signer), raw(text), text.size()) == 0;
}

void Cipher::seal(const std::uint64_t number, const ByteView header, const ByteView text,
                  Bytes& out) const {
  const auto at = out.size();
  out.resize(at + text.size() + kTagSize);
  const auto sealed = std::span{out}.subspan(at);
  auto context = start(key_, number);
  crypto_aead_write(&context, raw(sealed), raw(sealed.last(kTagSize)), raw(header), header.size(),
                    raw(text), text.size());
}

std::optional<Bytes> Cipher::open(const std::uint64_t number, const ByteView header,
                                  const ByteView sealed) const {
  if (sealed.size() < kTagSize) {
    return std::nullopt;
  }
  Bytes text(sealed.size() - kTagSize);
  auto context = start(key_, number);
  const auto failed = crypto_aead_read(&context, raw(text), raw(sealed.last(kTagSize)), raw(header),
                                       header.size(), raw(sealed), text.size()) != 0;
  return failed ? std::nullopt : std::optional{std::move(text)};
}

} // namespace net
