#pragma once

#include <stdint.h>

// Platform-neutral sensor-to-backlight policy. ADC access remains in the
// hardware reader; this class owns calibration, filtering and output slew.
class AdaptiveBrightnessPolicy {
 public:
  enum class Mode : uint8_t {
    Manual = 0,
    Automatic = 1
  };

  enum : uint8_t {
    MinBrightnessPercent = 1,
    MaxBrightnessPercent = 100,
    DefaultMinimumAutomaticBrightnessPercent = 20,
    DefaultMaximumAutomaticBrightnessPercent = 95,
    OutputStepPercent = 1,
    FilterPreviousWeight = 15,
    FilterDivisor = 16,
    TargetDeadbandPercent = 5
  };

  enum : uint32_t {
    OutputStepIntervalMs = 150UL
  };

  enum : uint16_t {
    AdcMaximum = 4095,
    DefaultDarkAdc = 250,
    DefaultBrightAdc = 3500,
    MinimumCalibrationSpan = 128
  };

  AdaptiveBrightnessPolicy()
      : started_(false),
        mode_(Mode::Manual),
        manualBrightnessPercent_(100),
        outputBrightnessPercent_(100),
        targetBrightnessPercent_(100),
        minimumAutomaticBrightnessPercent_(
            DefaultMinimumAutomaticBrightnessPercent),
        maximumAutomaticBrightnessPercent_(
            DefaultMaximumAutomaticBrightnessPercent),
        darkAdc_(DefaultDarkAdc),
        brightAdc_(DefaultBrightAdc),
        hasReading_(false),
        lastRawAdc_(0),
        filteredAdcQ8_(0),
        lastOutputStepMs_(0) {}

  bool begin(
      uint32_t nowMs,
      uint8_t manualBrightnessPercent,
      Mode mode = Mode::Manual) {
    if (!isValidBrightness(manualBrightnessPercent) ||
        !isValidMode(mode)) {
      return false;
    }

    started_ = true;
    mode_ = mode;
    manualBrightnessPercent_ = manualBrightnessPercent;
    outputBrightnessPercent_ = manualBrightnessPercent;
    targetBrightnessPercent_ = manualBrightnessPercent;
    hasReading_ = false;
    lastRawAdc_ = 0;
    filteredAdcQ8_ = 0;
    lastOutputStepMs_ = nowMs;
    return true;
  }

  bool setMode(Mode mode) {
    if (!started_ || !isValidMode(mode)) return false;
    mode_ = mode;
    if (mode_ == Mode::Manual) {
      targetBrightnessPercent_ = manualBrightnessPercent_;
      outputBrightnessPercent_ = manualBrightnessPercent_;
    } else if (hasReading_) {
      updateAutomaticTarget();
    }
    return true;
  }

  bool setManualBrightnessPercent(uint8_t brightnessPercent) {
    if (!started_ || !isValidBrightness(brightnessPercent)) return false;
    manualBrightnessPercent_ = brightnessPercent;
    if (mode_ == Mode::Manual) {
      targetBrightnessPercent_ = brightnessPercent;
      outputBrightnessPercent_ = brightnessPercent;
    }
    return true;
  }

  bool setAutomaticLimits(uint8_t minimumPercent, uint8_t maximumPercent) {
    if (!started_ || !isValidBrightness(minimumPercent) ||
        !isValidBrightness(maximumPercent) || minimumPercent > maximumPercent) {
      return false;
    }
    minimumAutomaticBrightnessPercent_ = minimumPercent;
    maximumAutomaticBrightnessPercent_ = maximumPercent;
    if (hasReading_) updateAutomaticTarget();
    return true;
  }

  // The selected divider orientation makes ADC counts rise with illumination.
  // Calibration endpoints are raw ADC counts, not lux values.
  bool setCalibration(uint16_t darkAdc, uint16_t brightAdc) {
    if (!started_ || darkAdc > AdcMaximum || brightAdc > AdcMaximum ||
        brightAdc <= darkAdc ||
        static_cast<uint16_t>(brightAdc - darkAdc) < MinimumCalibrationSpan) {
      return false;
    }
    darkAdc_ = darkAdc;
    brightAdc_ = brightAdc;
    if (hasReading_) updateAutomaticTarget();
    return true;
  }

