#include <clipboard/clipboard.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <span>
#include <string_view>

namespace clipboard {
namespace {

// What others use. Everything else only makes sense inside one program.
constexpr std::array<const char*, 3> kTypes{"text/html", "text/rtf", "image/png"};
constexpr const char* kText = "text/plain";
// Other names for the same. X11 programs only know the second one.
constexpr std::array<const char*, 2> kTextToo{"text/plain;charset=utf-8", "UTF8_STRING"};
// Files, as a list of places on this computer.
constexpr const char* kFiles = "text/uri-list";
// Set by password managers on Linux.
constexpr const char* kSecret = "x-kde-passwordManagerHint";

std::vector<std::byte> toBytes(const void* const data, const std::size_t size) {
  const auto* const start = static_cast<const std::byte*>(data);
  return {start, start + size};
}

std::vector<std::byte> read(const char* const type) {
  std::size_t size = 0;
  void* const data = SDL_GetClipboardData(type, &size);
  auto bytes = toBytes(data, data == nullptr ? 0 : size);
  SDL_free(data);
  return bytes;
}

// Pictures are PNG here, but many programs on Windows only know BMP.
std::vector<std::byte> convert(const std::span<const std::byte> bytes,
                               SDL_Surface* (*const load)(SDL_IOStream*, bool),
                               bool (*const save)(SDL_Surface*, SDL_IOStream*, bool)) {
  std::vector<std::byte> result;
  SDL_Surface* const picture = load(SDL_IOFromConstMem(bytes.data(), bytes.size()), true);
  SDL_IOStream* const out = SDL_IOFromDynamicMem();
  if (picture != nullptr && save(picture, out, false)) {
    const auto size = static_cast<std::size_t>(SDL_TellIO(out));
    result = toBytes(SDL_GetPointerProperty(SDL_GetIOProperties(out),
                                            SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, nullptr),
                     size);
  }
  SDL_DestroySurface(picture);
  SDL_CloseIO(out);
  return result;
}

} // namespace

struct Clipboard::State {
  std::atomic<bool> changed{};

  static bool onEvent(void* const context, SDL_Event* const event) {
    if (event->type == SDL_EVENT_CLIPBOARD_UPDATE && !event->clipboard.owner) {
      static_cast<State*>(context)->changed = true;
    }
    return true;
  }
};

Clipboard::Clipboard(const std::string&) : state_{std::make_unique<State>()} {
  SDL_AddEventWatch(&State::onEvent, state_.get());
}
Clipboard::~Clipboard() {
  SDL_RemoveEventWatch(&State::onEvent, state_.get());
}

std::optional<Content> Clipboard::changed() {
  if (!state_->changed.exchange(false) || SDL_HasClipboardData(kFiles) ||
      SDL_HasClipboardData(kSecret)) {
    return std::nullopt;
  }
  Item item;
  std::size_t size = 0;
  const auto add = [&](const char* const type, std::vector<std::byte> bytes) {
    size += bytes.size();
    if (!bytes.empty()) {
      item.push_back({type, std::move(bytes)});
    }
  };
  if (SDL_HasClipboardText()) {
    char* const text = SDL_GetClipboardText();
    add(kText, toBytes(text, SDL_strlen(text)));
    SDL_free(text);
  }
  for (const char* const type : kTypes) {
    if (SDL_HasClipboardData(type)) {
      add(type, read(type));
    }
  }
  if (item.empty() && SDL_HasClipboardData("image/bmp")) {
    add("image/png", convert(read("image/bmp"), SDL_LoadBMP_IO, SDL_SavePNG_IO));
  }
  return item.empty() || size > kMostBytes ? std::nullopt : std::optional{Content{std::move(item)}};
}

void Clipboard::write(const Content& content) {
  // Only macOS has several items at once.
  if (content.empty()) {
    return;
  }
  auto held = std::make_unique<Item>();
  for (const auto& form : content.front()) {
    if (form.type == kText) {
      held->push_back(form);
      for (const char* const name : kTextToo) {
        held->push_back({name, form.bytes});
      }
    } else if (std::ranges::find(kTypes, std::string_view{form.type}) != kTypes.end()) {
      held->push_back(form);
    }
    if (form.type == "image/png") {
      held->push_back({"image/bmp", convert(form.bytes, SDL_LoadPNG_IO, SDL_SaveBMP_IO)});
    }
  }
  if (held->empty()) {
    return;
  }
  std::vector<const char*> types;
  for (const auto& form : *held) {
    types.push_back(form.type.c_str());
  }
  const auto give = [](void* const context, const char* const type,
                       std::size_t* const size) -> const void* {
    const auto& item = *static_cast<const Item*>(context);
    const auto form =
        type == nullptr ? item.end() : std::ranges::find(item, std::string_view{type}, &Form::type);
    *size = form == item.end() ? 0 : form->bytes.size();
    return form == item.end() ? nullptr : form->bytes.data();
  };
  const auto release = [](void* const context) { delete static_cast<Item*>(context); };
  SDL_SetClipboardData(give, release, held.release(), types.data(), types.size());
}

} // namespace clipboard
