#include "call.hpp"

namespace view {

Call::Call(Tell tell, QObject* const parent)
    : QObject{parent}, tell_{std::move(tell)},
      others_{{{"name", [](const auto& each) { return QString::fromStdString(each.name); }},
               {"muted", [](const auto& each) { return each.isMuted; }},
               {"speaks", [](const auto& each) { return each.speaks; }}},
              [](const auto& one, const auto& other) { return one.id == other.id; }} {}

void Call::set(const session::CallView& view, const std::function<Device*(const net::Key&)>& find) {
  auto* const ringing = view.ringing ? find(*view.ringing) : nullptr;
  if (view == view_ && ringing == ringing_) {
    return;
  }
  view_ = view;
  ringing_ = ringing;
  others_.set(view.others);
  calling_.clear();
  for (const auto& key : view.calling) {
    if (const auto* const device = find(key)) {
      calling_.append(device->name());
    }
  }
  emit changed();
}

QStringList Call::alreadyIn() const {
  QStringList result;
  for (const auto& name : view_.alreadyIn) {
    result.append(QString::fromStdString(name));
  }
  return result;
}

bool Call::isWith(const net::Key& key) const {
  return view_.isIn && std::ranges::find(view_.others, session::VoiceCall::idOf(key),
                                         &session::Speaker::id) != view_.others.end();
}

bool Call::isCalling(const net::Key& key) const {
  return std::ranges::find(view_.calling, key) != view_.calling.end();
}

void Call::ring(const Device* const device) {
  tell_([key = device->key()](app::Node& node) { node.ringUp(key); });
}
void Call::answer(const bool joins) {
  if (view_.ringing) {
    tell_([key = *view_.ringing, joins](app::Node& node) { node.answerCall(key, joins); });
  }
}
void Call::leave() {
  tell_([](app::Node& node) { node.leaveCall(); });
}
void Call::setMuted(const bool on) {
  tell_([on](app::Node& node) { node.muteInCall(on); });
}
void Call::muteOther(const int row) {
  if (row >= 0 && row < others_.rowCount()) {
    const auto id = others_.rows()[static_cast<std::size_t>(row)].id;
    tell_([id](app::Node& node) { node.muteOther(id); });
  }
}

} // namespace view
