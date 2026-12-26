#include "main_page.hpp"

#include <desktop/permission.hpp>

#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace app {
namespace {

using session::Access;
using session::FileState;

constexpr float kListWidth = 240;
constexpr float kRowHeight = 46;
constexpr float kDot = 4;
constexpr float kFieldWidth = 260;
constexpr float kNumberWidth = 80;
constexpr float kCodeWidth = 200;
constexpr float kProgressWidth = 160;

void pushId(const net::Key& key) {
  const auto* const start = reinterpret_cast<const char*>(key.data());
  ImGui::PushID(start, start + key.size());
}

void plain(const std::string& text) {
  ImGui::TextWrapped("%s", text.c_str());
  Accessibility::name(text);
}

void coloured(const std::string& text, const ImU32 colour) {
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  plain(text);
  ImGui::PopStyleColor();
}

void quiet(const std::string& text) {
  coloured(text, Theme::kQuiet);
}

// hint is what the field is for.
bool field(const char* const id, const char* const hint, std::string& text,
           const ImGuiInputTextFlags flags = 0) {
  const bool done = ImGui::InputTextWithHint(id, hint, &text, flags);
  Accessibility::name(hint);
  Accessibility::value(text);
  return done;
}

void title(const std::string& text) {
  ImGui::PushFont(nullptr, Theme::kTitle);
  plain(text);
  ImGui::PopFont();
}

bool checkbox(const char* const text, bool* const on) {
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{4, 4});
  const bool changed = ImGui::Checkbox(text, on);
  ImGui::PopStyleVar();
  return changed;
}

bool mainButton(const char* const text) {
  ImGui::PushStyleColor(ImGuiCol_Button, Theme::kAccent);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Theme::kAccent);
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, Theme::kAccent);
  const bool pressed = ImGui::Button(text);
  ImGui::PopStyleColor(3);
  return pressed;
}

std::string amount(const std::uint64_t bytes) {
  constexpr std::array kUnits{"B", "KB", "MB", "GB", "TB"};
  auto value = static_cast<double>(bytes);
  std::size_t unit = 0;
  for (; value >= 1000 && unit + 1 < kUnits.size(); ++unit) {
    value /= 1000;
  }
  std::array<char, 32> text{};
  std::snprintf(text.data(), text.size(), value < 10 && unit > 0 ? "%.1f %s" : "%.0f %s", value,
                kUnits[unit]);
  return text.data();
}

std::string milliseconds(const std::chrono::microseconds time) {
  return std::to_string(std::max<long>(1, std::lround(static_cast<double>(time.count()) / 1000))) +
         " ms";
}

std::string statusOf(const Computer& computer) {
  switch (computer.stage) {
  case Stage::away:
    return computer.isUsed ? "Looking for it" : computer.nearby ? "Nearby" : "";
  case Stage::calling:
    return "Calling";
  case Stage::typeCode:
  case Stage::showCode:
  case Stage::waiting:
    return "Pairing";
  case Stage::connected:
    return computer.theirs == Access::allowed ? "Uses this computer"
                                              : "Connected, " + milliseconds(computer.roundTrip);
  }
  return "";
}

ImU32 colourOf(const Computer& computer) {
  return computer.stage == Stage::connected                 ? Theme::kGood
         : computer.stage != Stage::away || computer.isUsed ? Theme::kBusy
         : computer.nearby                                  ? Theme::kText
                                                            : Theme::kRaised;
}

// Fills the space that is left above so many rows of buttons.
ImVec2 above(const float rows) {
  return {0, std::max(60.0F, ImGui::GetContentRegionAvail().y -
                                 rows * ImGui::GetFrameHeightWithSpacing())};
}

} // namespace

