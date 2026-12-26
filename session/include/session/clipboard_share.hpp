#pragma once

#include <clipboard/clipboard.hpp>
#include <net/link.hpp>

#include <cstddef>
#include <optional>

namespace session {

// Sends what is copied to the other computer, and receives it.
class ClipboardShare {
public:
  static void send(const clipboard::Content& content, net::Link& link);

  // False if the message is about something else.
  bool on(net::ByteView message);
  // What was copied on the other computer, once all of it is here.
  [[nodiscard]] std::optional<clipboard::Content> take();

private:
  clipboard::Content coming_;
  std::size_t size_{};
  bool continues_{};
  bool complete_{};
};

} // namespace session
