#include <net/handshake.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <string_view>
#include <utility>

using net::Bytes;
using net::Handshake;
using net::Key;
using net::KeyPair;
using Role = Handshake::Role;

namespace {

Bytes fromHex(const std::string_view text) {
  const auto digit = [](const char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  Bytes bytes;
  for (std::size_t at = 0; at < text.size(); at += 2) {
    bytes.push_back(static_cast<std::byte>(digit(text[at]) * 16 + digit(text[at + 1])));
  }
  return bytes;
}

KeyPair keyPair(const std::string_view secret) {
  Key key;
  std::ranges::copy(fromHex(secret), key.begin());
  return net::keyPairFrom(key);
}

// From https://github.com/haskell-cryptography/cacophony/tree/master/vectors
struct Message {
  std::string_view payload;
  std::string_view sealed;
};
constexpr std::string_view kPrologue = "4a6f686e2047616c74";
constexpr std::string_view kCaller =
    "e61ef9919cde45dd5f82166404bd08e38bceb5dfdfded0a34c8df7ed542214d1";
constexpr std::string_view kCallerOneTime =
    "893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a";
constexpr std::string_view kAnswerer =
    "4a3acbfdb163dec651dfa3194dece676d437029c62a408b4c5ea9114246e4893";
constexpr std::string_view kAnswererOneTime =
    "bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b";
constexpr std::string_view kTranscript =
    "8cf47d7b3cb5804c0109d48e8bcdbee2cbb65687d8ea2c92994ca361fb86151ad93627b98936"
    "cbb32de56e8abb21def3925011ac3e35db9cbeea73ab9a4392c2";
constexpr Message kMessages[]{
    {"4c756477696720766f6e204d69736573",
     "ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c79444c7564776967"
     "20766f6e204d69736573"},
    {"4d757272617920526f746862617264",
     "95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f1448088430505b6745ce6"
     "4a5f33f0e8e3b83f11ce8802bca507f4f2d8b564dbe277e1966116e132faa2dfd70b8b077b9f"
     "94b913df5056ae1319469b824a98d54bbaa82c325595587064f978c4b6d104f7596e6f"},
    {"462e20412e20486179656b",
     "99579e1c1ee15e422a57ddd6b16d37087b17558e8369c18991b4b2ca3a824abf904cdcf5458b"
     "5431a75af034ca9e9b982de039eaaf156775e2d580cd4e5ebae89c3f8cb2594b556d8a8169"},
    {"4361726c204d656e676572", "fc56eea290b3f3a21aac0c70cd5787b5ee99be37d2f4d751329b55"},
    {"4a65616e2d426170746973746520536179",
     "bb31c9da10d5639a4cdb88a12f5c61de41bbc7df09bf75d94f8184fe4157f5c68f"},
    {"457567656e2042f6686d20766f6e2042617765726b",
     "f6199cadb152fb27f82be0a0891ec76a33598ae92a46cab2fb5a8ed5bf48b7f267f8370af7"},
};
constexpr std::size_t kHandshakeMessages = 3;

struct Pair {
  Handshake caller{Role::caller, keyPair(kCaller), fromHex(kPrologue), keyPair(kCallerOneTime)};
  Handshake answerer{Role::answerer, keyPair(kAnswerer), fromHex(kPrologue),
                     keyPair(kAnswererOneTime)};
};

} // namespace

TEST_CASE("the handshake matches the published example") {
  Pair pair;
  Handshake* writer = &pair.caller;
  Handshake* reader = &pair.answerer;
  for (std::size_t at = 0; at < kHandshakeMessages; ++at) {
    CHECK(writer->isOurTurn());
    CHECK(!reader->isOurTurn());
    const auto message = writer->write(fromHex(kMessages[at].payload));
    CHECK(message == fromHex(kMessages[at].sealed));
    CHECK(reader->read(message) == fromHex(kMessages[at].payload));
    std::swap(writer, reader);
  }
  for (const auto* side : {&pair.caller, &pair.answerer}) {
    CHECK(side->isFinished());
    CHECK(std::ranges::equal(side->transcript(), fromHex(kTranscript)));
  }
  CHECK(pair.caller.other() == keyPair(kAnswerer).open);
  CHECK(pair.answerer.other() == keyPair(kCaller).open);

  // The messages after the handshake take turns too, starting with the answerer.
  const auto caller = pair.caller.ciphers();
  const auto answerer = pair.answerer.ciphers();
  for (std::size_t at = kHandshakeMessages; at < std::size(kMessages); ++at) {
    const bool callerSends = at % 2 == 0;
    const std::uint64_t number = (at - kHandshakeMessages) / 2;
    Bytes sealed;
    (callerSends ? caller : answerer).send.seal(number, {}, fromHex(kMessages[at].payload), sealed);
    CHECK(sealed == fromHex(kMessages[at].sealed));
    CHECK((callerSends ? answerer : caller).receive.open(number, {}, sealed) ==
          fromHex(kMessages[at].payload));
  }
}

TEST_CASE("a changed or shortened handshake message is refused") {
  for (std::size_t broken = 1; broken < kHandshakeMessages; ++broken) {
    const auto size = fromHex(kMessages[broken].sealed).size();
    for (std::size_t at = 0; at < size; at += 7) {
      for (const bool shorten : {false, true}) {
        Pair pair;
        Handshake* writer = &pair.caller;
        Handshake* reader = &pair.answerer;
        for (std::size_t step = 0; step < broken; ++step) {
          REQUIRE(reader->read(writer->write()));
          std::swap(writer, reader);
        }
        auto message = writer->write(fromHex(kMessages[broken].payload));
        if (shorten) {
          message.resize(at);
        } else {
          message[at] ^= std::byte{1};
        }
        CHECK(!reader->read(message));
        CHECK(!reader->isFinished());
      }
    }
  }
}

TEST_CASE("different prologues do not match") {
  Handshake caller{Role::caller, net::makeKeyPair(), fromHex("01")};
  Handshake answerer{Role::answerer, net::makeKeyPair(), fromHex("02")};
  REQUIRE(answerer.read(caller.write()));
  CHECK(!caller.read(answerer.write()));
}

TEST_CASE("a sealed message only opens unchanged") {
  Key key;
  net::fillRandom(key);
  const net::Cipher cipher{key};
  const auto header = fromHex("0102");
  Bytes sealed;
  cipher.seal(5, header, fromHex("aabbcc"), sealed);
  CHECK(cipher.open(5, header, sealed) == fromHex("aabbcc"));
  CHECK(!cipher.open(6, header, sealed));
  CHECK(!cipher.open(5, fromHex("0103"), sealed));
  sealed[0] ^= std::byte{1};
  CHECK(!cipher.open(5, header, sealed));
}
