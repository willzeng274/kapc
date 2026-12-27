#include <session/invitation.hpp>
#include <session/meeting.hpp>

#include <meeting.hpp>

#include <cstring>

namespace session {
namespace {

void send(const auto& message, net::Link& link) {
  net::Bytes bytes;
  if (kapb::encode(message, bytes)) {
    link.send(net::Stream::control, bytes);
  }
}

template <typename To> To copy(const auto& from) {
  To to{};
  static_assert(sizeof(to) == sizeof(from));
  std::memcpy(to.data(), from.data(), sizeof(to));
  return to;
}

using WireNonce = decltype(meeting::CallerNonce::nonce);

} // namespace

void Meeting::start(const std::string& ourName, net::Link& link) {
  if (call_ == Call::fromUsInvited) {
    send(meeting::Invited{.proof = copy<decltype(meeting::Invited::proof)>(
                              proofOf(secret_, transcript_))},
         link);
  }
  send(meeting::Meet{.name = ourName, .known = known_, .pair = call_ == Call::fromUsToPair}, link);
}

void Meeting::on(const net::ByteView message, net::Link& link) {
  if (const auto invited = kapb::decode<meeting::Invited>(message);
      invited && call_ == Call::fromThem && name_.empty()) {
    proof_ = copy<net::Hash>(invited->proof);
    return;
  }
  if (const auto meet = kapb::decode<meeting::Meet>(message); meet && name_.empty()) {
    name_ = meet->name.empty() ? "Computer" : meet->name;
    if (known_ && meet->known) {
      stage_ = Stage::done;
    } else if (proof_ != net::Hash{}) {
      stage_ = Stage::invited;
    } else if (call_ == Call::fromUsInvited) {
      weAgree_ = true; // By using the invitation.
    } else if (call_ != Call::fromUsToPair && !meet->pair) {
      stage_ = Stage::forgotten;
    } else if (call_ == Call::fromUsToPair) {
      send(meeting::Promise{.promise =
                                copy<decltype(meeting::Promise::promise)>(net::promiseOf(ours_))},
           link);
    }
    return;
  }
  if (const auto promise = kapb::decode<meeting::Promise>(message);
      promise && call_ == Call::fromThem && promise_ == net::Hash{}) {
    promise_ = copy<net::Hash>(promise->promise);
    send(meeting::AnswererNonce{.nonce = copy<WireNonce>(ours_)}, link);
    return;
  }
  if (const auto theirs = kapb::decode<meeting::AnswererNonce>(message);
      theirs && call_ == Call::fromUsToPair && code_.empty()) {
    code_ = net::pairingCode(transcript_, ours_, copy<net::Nonce>(theirs->nonce));
    send(meeting::CallerNonce{.nonce = copy<WireNonce>(ours_)}, link);
    stage_ = Stage::typeCode;
    return;
  }
  if (const auto theirs = kapb::decode<meeting::CallerNonce>(message);
      theirs && call_ == Call::fromThem && code_.empty()) {
    const auto nonce = copy<net::Nonce>(theirs->nonce);
    if (net::promiseOf(nonce) != promise_) {
      stage_ = Stage::failed;
      return;
    }
    code_ = net::pairingCode(transcript_, nonce, ours_);
    stage_ = Stage::showCode;
    return;
  }
  if (kapb::decode<meeting::Same>(message) && (!code_.empty() || call_ == Call::fromUsInvited) &&
      stage_ != Stage::failed) {
    theyAgree_ = true;
    if (weAgree_) {
      stage_ = Stage::done;
    }
  }
}

void Meeting::enter(const std::string& code, net::Link& link) {
  if (stage_ != Stage::typeCode) {
    return;
  }
  if (code != code_) {
    stage_ = Stage::failed;
    return;
  }
  agree(link);
}

void Meeting::approve(net::Link& link) {
  if (stage_ == Stage::showCode) {
    agree(link);
  }
}

void Meeting::welcome(net::Link& link) {
  if (stage_ == Stage::invited) {
    theyAgree_ = true;
    agree(link);
  }
}

void Meeting::agree(net::Link& link) {
  weAgree_ = true;
  send(meeting::Same{}, link);
  stage_ = theyAgree_ ? Stage::done : Stage::waiting;
}

} // namespace session
