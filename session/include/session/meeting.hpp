#pragma once

#include <net/link.hpp>
#include <net/pairing.hpp>

#include <optional>
#include <string>

namespace session {

// The start of a connection. Computers that know each other can go on at once.
// Others have to compare a code first, if someone wants to pair them. The one that called asks for
// it, and the other one shows it and asks whether that is fine.
class Meeting {
public:
  enum class Stage {
    waiting,  // For the other computer.
    typeCode, // The other computer shows the code. Call enter.
    showCode, // Call approve.
    invited,  // The other computer says so. Look at proof, and call welcome if it is right.
    done,     // Both trust each other.
    failed,
    forgotten, // One does not know the other any more, so neither should.
  };
  enum class Call { fromThem, fromUs, fromUsToPair, fromUsInvited };

  Meeting(Call call, bool known, const net::Hash& transcript)
      : call_{call}, known_{known}, transcript_{transcript} {}
  // Call it before start, and only if the other computer is the one that invited.
  void showInvitation(const net::Key& secret) { secret_ = secret; }

  void start(const std::string& ourName, net::Link& link);
  void on(net::ByteView message, net::Link& link);

  [[nodiscard]] Stage stage() const { return stage_; }
  // Of the other computer. Empty until it said it.
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] const std::string& code() const { return code_; }

  // One wrong code ends it, so that nobody can try them all.
  void enter(const std::string& code, net::Link& link);
  void approve(net::Link& link);
  // Of the other computer, that it has an invitation.
  [[nodiscard]] const net::Hash& proof() const { return proof_; }
  [[nodiscard]] const net::Hash& transcript() const { return transcript_; }
  void welcome(net::Link& link);

private:
  void agree(net::Link& link);

  Call call_;
  bool known_;
  net::Hash transcript_;
  Stage stage_{Stage::waiting};
  std::string name_;
  std::string code_;
  net::Nonce ours_{net::makeNonce()};
  net::Hash promise_{};
  net::Key secret_{};
  net::Hash proof_{};
  bool weAgree_{};
  bool theyAgree_{};
};

} // namespace session
