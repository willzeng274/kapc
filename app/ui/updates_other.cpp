#include "updates.hpp"

// There, whatever installed kapc also updates it.
namespace ui {

struct Updates::Native {};

Updates::Updates(IsIdle isIdle, QObject* const parent)
    : QObject{parent}, isIdle_{std::move(isIdle)} {}
Updates::~Updates() = default;

bool Updates::isAutomatic() const {
  return false;
}
void Updates::setAutomatic(bool /*on*/) {}
void Updates::look() {}

} // namespace ui
