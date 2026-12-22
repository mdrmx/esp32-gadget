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

    // Average a 20ms burst rather than trusting one instantaneous ADC read.
    // This spans one 50Hz mains-light cycle (two 100Hz full-wave cycles) and
    // reduces aliasing from flickering indoor lamps before policy filtering.
    uint32_t sampleTotal = 0;
    for (uint8_t i = 0; i < BurstSampleCount; ++i) {
      uint16_t sample = analogRead(SensorPin);
      if (sample > 4095U) sample = 4095U;
      sampleTotal += sample;
      if (i + 1U < BurstSampleCount) {
        delayMicroseconds(BurstSampleSpacingUs);
      }
    }
    lastRawAdc_ = static_cast<uint16_t>(
        (sampleTotal + BurstSampleCount / 2U) / BurstSampleCount);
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
