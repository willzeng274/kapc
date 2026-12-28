#include <input/key_guard.hpp>

namespace input {

struct KeyGuard::State {};

KeyGuard::KeyGuard() = default;
KeyGuard::~KeyGuard() = default;

void KeyGuard::watch(int) {}

} // namespace input
