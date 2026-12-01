#ifndef ESP32_GADGET_REMOTE_CONTROL_APP_H
#define ESP32_GADGET_REMOTE_CONTROL_APP_H

#include <stdint.h>

#include "../Application.h"
#include "../../services/RemoteCommandCatalog.h"
#include "RemoteControlLayout.h"

// Event-driven Remote Control application. It borrows the platform's IR
// sender, clock and drawing services and owns only its interaction state.
class RemoteControlApp : public Application {
 public:
  enum : uint8_t {
    NoCommand = 0xFF
  };

  enum {
    ButtonHighlightDurationMs = 120
  };

  struct Hooks {
    bool (*serviceReady)();
    bool (*sendCommand)(uint8_t commandIndex);
    uint32_t (*millisNow)();
    void (*draw)(
        uint8_t highlightedCommandIndex,
        bool highlightActive,
        bool fullRedraw,
        uint8_t previousCommandIndex,
        bool hadPreviousHighlight);

    Hooks()
        : serviceReady(nullptr),
          sendCommand(nullptr),
          millisNow(nullptr),
          draw(nullptr) {}
  };

  RemoteControlApp()
      : hooks_(),
        configured_(false),
        active_(false),
        hasLastCommand_(false),
        lastCommandIndex_(NoCommand),
        lastSendSucceeded_(false),
        highlightActive_(false),
        highlightedCommandIndex_(NoCommand),
        highlightUntilMs_(0),
        touchActive_(false),
        touchMoved_(false),
        touchStartX_(0),
        touchStartY_(0) {}

  const char* id() const override {
    return "remote";
  }

  bool configure(const Hooks& hooks) {
    if (active_ || hooks.serviceReady == nullptr ||
        hooks.sendCommand == nullptr || hooks.millisNow == nullptr ||
        hooks.draw == nullptr) {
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
    touchActive_ = false;
    touchMoved_ = false;
    highlightActive_ = false;
    highlightedCommandIndex_ = NoCommand;
    redraw(true);
    return true;
  }

  // Owns the full touch-to-command gesture for this app. The platform
  // delivers samples only after global gestures and overlays have had first
  // refusal, so a Remote tap cannot interfere with launcher or Wi-Fi input.
  void handleInput(const ApplicationInputEvent& event) override {
    if (!active_) {
      touchActive_ = false;
      touchMoved_ = false;
      return;
    }

    if (event.touchStarted && event.hasPosition) {
      touchActive_ = true;
      touchMoved_ = false;
      touchStartX_ = event.x;
      touchStartY_ = event.y;
    }

    if (touchActive_ && event.touchPresent && event.hasPosition &&
        (absoluteDifference(event.x, touchStartX_) > 12 ||
         absoluteDifference(event.y, touchStartY_) > 12)) {
      touchMoved_ = true;
    }

    if (touchActive_ && event.touchReleased) {
      if (!touchMoved_) {
        handleTap(
            touchStartX_,
            touchStartY_,
            event.displayWidth,
            event.displayHeight);
      }
      touchActive_ = false;
      touchMoved_ = false;
    }
  }

  // The platform manager calls update() once per loop. The press highlight is
  // cleared here without blocking touch sampling or delaying other services.
  void update() override {
    if (!active_ || !highlightActive_) {
      return;
    }

    const uint32_t now = hooks_.millisNow();
    // Signed subtraction keeps the deadline check safe across millis() wrap.
    if (static_cast<int32_t>(now - highlightUntilMs_) < 0) {
      return;
    }

    const uint8_t expiredCommandIndex = highlightedCommandIndex_;
    highlightedCommandIndex_ = NoCommand;
    highlightActive_ = false;
    redraw(false, expiredCommandIndex, true);
  }

  void end() override {
    active_ = false;
    touchActive_ = false;
    touchMoved_ = false;
    highlightActive_ = false;
    highlightedCommandIndex_ = NoCommand;
  }

  // Executes a validated logical tap and starts the temporary visual press
  // acknowledgement. The application input handler is the normal entry point.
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

    const uint8_t previousCommandIndex = highlightedCommandIndex_;
    const bool hadPreviousHighlight = highlightActive_;

    hasLastCommand_ = true;
    lastCommandIndex_ = commandIndex;
    lastSendSucceeded_ =
        hooks_.serviceReady() && hooks_.sendCommand(commandIndex);

    highlightedCommandIndex_ = commandIndex;
    highlightActive_ = true;
    highlightUntilMs_ =
        hooks_.millisNow() + ButtonHighlightDurationMs;

    redraw(false, previousCommandIndex, hadPreviousHighlight);
    return true;
  }

  // A platform overlay or screen operation may invalidate the whole display.
  // Re-entry therefore has an explicit full-redraw path; ordinary taps and
  // highlight expiry repaint only the affected button cells.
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

  bool isHighlightActive() const {
    return highlightActive_;
  }

  uint8_t highlightedCommandIndex() const {
    return highlightedCommandIndex_;
  }

 private:
  Hooks hooks_;
  bool configured_;
  bool active_;
  bool hasLastCommand_;
  uint8_t lastCommandIndex_;
  bool lastSendSucceeded_;
  bool highlightActive_;
  uint8_t highlightedCommandIndex_;
  uint32_t highlightUntilMs_;
  bool touchActive_;
  bool touchMoved_;
  int16_t touchStartX_;
  int16_t touchStartY_;

  static int absoluteDifference(int left, int right) {
    const int difference = left - right;
    return difference < 0 ? -difference : difference;
  }

  void redraw(
      bool fullRedraw,
      uint8_t previousCommandIndex = NoCommand,
      bool hadPreviousHighlight = false) const {
    if (hooks_.draw != nullptr) {
      hooks_.draw(
          highlightedCommandIndex_,
          highlightActive_,
          fullRedraw,
          previousCommandIndex,
          hadPreviousHighlight);
    }
  }
};

#endif  // ESP32_GADGET_REMOTE_CONTROL_APP_H
