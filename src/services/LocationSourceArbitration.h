#pragma once

#include <stdint.h>

#include "LocationSnapshot.h"

// Platform-neutral source precedence and freshness policy. Higher-quality
// sources can replace lower-quality ones immediately; a lower-quality source
// may replace a higher-quality source only after that current fix is stale.
class LocationSourceArbitration {
public:
  static bool shouldAccept(
    const LocationSnapshotStore::Snapshot& current,
    LocationSnapshotStore::Source candidateSource,
    uint32_t candidateObservedAtMs,
    uint32_t nowMs
  ) {
    typedef LocationSnapshotStore::Source Source;

    if (!current.valid) {
      return true;
    }

    if (candidateSource == Source::ConfiguredFallback) {
      // A configured default never destroys a measured fix, even when that
      // measured fix is old. It remains useful as a boot-time initial value.
      return current.source == Source::ConfiguredFallback &&
        isNewer(candidateObservedAtMs, current.observedAtMs);
    }

    if (candidateSource == current.source) {
      return isNewer(candidateObservedAtMs, current.observedAtMs);
    }

    if (priority(candidateSource) > priority(current.source)) {
      return true;
    }

    if (priority(candidateSource) < priority(current.source)) {
      return isStale(current, nowMs) &&
        isNewer(candidateObservedAtMs, current.observedAtMs);
    }

    return false;
  }

  // A place name is metadata for one exact coordinate result. Match
  // both source and monotonic observation time so a rejected or superseded
  // provider result cannot rename the currently selected location.
  static bool matchesSelectedFix(
    const LocationSnapshotStore::Snapshot& current,
    LocationSnapshotStore::Source source,
    uint32_t observedAtMs
  ) {
    return current.valid &&
      current.source == source &&
      current.observedAtMs == observedAtMs;
  }

  static uint32_t freshnessLimitMs(
    LocationSnapshotStore::Source source
  ) {
    return source == LocationSnapshotStore::Source::Gnss
      ? LocationSnapshotStore::GnssFreshnessMs
      : LocationSnapshotStore::NetworkFreshnessMs;
  }

  static bool isStale(
    const LocationSnapshotStore::Snapshot& snapshot,
    uint32_t nowMs
  ) {
    return !snapshot.valid ||
      static_cast<uint32_t>(nowMs - snapshot.observedAtMs) >
        freshnessLimitMs(snapshot.source);
  }

private:
  static uint8_t priority(LocationSnapshotStore::Source source) {
    switch (source) {
      case LocationSnapshotStore::Source::Gnss:
        return 3;
      case LocationSnapshotStore::Source::GoogleWifi:
        return 2;
      case LocationSnapshotStore::Source::IpGeolocation:
        return 1;
      case LocationSnapshotStore::Source::ConfiguredFallback:
      default:
        return 0;
    }
  }

  static bool isNewer(uint32_t candidate, uint32_t current) {
    const uint32_t elapsed = static_cast<uint32_t>(candidate - current);
    return elapsed != 0 && elapsed < 0x80000000UL;
  }
};
