#include <input/keys.hpp>

#include <algorithm>
#include <iterator>

namespace input {
namespace {

constexpr int kNone = -1;

struct Row {
  Key key;
  int mac;     // kVK_ in Carbon's Events.h, or NX_KEYTYPE_ in ev_keymap.h
  int windows; // Scan code set 1, with 0xE0 in front of some
  int evdev;   // KEY_ in input-event-codes.h
};

// clang-format off
constexpr Row kRows[]{
    {0x70004, 0, 0x1E, 30}, // A
    {0x70005, 11, 0x30, 48}, // B
    {0x70006, 8, 0x2E, 46}, // C
    {0x70007, 2, 0x20, 32}, // D
    {0x70008, 14, 0x12, 18}, // E
    {0x70009, 3, 0x21, 33}, // F
    {0x7000A, 5, 0x22, 34}, // G
    {0x7000B, 4, 0x23, 35}, // H
    {0x7000C, 34, 0x17, 23}, // I
    {0x7000D, 38, 0x24, 36}, // J
    {0x7000E, 40, 0x25, 37}, // K
    {0x7000F, 37, 0x26, 38}, // L
    {0x70010, 46, 0x32, 50}, // M
    {0x70011, 45, 0x31, 49}, // N
    {0x70012, 31, 0x18, 24}, // O
    {0x70013, 35, 0x19, 25}, // P
    {0x70014, 12, 0x10, 16}, // Q
    {0x70015, 15, 0x13, 19}, // R
    {0x70016, 1, 0x1F, 31}, // S
    {0x70017, 17, 0x14, 20}, // T
    {0x70018, 32, 0x16, 22}, // U
    {0x70019, 9, 0x2F, 47}, // V
    {0x7001A, 13, 0x11, 17}, // W
    {0x7001B, 7, 0x2D, 45}, // X
    {0x7001C, 16, 0x15, 21}, // Y
    {0x7001D, 6, 0x2C, 44}, // Z
    {0x7001E, 18, 0x02, 2}, // 1
    {0x7001F, 19, 0x03, 3}, // 2
    {0x70020, 20, 0x04, 4}, // 3
    {0x70021, 21, 0x05, 5}, // 4
    {0x70022, 23, 0x06, 6}, // 5
    {0x70023, 22, 0x07, 7}, // 6
    {0x70024, 26, 0x08, 8}, // 7
    {0x70025, 28, 0x09, 9}, // 8
    {0x70026, 25, 0x0A, 10}, // 9
    {0x70027, 29, 0x0B, 11}, // 0
    {0x70028, 36, 0x1C, 28}, // Enter
    {0x70029, 53, 0x01, 1}, // Escape
    {0x7002A, 51, 0x0E, 14}, // Backspace
    {0x7002B, 48, 0x0F, 15}, // Tab
    {0x7002C, 49, 0x39, 57}, // Space
    {0x7002D, 27, 0x0C, 12}, // -
    {0x7002E, 24, 0x0D, 13}, // =
    {0x7002F, 33, 0x1A, 26}, // [
    {0x70030, 30, 0x1B, 27}, // ]
    {0x70031, 42, 0x2B, 43}, // Backslash
    {0x70033, 41, 0x27, 39}, // ;
    {0x70034, 39, 0x28, 40}, // '
    {0x70035, 50, 0x29, 41}, // `
    {0x70036, 43, 0x33, 51}, // ,
    {0x70037, 47, 0x34, 52}, // .
    {0x70038, 44, 0x35, 53}, // /
    {0x70039, 57, 0x3A, 58}, // Caps Lock
    {0x7003A, 122, 0x3B, 59}, // F1
    {0x7003B, 120, 0x3C, 60}, // F2
    {0x7003C, 99, 0x3D, 61}, // F3
    {0x7003D, 118, 0x3E, 62}, // F4
    {0x7003E, 96, 0x3F, 63}, // F5
    {0x7003F, 97, 0x40, 64}, // F6
    {0x70040, 98, 0x41, 65}, // F7
    {0x70041, 100, 0x42, 66}, // F8
    {0x70042, 101, 0x43, 67}, // F9
    {0x70043, 109, 0x44, 68}, // F10
    {0x70044, 103, 0x57, 87}, // F11
    {0x70045, 111, 0x58, 88}, // F12
    {0x70046, kNone, 0xE037, 99}, // Print Screen
    {0x70047, kNone, 0x46, 70}, // Scroll Lock
    {0x70048, kNone, 0xE045, 119}, // Pause
    {0x70049, 114, 0xE052, 110}, // Insert, Help on a Mac
    {0x7004A, 115, 0xE047, 102}, // Home
    {0x7004B, 116, 0xE049, 104}, // Page Up
    {0x7004C, 117, 0xE053, 111}, // Delete
    {0x7004D, 119, 0xE04F, 107}, // End
    {0x7004E, 121, 0xE051, 109}, // Page Down
    {0x7004F, 124, 0xE04D, 106}, // Right
    {0x70050, 123, 0xE04B, 105}, // Left
    {0x70051, 125, 0xE050, 108}, // Down
    {0x70052, 126, 0xE048, 103}, // Up
    {0x70053, 71, 0x45, 69}, // Num Lock, Clear on a Mac
    {0x70054, 75, 0xE035, 98}, // Keypad /
    {0x70055, 67, 0x37, 55}, // Keypad *
    {0x70056, 78, 0x4A, 74}, // Keypad -
    {0x70057, 69, 0x4E, 78}, // Keypad +
    {0x70058, 76, 0xE01C, 96}, // Keypad Enter
    {0x70059, 83, 0x4F, 79}, // Keypad 1
    {0x7005A, 84, 0x50, 80}, // Keypad 2
    {0x7005B, 85, 0x51, 81}, // Keypad 3
    {0x7005C, 86, 0x4B, 75}, // Keypad 4
    {0x7005D, 87, 0x4C, 76}, // Keypad 5
    {0x7005E, 88, 0x4D, 77}, // Keypad 6
    {0x7005F, 89, 0x47, 71}, // Keypad 7
    {0x70060, 91, 0x48, 72}, // Keypad 8
    {0x70061, 92, 0x49, 73}, // Keypad 9
    {0x70062, 82, 0x52, 82}, // Keypad 0
    {0x70063, 65, 0x53, 83}, // Keypad .
    {0x70064, 10, 0x56, 86}, // Next to left Shift on European keyboards
    {0x70065, kNone, 0xE05D, 127}, // Menu
    {0x70067, 81, kNone, 117}, // Keypad =
    {0x70085, 95, 0x7E, 121}, // Keypad , in Brazil
    {0x70087, 94, 0x73, 89}, // Next to right Shift in Japan and Brazil
    {0x70088, kNone, 0x70, 93}, // Katakana and Hiragana
    {0x70089, 93, 0x7D, 124}, // Yen
    {0x7008A, kNone, 0x79, 92}, // Henkan
    {0x7008B, kNone, 0x7B, 94}, // Muhenkan
    {0x70090, 104, 0xF2, 122}, // Hangul, Kana on a Mac
    {0x70091, 102, 0xF1, 123}, // Hanja, Eisu on a Mac
    {0x70068, 105, 0x64, 183}, // F13
    {0x70069, 107, 0x65, 184}, // F14
    {0x7006A, 113, 0x66, 185}, // F15
    {0x7006B, 106, 0x67, 186}, // F16
    {0x7006C, 64, 0x68, 187}, // F17
    {0x7006D, 79, 0x69, 188}, // F18
    {0x7006E, 80, 0x6A, 189}, // F19
    {0x7006F, 90, 0x6B, 190}, // F20
    {0x70070, kNone, 0x6C, 191}, // F21
    {0x70071, kNone, 0x6D, 192}, // F22
    {0x70072, kNone, 0x6E, 193}, // F23
    {0x70073, kNone, 0x76, 194}, // F24
    {0x700E0, 59, 0x1D, 29}, // Left Control
    {0x700E1, 56, 0x2A, 42}, // Left Shift
    {0x700E2, 58, 0x38, 56}, // Left Option or Alt
    {0x700E3, 55, 0xE05B, 125}, // Left Command or Windows
    {0x700E4, 62, 0xE01D, 97}, // Right Control
    {0x700E5, 60, 0x36, 54}, // Right Shift
    {0x700E6, 61, 0xE038, 100}, // Right Option or Alt
    {0x700E7, 54, 0xE05C, 126}, // Right Command or Windows
    {0xC00E9, 0 | kMedia, 0xE030, 115}, // Volume Up
    {0xC00EA, 1 | kMedia, 0xE02E, 114}, // Volume Down
    {0xC00E2, 7 | kMedia, 0xE020, 113}, // Mute
    {0xC00CD, 16 | kMedia, 0xE022, 164}, // Play or pause
    {0xC00B5, 17 | kMedia, 0xE019, 163}, // Next track
    {0xC00B6, 18 | kMedia, 0xE010, 165}, // Previous track
    {0xC00B7, kNone, 0xE024, 166}, // Stop
    {0xC0223, kNone, 0xE032, 172}, // Browser, home
    {0xC0224, kNone, 0xE06A, 158}, // Browser, back
    {0xC0225, kNone, 0xE069, 159}, // Browser, forward
    {0xC0192, kNone, 0xE021, 140}, // Calculator
    {0xC018A, kNone, 0xE06C, 155}, // Mail
    {0xC006F, 2 | kMedia, kNone, 225}, // Brighter screen
    {0xC0070, 3 | kMedia, kNone, 224}, // Darker screen
};
// clang-format on

#if defined(__APPLE__)
constexpr auto kColumn = &Row::mac;
#elif defined(_WIN32)
constexpr auto kColumn = &Row::windows;
#else
constexpr auto kColumn = &Row::evdev;
#endif

} // namespace

std::optional<int> toCode(const Key key) {
  const auto* const row = std::ranges::find(kRows, key, &Row::key);
  return row == std::end(kRows) || row->*kColumn == kNone ? std::nullopt
                                                          : std::optional{row->*kColumn};
}

std::optional<Key> toKey(const int code) {
  const auto* const row = std::ranges::find(kRows, code, kColumn);
  return row == std::end(kRows) || code == kNone ? std::nullopt : std::optional{row->key};
}

} // namespace input
