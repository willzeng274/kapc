#pragma once

#include "accessibility.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <functional>
#include <memory>
#include <string>

namespace app {

struct Theme {
  static constexpr ImU32 kCanvas = IM_COL32(0x10, 0x10, 0x12, 0xFF);
  static constexpr ImU32 kPanel = IM_COL32(0x19, 0x1A, 0x1D, 0xFF);
  static constexpr ImU32 kRaised = IM_COL32(0x26, 0x27, 0x2B, 0xFF);
  static constexpr ImU32 kHover = IM_COL32(0x32, 0x33, 0x38, 0xFF);
  static constexpr ImU32 kText = IM_COL32(0xF2, 0xF2, 0xF0, 0xFF);
  static constexpr ImU32 kQuiet = IM_COL32(0x9A, 0x9A, 0x9E, 0xFF);
  static constexpr ImU32 kAccent = IM_COL32(0x0A, 0x84, 0xFF, 0xFF);
  static constexpr ImU32 kGood = IM_COL32(0x30, 0xD1, 0x58, 0xFF);
  static constexpr ImU32 kBusy = IM_COL32(0xFF, 0x9F, 0x0A, 0xFF);
  static constexpr ImU32 kBad = IM_COL32(0xFF, 0x45, 0x3A, 0xFF);

  static constexpr float kFont = 14;
  static constexpr float kTitle = 20;
  static constexpr float kCode = 40;
};

// A window of the system with its own ImGui in it. Only draws when asked to.
class Window {
public:
  Window(const std::string& title, int width, int height, SDL_WindowFlags flags = 0);
  ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  [[nodiscard]] SDL_Window* native() const { return window_; }
  [[nodiscard]] SDL_Renderer* renderer() const { return renderer_; }
  [[nodiscard]] SDL_WindowID id() const { return SDL_GetWindowID(window_); }
  [[nodiscard]] bool isVisible() const;

  // True if ImGui wants the event for itself.
  bool handle(const SDL_Event& event);
  // under is drawn before ImGui. Nobody sees it before present.
  void draw(const std::function<void()>& under, const std::function<void()>& content);
  void present() { SDL_RenderPresent(renderer_); }
  // Something is still moving, so draw again soon.
  [[nodiscard]] bool isRestless() const { return again_ > 0; }

private:
  SDL_Window* window_{};
  SDL_Renderer* renderer_{};
  ImGuiContext* context_{};
  std::unique_ptr<Accessibility> accessibility_;
  int again_{};
};

} // namespace app
