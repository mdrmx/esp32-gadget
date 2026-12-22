#pragma once

#include <stdint.h>
#include <string.h>

#include "../Application.h"
#include "../../services/DeviceSettingsStore.h"
#include "SettingsLayout.h"

// Owns the Settings page, touch interaction and persistent preference edits.
// Display/Wi-Fi hardware and rendering remain borrowed through narrow hooks.
template <typename Storage>
class SettingsApp : public Application {
 public:
  typedef DeviceSettingsStore<Storage> Store;
  typedef typename Store::Status StoreStatus;
  typedef DeviceSettings Settings;

  struct Hooks {
    void (*draw)(
        SettingsLayout::Page page,
        const Settings& settings,
        StoreStatus storageStatus,
        const char* message,
        bool resetConfirmation);
    bool (*apply)(const Settings& settings);
    bool (*openNetworkSettings)();
    void (*drawUpdate)(
        SettingsLayout::Page page,
        const Settings& settings,
        StoreStatus storageStatus,
        const char* message,
        bool resetConfirmation,
        SettingsLayout::Action action,
        bool pageChanged);

    Hooks()
        : draw(nullptr), apply(nullptr), openNetworkSettings(nullptr),
          drawUpdate(nullptr) {}
  };

  explicit SettingsApp(Store& store)
      : store_(store),
        hooks_(),
        configured_(false),
        active_(false),
        hasStarted_(false),
        page_(SettingsLayout::Page::Display),
        touchActive_(false),
        touchMoved_(false),
        touchStartX_(0),
        touchStartY_(0),
        resetConfirmation_(false),
        message_() {}

  const char* id() const override { return "settings"; }

  bool configure(const Hooks& hooks) {
    if (active_ || hooks.draw == nullptr || hooks.apply == nullptr ||
        hooks.openNetworkSettings == nullptr || hooks.drawUpdate == nullptr) {
      return false;
    }
    hooks_ = hooks;
    configured_ = true;
    return true;
  }

  bool begin() override {
    if (active_ || hasStarted_ || !configured_) return false;
    if (!store_.isInitialized()) store_.begin();
    if (!hooks_.apply(store_.settings())) return false;

    hasStarted_ = true;
    enterForeground();
    return true;
  }

  bool resume() override {
    if (active_ || !hasStarted_ || !configured_) return false;
    if (!hooks_.apply(store_.settings())) return false;
    enterForeground();
    return true;
  }

  void handleInput(const ApplicationInputEvent& event) override {
    if (!active_) {
      resetTouch();
      return;
    }

    if (event.touchStarted && event.hasPosition) {
      touchActive_ = true;
      touchMoved_ = false;
      touchStartX_ = event.x;
      touchStartY_ = event.y;
    }

    if (touchActive_ && event.touchPresent && event.hasPosition &&
        (absoluteDifference(event.x, touchStartX_) > TapSlopPixels ||
         absoluteDifference(event.y, touchStartY_) > TapSlopPixels)) {
      touchMoved_ = true;
    }

    if (touchActive_ && event.touchReleased) {
      if (!touchMoved_) {
        handleTap(touchStartX_, touchStartY_);
      }
      resetTouch();
    }
  }

  void update() override {}

  void suspend() override {
    active_ = false;
    resetTouch();
    resetConfirmation_ = false;
  }

  void end() override { suspend(); }

  // The platform calls this after a modal overlay closes while Settings remains
  // the foreground application (notably the existing Wi-Fi preferences flow).
  void refreshDisplay() {
    if (active_) draw();
  }

  bool handleTap(int x, int y) {
    if (!active_) return false;

    SettingsLayout::Page selectedPage = page_;
    if (SettingsLayout::pageAt(x, y, selectedPage)) {
      const bool pageChanged = selectedPage != page_;
      page_ = selectedPage;
      resetConfirmation_ = false;
      message_[0] = '\0';

      // Network is a direct entry point to the existing platform Wi-Fi modal.
      // Re-tapping its tab while already on the return page opens it again.
      if (page_ == SettingsLayout::Page::Network) {
        if (!hooks_.openNetworkSettings()) {
          setMessage("Wi-Fi settings unavailable");
          drawUpdate(SettingsLayout::Action::None, pageChanged);
        }
        return true;
      }

      if (pageChanged) {
        drawUpdate(SettingsLayout::Action::None, true);
      }
      return true;
    }

    SettingsLayout::Action action = SettingsLayout::Action::None;
    switch (page_) {
      case SettingsLayout::Page::Display:
        action = SettingsLayout::displayActionAt(x, y);
        break;
      case SettingsLayout::Page::Text:
        action = SettingsLayout::textActionAt(x, y);
        break;
      case SettingsLayout::Page::Network:
        action = SettingsLayout::Action::None;
        break;
    }

    if (action == SettingsLayout::Action::None) return false;
    perform(action);
    return true;
  }

