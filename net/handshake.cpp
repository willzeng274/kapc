#include <net/handshake.hpp>

#include <algorithm>
#include <string_view>

namespace net {
namespace {

constexpr std::string_view kProtocol = "Noise_XX_25519_ChaChaPoly_BLAKE2b";
constexpr std::size_t kSealedKeySize = kKeySize + kTagSize;

Hash keyedHash(const Hash& key, const ByteView text) {
  // HMAC, RFC 2104, with the block size of BLAKE2b.
  constexpr std::size_t kBlockSize = 128;
  constexpr std::byte kInner{0x36};
  constexpr std::byte kOuter{0x5C};
  std::array<std::byte, kBlockSize> inner{};
  std::ranges::copy(key, inner.begin());
  auto outer = inner;
  for (auto& byte : inner) {
    byte ^= kInner;
  }
  for (auto& byte : outer) {
    byte ^= kOuter;
  }
  return hash(outer, hash(inner, text));
}

// HKDF, RFC 5869, with two outputs.
std::pair<Hash, Hash> derive(const Hash& chain, const ByteView secret) {
  const auto base = keyedHash(chain, secret);
  const std::array one{std::byte{1}};
  const auto first = keyedHash(base, one);
  Bytes next{first.begin(), first.end()};
  next.push_back(std::byte{2});
  return {first, keyedHash(base, next)};
}

Key keyFrom(const Hash& hash) {
  Key key;
  std::copy_n(hash.begin(), key.size(), key.begin());
  return key;
}

Key keyFrom(const ByteView bytes) {
  Key key;
  std::copy_n(bytes.begin(), key.size(), key.begin());
  return key;
}

void append(Bytes& out, const ByteView bytes) {
  out.insert(out.end(), bytes.begin(), bytes.end());
}

} // namespace

Handshake::Handshake(const Role role, const KeyPair& own, const ByteView prologue,
                     const KeyPair& oneTime)
    : role_{role}, own_{own}, oneTime_{oneTime} {
  static_assert(kProtocol.size() <= kHashSize);
  std::ranges::copy(std::as_bytes(std::span{kProtocol}), transcript_.begin());
  chain_ = transcript_;
  mix(prologue);
}

void Handshake::mix(const ByteView bytes) {
  transcript_ = hash(transcript_, bytes);
}

void Handshake::mixSecret(const Key& secret, const Key& open) {
  const auto [chain, key] = derive(chain_, sharedSecret(secret, open));
  chain_ = chain;
  cipher_.emplace(keyFrom(key));
  number_ = 0;
}

void Handshake::seal(const ByteView text, Bytes& out) {
  const auto at = out.size();
  if (cipher_) {
    cipher_->seal(number_++, transcript_, text, out);
  } else {
    append(out, text);
  }
  mix(std::span{out}.subspan(at));
}

std::optional<Bytes> Handshake::open(const ByteView sealed) {
  auto text = cipher_ ? cipher_->open(number_++, transcript_, sealed)
                      : std::optional{Bytes{sealed.begin(), sealed.end()}};
  mix(sealed);
  return text;
}

Bytes Handshake::write(const ByteView payload) {
  Bytes out;
  switch (step_) {
  case 0:
    append(out, oneTime_.open);
    mix(oneTime_.open);
    break;
  case 1:
    append(out, oneTime_.open);
    mix(oneTime_.open);
    mixSecret(oneTime_.secret, otherOneTime_);
    seal(own_.open, out);
    mixSecret(own_.secret, otherOneTime_);
    break;
  case 2:
    seal(own_.open, out);
    mixSecret(own_.secret, otherOneTime_);
    break;
  }
  seal(payload, out);
  ++step_;
  return out;
}

std::optional<Bytes> Handshake::read(ByteView message) {
  const auto take = [&](const std::size_t size) {
    const auto part = message.first(size);
    message = message.subspan(size);
    return part;
  };
  const auto readOneTimeKey = [&] {
    otherOneTime_ = keyFrom(take(kKeySize));
    mix(otherOneTime_);
  };
  const auto readKey = [&] {
    const auto key = open(take(kSealedKeySize));
    if (key) {
      otherKey_ = keyFrom(ByteView{*key});
    }
    return key.has_value();
  };

  constexpr std::array kSmallest{kKeySize, kKeySize + kSealedKeySize, kSealedKeySize};
  if (isFinished() || message.size() < kSmallest[static_cast<std::size_t>(step_)]) {
    return std::nullopt;
  }
  switch (step_) {
  case 0:
    readOneTimeKey();
    break;
  case 1:
    readOneTimeKey();
    mixSecret(oneTime_.secret, otherOneTime_);
    if (!readKey()) {
      return std::nullopt;
    }
    mixSecret(oneTime_.secret, otherKey_);
    break;
  case 2:
    if (!readKey()) {
      return std::nullopt;
    }
    mixSecret(oneTime_.secret, otherKey_);
    break;
  }
  auto payload = open(message);
  if (payload) {
    ++step_;
  }
  return payload;
}

Handshake::Ciphers Handshake::ciphers() const {
  const auto [caller, answerer] = derive(chain_, {});
  const Cipher fromCaller{keyFrom(caller)};
  const Cipher fromAnswerer{keyFrom(answerer)};
  return role_ == Role::caller ? Ciphers{.send = fromCaller, .receive = fromAnswerer}
                               : Ciphers{.send = fromAnswerer, .receive = fromCaller};
}

} // namespace net
