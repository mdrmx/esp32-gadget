#pragma once

#include <stdint.h>

// Provider-neutral acquisition preferences shared by the platform demand
// manager and its provider adapters. All values are bounded and fixed-size.
// preferredAccuracy applies to one-shot requests; updateIntervalMs and
// minimumMovementMeters describe the cadence of ongoing tracking sessions.
enum class LocationAccuracyPreference : uint8_t {
  LowPower = 0,
  Balanced,
  HighAccuracy
};

struct LocationOptions {
  enum {
    MinUpdateIntervalMs = 1000UL,
    MaxUpdateIntervalMs = 3600000UL,
    MaxMinimumMovementMeters = 100000UL
  };

  LocationAccuracyPreference preferredAccuracy;
  uint32_t updateIntervalMs;
  uint32_t minimumMovementMeters;

  LocationOptions()
      : preferredAccuracy(LocationAccuracyPreference::Balanced),
        updateIntervalMs(1000UL),
        minimumMovementMeters(0UL) {}

  static bool isValidAccuracy(
    LocationAccuracyPreference accuracy
  ) {
    return accuracy == LocationAccuracyPreference::LowPower ||
           accuracy == LocationAccuracyPreference::Balanced ||
           accuracy == LocationAccuracyPreference::HighAccuracy;
  }

  static bool isValid(const LocationOptions& options) {
    return isValidAccuracy(options.preferredAccuracy) &&
           options.updateIntervalMs >= MinUpdateIntervalMs &&
           options.updateIntervalMs <= MaxUpdateIntervalMs &&
           options.minimumMovementMeters <= MaxMinimumMovementMeters;
  }
};
