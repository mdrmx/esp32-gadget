#pragma once

#include <math.h>
#include <stdint.h>

#include "LocationOptions.h"
#include "LocationSnapshot.h"
#include "LocationSourceArbitration.h"

// Builds a session-scoped GNSS sample stream from the always-on platform
// location snapshot.
//
// The WPI430 has no wired power-enable control. The platform must therefore
// continue draining Serial1 and publishing every fresh GNSS fix to the shared
// LocationSnapshotStore, even when no tracking session exists. This class
// applies consumer-requested cadence and movement filtering to a separate
// stream; it never throttles the receiver or the shared snapshot.
class LocationTrackingPublisher {
public:
  struct Snapshot {
    bool active;
    bool hasSample;
    bool hasCurrentGnssFix;
    float latitude;
    float longitude;
    LocationSnapshotStore::Source source;
    uint32_t fixObservedAtMs;
    uint32_t currentGnssFixObservedAtMs;
    uint32_t publishedAtMs;
    uint32_t revision;

    Snapshot()
        : active(false),
          hasSample(false),
          hasCurrentGnssFix(false),
          latitude(0.0f),
          longitude(0.0f),
          source(LocationSnapshotStore::Source::Gnss),
          fixObservedAtMs(0),
          currentGnssFixObservedAtMs(0),
          publishedAtMs(0),
          revision(0) {}
  };

  LocationTrackingPublisher()
      : snapshot_(),
        hasTrackingGeneration_(false),
        trackingGeneration_(0),
        hasPublishedObservation_(false),
        lastPublishedFixObservedAtMs_(0),
        hasPublishedFix_(false),
        lastPublishedAtMs_(0),
        lastPublishedLatitude_(0.0f),
        lastPublishedLongitude_(0.0f) {}

  // Returns true only when a new session-scoped sample is published.
  //
  // A new tracking lifetime publishes its first available fresh GNSS fix
  // immediately. Later samples require both the requested minimum interval
  // and minimum displacement from the last emitted sample. A fix seen before
  // the interval expires remains eligible for publication when that interval
  // becomes due. A fresh fix after GNSS loss also resumes immediately.
  //
  // trackingGeneration changes only when the demand manager moves from zero
  // sessions to one; it detects stop/restart boundaries even when this
  // publisher is not polled during the gap.
  bool update(
    bool hasTrackingDemand,
    const LocationOptions& effectiveOptions,
    const LocationSnapshotStore::Snapshot& location,
    uint32_t nowMs,
    uint32_t trackingGeneration = 0) {
    if (!hasTrackingDemand) {
      deactivate();
      return false;
    }

    if (!snapshot_.active) {
      snapshot_.active = true;
    }

    if (!hasTrackingGeneration_ ||
        trackingGeneration_ != trackingGeneration) {
      beginTrackingLifetime(trackingGeneration);
    }

    if (!LocationOptions::isValid(effectiveOptions)) {
      markGnssUnavailable();
      return false;
    }

    if (!location.valid ||
        location.source != LocationSnapshotStore::Source::Gnss ||
        LocationSourceArbitration::isStale(location, nowMs)) {
      markGnssUnavailable();
      return false;
    }

    // A new update may arrive after a long gap in publisher polling. Check
    // the previous observation's age before replacing its timestamp, or that
    // gap would be hidden and a recovered fix could be filtered as ordinary.
    const bool previousObservationExpired =
      snapshot_.hasCurrentGnssFix &&
      static_cast<uint32_t>(
        nowMs - snapshot_.currentGnssFixObservedAtMs) >
          LocationSnapshotStore::GnssFreshnessMs;
    const bool recoveredGnss =
      !snapshot_.hasCurrentGnssFix || previousObservationExpired;
    snapshot_.hasCurrentGnssFix = true;
    snapshot_.currentGnssFixObservedAtMs = location.observedAtMs;

    if (!recoveredGnss && hasPublishedObservation_ &&
        !isNewer(location.observedAtMs, lastPublishedFixObservedAtMs_)) {
      return false;
    }

    // Do not consume an otherwise-new fix until the interval is due. The
    // platform polls continuously, so the same current fix can be reconsidered
    // on the next pass rather than waiting for another receiver epoch.
    if (hasPublishedFix_ && !recoveredGnss) {
      const uint32_t elapsedSincePublish =
        static_cast<uint32_t>(nowMs - lastPublishedAtMs_);
      if (elapsedSincePublish < effectiveOptions.updateIntervalMs) {
        return false;
      }
    }

    if (!hasPublishedFix_ || recoveredGnss) {
      publish(location, nowMs);
      return true;
    }

    const float movedMeters = distanceMeters(
      lastPublishedLatitude_,
      lastPublishedLongitude_,
      location.latitude,
      location.longitude);
    if (movedMeters <
        static_cast<float>(effectiveOptions.minimumMovementMeters)) {
      // Do not consume a fix rejected by the movement filter. A later loop
      // pass can reconsider it if session aggregation changes the threshold.
      return false;
    }

    publish(location, nowMs);
    return true;
  }

  Snapshot snapshot() const {
    return snapshot_;
  }

