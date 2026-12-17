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
    float latitude;
    float longitude;
    LocationSnapshotStore::Source source;
    uint32_t fixObservedAtMs;
    uint32_t publishedAtMs;
    uint32_t revision;

    Snapshot()
        : active(false),
          hasSample(false),
          latitude(0.0f),
          longitude(0.0f),
          source(LocationSnapshotStore::Source::Gnss),
          fixObservedAtMs(0),
          publishedAtMs(0),
          revision(0) {}
  };

  LocationTrackingPublisher() : snapshot_(), hasEvaluatedFix_(false),
      lastEvaluatedFixAtMs_(0), hasPublishedFix_(false),
      lastPublishedAtMs_(0), lastPublishedLatitude_(0.0f),
      lastPublishedLongitude_(0.0f) {}

  // Returns true only when a new session-scoped sample is published.
  //
  // A session's first available fresh GNSS fix is emitted immediately.
  // Later samples require both the requested minimum interval and the
  // minimum displacement from the last emitted sample. Displacement is
  // measured from the last emitted point so small movements accumulate.
  bool update(
    bool hasTrackingDemand,
    const LocationOptions& effectiveOptions,
    const LocationSnapshotStore::Snapshot& location,
    uint32_t nowMs) {
    if (!hasTrackingDemand) {
      deactivate();
      return false;
    }

    if (!snapshot_.active) {
      snapshot_.active = true;
      advanceRevision();
      hasEvaluatedFix_ = false;
      hasPublishedFix_ = false;
    }

    if (!LocationOptions::isValid(effectiveOptions) ||
        !location.valid ||
        location.source != LocationSnapshotStore::Source::Gnss ||
        LocationSourceArbitration::isStale(location, nowMs)) {
      return false;
    }

    if (hasEvaluatedFix_ &&
        !isNewer(location.observedAtMs, lastEvaluatedFixAtMs_)) {
      return false;
    }
    hasEvaluatedFix_ = true;
    lastEvaluatedFixAtMs_ = location.observedAtMs;

    if (!hasPublishedFix_) {
      publish(location, nowMs);
      return true;
    }

    const uint32_t elapsedSincePublish =
      static_cast<uint32_t>(nowMs - lastPublishedAtMs_);
    if (elapsedSincePublish < effectiveOptions.updateIntervalMs) {
      return false;
    }

    const double movedMeters = distanceMeters(
      lastPublishedLatitude_,
      lastPublishedLongitude_,
      location.latitude,
      location.longitude);
    if (movedMeters <
        static_cast<double>(effectiveOptions.minimumMovementMeters)) {
      return false;
    }

    publish(location, nowMs);
    return true;
  }

  Snapshot snapshot() const {
    return snapshot_;
  }

  bool hasFreshSample(uint32_t nowMs) const {
    return snapshot_.active &&
      snapshot_.hasSample &&
      static_cast<uint32_t>(nowMs - snapshot_.fixObservedAtMs) <=
        LocationSnapshotStore::GnssFreshnessMs;
  }

private:
  Snapshot snapshot_;
  bool hasEvaluatedFix_;
  uint32_t lastEvaluatedFixAtMs_;
  bool hasPublishedFix_;
  uint32_t lastPublishedAtMs_;
  float lastPublishedLatitude_;
  float lastPublishedLongitude_;

  void deactivate() {
    if (snapshot_.active || snapshot_.hasSample) {
      snapshot_.active = false;
      snapshot_.hasSample = false;
      snapshot_.latitude = 0.0f;
      snapshot_.longitude = 0.0f;
      snapshot_.fixObservedAtMs = 0;
      snapshot_.publishedAtMs = 0;
      advanceRevision();
    }
    hasEvaluatedFix_ = false;
    lastEvaluatedFixAtMs_ = 0;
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
    snapshot_.latitude = location.latitude;
    snapshot_.longitude = location.longitude;
    snapshot_.source = LocationSnapshotStore::Source::Gnss;
    snapshot_.fixObservedAtMs = location.observedAtMs;
    snapshot_.publishedAtMs = nowMs;
    advanceRevision();

    hasPublishedFix_ = true;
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

  static double distanceMeters(
    float latitude1,
    float longitude1,
    float latitude2,
    float longitude2) {
    const double pi = 3.14159265358979323846;
    const double earthRadiusMeters = 6371000.0;
    const double lat1 = static_cast<double>(latitude1) * pi / 180.0;
    const double lat2 = static_cast<double>(latitude2) * pi / 180.0;
    const double deltaLat = lat2 - lat1;
    const double deltaLon =
      (static_cast<double>(longitude2) -
       static_cast<double>(longitude1)) * pi / 180.0;
    const double sinHalfLat = sin(deltaLat * 0.5);
    const double sinHalfLon = sin(deltaLon * 0.5);
    double a = sinHalfLat * sinHalfLat +
      cos(lat1) * cos(lat2) * sinHalfLon * sinHalfLon;
    if (a < 0.0) a = 0.0;
    if (a > 1.0) a = 1.0;
    return 2.0 * earthRadiusMeters *
      atan2(sqrt(a), sqrt(1.0 - a));
  }
};
