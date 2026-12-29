#include "questions.hpp"

namespace app {

std::optional<Question> Questions::next(const View& view) {
  using What = Question::What;
  std::optional<Question> found;
  for (const auto& computer : view.computers) {
    const bool isConnected = computer.stage == Stage::connected;
    for (const auto& [what, isWanted] :
         {std::pair{What::use, isConnected && computer.theirs == session::Access::asked},
          std::pair{What::screen, isConnected && computer.wantsScreen},
          std::pair{What::input, isConnected && computer.wantsInput},
          std::pair{What::share, isConnected && computer.wantsShare},
          std::pair{What::shell, isConnected && !computer.wantsShell.empty()},
          std::pair{What::port, isConnected && computer.wantsPort.has_value()}}) {
      if (!isWanted) {
        declined_.erase({computer.key, what});
      } else if (!found && !declined_.contains({computer.key, what})) {
        found = {.what = what,
                 .key = computer.key,
                 .port = what == What::port ? computer.wantsPort->port : std::uint16_t{}};
      }
    }
  }
  return found;
}

void Questions::allow(Node& node, const Question& question, const bool always) {
  node.changeSettings([&](Settings& settings) {
    if (auto* const known = settings.find(question.key)) {
      known->withoutAsking |= always;
      known->may.screen |= question.what == Question::What::screen;
      known->may.mouse |= question.what == Question::What::input;
      known->may.keys |= question.what == Question::What::input;
      known->may.share |= question.what == Question::What::share;
      known->may.shell |= question.what == Question::What::shell;
      if (question.what == Question::What::port) {
        known->ports.push_back(question.port);
      }
    }
  });
  if (question.what == Question::What::use) {
    node.answer(question.key, true);
  }
}

void Questions::refuse(Node& node, const Question& question) {
  if (question.what == Question::What::use) {
    node.answer(question.key, false);
  } else if (question.what == Question::What::share) {
    node.refuseShare(question.key);
  } else if (question.what == Question::What::shell) {
    node.refuseShell(question.key);
  } else if (question.what == Question::What::port) {
    node.refusePort(question.key);
  }
}

} // namespace app
