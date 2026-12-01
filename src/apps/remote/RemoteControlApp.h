#ifndef ESP32_GADGET_REMOTE_CONTROL_APP_H
#define ESP32_GADGET_REMOTE_CONTROL_APP_H

#include <stdint.h>

#include "../Application.h"
#include "../../services/RemoteCommandCatalog.h"
#include "RemoteControlLayout.h"

// A small event-driven second application. It borrows platform services via
// hooks and owns only its selected-command/status state.
class RemoteControlApp : public Application {
 public:
  enum : uint8_t {
    NoCommand = 0xFF
  };

  struct Hooks {
    bool (*serviceReady)();
    bool (*sendCommand)(uint8_t commandIndex);
    void (*draw)(
        uint8_t lastCommandIndex,
        bool hasLastCommand,
        bool lastSendSucceeded,
        bool serviceReady,
        bool fullRedraw,
        uint8_t previousCommandIndex,
        bool hadPreviousCommand);

    Hooks()
        : serviceReady(nullptr),
          sendCommand(nullptr),
          draw(nullptr) {}
  };

  RemoteControlApp()
      : hooks_(),
        configured_(false),
        active_(false),
        hasLastCommand_(false),
        lastCommandIndex_(NoCommand),
        lastSendSucceeded_(false) {}

  const char* id() const override {
    return "remote";
  }

  bool configure(const Hooks& hooks) {
    if (active_ || hooks.serviceReady == nullptr ||
        hooks.sendCommand == nullptr || hooks.draw == nullptr) {
      return false;
    }
    hooks_ = hooks;
    configured_ = true;
    return true;
  }

  bool begin() override {
    if (active_ || !configured_) {
      return false;
    }

    active_ = true;
    redraw(true);
    return true;
  }

  // The first Remote Control view is event-driven. Infrared receive polling is
  // platform-owned; button taps are dispatched by the platform touch sampler.
  void update() override {}

  void end() override {
    active_ = false;
  }

  bool handleTap(
      int x,
      int y,
      int displayWidth,
      int displayHeight) {
    if (!active_) {
      return false;
    }

    uint8_t commandIndex = NoCommand;
    if (!RemoteControlLayout::commandAt(
            x, y, displayWidth, displayHeight, commandIndex)) {
      return false;
    }

    const uint8_t previousCommandIndex = lastCommandIndex_;
    const bool hadPreviousCommand = hasLastCommand_;

    hasLastCommand_ = true;
    lastCommandIndex_ = commandIndex;
    lastSendSucceeded_ =
        hooks_.serviceReady() && hooks_.sendCommand(commandIndex);
    redraw(false, previousCommandIndex, hadPreviousCommand);
    return true;
  }

  // A platform overlay or screen operation may invalidate the whole display.
  // Re-entry therefore has an explicit full-redraw path; ordinary taps do not.
  void refreshDisplay() {
    if (active_) {
      redraw(true);
    }
  }

  bool isActive() const {
    return active_;
  }

  bool hasLastCommand() const {
    return hasLastCommand_;
  }

  uint8_t lastCommandIndex() const {
    return lastCommandIndex_;
  }

  bool lastSendSucceeded() const {
    return lastSendSucceeded_;
  }

 private:
  Hooks hooks_;
  bool configured_;
  bool active_;
  bool hasLastCommand_;
  uint8_t lastCommandIndex_;
  bool lastSendSucceeded_;

  void redraw(
      bool fullRedraw,
      uint8_t previousCommandIndex = NoCommand,
      bool hadPreviousCommand = false) const {
    if (hooks_.draw != nullptr) {
      hooks_.draw(
          lastCommandIndex_,
          hasLastCommand_,
          lastSendSucceeded_,
          hooks_.serviceReady(),
          fullRedraw,
          previousCommandIndex,
          hadPreviousCommand);
    }
  }
};

#endif  // ESP32_GADGET_REMOTE_CONTROL_APP_H
