#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

// Platform-neutral, fixed-size representation of the latest known device
// location. No Arduino String, heap allocation or provider access is required.
class LocationSnapshotStore {
public:
  enum class Source : uint8_t {
    ConfiguredFallback = 0,
    GoogleWifi,
    IpGeolocation,
    Gnss
  };

  enum class Status : uint8_t {
    Unavailable = 0,
    Resolving,
    Fallback,
    Ready,
    Failed
  };

  static const size_t DisplayNameCapacity = 48;

  struct Snapshot {
    float latitude;
    float longitude;
    Source source;
    float accuracyRadiusMeters;
    bool hasAccuracyRadius;
    uint32_t observedAtMs;
    bool valid;
    bool resolving;
    bool lastAttemptFailed;
    Status status;
    char displayName[DisplayNameCapacity];
    bool hasDisplayName;
    uint32_t revision;
  };

  LocationSnapshotStore() : snapshot_{} {}

  // Publish the configured coordinates immediately. A valid fallback is
  // usable by offline applications but remains distinguishable from a fix
  // measured by a positioning provider.
  void initialiseFallback(
    float latitude,
    float longitude,
    uint32_t observedAtMs
  ) {
    snapshot_ = Snapshot{};
    snapshot_.latitude = latitude;
    snapshot_.longitude = longitude;
    snapshot_.source = Source::ConfiguredFallback;
    snapshot_.observedAtMs = observedAtMs;
    snapshot_.valid = isValidCoordinates(latitude, longitude);
    snapshot_.status = snapshot_.valid
      ? Status::Fallback
      : Status::Unavailable;
    snapshot_.revision = 1;
  }

  Snapshot snapshot() const {
    return snapshot_;
  }

  bool hasFix() const {
    return snapshot_.valid;
  }

  bool isResolving() const {
    return snapshot_.resolving;
  }

  bool lastAttemptFailed() const {
    return snapshot_.lastAttemptFailed;
  }

  bool hasMeasuredFix() const {
    return snapshot_.valid &&
           snapshot_.source != Source::ConfiguredFallback;
  }

  uint32_t revision() const {
    return snapshot_.revision;
  }

  bool isStale(uint32_t nowMs, uint32_t maxAgeMs) const {
    return !snapshot_.valid ||
           static_cast<uint32_t>(nowMs - snapshot_.observedAtMs) > maxAgeMs;
  }

  // Mark a refresh without discarding the last usable coordinate snapshot.
  void markResolving() {
    if (snapshot_.resolving && snapshot_.status == Status::Resolving) {
      return;
    }
    snapshot_.resolving = true;
    snapshot_.lastAttemptFailed = false;
    snapshot_.status = Status::Resolving;
    advanceRevision();
  }

  bool publishFix(
    float latitude,
    float longitude,
    Source source,
    float accuracyRadiusMeters,
    bool hasAccuracyRadius,
    uint32_t observedAtMs
  ) {
    if (!isValidCoordinates(latitude, longitude)) {
      return false;
    }

    if (hasAccuracyRadius &&
        (!isfinite(accuracyRadiusMeters) || accuracyRadiusMeters < 0.0f)) {
      return false;
    }

    snapshot_.latitude = latitude;
    snapshot_.longitude = longitude;
    snapshot_.source = source;
    snapshot_.accuracyRadiusMeters =
      hasAccuracyRadius ? accuracyRadiusMeters : 0.0f;
    snapshot_.hasAccuracyRadius = hasAccuracyRadius;
    snapshot_.observedAtMs = observedAtMs;
    snapshot_.valid = true;
    snapshot_.resolving = false;
    snapshot_.lastAttemptFailed = false;
    snapshot_.status = source == Source::ConfiguredFallback
      ? Status::Fallback
      : Status::Ready;
    advanceRevision();
    return true;
  }

  // Place-name publication is independent from coordinate publication. It
  // changes neither fix provenance nor the fix's observation timestamp.
  bool publishDisplayName(const char* displayName) {
    if (displayName == nullptr) {
      return false;
    }

    char boundedName[DisplayNameCapacity] = {};
    size_t length = 0;
    while (length < DisplayNameCapacity - 1 && displayName[length] != '\0') {
      boundedName[length] = displayName[length];
      ++length;
    }

    const bool hasName = length > 0;
    if (snapshot_.hasDisplayName == hasName &&
        strncmp(snapshot_.displayName, boundedName, DisplayNameCapacity) == 0) {
      return false;
    }

    memcpy(snapshot_.displayName, boundedName, sizeof(boundedName));
    snapshot_.hasDisplayName = hasName;
    advanceRevision();
    return true;
  }

  // Complete an acquisition attempt. Failure is recorded separately from the
  // retained fix: a previous measured fix or configured fallback is not erased.
  void finishAttempt(bool succeeded) {
    const Status previousStatus = snapshot_.status;
    const bool previousResolving = snapshot_.resolving;
    const bool previousFailed = snapshot_.lastAttemptFailed;

    snapshot_.resolving = false;
    snapshot_.lastAttemptFailed = !succeeded;
    if (!snapshot_.valid) {
      snapshot_.status = succeeded ? Status::Unavailable : Status::Failed;
    } else if (snapshot_.source == Source::ConfiguredFallback) {
      snapshot_.status = Status::Fallback;
    } else {
      snapshot_.status = Status::Ready;
    }

    if (previousStatus != snapshot_.status ||
        previousResolving != snapshot_.resolving ||
        previousFailed != snapshot_.lastAttemptFailed) {
      advanceRevision();
    }
  }

private:
  Snapshot snapshot_;

  void advanceRevision() {
    ++snapshot_.revision;
  }

  static bool isValidCoordinates(float latitude, float longitude) {
    return isfinite(latitude) && isfinite(longitude) &&
           latitude >= -90.0f && latitude <= 90.0f &&
           longitude >= -180.0f && longitude <= 180.0f;
  }
};
