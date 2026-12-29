#include "updates.hpp"

#import <Sparkle/Sparkle.h>

@interface KapcUpdates : NSObject <SPUUpdaterDelegate>
@property(copy) void (^onReady)(void (^restart)(void));
@end

@implementation KapcUpdates
- (BOOL)updater:(SPUUpdater*)updater
       willInstallUpdateOnQuit:(SUAppcastItem*)item
    immediateInstallationBlock:(void (^)(void))restart {
  self.onReady(restart);
  return YES;
}
@end

namespace ui {

struct Updates::Native {
  KapcUpdates* delegate{[KapcUpdates new]};
  SPUStandardUpdaterController* controller{};
};

Updates::Updates(IsIdle isIdle, QObject* const parent)
    : QObject{parent}, isIdle_{std::move(isIdle)} {
  if ([NSBundle.mainBundle objectForInfoDictionaryKey:@"SUFeedURL"] == nil) {
    return;
  }
  native_ = std::make_unique<Native>();
  native_->delegate.onReady = ^(void (^restart)(void)) {
    void (^kept)(void) = [restart copy];
    setReady([kept] { kept(); });
  };
  native_->controller =
      [[SPUStandardUpdaterController alloc] initWithUpdaterDelegate:native_->delegate
                                                 userDriverDelegate:nil];
}
Updates::~Updates() = default;

bool Updates::canBeAutomatic() const {
  return works();
}
bool Updates::isAutomatic() const {
  return works() && native_->controller.updater.automaticallyDownloadsUpdates;
}
void Updates::setAutomatic(const bool on) {
  if (works()) {
    native_->controller.updater.automaticallyDownloadsUpdates = on;
    emit changed();
  }
}
void Updates::look() {
  if (works()) {
    [native_->controller checkForUpdates:nil];
  }
}

} // namespace ui