  bool isActive() const { return active_; }
  SettingsLayout::Page page() const { return page_; }
  const Settings& settings() const { return store_.settings(); }
  StoreStatus storageStatus() const { return store_.status(); }
  bool resetConfirmationPending() const { return resetConfirmation_; }
  const char* message() const { return message_; }

 private:
  enum : int16_t { TapSlopPixels = 12 };

  Store& store_;
  Hooks hooks_;
  bool configured_;
  bool active_;
  bool hasStarted_;
  SettingsLayout::Page page_;
  bool touchActive_;
  bool touchMoved_;
  int16_t touchStartX_;
  int16_t touchStartY_;
  bool resetConfirmation_;
  char message_[48];

  static int absoluteDifference(int left, int right) {
    const int difference = left - right;
    return difference < 0 ? -difference : difference;
  }

  void resetTouch() {
    touchActive_ = false;
    touchMoved_ = false;
    touchStartX_ = 0;
    touchStartY_ = 0;
  }

  void enterForeground() {
    active_ = true;
    resetTouch();
    resetConfirmation_ = false;
    message_[0] = '\0';
    draw();
  }

  void draw() {
    if (active_ && hooks_.draw != nullptr) {
      hooks_.draw(
          page_, store_.settings(), store_.status(),
          message_, resetConfirmation_);
    }
  }

  // Touch actions use a targeted renderer update. The full draw hook is
  // reserved for first entry, resume, and restoration after an external modal.
  void drawUpdate(
      SettingsLayout::Action action,
      bool pageChanged = false) {
    if (!active_) return;
    if (hooks_.drawUpdate != nullptr) {
      hooks_.drawUpdate(
          page_, store_.settings(), store_.status(), message_,
          resetConfirmation_, action, pageChanged);
    } else {
      draw();
    }
  }

  void setMessage(const char* message) {
    if (message == nullptr) message = "";
    size_t length = 0;
    while (length < sizeof(message_) - 1 && message[length] != '\0') {
      ++length;
    }
    memcpy(message_, message, length);
    message_[length] = '\0';
  }