  // Call with each new ADC sample, and on every platform loop to advance the
  // bounded brightness ramp. Returns true only when output brightness changes.
  bool update(uint32_t nowMs, bool hasNewSample, uint16_t rawAdc) {
    if (!started_) return false;

    if (hasNewSample && rawAdc <= AdcMaximum) {
      lastRawAdc_ = rawAdc;
      const bool isFirstReading = !hasReading_;
      if (isFirstReading) {
        filteredAdcQ8_ = static_cast<uint32_t>(rawAdc) << 8;
        hasReading_ = true;
      } else {
        const uint32_t sampleQ8 = static_cast<uint32_t>(rawAdc) << 8;
        filteredAdcQ8_ =
            (filteredAdcQ8_ * FilterPreviousWeight + sampleQ8 +
             FilterDivisor / 2U) / FilterDivisor;
      }
      if (mode_ == Mode::Automatic) updateAutomaticTarget(isFirstReading);
    }

    if (mode_ != Mode::Automatic ||
        static_cast<uint32_t>(nowMs - lastOutputStepMs_) <
            OutputStepIntervalMs) {
      return false;
    }

    lastOutputStepMs_ = nowMs;
    if (outputBrightnessPercent_ == targetBrightnessPercent_) return false;

    if (outputBrightnessPercent_ < targetBrightnessPercent_) {
      const uint8_t difference = static_cast<uint8_t>(
          targetBrightnessPercent_ - outputBrightnessPercent_);
      const uint8_t step = difference < OutputStepPercent
          ? difference : static_cast<uint8_t>(OutputStepPercent);
      outputBrightnessPercent_ = static_cast<uint8_t>(
          outputBrightnessPercent_ + step);
    } else {
      const uint8_t difference = static_cast<uint8_t>(
          outputBrightnessPercent_ - targetBrightnessPercent_);
      const uint8_t step = difference < OutputStepPercent
          ? difference : static_cast<uint8_t>(OutputStepPercent);
      outputBrightnessPercent_ = static_cast<uint8_t>(
          outputBrightnessPercent_ - step);
    }
    return true;
  }

  bool isStarted() const { return started_; }
  Mode mode() const { return mode_; }
  uint8_t manualBrightnessPercent() const {
    return manualBrightnessPercent_;
  }
  uint8_t brightnessPercent() const { return outputBrightnessPercent_; }
  uint8_t targetBrightnessPercent() const {
    return targetBrightnessPercent_;
  }
  uint8_t minimumAutomaticBrightnessPercent() const {
    return minimumAutomaticBrightnessPercent_;
  }
  uint8_t maximumAutomaticBrightnessPercent() const {
    return maximumAutomaticBrightnessPercent_;
  }
  uint16_t darkAdc() const { return darkAdc_; }
  uint16_t brightAdc() const { return brightAdc_; }
  bool hasReading() const { return hasReading_; }
  uint16_t lastRawAdc() const { return lastRawAdc_; }
  uint16_t filteredAdc() const {
    return hasReading_
        ? static_cast<uint16_t>((filteredAdcQ8_ + 128U) >> 8)
        : 0;
  }

 private:
  static bool isValidBrightness(uint8_t percent) {
    return percent >= MinBrightnessPercent && percent <= MaxBrightnessPercent;
  }

  static bool isValidMode(Mode mode) {
    return mode == Mode::Manual || mode == Mode::Automatic;
  }

  void updateAutomaticTarget(bool force = false) {
    uint16_t reading = filteredAdc();
    if (reading < darkAdc_) reading = darkAdc_;
    if (reading > brightAdc_) reading = brightAdc_;

    const uint32_t sensorRange =
        static_cast<uint32_t>(brightAdc_ - darkAdc_);
    const uint32_t sensorPosition =
        static_cast<uint32_t>(reading - darkAdc_);
    const uint32_t brightnessRange = static_cast<uint32_t>(
        maximumAutomaticBrightnessPercent_ -
        minimumAutomaticBrightnessPercent_);
    const uint8_t requested = static_cast<uint8_t>(
        minimumAutomaticBrightnessPercent_ +
        (sensorPosition * brightnessRange + sensorRange / 2U) / sensorRange);

    const uint8_t difference = requested > targetBrightnessPercent_
        ? static_cast<uint8_t>(requested - targetBrightnessPercent_)
        : static_cast<uint8_t>(targetBrightnessPercent_ - requested);
    // A five-point deadband prevents small sensor fluctuations from moving
    // the target back and forth. Exact configured endpoints remain reachable
    // despite the deadband.
    if (force || requested == targetBrightnessPercent_ ||
        difference >= TargetDeadbandPercent ||
        requested == minimumAutomaticBrightnessPercent_ ||
        requested == maximumAutomaticBrightnessPercent_) {
      targetBrightnessPercent_ = requested;
    }
  }

  bool started_;
  Mode mode_;
  uint8_t manualBrightnessPercent_;
  uint8_t outputBrightnessPercent_;
  uint8_t targetBrightnessPercent_;
  uint8_t minimumAutomaticBrightnessPercent_;
  uint8_t maximumAutomaticBrightnessPercent_;
  uint16_t darkAdc_;
  uint16_t brightAdc_;
  bool hasReading_;
  uint16_t lastRawAdc_;
  uint32_t filteredAdcQ8_;
  uint32_t lastOutputStepMs_;
};
