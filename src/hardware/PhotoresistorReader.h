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
    SampleIntervalMs = 250UL
  };

  PhotoresistorReader()
      : started_(false), hasSample_(false), lastSampleMs_(0), lastRawAdc_(0) {}

  bool begin() {
    pinMode(SensorPin, INPUT);
    analogReadResolution(AdcResolutionBits);
    analogSetPinAttenuation(SensorPin, ADC_11db);
    // Discard the first conversion after ADC setup to allow the input to settle.
    analogRead(SensorPin);
    started_ = true;
    hasSample_ = false;
    lastSampleMs_ = 0;
    lastRawAdc_ = 0;
    return true;
  }

  // Reads at most four times per second. Unsigned elapsed-time arithmetic is
  // safe across millis() rollover.
  bool readIfDue(uint32_t nowMs, uint16_t& rawAdc) {
    if (!started_ || (hasSample_ &&
        static_cast<uint32_t>(nowMs - lastSampleMs_) < SampleIntervalMs)) {
      return false;
    }

    lastRawAdc_ = analogRead(SensorPin);
    if (lastRawAdc_ > 4095U) lastRawAdc_ = 4095U;
    lastSampleMs_ = nowMs;
    hasSample_ = true;
    rawAdc = lastRawAdc_;
    return true;
  }

  bool isStarted() const { return started_; }
  bool hasSample() const { return hasSample_; }
  uint16_t lastRawAdc() const { return lastRawAdc_; }
  uint32_t lastSampleMs() const { return lastSampleMs_; }

 private:
  bool started_;
  bool hasSample_;
  uint32_t lastSampleMs_;
  uint16_t lastRawAdc_;
};
