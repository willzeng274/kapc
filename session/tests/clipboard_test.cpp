#include "connected.hpp"

#include <session/clipboard_share.hpp>

#include <session.hpp>

using clipboard::Content;
using session::ClipboardShare;

namespace {

net::Bytes bytes(const std::size_t size) {
  return net::Bytes(size, static_cast<std::byte>(size % 251));
}

std::optional<Content> receive(Connected& both) {
  ClipboardShare share;
  std::optional<Content> content;
  both.b.onMessage = [&](const net::MessageReceived& received) {
    CHECK(share.on(received.message));
    if (auto taken = share.take()) {
      content = std::move(taken);
    }
  };
  both.runUntil([&] { return content.has_value(); });
  return content;
}

net::Bytes encoded(const auto& message) {
  net::Bytes result;
  REQUIRE(kapb::encode(message, result));
  return result;
}

} // namespace

TEST_CASE("all formats of what was copied arrive, also large ones") {
  Connected both;
  const Content content{
      {{"text/plain", bytes(5)}, {"text/html", {}}, {"image/png", bytes(3'500'000)}},
      {{"text/plain", bytes(1'000'000)}}};
  ClipboardShare::send(content, both.a.link());
  const auto received = receive(both);
  REQUIRE(received);
  CHECK(*received == content);
}

TEST_CASE("only the newest is left when someone copies twice") {
  Connected both;
  ClipboardShare share;
  CHECK(share.on(encoded(session::Copied{})));
  CHECK(share.on(encoded(
      session::CopiedPart{.item = 0, .type = "text/plain", .data = bytes(3), .more = true})));
  ClipboardShare::send({{{"text/plain", bytes(9)}}}, both.a.link());
  const auto received = receive(both);
  REQUIRE(received);
  CHECK(*received == Content{{{"text/plain", bytes(9)}}});
}

TEST_CASE("too much is refused") {
  ClipboardShare share;
  const auto part = bytes(1'000'000);
  const auto large =
      encoded(session::CopiedPart{.item = 0, .type = "text/plain", .data = part, .more = true});
  CHECK(share.on(encoded(session::Copied{})));
  for (std::size_t sent = 0; sent <= clipboard::kMostBytes; sent += part.size()) {
    CHECK(share.on(large));
  }
  CHECK(share.on(encoded(session::CopiedAll{})));
  CHECK(!share.take());

  CHECK(share.on(encoded(session::Copied{})));
  CHECK(share.on(encoded(
      session::CopiedPart{.item = 65535, .type = "text/plain", .data = {}, .more = false})));
  CHECK(share.on(encoded(session::CopiedAll{})));
  CHECK(!share.take());
}
