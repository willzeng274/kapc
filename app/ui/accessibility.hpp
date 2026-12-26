#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace app {

// Tells screen readers, and programs that use others, what is in a window. ImGui
// only draws. But it reports every button and field while it does, for tests, and
// that is enough.
class Accessibility {
public:
  // The window must not have been visible yet.
  Accessibility(SDL_Window* window, ImGuiContext* context);
  ~Accessibility();
  Accessibility(const Accessibility&) = delete;
  Accessibility& operator=(const Accessibility&) = delete;

  // Around each frame of ImGui.
  void begin();
  void end();

  // What the last item says, when ImGui does not know it. For text, and for
  // buttons without any.
  static void name(const std::string& text);
  // What is in the last field.
  static void value(const std::string& text);

  struct Item {
    std::uint64_t id{};
    ImVec4 box;
    std::string name;
    std::string value;
    enum class Kind : std::uint8_t { text, button, checkbox, field } kind{};
    bool checked{};
    bool operator==(const Item& other) const;
  };
  // For the functions that ImGui calls.
  void add(std::uint64_t id, const ImVec4& box);
  void describe(std::uint64_t id, const char* label, Item::Kind kind, bool checked);

private:
  struct Adapter; // Of the system.

  ImGuiContext* context_;
  std::vector<Item> items_;
  std::vector<Item> told_;
  ImVec4 lastBox_{};
  std::uint64_t texts_{};

  std::mutex mutex_; // For the next one.
  std::vector<ImGuiID> pressed_;

  std::unique_ptr<Adapter> adapter_;
};

} // namespace app
