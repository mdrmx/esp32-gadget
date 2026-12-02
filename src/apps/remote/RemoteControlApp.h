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
    bool (*editorIsOpen)();
    bool (*openEditor)();
    bool (*handleEditorTap)(
        int x, int y, int displayWidth, int displayHeight);
    void (*drawEditor)();
    void (*updateEditor)();
    void (*discardEditor)();

    Hooks()
        : serviceReady(nullptr),
          sendCommand(nullptr),
          millisNow(nullptr),
          draw(nullptr),
          editorIsOpen(nullptr),
          openEditor(nullptr),
          handleEditorTap(nullptr),
          drawEditor(nullptr),
          updateEditor(nullptr),
          discardEditor(nullptr) {}
  };

  RemoteControlApp()
      : hooks_(),
        configured_(false),
        hasStarted_(false),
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
        hooks.draw == nullptr || hooks.editorIsOpen == nullptr ||
        hooks.openEditor == nullptr ||
        hooks.handleEditorTap == nullptr ||
        hooks.drawEditor == nullptr ||
        hooks.updateEditor == nullptr ||
        hooks.discardEditor == nullptr) {
      return false;
    }
    hooks_ = hooks;
    configured_ = true;
    return true;
  }

  // First activation marks the application as initialised. Later foreground
  // entries must use resume(), not begin().
  bool begin() override {
    if (active_ || hasStarted_ || !configured_) {
      return false;
    }

    hasStarted_ = true;
    enterForeground();
    return true;
  }

  // Re-entry restores the fixed remote layout while retaining command history.
  // Any contact/highlight from before suspension is intentionally discarded.
  bool resume() override {
    if (active_ || !hasStarted_ || !configured_) {
      return false;
    }

    enterForeground();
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
    if (!active_) {
      return;
    }
    if (hooks_.editorIsOpen()) {
      hooks_.updateEditor();
      return;
    }
    if (!highlightActive_) {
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

  // Suspending Remote must never complete a partial tap or transmit a command.
  // Last-command/result history is retained for the next foreground visit.
  void suspend() override {
    if (configured_ && hooks_.editorIsOpen()) {
      hooks_.discardEditor();
    }
    active_ = false;
    resetTransientInteraction();
  }

  void end() override {
    suspend();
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

    if (hooks_.editorIsOpen()) {
      (void)hooks_.handleEditorTap(
          x, y, displayWidth, displayHeight);
      if (hooks_.editorIsOpen()) {
        hooks_.updateEditor();
      } else {
        redraw(true);
      }
      return true;
    }

    if (RemoteControlLayout::presetEditorHit(
            x, y, displayWidth, displayHeight)) {
      // The editor is a separate UI mode. Clear transient press feedback so
      // the timer cannot repaint a Remote button over the editor screen.
      highlightActive_ = false;
      highlightedCommandIndex_ = NoCommand;
      highlightUntilMs_ = 0;
      if (hooks_.openEditor()) {
        hooks_.drawEditor();
        return true;
      }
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
    if (!active_) {
      return;
    }
    if (hooks_.editorIsOpen()) {
      hooks_.drawEditor();
    } else {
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
  bool hasStarted_;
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

  void resetTransientInteraction() {
    touchActive_ = false;
    touchMoved_ = false;
    touchStartX_ = 0;
    touchStartY_ = 0;
    highlightActive_ = false;
    highlightedCommandIndex_ = NoCommand;
    highlightUntilMs_ = 0;
  }

  void enterForeground() {
    active_ = true;
    resetTransientInteraction();
    redraw(true);
  }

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
