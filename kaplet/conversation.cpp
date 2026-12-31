#include "conversation.hpp"

#include <algorithm>
#include <utility>

namespace kaplet {
namespace {

using app::Notice;
using app::Stage;
using session::Access;

constexpr const char* kAway = "is away";

std::string stateOf(const app::Computer& computer) {
  if (computer.stage != Stage::connected) {
    return kAway;
  }
  if (computer.theirs != Access::allowed) {
    return "is connected";
  }
  if (computer.pausedForThem.isOn()) {
    return "is paused";
  }
  return computer.controlsUs  ? "controls this computer"
         : computer.watchesUs ? "sees this screen"
                              : "may use this computer";
}

std::string textOf(const Notice::What what) {
  switch (what) {
  case Notice::What::noAnswer:
    return "does not answer";
  case Notice::What::notPaired:
    return "was not paired";
  case Notice::What::itself:
    return "is this computer. Use the invitation on the other one";
  case Notice::What::forgotten:
    return "is not paired with this computer any more";
  case Notice::What::refused:
    return "did not allow it";
  case Notice::What::ended:
    return "ended the session";
  case Notice::What::said:
    return "sent a message. Open kapc to read it";
  case Notice::What::offered:
    return "offers a file. Open kapc to accept it";
  case Notice::What::notSent:
    return "did not get the file";
  case Notice::What::runs:
    return "runs";
  case Notice::What::opened:
    return "can be reached at a port here";
  case Notice::What::hung:
  case Notice::What::declinedCall:
  case Notice::What::noAnswerToCall:
  case Notice::What::missedCall:
  case Notice::What::mutedInCall:
    return "did not get clicks in time";
  }
  return {};
}

} // namespace

Conversation::Conversation(Tell tell, Write write)
    : tell_{std::move(tell)}, write_{std::move(write)} {}

void Conversation::set(const app::View& view) {
  for (const auto& computer : view.computers) {
    if (computer.known) {
      describe(computer);
    }
  }
  if (auto next = questionIn(view); next != asked_) {
    asked_ = std::move(next);
    ask();
  }
}

void Conversation::on(const Notice& notice) {
  write_((notice.computer.empty() ? "The other computer" : notice.computer) + " " +
         textOf(notice.what) +
         (!notice.command.empty() ? ": " + notice.command
          : notice.port != 0      ? ": localhost:" + std::to_string(notice.port)
                                  : "."));
}

void Conversation::answer(const std::string& line) {
  if (line == "stop" || line == "start") {
    const bool stops = line == "stop";
    tell_([stops](app::Node& node) { node.close(stops); });
    write_(stops ? "Stopped. Nobody can use this computer until you type start."
                 : "Others can use this computer again.");
    return;
  }
  if (!asked_) {
    return;
  }
  const auto asked = *std::exchange(asked_, {});
  if (asked.what == Asked::What::code) {
    tell_([key = asked.key, line](app::Node& node) { node.enter(key, line); });
    return;
  }
  const bool always = line == "always";
  if (line != "y" && line != "yes" && !always) {
    decline(asked);
    return;
  }
  tell_([asked, always](app::Node& node) {
    asked.question ? app::Questions::allow(node, *asked.question, always) : node.approve(asked.key);
  });
}

void Conversation::leave() {
  isAlone_ = true;
  if (asked_) {
    decline(*std::exchange(asked_, {}));
  }
}

std::optional<Conversation::Asked> Conversation::questionIn(const app::View& view) {
  using What = app::Question::What;
  for (const auto& computer : view.computers) {
    if (computer.stage == Stage::typeCode) {
      return Asked{Asked::What::code, computer.key,
                   "Type the code that " + computer.name + " shows:"};
    }
    if (computer.stage == Stage::showCode) {
      return Asked{Asked::What::pair, computer.key,
                   computer.name + " wants to pair. Type this code there: " + computer.code +
                       "\nPair with it? (y/n)"};
    }
  }
  const auto question = questions_.next(view);
  if (!question) {
    return std::nullopt;
  }
  const auto computer = std::ranges::find(view.computers, question->key, &app::Computer::key);
  const auto& name = computer->name;
  const std::string text =
      question->what == What::use ? " wants to use this computer. Allow it? (y/n/always)"
      : question->what == What::screen
          ? " wants to see this screen, and hear what plays. Allow it from now on? (y/n)"
      : question->what == What::input
          ? " wants to use the mouse and the keyboard. Allow it from now on? (y/n)"
      : question->what == What::shell
          ? " wants to run commands on this computer, first this one:\n\n  " +
                computer->wantsShell +
                "\n\nCommands can read, change and delete everything that you can, and nothing of "
                "it shows on the screen. Allow them from now on? (y/n)"
      : question->what == What::port
          ? " wants to open port " + std::to_string(question->port) + " on this computer, for " +
                computer->wantsPort->what +
                ". Programs here can then reach something on its computer at localhost:" +
                std::to_string(question->port) + ". Allow this port from now on? (y/n)"
          : " wants to share this computer. Others can then do as much here as it may itself. "
            "Allow it from now on? (y/n)";
  return Asked{Asked::What::use, question->key, name + text, question};
}

void Conversation::describe(const app::Computer& computer) {
  auto state = stateOf(computer);
  // At first each of them is away, which is nothing new.
  auto& before = states_.try_emplace(computer.key, kAway).first->second;
  if (before != state) {
    before = std::move(state);
    write_(computer.name + " " + before + ".");
  }
}

void Conversation::ask() {
  if (!asked_) {
    return;
  }
  write_(asked_->text);
  if (isAlone_) {
    write_("Nobody is here to answer, so the answer is no.");
    decline(*asked_);
  }
}

void Conversation::decline(const Asked& asked) {
  if (asked.question) {
    questions_.decline(*asked.question);
  }
  tell_([asked](app::Node& node) {
    asked.question ? app::Questions::refuse(node, *asked.question) : node.cancel(asked.key);
  });
}

} // namespace kaplet
