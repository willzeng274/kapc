#pragma once

#include <node.hpp>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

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
  // One line that the person wrote.
  void answer(const std::string& line);
  // Nobody is there any more, so every question is answered with no.
  void leave();

private:
  struct Question {
    enum class What { code, pair, use, screen, input };
    What what{};
    net::Key key{};
    std::string text{};
    bool operator==(const Question&) const = default;
  };
  [[nodiscard]] std::optional<Question> questionIn(const app::View& view);
  // Asks again when it wants the same after it stopped wanting it.
  void forgetDeclined(const app::Computer& computer);
  void describe(const app::Computer& computer);
  void ask();
  void decline(const Question& question);

  Tell tell_;
  Write write_;
  bool isAlone_{};
  std::optional<Question> question_;
  std::set<std::pair<net::Key, Question::What>> declined_;
  std::map<net::Key, std::string> states_; // As they were described.
};

} // namespace kaplet