  // A filtered sample remains usable while fresh GNSS input continues, even
  // when a stationary device or a long requested interval means no new sample
  // has been emitted recently. The age of the latest GNSS input, not the age
  // of the last emitted sample, determines availability.
  bool hasFreshSample(uint32_t nowMs) const {
    return snapshot_.active &&
      snapshot_.hasSample &&
      snapshot_.hasCurrentGnssFix &&
      static_cast<uint32_t>(
        nowMs - snapshot_.currentGnssFixObservedAtMs) <=
          LocationSnapshotStore::GnssFreshnessMs;
  }

private:
  Snapshot snapshot_;
  bool hasTrackingGeneration_;
  uint32_t trackingGeneration_;
  bool hasPublishedObservation_;
  uint32_t lastPublishedFixObservedAtMs_;
  bool hasPublishedFix_;
  uint32_t lastPublishedAtMs_;
  float lastPublishedLatitude_;
  float lastPublishedLongitude_;

  void beginTrackingLifetime(uint32_t trackingGeneration) {
    snapshot_.active = true;
    snapshot_.hasSample = false;
    snapshot_.hasCurrentGnssFix = false;
    snapshot_.latitude = 0.0f;
    snapshot_.longitude = 0.0f;
    snapshot_.fixObservedAtMs = 0;
    snapshot_.currentGnssFixObservedAtMs = 0;
    snapshot_.publishedAtMs = 0;
    advanceRevision();

    hasTrackingGeneration_ = true;
    trackingGeneration_ = trackingGeneration;
    hasPublishedObservation_ = false;
    lastPublishedFixObservedAtMs_ = 0;
    hasPublishedFix_ = false;
    lastPublishedAtMs_ = 0;
    lastPublishedLatitude_ = 0.0f;
    lastPublishedLongitude_ = 0.0f;
  }

  void markGnssUnavailable() {
    snapshot_.hasCurrentGnssFix = false;
    snapshot_.currentGnssFixObservedAtMs = 0;
  }

  void deactivate() {
    if (snapshot_.active || snapshot_.hasSample ||
        snapshot_.hasCurrentGnssFix) {
      snapshot_.active = false;
      snapshot_.hasSample = false;
      snapshot_.hasCurrentGnssFix = false;
      snapshot_.latitude = 0.0f;
      snapshot_.longitude = 0.0f;
      snapshot_.fixObservedAtMs = 0;
      snapshot_.currentGnssFixObservedAtMs = 0;
      snapshot_.publishedAtMs = 0;
      advanceRevision();
    }
    hasTrackingGeneration_ = false;
    trackingGeneration_ = 0;
    hasPublishedObservation_ = false;
    lastPublishedFixObservedAtMs_ = 0;
    hasPublishedFix_ = false;
    lastPublishedAtMs_ = 0;
    lastPublishedLatitude_ = 0.0f;
    lastPublishedLongitude_ = 0.0f;
  }

  void publish(
    const LocationSnapshotStore::Snapshot& location,
    uint32_t nowMs) {
    snapshot_.active = true;
    snapshot_.hasSample = true;
    snapshot_.hasCurrentGnssFix = true;
    snapshot_.latitude = location.latitude;
    snapshot_.longitude = location.longitude;
    snapshot_.source = LocationSnapshotStore::Source::Gnss;
    snapshot_.fixObservedAtMs = location.observedAtMs;
    snapshot_.currentGnssFixObservedAtMs = location.observedAtMs;
    snapshot_.publishedAtMs = nowMs;
    advanceRevision();

    hasPublishedFix_ = true;
    hasPublishedObservation_ = true;
    lastPublishedFixObservedAtMs_ = location.observedAtMs;
    lastPublishedAtMs_ = nowMs;
    lastPublishedLatitude_ = location.latitude;
    lastPublishedLongitude_ = location.longitude;
  }

  void advanceRevision() {
    ++snapshot_.revision;
  }

  static bool isNewer(uint32_t candidate, uint32_t current) {
    const uint32_t elapsed = static_cast<uint32_t>(candidate - current);
    return elapsed != 0 && elapsed < 0x80000000UL;
  }

  static float distanceMeters(
    float latitude1,
    float longitude1,
    float latitude2,
    float longitude2) {
    const float pi = 3.14159265358979323846f;
    const float earthRadiusMeters = 6371000.0f;
    // Subtract in coordinate space before converting to radians. This
    // preserves small deltas that can be rounded away when independently
    // converting both coordinates first.
    const float deltaLat =
      (latitude2 - latitude1) * pi / 180.0f;

    // Use the shortest signed longitude delta so crossing +/-180 degrees
    // measures the small antimeridian displacement, not almost 360 degrees.
    float deltaLongitudeDegrees = longitude2 - longitude1;
    if (deltaLongitudeDegrees > 180.0f) {
      deltaLongitudeDegrees -= 360.0f;
    } else if (deltaLongitudeDegrees < -180.0f) {
      deltaLongitudeDegrees += 360.0f;
    }
    const float deltaLon = deltaLongitudeDegrees * pi / 180.0f;
    const float lat1 = latitude1 * pi / 180.0f;
    const float lat2 = latitude2 * pi / 180.0f;
    const float sinHalfLat = sinf(deltaLat * 0.5f);
    const float sinHalfLon = sinf(deltaLon * 0.5f);
    float a = sinHalfLat * sinHalfLat +
      cosf(lat1) * cosf(lat2) * sinHalfLon * sinHalfLon;
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    return 2.0f * earthRadiusMeters *
      atan2f(sqrtf(a), sqrtf(1.0f - a));
  }
};
