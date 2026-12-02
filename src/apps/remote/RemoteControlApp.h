#ifndef ESP32_GADGET_REMOTE_CONTROL_APP_H
#define ESP32_GADGET_REMOTE_CONTROL_APP_H

#include <stdint.h>

#include "../Application.h"
#include "../../services/RemoteCommandCatalog.h"
#include "../../services/RemotePresetStore.h"
#include "../../services/RemotePresetRuntime.h"
#include "../../services/RemotePresetEditor.h"
#include "RemoteControlLayout.h"

// Remote Control owns its complete application domain: preset store, active
// preset runtime, editor/draft state and foreground interaction. It borrows
// platform storage and IR capture hardware and receives narrow send/draw hooks.
template <typename Storage, typename LearningService>
class RemoteControlApp : public Application {
 public:
  typedef RemotePresetStore<Storage> PresetStore;
  typedef RemotePresetRuntime<PresetStore> PresetRuntime;
  typedef RemotePresetEditor<
      PresetStore, PresetRuntime, LearningService> PresetEditor;
  typedef typename PresetStore::Status PresetStatus;

  enum : uint8_t { NoCommand = 0xFF };
  enum { ButtonHighlightDurationMs = 120 };

  struct Hooks {
    bool (*transmitterReady)();
    bool (*sendNEC)(uint16_t address, uint16_t command);
    uint32_t (*millisNow)();
    void (*draw)(
        uint8_t highlightedCommandIndex,
        bool highlightActive,
        bool fullRedraw,
        uint8_t previousCommandIndex,
        bool hadPreviousHighlight);
    void (*drawPresetEditor)(PresetEditor& editor);
    void (*updatePresetEditor)(PresetEditor& editor);
    void (*presetStatusChanged)(uint8_t status, const char* activeName);

    Hooks()
        : transmitterReady(nullptr),
          sendNEC(nullptr),
          millisNow(nullptr),
          draw(nullptr),
          drawPresetEditor(nullptr),
          updatePresetEditor(nullptr),
          presetStatusChanged(nullptr) {}
  };

  RemoteControlApp(Storage& storage, LearningService& learning)
      : hooks_(),
        presetStore_(storage),
        presetRuntime_(presetStore_),
        presetEditor_(presetStore_, presetRuntime_, learning),
        presetStatus_(PresetStatus::NotReady),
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

  const char* id() const override { return "remote"; }

  bool configure(const Hooks& hooks) {
    if (active_ || hooks.transmitterReady == nullptr ||
        hooks.sendNEC == nullptr || hooks.millisNow == nullptr ||
        hooks.draw == nullptr || hooks.drawPresetEditor == nullptr ||
        hooks.updatePresetEditor == nullptr ||
        hooks.presetStatusChanged == nullptr) {
      return false;
    }
    hooks_ = hooks;
    configured_ = true;
    return true;
  }

  // Preset storage is initialised when Remote first enters the foreground,
  // not by unrelated platform setup. Failed initialisation remains fail-closed.
  bool begin() override {
    if (active_ || hasStarted_ || !configured_) return false;
    initialisePresetRuntime();
    hasStarted_ = true;
    enterForeground();
    return true;
  }

  // A failed storage read may be retried on a later visit. A healthy runtime
  // and its active preset snapshot are retained across normal app suspension.
  bool resume() override {
    if (active_ || !hasStarted_ || !configured_) return false;
    initialisePresetRuntime();
    enterForeground();
    return true;
  }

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
        handleTap(touchStartX_, touchStartY_,
                  event.displayWidth, event.displayHeight);
      }
      touchActive_ = false;
      touchMoved_ = false;
    }
  }

  void update() override {
    if (!active_) return;

    if (presetEditor_.isOpen()) {
      presetEditor_.update();
      hooks_.updatePresetEditor(presetEditor_);
      presetEditor_.clearViewChanges();
      return;
    }

    if (!highlightActive_) return;
    const uint32_t now = hooks_.millisNow();
    if (static_cast<int32_t>(now - highlightUntilMs_) < 0) return;

    const uint8_t expiredCommandIndex = highlightedCommandIndex_;
    highlightedCommandIndex_ = NoCommand;
    highlightActive_ = false;
    redraw(false, expiredCommandIndex, true);
  }

  // Leaving Remote discards an unsaved draft and cancels active NEC capture.
  // Persisted preset data and last-command/result history are retained.
  void suspend() override {
    if (presetEditor_.isOpen()) presetEditor_.discardAndClose();
    active_ = false;
    resetTransientInteraction();
  }

  void end() override { suspend(); }

  bool handleTap(int x, int y, int displayWidth, int displayHeight) {
    if (!active_) return false;

    if (presetEditor_.isOpen()) {
      (void)presetEditor_.handleTap(x, y, displayWidth, displayHeight);
      presetEditor_.update();
      if (presetEditor_.isOpen()) {
        hooks_.updatePresetEditor(presetEditor_);
        presetEditor_.clearViewChanges();
      } else {
        presetEditor_.clearViewChanges();
        redraw(true);
      }
      return true;
    }

    if (RemoteControlLayout::presetEditorHit(
            x, y, displayWidth, displayHeight)) {
      highlightActive_ = false;
      highlightedCommandIndex_ = NoCommand;
      highlightUntilMs_ = 0;
      if (presetEditor_.open()) {
        hooks_.drawPresetEditor(presetEditor_);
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
    RemoteCommand command = {};
    lastSendSucceeded_ =
        hooks_.transmitterReady() &&
        presetRuntime_.getCommand(commandIndex, command) &&
        hooks_.sendNEC(command.address, command.command);

    highlightedCommandIndex_ = commandIndex;
    highlightActive_ = true;
    highlightUntilMs_ =
        hooks_.millisNow() + ButtonHighlightDurationMs;
    redraw(false, previousCommandIndex, hadPreviousHighlight);
    return true;
  }

  // Platform overlays can invalidate the display. Restore whichever Remote
  // mode currently owns it: command grid or app-owned preset editor.
  void refreshDisplay() {
    if (!active_) return;
    if (presetEditor_.isOpen()) {
      hooks_.drawPresetEditor(presetEditor_);
    } else {
      redraw(true);
    }
  }

  bool isActive() const { return active_; }
  bool hasLastCommand() const { return hasLastCommand_; }
  uint8_t lastCommandIndex() const { return lastCommandIndex_; }
  bool lastSendSucceeded() const { return lastSendSucceeded_; }
  bool isHighlightActive() const { return highlightActive_; }
  uint8_t highlightedCommandIndex() const { return highlightedCommandIndex_; }

  bool presetsReady() const { return presetRuntime_.isReady(); }
  PresetStatus presetStatus() const { return presetStatus_; }
  const char* activePresetName() const { return presetRuntime_.activeName(); }
  const char* commandLabel(uint8_t commandIndex) const {
    return presetRuntime_.labelAt(commandIndex);
  }
  PresetEditor& presetEditor() { return presetEditor_; }
  const PresetEditor& presetEditor() const { return presetEditor_; }

 private:
  Hooks hooks_;
  PresetStore presetStore_;
  PresetRuntime presetRuntime_;
  PresetEditor presetEditor_;
  PresetStatus presetStatus_;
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

  void initialisePresetRuntime() {
    if (presetRuntime_.isReady()) return;
    presetStatus_ = presetRuntime_.begin();
    hooks_.presetStatusChanged(
        static_cast<uint8_t>(presetStatus_), presetRuntime_.activeName());
  }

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
