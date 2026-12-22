#pragma once

#include <Arduino.h>

// Bounded ADC1 reader for the V2 / Rev2.0 photoresistor divider on GPIO2.
// This pin is shared with camera CAM_D7; the camera connector must remain empty.
class PhotoresistorReader {
 public:
  enum : uint8_t {
    SensorPin = 2,
    AdcResolutionBits = 12
  };

  enum : uint32_t {
    SampleIntervalMs = 250UL,
    BurstSampleSpacingUs = 1000UL
  };

  enum : uint8_t {
    BurstSampleCount = 21
  };

  PhotoresistorReader()
      : started_(false),
        hasSample_(false),
        sampling_(false),
        lastSampleMs_(0),
        nextBurstSampleUs_(0),
        burstSampleTotal_(0),
        burstSampleCount_(0),
        lastRawAdc_(0) {}

  bool begin() {
    pinMode(SensorPin, INPUT);
    analogReadResolution(AdcResolutionBits);
    analogSetPinAttenuation(SensorPin, ADC_11db);
    // Discard the first conversion after ADC setup to allow the input to settle.
    analogRead(SensorPin);
    started_ = true;
    hasSample_ = false;
    sampling_ = false;
    lastSampleMs_ = 0;
    nextBurstSampleUs_ = 0;
    burstSampleTotal_ = 0;
    burstSampleCount_ = 0;
    lastRawAdc_ = 0;
    return true;
  }

  // Collect one conversion per call, spaced by at least 1ms. The 21-sample
  // burst spans about 20ms without blocking the UI/touch loop. The rounded
  // mean suppresses mains-light flicker before policy-level EMA filtering.
  // The caller supplies millis() and micros() snapshots for deterministic tests.
  bool readIfDue(
      uint32_t nowMs,
      uint32_t nowUs,
      uint16_t& rawAdc) {
    if (!started_) return false;

    if (!sampling_) {
      if (hasSample_ && static_cast<uint32_t>(nowMs - lastSampleMs_) <
          SampleIntervalMs) {
        return false;
      }
      sampling_ = true;
      burstSampleTotal_ = 0;
      burstSampleCount_ = 0;
      nextBurstSampleUs_ = nowUs;
    }

    if (burstSampleCount_ != 0U &&
        static_cast<int32_t>(nowUs - nextBurstSampleUs_) < 0) {
      return false;
    }

    uint16_t sample = analogRead(SensorPin);
    if (sample > 4095U) sample = 4095U;
    burstSampleTotal_ += sample;
    ++burstSampleCount_;
    nextBurstSampleUs_ = nowUs + BurstSampleSpacingUs;

    if (burstSampleCount_ < BurstSampleCount) return false;

    lastRawAdc_ = static_cast<uint16_t>(
        (burstSampleTotal_ + BurstSampleCount / 2U) / BurstSampleCount);
    lastSampleMs_ = nowMs;
    hasSample_ = true;
    sampling_ = false;
    rawAdc = lastRawAdc_;
    return true;
  }

  bool isStarted() const { return started_; }
  bool hasSample() const { return hasSample_; }
  bool isSampling() const { return sampling_; }
  uint8_t burstSamplesCollected() const { return burstSampleCount_; }
  uint16_t lastRawAdc() const { return lastRawAdc_; }
  uint32_t lastSampleMs() const { return lastSampleMs_; }

 private:
  bool started_;
  bool hasSample_;
  bool sampling_;
  uint32_t lastSampleMs_;
  uint32_t nextBurstSampleUs_;
  uint32_t burstSampleTotal_;
  uint8_t burstSampleCount_;
  uint16_t lastRawAdc_;
};