  void perform(SettingsLayout::Action action) {
    if (action == SettingsLayout::Action::ResetDefaults) {
      if (!resetConfirmation_) {
        resetConfirmation_ = true;
        setMessage("Tap again to confirm");
        drawUpdate(action);
        return;
      }
      const StoreStatus status = store_.resetToDefaults();
      resetConfirmation_ = false;
      if (status != StoreStatus::Success) {
        setMessage("Could not restore defaults");
        drawUpdate(action);
        return;
      }
      if (!hooks_.apply(store_.settings())) {
        setMessage("Defaults saved; apply failed");
      } else {
        setMessage("Defaults restored");
      }
      drawUpdate(action);
      return;
    }

    resetConfirmation_ = false;

    Settings candidate = store_.settings();
    const StoreStatus storageStatus = store_.status();
    if (!store_.isWritable()) {
      setMessage(storageStatus == StoreStatus::UnsupportedVersion
          ? "Stored settings need migration"
          : "Restore defaults to unlock edits");
      drawUpdate(action);
      return;
    }

    switch (action) {
      case SettingsLayout::Action::ModeManual:
        candidate.brightnessMode = Settings::BrightnessMode::Manual;
        break;
      case SettingsLayout::Action::ModeAutomatic:
        candidate.brightnessMode = Settings::BrightnessMode::Automatic;
        break;
      case SettingsLayout::Action::ManualDown:
        candidate.manualBrightnessPercent =
            decrement(candidate.manualBrightnessPercent, 5);
        break;
      case SettingsLayout::Action::ManualUp:
        candidate.manualBrightnessPercent =
            increment(candidate.manualBrightnessPercent, 5);
        break;
      case SettingsLayout::Action::MinimumDown:
        candidate.minimumAutomaticBrightnessPercent =
            decrement(candidate.minimumAutomaticBrightnessPercent, 5);
        break;
      case SettingsLayout::Action::MinimumUp:
        candidate.minimumAutomaticBrightnessPercent =
            increment(candidate.minimumAutomaticBrightnessPercent, 5);
        if (candidate.minimumAutomaticBrightnessPercent >
            candidate.maximumAutomaticBrightnessPercent) {
          candidate.maximumAutomaticBrightnessPercent =
              candidate.minimumAutomaticBrightnessPercent;
        }
        break;
      case SettingsLayout::Action::MaximumDown:
        candidate.maximumAutomaticBrightnessPercent =
            decrement(candidate.maximumAutomaticBrightnessPercent, 5);
        if (candidate.maximumAutomaticBrightnessPercent <
            candidate.minimumAutomaticBrightnessPercent) {
          candidate.minimumAutomaticBrightnessPercent =
              candidate.maximumAutomaticBrightnessPercent;
        }
        break;
      case SettingsLayout::Action::MaximumUp:
        candidate.maximumAutomaticBrightnessPercent =
            increment(candidate.maximumAutomaticBrightnessPercent, 5);
        break;
      case SettingsLayout::Action::TimeoutPrevious:
        candidate.displayInactivityTimeoutMs =
            previousTimeout(candidate.displayInactivityTimeoutMs);
        break;
      case SettingsLayout::Action::TimeoutNext:
        candidate.displayInactivityTimeoutMs =
            nextTimeout(candidate.displayInactivityTimeoutMs);
        break;
      case SettingsLayout::Action::TextSmall:
        candidate.textScale = Settings::TextScale::Small;
        break;
      case SettingsLayout::Action::TextStandard:
        candidate.textScale = Settings::TextScale::Standard;
        break;
      case SettingsLayout::Action::TextLarge:
        candidate.textScale = Settings::TextScale::Large;
        break;
      default:
        return;
    }

    commit(candidate, action);
  }

  void commit(const Settings& candidate, SettingsLayout::Action action) {
    const Settings previous = store_.settings();
    const StoreStatus status = store_.save(candidate);
    if (status != StoreStatus::Success) {
      setMessage(status == StoreStatus::StorageError
          ? "Could not save settings" : "Invalid setting");
      drawUpdate(action);
      return;
    }

    if (!hooks_.apply(store_.settings())) {
      // Keep persistent and live state consistent if the platform rejects an
      // otherwise valid setting. The original value remains the rollback target.
      if (store_.save(previous) == StoreStatus::Success) {
        hooks_.apply(previous);
      }
      setMessage("Could not apply settings");
      drawUpdate(action);
      return;
    }

    setMessage(page_ == SettingsLayout::Page::Text
        ? "Text size applied across apps"
        : "Saved");
    drawUpdate(action);
  }

  static uint8_t decrement(uint8_t value, uint8_t step) {
    return value <= static_cast<uint8_t>(1 + step)
        ? 1 : static_cast<uint8_t>(value - step);
  }

  static uint8_t increment(uint8_t value, uint8_t step) {
    return value >= static_cast<uint8_t>(100 - step)
        ? 100 : static_cast<uint8_t>(value + step);
  }

  static uint32_t previousTimeout(uint32_t value) {
    static const uint32_t options[] = {
      0UL, 30000UL, 60000UL, 120000UL, 300000UL, 600000UL
    };
    for (uint8_t i = 0; i < 6; ++i) {
      if (options[i] == value) return options[(i + 5U) % 6U];
    }
    return 60000UL;
  }

  static uint32_t nextTimeout(uint32_t value) {
    static const uint32_t options[] = {
      0UL, 30000UL, 60000UL, 120000UL, 300000UL, 600000UL
    };
    for (uint8_t i = 0; i < 6; ++i) {
      if (options[i] == value) return options[(i + 1U) % 6U];
    }
    return 60000UL;
  }
};
