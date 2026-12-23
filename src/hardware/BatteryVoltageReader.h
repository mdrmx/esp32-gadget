#pragma once
#include <Arduino.h>

// Onboard Waveshare ESP32-S3 Touch LCD 2 V2 BAT_ADC input: GPIO5 / ADC1 CH4.
// The schematic's 200k/100k divider scales cell voltage by nominally 1:3.
class BatteryVoltageReader {
 public:
  enum : uint8_t { SensorPin = 5, AdcResolutionBits = 12, BurstSampleCount = 8 };
  enum : uint32_t { SampleIntervalMs = 2000UL, BurstSampleSpacingUs = 1000UL };

  BatteryVoltageReader()
      : started_(false), hasSample_(false), sampling_(false),
        lastSampleMs_(0), lastBurstSampleUs_(0),
        burstSampleTotalMilliVolts_(0), burstSampleCount_(0),
        lastAdcMilliVolts_(0) {}

  bool begin() {
    pinMode(SensorPin, INPUT);
    analogReadResolution(AdcResolutionBits);
    // 4.2V cell / 3 ~= 1.4V at the ADC; 6dB uses the S3 input range well.
    analogSetPinAttenuation(SensorPin, ADC_6db);
    (void)analogReadMilliVolts(SensorPin);
    started_ = true;
    hasSample_ = false;
    sampling_ = false;
    lastSampleMs_ = 0;
    lastBurstSampleUs_ = 0;
    burstSampleTotalMilliVolts_ = 0;
    burstSampleCount_ = 0;
    lastAdcMilliVolts_ = 0;
    return true;
  }

  // One calibrated conversion is taken per loop pass; the driver never waits.
  bool readIfDue(uint32_t nowMs, uint32_t nowUs, uint16_t& adcMilliVolts) {
    if (!started_) return false;
    if (!sampling_) {
      if (hasSample_ &&
          static_cast<uint32_t>(nowMs - lastSampleMs_) < SampleIntervalMs) {
        return false;
      }
      sampling_ = true;
      burstSampleTotalMilliVolts_ = 0;
      burstSampleCount_ = 0;
    }
    // Unsigned elapsed-time arithmetic is rollover-safe and has no signed
    // half-range failure when the sampling loop resumes after a long pause.
    if (burstSampleCount_ != 0U &&
        static_cast<uint32_t>(nowUs - lastBurstSampleUs_) <
            BurstSampleSpacingUs) {
      return false;
    }
    uint32_t sample = analogReadMilliVolts(SensorPin);
    if (sample > 3000U) sample = 3000U;
    burstSampleTotalMilliVolts_ += sample;
    ++burstSampleCount_;
    lastBurstSampleUs_ = nowUs;
    if (burstSampleCount_ < BurstSampleCount) return false;

    lastAdcMilliVolts_ = static_cast<uint16_t>(
        (burstSampleTotalMilliVolts_ + BurstSampleCount / 2U) /
        BurstSampleCount);
    lastSampleMs_ = nowMs;
    hasSample_ = true;
    sampling_ = false;
    adcMilliVolts = lastAdcMilliVolts_;
    return true;
  }

  bool isStarted() const { return started_; }
  bool hasSample() const { return hasSample_; }
  bool isSampling() const { return sampling_; }
  uint8_t burstSamplesCollected() const { return burstSampleCount_; }
  uint16_t lastAdcMilliVolts() const { return lastAdcMilliVolts_; }
  uint32_t lastSampleMs() const { return lastSampleMs_; }

 private:
  bool started_;
  bool hasSample_;
  bool sampling_;
  uint32_t lastSampleMs_;
  uint32_t lastBurstSampleUs_;
  uint32_t burstSampleTotalMilliVolts_;
  uint8_t burstSampleCount_;
  uint16_t lastAdcMilliVolts_;
};
