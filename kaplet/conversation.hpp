#pragma once

#include <questions.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace kaplet {

// What a person at a terminal reads and answers. Tells what changes, and asks one question
// at a time.
class Conversation {
public:
  using Tell = std::function<void(std::function<void(app::Node&)>)>;
  using Write = std::function<void(const std::string& line)>;
  Conversation(Tell tell, Write write);

  void set(const app::View& view);
  void on(const app::Notice& notice);
  // One line that the person wrote. Other than answers there are stop and start, for everyone.
  void answer(const std::string& line);
  // Nobody is there any more, so every question is answered with no.
  void leave();

private:
  // About a code, or about what another computer may do here.
  struct Asked {
    enum class What { code, pair, use };
    What what{};
    net::Key key{};
    std::string text{};
    std::optional<app::Question> question{};
    bool operator==(const Asked&) const = default;
  };
  [[nodiscard]] std::optional<Asked> questionIn(const app::View& view);
  void describe(const app::Computer& computer);
  void ask();
  void decline(const Asked& asked);

  Tell tell_;
  Write write_;
  bool isAlone_{};
  app::Questions questions_;
  std::optional<Asked> asked_;
  std::map<net::Key, std::string> states_; // As they were described.
};

} // namespace kaplet
