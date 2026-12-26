#pragma once

#include <net/link.hpp>

#include <session.hpp>

namespace session {

void send(const auto& message, const net::Stream stream, net::Link& link) {
  static thread_local net::Bytes bytes;
  if (kapb::encode(message, bytes)) {
    link.send(stream, bytes);
  }
}

} // namespace session
