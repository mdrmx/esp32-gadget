#pragma once

#include <stdint.h>

// Platform-neutral inactivity and wake policy for the shared display.
// Hardware PWM and touch sampling remain in their existing platform owners.
class DisplayPowerPolicy {
 public:
  enum : uint8_t {
    MinBrightnessPercent = 1,
    MaxBrightnessPercent = 100
  };

  DisplayPowerPolicy()
      : started_(false),
        awake_(false),
        wakeTouchActive_(false),
        brightnessPercent_(100),
        inactivityTimeoutMs_(60000UL),
        lastActivityMs_(0) {}

  bool begin(
      uint32_t nowMs,
      uint32_t inactivityTimeoutMs,
      uint8_t brightnessPercent) {
    if (!isValidBrightness(brightnessPercent)) return false;

    started_ = true;
    awake_ = true;
    wakeTouchActive_ = false;
    brightnessPercent_ = brightnessPercent;
    inactivityTimeoutMs_ = inactivityTimeoutMs;
    lastActivityMs_ = nowMs;
    return true;
  }

  bool setBrightnessPercent(uint8_t brightnessPercent) {
    if (!started_ || !isValidBrightness(brightnessPercent)) return false;
    brightnessPercent_ = brightnessPercent;
    return true;
  }

  bool setInactivityTimeoutMs(uint32_t timeoutMs) {
    if (!started_) return false;
    inactivityTimeoutMs_ = timeoutMs;
    return true;
  }

  // Returns true only when the policy transitions from awake to blacked out.
  // Unsigned subtraction makes the timeout safe across millis() rollover.
  bool update(uint32_t nowMs) {
    if (!started_ || !awake_ || inactivityTimeoutMs_ == 0) return false;

    if (static_cast<uint32_t>(nowMs - lastActivityMs_) <
        inactivityTimeoutMs_) {
      return false;
    }

    awake_ = false;
    wakeTouchActive_ = false;
    return true;
  }

  // Returns true when this sample belongs to the wake contact and must not be
  // delivered to the launcher, Wi-Fi overlay or foreground application.
  bool handleTouch(
      bool touchStarted,
      bool touchPresent,
      bool touchReleased,
      uint32_t nowMs) {
    if (!started_) return false;

    if (!awake_) {
      if (!touchStarted && !touchPresent) return false;

      awake_ = true;
      wakeTouchActive_ = !touchReleased;
      lastActivityMs_ = nowMs;
      return true;
    }

    if (wakeTouchActive_) {
      if (touchStarted) {
        // A fresh controller DOWN edge proves this is a new contact. Recover
        // even if the previous wake contact's UP sample was lost.
        wakeTouchActive_ = false;
        lastActivityMs_ = nowMs;
        return false;
      }
      if (touchReleased) wakeTouchActive_ = false;
      return true;
    }

    if (touchStarted || touchPresent || touchReleased) {
      lastActivityMs_ = nowMs;
    }
    return false;
  }

  bool isStarted() const { return started_; }
  bool isAwake() const { return awake_; }
  bool wakeTouchActive() const { return wakeTouchActive_; }
  uint8_t brightnessPercent() const { return brightnessPercent_; }
  uint32_t inactivityTimeoutMs() const { return inactivityTimeoutMs_; }
  uint32_t lastActivityMs() const { return lastActivityMs_; }

 private:
  static bool isValidBrightness(uint8_t brightnessPercent) {
    return brightnessPercent >= MinBrightnessPercent &&
        brightnessPercent <= MaxBrightnessPercent;
  }

  bool started_;
  bool awake_;
  bool wakeTouchActive_;
  uint8_t brightnessPercent_;
  uint32_t inactivityTimeoutMs_;
  uint32_t lastActivityMs_;
};
