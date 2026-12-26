#include "window.hpp"

#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <system_error>

namespace app {
namespace {

// The font that the rest of the system uses. The first that exists.
constexpr std::array kFonts{
    "/System/Library/Fonts/SFNS.ttf",
    "C:\\Windows\\Fonts\\segoeui.ttf",
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
};

// ImGui needs some frames after an event until everything has its place.
constexpr int kFramesAfterEvent = 3;

void setStyle() {
  auto& style = ImGui::GetStyle();
  ImGui::StyleColorsDark();
  style.WindowPadding = {20, 18};
  style.FramePadding = {12, 7};
  style.ItemSpacing = {10, 10};
  style.ItemInnerSpacing = {8, 6};
  style.FrameRounding = 7;
  style.ChildRounding = 10;
  style.PopupRounding = 10;
  style.GrabRounding = 7;
  style.ScrollbarRounding = 7;
  style.ScrollbarSize = 10;
  style.WindowBorderSize = 0;
  style.ChildBorderSize = 0;
  style.PopupBorderSize = 0;
  const auto set = [&](const ImGuiCol which, const ImU32 colour) {
    style.Colors[which] = ImGui::ColorConvertU32ToFloat4(colour);
  };
  set(ImGuiCol_WindowBg, Theme::kCanvas);
  set(ImGuiCol_ChildBg, Theme::kPanel);
  set(ImGuiCol_PopupBg, Theme::kPanel);
  set(ImGuiCol_Text, Theme::kText);
  set(ImGuiCol_TextDisabled, Theme::kQuiet);
  set(ImGuiCol_FrameBg, Theme::kRaised);
  set(ImGuiCol_FrameBgHovered, Theme::kHover);
  set(ImGuiCol_FrameBgActive, Theme::kHover);
  set(ImGuiCol_Button, Theme::kRaised);
  set(ImGuiCol_ButtonHovered, Theme::kHover);
  set(ImGuiCol_ButtonActive, Theme::kHover);
  set(ImGuiCol_Header, Theme::kHover);
  set(ImGuiCol_HeaderHovered, Theme::kHover);
  set(ImGuiCol_HeaderActive, Theme::kHover);
  set(ImGuiCol_CheckMark, Theme::kAccent);
  set(ImGuiCol_PlotHistogram, Theme::kAccent);
  set(ImGuiCol_ScrollbarBg, 0);
}

} // namespace

Window::Window(const std::string& title, const int width, const int height,
               const SDL_WindowFlags flags) {
  window_ = SDL_CreateWindow(title.c_str(), width, height,
                             flags | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                 SDL_WINDOW_RESIZABLE);
  renderer_ = window_ == nullptr ? nullptr : SDL_CreateRenderer(window_, nullptr);
  if (renderer_ == nullptr) {
    SDL_DestroyWindow(window_);
    throw std::runtime_error{std::string{"cannot open a window: "} + SDL_GetError()};
  }
  SDL_SetRenderVSync(renderer_, 1);

  auto* const before = ImGui::GetCurrentContext();
  context_ = ImGui::CreateContext();
  ImGui::SetCurrentContext(context_);
  auto& io = ImGui::GetIO();
  io.IniFilename = nullptr; // The windows look the same every time.
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  for (const auto* const font : kFonts) {
    std::error_code ignored;
    if (std::filesystem::exists(font, ignored)) {
      io.Fonts->AddFontFromFileTTF(font);
      break;
    }
  }
  setStyle();
  ImGui::GetStyle().FontSizeBase = Theme::kFont;
  ImGui_ImplSDL3_InitForSDLRenderer(window_, renderer_);
  ImGui_ImplSDLRenderer3_Init(renderer_);
  ImGui::SetCurrentContext(before);
  accessibility_ = std::make_unique<Accessibility>(window_, context_);
  if ((flags & SDL_WINDOW_HIDDEN) == 0) {
    SDL_ShowWindow(window_);
  }
}

Window::~Window() {
  accessibility_.reset();
  auto* const before = ImGui::GetCurrentContext();
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext(context_);
  ImGui::SetCurrentContext(before == context_ ? nullptr : before);
  SDL_DestroyRenderer(renderer_);
  SDL_DestroyWindow(window_);
}

bool Window::isVisible() const {
  return (SDL_GetWindowFlags(window_) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)) == 0;
}

bool Window::handle(const SDL_Event& event) {
  ImGui::SetCurrentContext(context_);
  again_ = kFramesAfterEvent;
  ImGui_ImplSDL3_ProcessEvent(&event);
  const auto& io = ImGui::GetIO();
  const bool isKey = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP;
  return isKey ? io.WantCaptureKeyboard : io.WantCaptureMouse;
}

void Window::draw(const std::function<void()>& under, const std::function<void()>& content) {
  ImGui::SetCurrentContext(context_);
  again_ = again_ > 0 ? again_ - 1 : 0;
  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  accessibility_->begin();
  ImGui::NewFrame();
  content();
  ImGui::Render();
  accessibility_->end();
  const auto scale = ImGui::GetIO().DisplayFramebufferScale;
  SDL_SetRenderScale(renderer_, 1, 1);
  SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
  SDL_RenderClear(renderer_);
  under();
  SDL_SetRenderScale(renderer_, scale.x, scale.y);
  ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
}

} // namespace app