void MainPage::draw(const Model& model) {
  const auto* const screen = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(screen->WorkPos);
  ImGui::SetNextWindowSize(screen->WorkSize);
  ImGui::Begin("main", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoBringToFrontOnFocus);
  drawList(model);
  ImGui::SameLine(0, 20);
  ImGui::BeginChild("right", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
  drawRequests(model);
  const auto computer = std::ranges::find(model.computers, selected_, &Computer::key);
  if (showsSettings_) {
    drawSettings(model);
  } else if (computer != model.computers.end()) {
    drawComputer(*computer);
  } else {
    title("Use one computer from another");
    quiet("Open kapc on the other computer. It then shows up on the left if both are on the same "
          "network. Otherwise add it by its name or address.");
  }
  if (!model.problem.empty()) {
    ImGui::Spacing();
    coloured(model.problem, Theme::kBad);
  }
  ImGui::EndChild();
  ImGui::End();
}

void MainPage::drawList(const Model& model) {
  ImGui::BeginChild("list", {kListWidth, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
  ImGui::BeginChild("computers", above(2), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{0, 2});
  for (const auto& computer : model.computers) {
    pushId(computer.key);
    const auto place = ImGui::GetCursorScreenPos();
    const ImVec2 end{place.x + ImGui::GetContentRegionAvail().x, place.y + kRowHeight};
    auto* const canvas = ImGui::GetWindowDrawList();
    if (ImGui::InvisibleButton("computer", {-1, kRowHeight})) {
      select(computer.key);
    }
    const auto status = statusOf(computer);
    Accessibility::name(status.empty() ? computer.name : computer.name + ", " + status);
    const bool isSelected = !showsSettings_ && computer.key == selected_;
    if (isSelected || ImGui::IsItemHovered()) {
      canvas->AddRectFilled(place, end, isSelected ? Theme::kHover : Theme::kRaised,
                            ImGui::GetStyle().FrameRounding);
    }
    const float line = ImGui::GetTextLineHeight();
    const float top = place.y + (kRowHeight - (status.empty() ? 1 : 2) * line) / 2;
    canvas->AddCircleFilled({place.x + 10, top + line / 2}, kDot, colourOf(computer));
    canvas->AddText({place.x + 24, top}, Theme::kText, computer.name.c_str());
    canvas->AddText({place.x + 24, top + line}, Theme::kQuiet, status.c_str());
    ImGui::PopID();
  }
  ImGui::PopStyleVar();
  ImGui::EndChild();
  if (ImGui::Button("Add by address", {-1, 0})) {
    ImGui::OpenPopup("address");
  }
  drawAddress();
  if (ImGui::Button("Settings", {-1, 0})) {
    showSettings(model);
  }
  ImGui::EndChild();
}

void MainPage::drawAddress() {
  if (!ImGui::BeginPopup("address")) {
    return;
  }
  quiet("The name or address of the other computer");
  if (ImGui::IsWindowAppearing()) {
    ImGui::SetKeyboardFocusHere();
  }
  ImGui::SetNextItemWidth(kFieldWidth);
  const bool entered =
      field("##address", "desk.local", address_, ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  if ((mainButton("Call") || entered) && !address_.empty()) {
    node_.call(address_);
    select({});
    address_.clear();
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

void MainPage::drawRequests(const Model& model) {
  for (const auto& computer : model.computers) {
    const bool asks = computer.stage == Stage::connected && computer.theirs == Access::asked;
    const bool uses = computer.stage == Stage::connected && computer.theirs == Access::allowed;
    if (!asks && !uses) {
      continue;
    }
    pushId(computer.key);
    ImGui::BeginChild("request", {0, 0},
                      ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::AlignTextToFramePadding();
    plain(computer.name + (asks                  ? " wants to use this computer"
                           : computer.controlsUs ? " uses this computer"
                                                 : " sees this computer"));
    if (asks) {
      if (mainButton("Allow")) {
        node_.answer(computer.key, true);
      }
      ImGui::SameLine();
    }
    if (ImGui::Button(asks ? "Refuse" : "End this")) {
      node_.answer(computer.key, false);
    }
    ImGui::EndChild();
    ImGui::PopID();
  }
}

void MainPage::drawComputer(const Computer& computer) {
  title(computer.name.empty() ? "Another computer" : computer.name);
  if (computer.stage == Stage::typeCode || computer.stage == Stage::showCode ||
      computer.stage == Stage::waiting) {
    return drawPairing(computer);
  }
  if (computer.stage == Stage::calling && !computer.isUsed) {
    quiet("Calling");
    if (ImGui::Button("Cancel")) {
      node_.hangUp(computer.key);
    }
    return;
  }
  if (!computer.known) {
    quiet("You have not used this computer before.");
    if (mainButton("Pair")) {
      node_.call(computer.key);
    }
    return;
  }
  if (computer.isUsed) {
    quiet(computer.stage != Stage::connected ? "Looking for it. This goes on by itself."
          : computer.ours == Access::asked   ? "Someone has to allow it there."
          : computer.ours == Access::refused ? "It was refused there."
                                             : "You are using it.");
    if (ImGui::Button("Stop")) {
      node_.stopUsing(computer.key);
    }
  } else if (mainButton("Use it")) {
    node_.use(computer.key, {.listen = node_.settings().sound});
  }
  if (computer.stage == Stage::connected) {
    drawConnected(computer);
  } else if (!computer.isUsed) {
    ImGui::SameLine();
    if (ImGui::Button("Connect")) {
      node_.call(computer.key);
    }
  }
  bool withoutAsking = computer.withoutAsking;
  if (checkbox("May use this computer without asking", &withoutAsking)) {
    node_.changeSettings([key = computer.key, withoutAsking](Settings& settings) {
      if (auto* const known = settings.find(key)) {
        known->withoutAsking = withoutAsking;
      }
    });
  }
  if (ImGui::Button("Forget")) {
    node_.hangUp(computer.key);
    node_.changeSettings([key = computer.key](Settings& settings) {
      std::erase_if(settings.known, [&](const auto& known) { return known.key == key; });
    });
  }
}

void MainPage::drawPairing(const Computer& computer) {
  if (computer.stage == Stage::waiting) {
    quiet("Now confirm it on the other computer.");
  } else if (computer.stage == Stage::typeCode) {
    quiet("Type the code that the other computer shows.");
    ImGui::PushFont(nullptr, Theme::kCode);
    ImGui::SetNextItemWidth(kCodeWidth);
    if (ImGui::IsWindowAppearing() || code_.empty()) {
      ImGui::SetKeyboardFocusHere();
    }
    field("##code", "Code", code_, ImGuiInputTextFlags_CharsDecimal);
    ImGui::PopFont();
    constexpr std::size_t kDigits = 6;
    if (code_.size() >= kDigits) {
      node_.enter(computer.key, code_.substr(0, kDigits));
      code_.clear();
    }
  } else {
    quiet("wants to pair with this computer. Type this code there, and approve it here.");
    ImGui::PushFont(nullptr, Theme::kCode);
    plain(computer.code);
    ImGui::PopFont();
    if (mainButton("Approve")) {
      node_.approve(computer.key);
    }
    ImGui::SameLine();
  }
  if (ImGui::Button("Cancel")) {
    code_.clear();
    node_.hangUp(computer.key);
  }
}

void MainPage::drawConnected(const Computer& computer) {
  ImGui::SameLine();
  if (ImGui::Button("Disconnect")) {
    node_.hangUp(computer.key);
  }
  ImGui::SameLine();
  if (ImGui::Button("Send a file")) {
    struct Target {
      Node& node;
      net::Key key;
    };
    SDL_ShowOpenFileDialog(
        [](void* const context, const char* const* const files, int) {
          const std::unique_ptr<Target> target{static_cast<Target*>(context)};
          for (const char* const* file = files; file != nullptr && *file != nullptr; ++file) {
            target->node.act(target->key, [path = toPath(*file)](auto& session, auto& link) {
              session.files().offer(path, link);
            });
          }
        },
        new Target{node_, computer.key}, window_, nullptr, 0, nullptr, true);
  }
  drawFiles(computer);
  drawMessages(computer);
}

void MainPage::drawFiles(const Computer& computer) {
  for (const auto& file : computer.files) {
    ImGui::PushID(static_cast<int>(file.id) * 2 + (file.sending ? 1 : 0));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(file.name.c_str());
    Accessibility::name(file.name);
    ImGui::SameLine();
    const bool isOpen = file.state == FileState::offered || file.state == FileState::moving;
    if (file.state == FileState::moving) {
      const auto part = file.size == 0 ? 1.0F
                                       : static_cast<float>(static_cast<double>(file.moved) /
                                                            static_cast<double>(file.size));
      ImGui::ProgressBar(part, {kProgressWidth, 0}, amount(file.moved).c_str());
    } else {
      ImGui::TextDisabled("%s, %s", amount(file.size).c_str(),
                          file.state == FileState::done      ? (file.sending ? "sent" : "received")
                          : file.state == FileState::stopped ? "stopped"
                          : file.sending                     ? "waiting for a yes"
                                                             : "offered");
    }
    if (file.state == FileState::offered && !file.sending) {
      ImGui::SameLine();
      if (mainButton("Save")) {
        struct Target {
          Node& node;
          net::Key key;
          std::uint32_t id;
        };
        SDL_ShowSaveFileDialog(
            [](void* const context, const char* const* const files, int) {
              const std::unique_ptr<Target> target{static_cast<Target*>(context)};
              if (files != nullptr && *files != nullptr) {
                target->node.act(target->key, [id = target->id,
                                               path = toPath(*files)](auto& session, auto& link) {
                  session.files().accept(id, path, link);
                });
              }
            },
            new Target{node_, computer.key, file.id}, window_, nullptr, 0,
            (std::string{SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS)} + file.name).c_str());
      }
    }
    if (isOpen) {
      ImGui::SameLine();
      if (ImGui::Button("Stop")) {
        node_.act(computer.key, [id = file.id, sending = file.sending](auto& session, auto& link) {
          session.files().stop(id, sending, link);
        });
      }
    }
    ImGui::PopID();
  }
}

void MainPage::drawMessages(const Computer& computer) {
  // Room for the message and what is below it.
  ImGui::BeginChild("messages", above(3), ImGuiChildFlags_AlwaysUseWindowPadding);
  const float left = ImGui::GetCursorPosX();
  const float width = ImGui::GetContentRegionAvail().x;
  const float most = width * 0.8F;
  for (const auto& [byUs, text] : computer.said) {
    // Rounded up, or the last word would go to the next line.
    const float used = std::ceil(ImGui::CalcTextSize(text.c_str(), nullptr, false, most).x);
    const float start = byUs ? left + width - used : left;
    ImGui::SetCursorPosX(start);
    ImGui::PushTextWrapPos(start + used + 1);
    ImGui::PushStyleColor(ImGuiCol_Text, byUs ? Theme::kQuiet : Theme::kText);
    ImGui::TextUnformatted(text.c_str());
    Accessibility::name(text);
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
  }
  if (std::exchange(messagesSeen_, computer.said.size()) != computer.said.size()) {
    ImGui::SetScrollHereY(1);
  }
  ImGui::EndChild();
  ImGui::SetNextItemWidth(-1);
  if (field("##message", "Message", message_, ImGuiInputTextFlags_EnterReturnsTrue) &&
      !message_.empty()) {
    node_.act(computer.key, [text = std::exchange(message_, {})](auto& session, auto& link) {
      session.say(text, link);
    });
    ImGui::SetKeyboardFocusHere(-1);
  }
}

void MainPage::drawSettings(const Model& model) {
  title("Settings");
  quiet("Name of this computer");
  ImGui::SetNextItemWidth(kFieldWidth);
  if (field("##name", "Name", name_)) {
    node_.changeSettings([name = name_](Settings& settings) { settings.name = name; });
  }
  const auto toggle = [&](const char* const text, bool Settings::* const which) {
    bool on = model.settings.*which;
    if (checkbox(text, &on)) {
      node_.changeSettings([which, on](Settings& settings) { settings.*which = on; });
    }
  };
  toggle("Share what I copy", &Settings::clipboard);
  toggle("Play the sound of the other computer", &Settings::sound);
#ifdef __APPLE__
  toggle("Make a virtual screen when there is no monitor", &Settings::virtualScreen);
#endif
  int most = model.settings.mostMbps;
  ImGui::SetNextItemWidth(kNumberWidth);
  if (ImGui::InputInt("Mbps at most for a picture, 0 for no limit", &most, 0)) {
    node_.changeSettings([most](Settings& settings) { settings.mostMbps = std::max(most, 0); });
  }
  bool startsAtLogin = desktop::startsAtLogin();
  if (checkbox("Start at login", &startsAtLogin)) {
    desktop::setStartsAtLogin(startsAtLogin);
  }
#ifdef __APPLE__
  ImGui::Spacing();
  quiet("macOS has to allow kapc what others do on this computer.");
  using desktop::Permission;
  struct Row {
    Permission permission;
    const char* text;
  };
  for (const auto& [permission, text] : {Row{Permission::seeScreen, "See the screen"},
                                         Row{Permission::useInput, "Use the mouse and keyboard"},
                                         Row{Permission::microphone, "Use the microphone"}}) {
    ImGui::PushID(text);
    const bool allowed = desktop::isAllowed(permission);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text);
    Accessibility::name(text + std::string{allowed ? ": allowed" : ""});
    ImGui::SameLine(kListWidth);
    if (allowed) {
      ImGui::TextDisabled("Allowed");
    } else if (ImGui::Button("Allow")) {
      desktop::ask(permission);
    }
    ImGui::PopID();
  }
  quiet("Other programs on this Mac can use the microphone of the computer that uses it.");
  if (desktop::hasMicrophoneDevice()) {
    quiet("The microphone for that is installed.");
  } else if (ImGui::Button("Install the microphone")) {
    desktop::installMicrophoneDevice();
  }
#endif
}

void MainPage::drop(const std::string& path) {
  node_.act(selected_, [path = toPath(path)](auto& session, auto& link) {
    session.files().offer(path, link);
  });
}

} // namespace app
