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
  // The validated receiver normally emits a coherent fix once per second.
  // Five seconds tolerates several missed epochs without treating an old
  // coordinate as a live GNSS position.
  static const uint32_t GnssFreshnessMs = 5000UL;
  static const uint32_t NetworkFreshnessMs = 3600000UL;

  // GGA and GSA have independent observation times. GSA carries no UTC epoch,
  // so its fix mode and DOP values are receiver-status metadata, not values
  // falsely attached to a particular RMC/GGA coordinate epoch.
  struct GnssMetadata {
    bool hasGgaStatus;
    uint8_t fixQuality;
    uint8_t satellitesUsed;
    bool hasGgaHdop;
    float ggaHdop;
    uint32_t ggaObservedAtMs;

    bool hasGsaStatus;
    uint8_t fixType;
    uint8_t gsaSatelliteCount;
    bool hasPdop;
    float pdop;
    bool hasGsaHdop;
    float gsaHdop;
    bool hasVdop;
    float vdop;
    uint32_t gsaObservedAtMs;
  };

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
    GnssMetadata gnss;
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

  bool isGnssFixFresh(uint32_t nowMs) const {
    return snapshot_.valid &&
           snapshot_.source == Source::Gnss &&
           !isStale(nowMs, GnssFreshnessMs);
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

  // Publish the latest receiver-status records independently from the
  // selected coordinate source. GGA reports fix quality, satellites used and
  // its HDOP; GSA reports fix mode, satellites in the solution and DOP.
  // Older records cannot overwrite newer metadata (including across millis()
  // wrap). DOP is never converted into a metre-based accuracy radius.
  bool publishGnssMetadata(const GnssMetadata& incoming) {
    if (!isValidGnssMetadata(incoming)) {
      return false;
    }

    GnssMetadata updated = snapshot_.gnss;
    bool changed = false;

    if (incoming.hasGgaStatus &&
        (!updated.hasGgaStatus ||
         isSameOrNewer(incoming.ggaObservedAtMs, updated.ggaObservedAtMs))) {
      if (!sameGgaMetadata(updated, incoming)) {
        updated.hasGgaStatus = true;
        updated.fixQuality = incoming.fixQuality;
        updated.satellitesUsed = incoming.satellitesUsed;
        updated.hasGgaHdop = incoming.hasGgaHdop;
        updated.ggaHdop = incoming.hasGgaHdop ? incoming.ggaHdop : 0.0f;
        updated.ggaObservedAtMs = incoming.ggaObservedAtMs;
        changed = true;
      }
    }

    if (incoming.hasGsaStatus &&
        (!updated.hasGsaStatus ||
         isSameOrNewer(incoming.gsaObservedAtMs, updated.gsaObservedAtMs))) {
      if (!sameGsaMetadata(updated, incoming)) {
        updated.hasGsaStatus = true;
        updated.fixType = incoming.fixType;
        updated.gsaSatelliteCount = incoming.gsaSatelliteCount;
        updated.hasPdop = incoming.hasPdop;
        updated.pdop = incoming.hasPdop ? incoming.pdop : 0.0f;
        updated.hasGsaHdop = incoming.hasGsaHdop;
        updated.gsaHdop = incoming.hasGsaHdop ? incoming.gsaHdop : 0.0f;
        updated.hasVdop = incoming.hasVdop;
        updated.vdop = incoming.hasVdop ? incoming.vdop : 0.0f;
        updated.gsaObservedAtMs = incoming.gsaObservedAtMs;
        changed = true;
      }
    }

    if (!changed) {
      return false;
    }
    snapshot_.gnss = updated;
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

  static bool isSameOrNewer(uint32_t candidate, uint32_t current) {
    return static_cast<uint32_t>(candidate - current) < 0x80000000UL;
  }

  static bool sameGgaMetadata(
    const GnssMetadata& left,
    const GnssMetadata& right
  ) {
    return left.hasGgaStatus == right.hasGgaStatus &&
      left.fixQuality == right.fixQuality &&
      left.satellitesUsed == right.satellitesUsed &&
      left.hasGgaHdop == right.hasGgaHdop &&
      left.ggaHdop == (right.hasGgaHdop ? right.ggaHdop : 0.0f) &&
      left.ggaObservedAtMs == right.ggaObservedAtMs;
  }

  static bool sameGsaMetadata(
    const GnssMetadata& left,
    const GnssMetadata& right
  ) {
    return left.hasGsaStatus == right.hasGsaStatus &&
      left.fixType == right.fixType &&
      left.gsaSatelliteCount == right.gsaSatelliteCount &&
      left.hasPdop == right.hasPdop &&
      left.pdop == (right.hasPdop ? right.pdop : 0.0f) &&
      left.hasGsaHdop == right.hasGsaHdop &&
      left.gsaHdop == (right.hasGsaHdop ? right.gsaHdop : 0.0f) &&
      left.hasVdop == right.hasVdop &&
      left.vdop == (right.hasVdop ? right.vdop : 0.0f) &&
      left.gsaObservedAtMs == right.gsaObservedAtMs;
  }

  static bool isValidGnssMetadata(const GnssMetadata& metadata) {
    return (!metadata.hasGgaStatus ||
        (metadata.fixQuality <= 8 && metadata.satellitesUsed <= 99 &&
         (!metadata.hasGgaHdop ||
          (isfinite(metadata.ggaHdop) && metadata.ggaHdop >= 0.0f)))) &&
      (!metadata.hasGsaStatus ||
        (metadata.fixType >= 1 && metadata.fixType <= 3 &&
         metadata.gsaSatelliteCount <= 12 &&
         (!metadata.hasPdop ||
          (isfinite(metadata.pdop) && metadata.pdop >= 0.0f)) &&
         (!metadata.hasGsaHdop ||
          (isfinite(metadata.gsaHdop) && metadata.gsaHdop >= 0.0f)) &&
         (!metadata.hasVdop ||
          (isfinite(metadata.vdop) && metadata.vdop >= 0.0f))));
  }

  static bool isValidCoordinates(float latitude, float longitude) {
    return isfinite(latitude) && isfinite(longitude) &&
           latitude >= -90.0f && latitude <= 90.0f &&
           longitude >= -180.0f && longitude <= 180.0f;
  }
};
