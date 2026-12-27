#include "conversation.hpp"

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
  }
  return {};
}

} // namespace

Conversation::Conversation(Tell tell, Write write)
    : tell_{std::move(tell)}, write_{std::move(write)} {}

void Conversation::set(const app::View& view) {
  for (const auto& computer : view.computers) {
    forgetDeclined(computer);
    if (computer.known) {
      describe(computer);
    }
  }
  if (auto question = questionIn(view); question != question_) {
    question_ = std::move(question);
    ask();
  }
}

void Conversation::on(const Notice& notice) {
  write_((notice.computer.empty() ? "The other computer" : notice.computer) + " " +
         textOf(notice.what) + ".");
}

void Conversation::answer(const std::string& line) {
  if (!question_) {
    return;
  }
  const auto question = *std::exchange(question_, {});
  if (question.what == Question::What::code) {
    tell_([key = question.key, line](app::Node& node) { node.enter(key, line); });
    return;
  }
  const bool always = question.what == Question::What::use && line == "always";
  if (line != "y" && line != "yes" && !always) {
    decline(question);
    return;
  }
  tell_([question, always](app::Node& node) {
    if (question.what == Question::What::pair) {
      node.approve(question.key);
      return;
    }
    node.changeSettings([&](app::Settings& settings) {
      if (auto* const known = settings.find(question.key)) {
        known->withoutAsking |= always;
        known->may.screen |= question.what == Question::What::screen;
        known->may.input |= question.what == Question::What::input;
      }
    });
    if (question.what == Question::What::use) {
      node.answer(question.key, true);
    }
  });
}

void Conversation::leave() {
  isAlone_ = true;
  if (question_) {
    decline(*std::exchange(question_, {}));
  }
}

std::optional<Conversation::Question> Conversation::questionIn(const app::View& view) {
  for (const auto& computer : view.computers) {
    if (computer.stage == Stage::typeCode) {
      return Question{Question::What::code, computer.key,
                      "Type the code that " + computer.name + " shows:"};
    }
    if (computer.stage == Stage::showCode) {
      return Question{Question::What::pair, computer.key,
                      computer.name + " wants to pair. Type this code there: " + computer.code +
                          "\nPair with it? (y/n)"};
    }
    if (computer.stage == Stage::connected && computer.theirs == Access::asked) {
      return Question{Question::What::use, computer.key,
                      computer.name + " wants to use this computer. Allow it? (y/n/always)"};
    }
    if (computer.wantsScreen && !declined_.contains({computer.key, Question::What::screen})) {
      return Question{Question::What::screen, computer.key,
                      computer.name + " wants to see this screen, and hear what plays. Allow it "
                                      "from now on? (y/n)"};
    }
    if (computer.wantsInput && !declined_.contains({computer.key, Question::What::input})) {
      return Question{Question::What::input, computer.key,
                      computer.name + " wants to use the mouse and the keyboard. Allow it from "
                                      "now on? (y/n)"};
    }
  }
  return {};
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
  if (!question_) {
    return;
  }
  write_(question_->text);
  if (isAlone_) {
    write_("Nobody is here to answer, so the answer is no.");
    decline(*question_);
  }
}

void Conversation::decline(const Question& question) {
  switch (question.what) {
  case Question::What::screen:
  case Question::What::input:
    declined_.insert({question.key, question.what});
    return; // It may not do that anyway.
  case Question::What::use:
    return tell_([key = question.key](app::Node& node) { node.answer(key, false); });
  case Question::What::code:
  case Question::What::pair:
    return tell_([key = question.key](app::Node& node) { node.cancel(key); });
  }
}

void Conversation::forgetDeclined(const app::Computer& computer) {
  if (!computer.wantsScreen) {
    declined_.erase({computer.key, Question::What::screen});
  }
  if (!computer.wantsInput) {
    declined_.erase({computer.key, Question::What::input});
  }
}

} // namespace kaplet
