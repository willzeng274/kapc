#pragma once

#include "node.hpp"

#include <optional>
#include <set>
#include <utility>

namespace app {

// Something that another computer wants to do here, and that nobody allowed yet.
struct Question {
  enum class What : std::uint8_t { use, screen, input, share, shell, port };
  What what{};
  net::Key key{};
  std::uint16_t port{};
  bool operator==(const Question&) const = default;
};

// Finds the next one, and remembers which were answered with no.
class Questions {
public:
  // Nothing if there is none.
  [[nodiscard]] std::optional<Question> next(const View& view);
  // With always, it does not have to ask to use this computer again. The rest is allowed
  // from now on anyway.
  static void allow(Node& node, const Question& question, bool always);
  // What it may not do goes on being refused, and is asked about again after the other
  // computer stopped wanting it.
  void decline(const Question& question) { declined_.insert({question.key, question.what}); }
  static void refuse(Node& node, const Question& question);

private:
  std::set<std::pair<net::Key, Question::What>> declined_;
};

} // namespace app
