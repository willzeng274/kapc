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
    done,     // Both trust each other.
    failed,
    forgotten, // One does not know the other any more, so neither should.
  };
  enum class Call { fromThem, fromUs, fromUsToPair };

  Meeting(Call call, bool known, const net::Hash& transcript)
      : call_{call}, known_{known}, transcript_{transcript} {}

  void start(const std::string& ourName, net::Link& link);
  void on(net::ByteView message, net::Link& link);

  [[nodiscard]] Stage stage() const { return stage_; }
  // Of the other computer. Empty until it said it.
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] const std::string& code() const { return code_; }

  // One wrong code ends it, so that nobody can try them all.
  void enter(const std::string& code, net::Link& link);
  void approve(net::Link& link);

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
  bool weAgree_{};
  bool theyAgree_{};
};

} // namespace session
