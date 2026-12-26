#include "session_window.hpp"

#include "scrolling.hpp"
#include "texture.hpp"

#include <algorithm>
#include <cmath>

namespace app {
namespace {

using session::Access;

// Most of a laptop screen, and it can be made larger.
constexpr int kWidth = 1280;
constexpr int kHeight = 800;
constexpr Uint64 kWatchUnseen = 3000; // Milliseconds

std::optional<input::Button> toButton(const Uint8 button) {
  switch (button) {
  case SDL_BUTTON_LEFT:
    return input::Button::left;
  case SDL_BUTTON_RIGHT:
    return input::Button::right;
  case SDL_BUTTON_MIDDLE:
    return input::Button::middle;
  case SDL_BUTTON_X1:
    return input::Button::back;
  case SDL_BUTTON_X2:
    return input::Button::forward;
  default:
    return std::nullopt;
  }
}

SDL_Cursor* toCursor(const desktop::Pointer& pointer) {
  auto pixels = pointer.pixels;
  SDL_Surface* const large =
      SDL_CreateSurfaceFrom(pointer.width, pointer.height, SDL_PIXELFORMAT_ARGB8888, pixels.data(),
                            pointer.width * static_cast<int>(sizeof(std::uint32_t)));
  // SDL wants the size for ordinary screens, and takes sharper ones on the side.
  SDL_Surface* const small =
      SDL_ScaleSurface(large, std::max(pointer.width / pointer.scale, 1),
                       std::max(pointer.height / pointer.scale, 1), SDL_SCALEMODE_LINEAR);
  if (pointer.scale > 1) {
    SDL_AddSurfaceAlternateImage(small, large);
  }
  SDL_Cursor* const cursor =
      SDL_CreateColorCursor(small, pointer.left / pointer.scale, pointer.top / pointer.scale);
  SDL_DestroySurface(small);
  SDL_DestroySurface(large);
  return cursor;
}

} // namespace

SessionWindow::SessionWindow(Node& node, const Computer& computer, const bool listens,
                             std::function<void()> onRelease)
    : node_{node}, computer_{computer}, use_{.listen = listens},
      window_{computer.name, kWidth, kHeight},
      keyboard_{node, computer.key, window_.native(), std::move(onRelease)} {}

SessionWindow::~SessionWindow() {
  keyboard_.turn(false);
  SDL_SetCursor(SDL_GetDefaultCursor());
  SDL_DestroyCursor(cursor_);
  SDL_DestroyTexture(texture_);
}

void SessionWindow::show(video::Picture picture) {
  const std::lock_guard lock{mutex_};
  next_ = std::move(picture);
}

void SessionWindow::update(const Computer& computer) {
  computer_ = computer;
  // Covered windows are not worth any energy. Not at once, or switching between
  // windows would flicker.
  const auto flags = SDL_GetWindowFlags(window_.native());
  const bool isSeen =
      (flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) == 0;
  if (isSeen) {
    seenAt_ = SDL_GetTicks();
  }
  if (const bool watch = isSeen || SDL_GetTicks() - seenAt_ < kWatchUnseen; watch != use_.watch) {
    use_.watch = watch;
    applyUse();
  }
  updateGrab();
  showPointer();
}

void SessionWindow::release() {
  use_.control = false;
  applyUse();
  updateGrab();
  showPointer();
}

void SessionWindow::applyUse() {
  node_.use(computer_.key, use_);
}

// While the mouse is over the picture, both work there and not here.
void SessionWindow::updateGrab() {
  const bool hasFocus = (SDL_GetWindowFlags(window_.native()) & SDL_WINDOW_INPUT_FOCUS) != 0;
  keyboard_.turn(use_.control && computer_.mayControl == true && shown_ && hasFocus &&
                 overPicture_ && !overBar_);
}

void SessionWindow::showPointer() {
  if (pointer_ != computer_.pointer) {
    pointer_ = computer_.pointer;
    SDL_DestroyCursor(cursor_);
    cursor_ = pointer_ ? toCursor(*pointer_) : nullptr;
  }
  if (SDL_GetMouseFocus() == window_.native()) {
    const bool isTheirs = use_.control && overPicture_ && !overBar_ && cursor_ != nullptr;
    SDL_SetCursor(isTheirs ? cursor_ : SDL_GetDefaultCursor());
  }
}

SDL_FRect SessionWindow::place() const {
  int width = 0;
  int height = 0;
  SDL_GetWindowSize(window_.native(), &width, &height);
  if (!shown_) {
    return {0, 0, static_cast<float>(width), static_cast<float>(height)};
  }
  const auto wide = static_cast<float>(shown_->size().width);
  const auto high = static_cast<float>(shown_->size().height);
  const float scale = std::min(static_cast<float>(width) / wide, static_cast<float>(height) / high);
  return {(static_cast<float>(width) - wide * scale) / 2,
          (static_cast<float>(height) - high * scale) / 2, wide * scale, high * scale};
}

void SessionWindow::move(const float x, const float y) {
  const auto picture = place();
  node_.act(computer_.key,
            [place = session::Controller::Place{.screen = computer_.watched,
                                                .x = (x - picture.x) / picture.w,
                                                .y = (y - picture.y) / picture.h}](
                auto& session, auto& link) { session.controller().move(place, link); });
}

void SessionWindow::handle(const SDL_Event& event) {
  overBar_ = window_.handle(event);
  if (event.type == SDL_EVENT_MOUSE_MOTION) {
    const SDL_FPoint mouse{event.motion.x, event.motion.y};
    const auto picture = place();
    // A drag may go on outside.
    overPicture_ = event.motion.state != 0 || SDL_PointInRectFloat(&mouse, &picture);
  } else if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
    overPicture_ = false;
  }
  updateGrab();
  showPointer();
  if (!use_.control || overBar_) {
    return;
  }
  switch (event.type) {
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP:
    return keyboard_.handle(event.key);
  case SDL_EVENT_MOUSE_MOTION:
    if (overPicture_) {
      move(event.motion.x, event.motion.y);
    }
    return;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (const auto button = toButton(event.button.button); button && overPicture_) {
      move(event.button.x, event.button.y);
      node_.act(computer_.key, [button = *button, down = event.button.down,
                                clicks = event.button.clicks](auto& session, auto& link) {
        session.controller().button(button, down, clicks, link);
      });
    }
    return;
  case SDL_EVENT_MOUSE_WHEEL:
    node_.act(computer_.key, [by = toScroll(event.wheel)](auto& session, auto& link) {
      session.controller().scroll(by.right, by.down, by.smooth, link);
    });
    return;
  case SDL_EVENT_PINCH_BEGIN:
  case SDL_EVENT_PINCH_UPDATE:
  case SDL_EVENT_PINCH_END: {
    const auto phase = event.type == SDL_EVENT_PINCH_BEGIN    ? input::Phase::begin
                       : event.type == SDL_EVENT_PINCH_UPDATE ? input::Phase::change
                                                              : input::Phase::end;
    const double larger = phase == input::Phase::change ? event.pinch.scale - 1.0 : 0;
    node_.act(computer_.key, [phase, larger](auto& session, auto& link) {
      session.controller().pinch(phase, larger, link);
    });
    return;
  }
  default:
    return;
  }
}

