#include "remote_screen.hpp"

#include "keys.hpp"
#include "picture_node.hpp"
#include "pointer_image.hpp"

#include <QGuiApplication>
#include <QNativeGestureEvent>
#include <QPixmap>
#include <QQuickWindow>
#include <QStyleHints>

#include <algorithm>
#include <cmath>
#include <ranges>
#include <utility>

namespace ui {
namespace {

std::optional<input::Button> toButton(const Qt::MouseButton button) {
  switch (button) {
  case Qt::LeftButton:
    return input::Button::left;
  case Qt::RightButton:
    return input::Button::right;
  case Qt::MiddleButton:
    return input::Button::middle;
  case Qt::BackButton:
    return input::Button::back;
  case Qt::ForwardButton:
    return input::Button::forward;
  default:
    return std::nullopt;
  }
}

QCursor toCursor(const desktop::Pointer& pointer) {
  return QCursor{QPixmap::fromImage(toImage(pointer)), pointer.left / pointer.scale,
                 pointer.top / pointer.scale};
}

} // namespace

RemoteScreen* RemoteScreen::holder_{};

RemoteScreen::RemoteScreen(QQuickItem* const parent) : QQuickItem{parent} {
  setFlag(ItemHasContents);
  setAcceptedMouseButtons(Qt::AllButtons);
  setAcceptHoverEvents(true);
  keyboard_ = std::make_unique<app::Keyboard>(
      [this](const input::Key key, const bool down) {
        keysTo_([key, down](auto& controller, auto& link) { controller.key(key, down, link); });
      },
      [this](const app::Action action) {
        QMetaObject::invokeMethod(this, [this, action] {
          if (program_) {
            program_->act(action);
          }
        });
      });
}

RemoteScreen::~RemoteScreen() {
  setHolding(false);
}

view::Device* RemoteScreen::device() const {
  return device_;
}

void RemoteScreen::setProgram(view::Program* const program) {
  if (program == program_) {
    return;
  }
  program_ = program;
  const auto follow = [this] {
    auto* const next = program_ ? program_->used() : nullptr;
    if (next != device_) {
      if (device_) {
        disconnect(device_, nullptr, this, nullptr);
        device_->setDriven(false);
      }
      releaseButtons(); // While it still knows where they are down, as the keys.
      setHolding(false);
      isDriving_ = false;
      isTold_ = false;
      device_ = next;
      shown_.reset();
      updateSize();
      wantsToDrive_ = true; // Whoever begins to use a computer wants to use it.
      if (device_) {
        connect(device_, &view::Device::driveAsked, this, &RemoteScreen::drive);
        connect(device_, &view::Device::changed, this, &RemoteScreen::follow);
        connect(device_, &view::Device::pictureCame, this, &RemoteScreen::show);
      }
    }
    this->follow();
  };
  connect(program, &view::Program::changed, this, follow);
  connect(program->preferences(), &view::Preferences::changed, this,
          [this] { keyboard_->setShortcuts(program_->preferences()->settings().shortcuts); });
  keyboard_->setShortcuts(program->preferences()->settings().shortcuts);
  follow();
  emit programChanged();
}

void RemoteScreen::updateSize() {
  QSize next;
  if (shown_ && device_) {
    const QSize picture{shown_->size().width, shown_->size().height};
    const auto hasShapeOf = [&](const QSize screen) {
      // Encoders round to even sizes.
      constexpr int kRounding = 2;
      const auto fits = screen.scaled(picture, Qt::KeepAspectRatio);
      return !screen.isEmpty() && picture.width() - fits.width() <= kRounding &&
             picture.height() - fits.height() <= kRounding;
    };
    const auto& computer = device_->computer();
    const auto screen = std::ranges::find(computer.screens, computer.watched, &video::Screen::id);
    const auto wanted = screen == computer.screens.end()
                            ? QSize{}
                            : QSize{screen->pixels.width, screen->pixels.height};
    // Just after a change of the screen this is still a picture of the one before.
    next = hasShapeOf(wanted) ? wanted : hasShapeOf(size_) ? size_ : picture;
  }
  if (next != size_) {
    size_ = next;
    emit pictureSizeChanged();
  }
}

// ---- the picture ----

void RemoteScreen::show(const video::Picture& picture) {
  const bool isFirst = !shown_;
  shown_ = picture;
  isNew_ = true;
  QQuickItem::update();
  updateSize();
  if (isFirst) {
    follow();
  }
}

QSGNode* RemoteScreen::updatePaintNode(QSGNode* const before, UpdatePaintNodeData*) {
  if (!shown_) {
    delete before;
    return nullptr;
  }
  auto* node = static_cast<PictureNode*>(before);
  if (node == nullptr || isNew_) {
    node = node == nullptr ? new PictureNode : node;
    node->show(*shown_);
    isNew_ = false;
  }
  node->setPlace(boundingRect());
  return node;
}

void RemoteScreen::geometryChange(const QRectF& now, const QRectF& before) {
  QQuickItem::geometryChange(now, before);
  QQuickItem::update();
  setFence();
}

void RemoteScreen::itemChange(const ItemChange change, const ItemChangeData& data) {
  QQuickItem::itemChange(change, data);
  if (change == ItemSceneChange && data.window != nullptr) {
    connect(data.window, &QWindow::activeChanged, this, &RemoteScreen::follow);
    connect(data.window, &QWindow::xChanged, this, &RemoteScreen::follow);
    connect(data.window, &QWindow::yChanged, this, &RemoteScreen::follow);
  }
  if (change == ItemActiveFocusHasChanged && !data.boolValue && isDriving_) {
    wantsToDrive_ = false; // Someone wants to write somewhere else, such as a message.
  }
  if (change == ItemSceneChange || change == ItemVisibleHasChanged ||
      change == ItemActiveFocusHasChanged) {
    follow();
  }
}

// ---- who the mouse and the keyboard are for ----

bool RemoteScreen::canControl() const {
  return device_ && device_->controls() && device_->mayControl() && shown_ &&
         device_->state() == view::Device::State::Shown && isVisible() && window() != nullptr;
}

void RemoteScreen::follow() {
  updateSize();
  if (!canControl()) {
    releaseButtons();
  }
  holdMouse();
  const bool isActive = window() != nullptr && window()->isActive();
  if (isDriving_ && !isActive) {
    wantsToDrive_ = false; // Someone went to another program, and needs both there.
  }
  if (const bool drives = wantsToDrive_ && canControl() && isActive;
      std::exchange(isDriving_, drives) != drives) {
    if (drives) {
      forceActiveFocus();
      if (!std::exchange(isTold_, true)) {
        program_->say(tr("You control %1. %2 gives your mouse and keyboard back.")
                          .arg(device_->name(), shortcutBack()));
      }
    } else {
      releaseButtons();
    }
  }
  setHolding(isDriving_ && device_->hasKeys());
  setFence();
  showPointer();
  if (device_) {
    device_->setDriven(isDriving_); // Calls this again.
  }
}

void RemoteScreen::drive() {
  wantsToDrive_ = true;
  if (window() != nullptr && !window()->isActive()) {
    window()->requestActivate();
  }
  follow();
}

void RemoteScreen::setFence() {
  std::optional<input::MouseFence::Area> next;
  if (isDriving_ && device_->hasMouse() && !hold_ && width() >= 1 && height() >= 1) {
    const auto start = mapToGlobal(QPointF{});
#ifdef __APPLE__
    next = {.left = start.x(), .top = start.y(), .width = width(), .height = height()};
#else
    // Qt makes everything smaller on a screen with many pixels, but not where that begins.
    const auto origin = QPointF{window()->screen()->geometry().topLeft()};
    const auto scale = window()->devicePixelRatio();
    const auto place = origin + (start - origin) * scale;
    next = {
        .left = place.x(), .top = place.y(), .width = width() * scale, .height = height() * scale};
#endif
  }
  if (next == fenced_) {
    return;
  }
  fenced_ = next;
  fence_.reset();
  if (next) {
    fence_ = std::make_unique<input::MouseFence>(
        *next, [this, area = *next](const double x, const double y) {
          const QPointF part{(x - area.left) / area.width, (y - area.top) / area.height};
          QMetaObject::invokeMethod(this, [this, part] {
            if (fence_) {
              move({part.x() * width(), part.y() * height()});
            }
          });
        });
  }
}

void RemoteScreen::holdMouse() {
  const bool isWanted = canControl() && device_->holdsMouse();
  if (isWanted && !window()->isActive()) {
    if (hold_) { // Someone went to another program, and needs the mouse there.
      hold_.reset();
      return device_->setHoldsMouse(false); // Calls follow again.
    }
    return window()->requestActivate();
  }
  if (isWanted == (hold_ != nullptr)) {
    return;
  }
  if (!isWanted) {
    hold_.reset();
    return;
  }
  releaseButtons();
  const auto middle = mapToGlobal(QPointF{width() / 2, height() / 2});
  hold_ = std::make_unique<input::MouseHold>(
      middle.x(), middle.y(),
      [send = device_->controller()](const double right, const double down) {
        send([right, down](auto& controller, auto& link) { controller.moveBy(right, down, link); });
      });
  program_->say(tr("The mouse is held for a game. %1 gives it back.").arg(shortcutBack()));
}

QString RemoteScreen::shortcutBack() const {
  const auto& shortcuts = program_->preferences()->settings().shortcuts;
  return QString::fromStdString(toText(shortcuts[static_cast<std::size_t>(app::Action::control)]));
}

void RemoteScreen::setHolding(const bool on) {
  if (on == (holder_ == this)) {
    return;
  }
  holder_ = on ? this : nullptr;
  if (on) {
    keysTo_ = device_->controller();
    if (const auto locks = input::currentLocks()) {
      setLocks(*locks);
    }
  }
#if defined(__APPLE__) || defined(_WIN32)
  grab_.reset();
  if (const auto swipe = std::exchange(swiping_, std::nullopt)) { // Not left half done there.
    keysTo_([isVertical = swipe->isVertical](auto& controller, auto& link) {
      controller.swipe({.phase = input::SwipeMove::Phase::end, .isVertical = isVertical}, link);
    });
  }
  if (on) {
    const auto status =
        device_->computer().about ? device_->computer().about->status : desktop::Status{};
    const auto follow = [this](const input::SwipeMove& move) {
      swiping_ = move.phase == input::SwipeMove::Phase::end ? std::nullopt : std::optional{move};
      keysTo_([move](auto& controller, auto& link) { controller.swipe(move, link); });
    };
    const auto press = [this, system = status.system,
                        reader = input::SwipeReader{}](const input::SwipeMove& move) mutable {
      const auto swipe = reader.read(move);
      const auto keys = swipe ? input::shortcutFor(*swipe, system) : std::vector<input::Key>{};
      for (const auto key : keys) {
        keyboard_->press(key, true);
      }
      for (const auto key : keys | std::views::reverse) {
        keyboard_->press(key, false);
      }
    };
    // Where neither is possible, swipes work here.
    const bool hasShortcut = !input::shortcutFor(input::Swipe::up, status.system).empty();
    grab_ = std::make_unique<input::KeyGrab>(
        [this](const input::Key key, const bool down) { keyboard_->press(key, down); },
        status.followsSwipes ? input::KeyGrab::OnSwipe{follow}
        : hasShortcut        ? input::KeyGrab::OnSwipe{press}
                             : nullptr);
  }
#else
  grab_ = on && window() != nullptr ? std::make_unique<KeyGrab>(*window()) : nullptr;
#endif
  if (static bool isTold = false; grab_ && !grab_->works() && !std::exchange(isTold, true)) {
    program_->say(
        tr("Your system keeps some keys for itself, such as the one that switches apps."));
  }
  if (!on) {
    keyboard_->releaseAll();
    locks_.reset();
  }
}

void RemoteScreen::setLocks(const input::Locks& locks) {
  if (std::exchange(locks_, locks) != locks) {
    keysTo_([locks](auto& controller, auto& link) { controller.setLocks(locks, link); });
  }
}

// With the mouse there is exactly one: that of this computer, which looks like the other one, or
// the other one, wherever that is. Without it, both can be seen, because this one is still used
// here.
void RemoteScreen::showPointer() {
  const bool isShown =
      device_ && shown_ && device_->state() == view::Device::State::Shown && isVisible();
  if (!isShown) {
    otherPointer_.reset();
    setPointer(Cursor::ofSystem);
    emit pointerChanged();
    return;
  }
  const auto& computer = device_->computer();
  const auto& there = computer.pointerAt;
  const bool hasMouse = isDriving_ && device_->hasMouse();
  constexpr std::chrono::milliseconds kUntilTold{100}; // How long it takes to come back to here.
  const bool isOurs = hasMouse && !hold_ &&
                      (!there || there->isOurs ||
                       (sinceMove_.isValid() && sinceMove_.durationElapsed() < kUntilTold));
  otherPointer_ = isOurs || !there || there->isHidden || there->screen != computer.watched
                      ? std::nullopt
                      : there;
  setPointer(!hasMouse && !hold_                     ? Cursor::ofSystem
             : !isOurs || (there && there->isHidden) ? Cursor::none
                                                     : Cursor::ofOther);
  emit pointerChanged();
}

void RemoteScreen::setPointer(const Cursor next) {
  const auto shape = next == Cursor::ofOther ? device_->computer().pointer : nullptr;
  if (next == cursor_ && shape == pointer_) {
    return;
  }
  cursor_ = next;
  pointer_ = shape;
  if (next == Cursor::none) {
    setCursor(Qt::BlankCursor);
  } else if (shape) {
    setCursor(toCursor(*shape));
  } else {
    unsetCursor();
  }
}

// ---- the mouse ----

void RemoteScreen::move(const QPointF& to) {
  if (!isDriving_ || hold_ || width() <= 1 || height() <= 1) {
    return;
  }
  // The last pixel here is the last one there, or nothing at its edge could be reached.
  const auto part = [](const double at, const double size) {
    return std::clamp(at / (size - 1), 0.0, 1.0);
  };
  const session::Controller::Place place{.screen = device_->computer().watched,
                                         .x = part(to.x(), width()),
                                         .y = part(to.y(), height())};
  sinceMove_.start();
  if (otherPointer_) {
    showPointer(); // It is ours from now on, and not only once the other computer says so.
  }
  device_->control([place](auto& controller, auto& link) { controller.move(place, link); });
}

void RemoteScreen::hoverEnterEvent(QHoverEvent* const event) {
  move(event->position());
}
void RemoteScreen::hoverMoveEvent(QHoverEvent* const event) {
  // Qt repeats it for new pictures. Someone else may have moved the mouse meanwhile.
  if (event->globalPosition() != movedAt_) {
    movedAt_ = event->globalPosition();
    move(event->position());
  }
}
void RemoteScreen::hoverLeaveEvent(QHoverEvent*) {
  // The fence says where it was stopped.
}

void RemoteScreen::press(QMouseEvent* const event, const bool down) {
  const auto button = toButton(event->button());
  if (!button) {
    return;
  }
  if (down && !isDriving_ && device_) {
    device_->drive(true); // The click counts there too, unless it has to be asked first.
  }
  if (!isDriving_) {
    return;
  }
  if (down) {
    // Qt only knows double clicks, and three select a paragraph.
    const auto* const hints = QGuiApplication::styleHints();
    const auto distance = (event->position() - clickedAt_).manhattanLength();
    const bool isAgain = sinceClick_.isValid() &&
                         sinceClick_.elapsed() < hints->mouseDoubleClickInterval() &&
                         distance < hints->mouseDoubleClickDistance();
    clicks_ = isAgain ? clicks_ + 1 : 1;
    sinceClick_.start();
    clickedAt_ = event->position();
    buttons_.insert(*button);
  } else {
    buttons_.erase(*button);
  }
  move(event->position());
  device_->control([button = *button, down, clicks = clicks_](auto& controller, auto& link) {
    controller.button(button, down, clicks, link);
  });
}

void RemoteScreen::releaseButtons() {
  for (const auto button : std::exchange(buttons_, {})) {
    if (device_) {
      device_->control(
          [button](auto& controller, auto& link) { controller.button(button, false, 1, link); });
    }
  }
}

void RemoteScreen::mousePressEvent(QMouseEvent* const event) {
  press(event, true);
}
void RemoteScreen::mouseDoubleClickEvent(QMouseEvent* const event) {
  press(event, true);
}
void RemoteScreen::mouseReleaseEvent(QMouseEvent* const event) {
  press(event, false);
}
void RemoteScreen::mouseMoveEvent(QMouseEvent* const event) {
  move(event->position()); // Also outside, while something is dragged.
}
void RemoteScreen::mouseUngrabEvent() {
  releaseButtons();
}

void RemoteScreen::wheelEvent(QWheelEvent* const event) {
  if (!isDriving_) {
    return event->ignore();
  }
  const bool smooth = event->hasPixelDelta();
  // Qt counts a step of a wheel like we do, and to the left and up.
  const auto by = smooth ? QPointF{event->pixelDelta()} * input::kScrollStep / input::kPixelsInStep
                         : QPointF{event->angleDelta()};
  const int right = static_cast<int>(std::lround(-by.x()));
  const int down = static_cast<int>(std::lround(-by.y()));
  if (right != 0 || down != 0) {
    device_->control([right, down, smooth](auto& controller, auto& link) {
      controller.scroll(right, down, smooth, link);
    });
  }
}

bool RemoteScreen::event(QEvent* const event) {
  if (event->type() != QEvent::NativeGesture || !isDriving_) {
    return QQuickItem::event(event);
  }
  const auto& gesture = *static_cast<QNativeGestureEvent*>(event);
  const auto pinch = [&](const input::Phase phase, const double larger) {
    device_->control(
        [phase, larger](auto& controller, auto& link) { controller.pinch(phase, larger, link); });
    return true;
  };
  switch (gesture.gestureType()) {
  case Qt::BeginNativeGesture:
    return pinch(input::Phase::begin, 0);
  case Qt::ZoomNativeGesture:
    return pinch(input::Phase::change, gesture.value());
  case Qt::EndNativeGesture:
    return pinch(input::Phase::end, 0);
  default:
    return QQuickItem::event(event);
  }
}

// ---- the keyboard ----

void RemoteScreen::key(QKeyEvent* const event, const bool down) {
#if defined(__APPLE__) || defined(_WIN32)
  if (grab_ && grab_->works()) {
    return; // It took this key already.
  }
#endif
  if (const auto key = toKey(*event); key && holder_ == this) {
#if !defined(__APPLE__) && !defined(_WIN32)
    if (const bool isCaps = *key == input::kCapsLock; !isCaps && *key != input::kNumLock) {
      if (down) {
        setLocks(locksIn(*event));
      }
    } else if (locks_ && down && !event->isAutoRepeat()) { // The other computer does the same.
      auto& lock = isCaps ? locks_->caps : locks_->num;
      lock = !lock;
    }
#endif
    keyboard_->press(*key, down);
  } else {
    event->ignore();
  }
}
void RemoteScreen::keyPressEvent(QKeyEvent* const event) {
  key(event, true);
}
void RemoteScreen::keyReleaseEvent(QKeyEvent* const event) {
  if (!event->isAutoRepeat()) {
    key(event, false);
  }
}

} // namespace ui
