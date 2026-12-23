#pragma once
#include <stdint.h>

// Voltage-derived capacity is approximate, not a fuel-gauge reading.
// Load, cell condition and temperature all affect the voltage/capacity curve.
class BatteryMonitorPolicy {
 public:
  enum : uint32_t {
    ReadingStaleTimeoutMs = 10000UL,
    DividerScaleNumerator = 3U,
    DividerScaleDenominator = 1U
  };
  enum : uint16_t {
    MinimumCellVoltageMilliVolts = 2700U,
    MaximumCellVoltageMilliVolts = 4400U
  };

  BatteryMonitorPolicy()
      : started_(false), hasReading_(false), valid_(false),
        lastSampleMs_(0), filteredCellVoltageMilliVoltsQ8_(0),
        stateOfChargePercent_(0) {}

  bool begin() {
    started_ = true;
    hasReading_ = false;
    valid_ = false;
    lastSampleMs_ = 0;
    filteredCellVoltageMilliVoltsQ8_ = 0;
    stateOfChargePercent_ = 0;
    return true;
  }

  // Input is the calibrated ESP32 pin voltage before the nominal 3:1 divider.
  // Implausible samples are ignored and do not refresh the stale timeout.
  bool update(uint32_t nowMs, bool hasNewSample, uint16_t adcMilliVolts) {
    if (!started_) return false;
    const bool oldValid = valid_;
    const uint8_t oldPercent = stateOfChargePercent_;
    if (hasNewSample) {
      const uint32_t cellMilliVolts =
          static_cast<uint32_t>(adcMilliVolts) *
          DividerScaleNumerator / DividerScaleDenominator;
      if (cellMilliVolts >= MinimumCellVoltageMilliVolts &&
          cellMilliVolts <= MaximumCellVoltageMilliVolts) {
        const uint32_t sampleQ8 = cellMilliVolts << 8;
        if (!hasReading_) {
          filteredCellVoltageMilliVoltsQ8_ = sampleQ8;
          hasReading_ = true;
        } else {
          const int32_t delta = static_cast<int32_t>(sampleQ8) -
              static_cast<int32_t>(filteredCellVoltageMilliVoltsQ8_);
          filteredCellVoltageMilliVoltsQ8_ = static_cast<uint32_t>(
              static_cast<int32_t>(filteredCellVoltageMilliVoltsQ8_) +
              delta / 8);
        }
        lastSampleMs_ = nowMs;
      }
    }
    valid_ = hasReading_ &&
        static_cast<uint32_t>(nowMs - lastSampleMs_) <
            ReadingStaleTimeoutMs;
    stateOfChargePercent_ = valid_
        ? estimatePercent(cellVoltageMilliVolts()) : 0U;
    return oldValid != valid_ ||
        (valid_ && oldPercent != stateOfChargePercent_);
  }

  bool isValid() const { return valid_; }
  uint16_t cellVoltageMilliVolts() const {
    return valid_ ? static_cast<uint16_t>(
        (filteredCellVoltageMilliVoltsQ8_ + 128U) >> 8) : 0U;
  }
  uint8_t stateOfChargePercent() const {
    return valid_ ? stateOfChargePercent_ : 0U;
  }
  uint32_t lastSampleMs() const { return lastSampleMs_; }

 private:
  struct CurvePoint { uint16_t milliVolts; uint8_t percent; };
  static uint8_t estimatePercent(uint16_t milliVolts) {
    // Provisional generic single-cell Li-ion/LiPo open-circuit estimate.
    static const CurvePoint curve[] = {
      {3300U,0U},{3500U,5U},{3600U,10U},{3650U,15U},
      {3700U,20U},{3750U,30U},{3800U,40U},{3850U,50U},
      {3900U,60U},{3950U,70U},{4000U,80U},{4100U,90U},{4200U,100U}
    };
    const uint8_t count =
        static_cast<uint8_t>(sizeof(curve) / sizeof(curve[0]));
    if (milliVolts <= curve[0].milliVolts) return curve[0].percent;
    if (milliVolts >= curve[count - 1U].milliVolts) {
      return curve[count - 1U].percent;
    }
    for (uint8_t i = 1; i < count; ++i) {
      if (milliVolts <= curve[i].milliVolts) {
        const CurvePoint& low = curve[i - 1U];
        const CurvePoint& high = curve[i];
        const uint32_t offset = milliVolts - low.milliVolts;
        const uint32_t span = high.milliVolts - low.milliVolts;
        const uint32_t range = high.percent - low.percent;
        return static_cast<uint8_t>(
            low.percent + (offset * range + span / 2U) / span);
      }
    }
    return 0;
  }

  bool started_;
  bool hasReading_;
  bool valid_;
  uint32_t lastSampleMs_;
  uint32_t filteredCellVoltageMilliVoltsQ8_;
  uint8_t stateOfChargePercent_;
};