bool SessionWindow::needsDrawing() {
  const std::lock_guard lock{mutex_};
  return next_ || window_.isRestless();
}

void SessionWindow::draw() {
  {
    const std::lock_guard lock{mutex_};
    if (auto next = std::exchange(next_, std::nullopt)) {
      texture_ = toTexture(window_.renderer(), *next, texture_);
      shown_ = std::move(next); // The texture needs it.
    }
  }
  window_.draw([this] { drawPicture(); }, [this] { drawBar(); });
}

void SessionWindow::drawPicture() {
  if (texture_ != nullptr) {
    auto where = place();
    const float density = SDL_GetWindowPixelDensity(window_.native());
    // Whole pixels, so that a picture of the same size stays sharp.
    where = {std::round(where.x * density), std::round(where.y * density),
             std::round(where.w * density), std::round(where.h * density)};
    SDL_RenderTexture(window_.renderer(), texture_, nullptr, &where);
  }
}

// A small handle at the top that opens when the mouse is over it, or for good when
// it is pressed.
void SessionWindow::drawBar() {
  const auto* const screen = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos({screen->WorkPos.x + screen->WorkSize.x / 2, screen->WorkPos.y},
                          ImGuiCond_Always, {0.5F, 0});
  ImGui::SetNextWindowBgAlpha(0.85F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{12, 6});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 9);
  ImGui::Begin("bar", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
  const auto delay = std::lround(static_cast<double>(computer_.delay.count()) / 1000);
  const auto status = computer_.stage != Stage::connected ? "Looking for " + computer_.name
                      : computer_.ours == Access::refused ? computer_.name + " refused"
                      : computer_.ours != Access::allowed
                          ? "Someone has to allow it on " + computer_.name
                          : computer_.name + ", " + std::to_string(delay) + " ms";
  // The name after ### stays the same, so that it is the same button.
  ImGui::PushStyleColor(ImGuiCol_Button, 0);
  if (ImGui::Button((status + "###status").c_str())) {
    staysOpen_ = !staysOpen_;
  }
  ImGui::PopStyleColor();
  const bool isOpen = staysOpen_ ||
                      ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows |
                                             ImGuiHoveredFlags_AllowWhenBlockedByPopup |
                                             ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) ||
                      ImGui::IsPopupOpen("screens");
  if (isOpen) {
    if (computer_.screens.size() > 1) {
      ImGui::SameLine();
      if (ImGui::Button("Screen")) {
        ImGui::OpenPopup("screens");
      }
      if (ImGui::BeginPopup("screens")) {
        for (const auto& each : computer_.screens) {
          ImGui::PushID(static_cast<int>(each.id));
          if (ImGui::Selectable(each.name.c_str(), each.id == computer_.watched)) {
            use_.screen = each.id;
            applyUse();
          }
          ImGui::PopID();
        }
        ImGui::EndPopup();
      }
    }
    const auto toggle = [&](const char* const text, bool& on) {
      ImGui::SameLine();
      if (ImGui::Checkbox(text, &on)) {
        applyUse();
      }
    };
    toggle("Control", use_.control);
    toggle("Sound", use_.listen);
    toggle("Microphone", use_.speak);
    ImGui::SameLine();
    const bool isFull = (SDL_GetWindowFlags(window_.native()) & SDL_WINDOW_FULLSCREEN) != 0;
    if (ImGui::Button(isFull ? "Window" : "Full screen")) {
      SDL_SetWindowFullscreen(window_.native(), !isFull);
    }
    ImGui::SameLine();
    if (ImGui::Button("End")) {
      node_.stopUsing(computer_.key);
    }
#ifdef __APPLE__
    ImGui::TextDisabled("Control, Option and Escape give the keyboard back to this Mac.");
#else
    ImGui::TextDisabled("Control, Alt and Escape give the keyboard back to this computer.");
#endif
    if (computer_.mayControl == false) {
      ImGui::TextDisabled("%s has to allow kapc to use its mouse and keyboard.",
                          computer_.name.c_str());
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
}

} // namespace app
