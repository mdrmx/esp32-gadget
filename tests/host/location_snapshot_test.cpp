#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/LocationSnapshot.h"

static bool expect(bool condition, const char* message) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s\n", message);
  }
  return condition;
}

static bool testConfiguredFallbackAndMeasuredFix() {
  LocationSnapshotStore store;
  store.initialiseFallback(53.4808f, -2.2426f, 100);

  LocationSnapshotStore::Snapshot snapshot = store.snapshot();
  if (!expect(snapshot.valid, "configured fallback is valid") ||
      !expect(snapshot.source ==
        LocationSnapshotStore::Source::ConfiguredFallback,
        "configured fallback source retained") ||
      !expect(snapshot.status == LocationSnapshotStore::Status::Fallback,
        "configured fallback status") ||
      !expect(!snapshot.hasAccuracyRadius,
        "configured fallback has no fabricated accuracy") ||
      !expect(!store.hasMeasuredFix(), "fallback is not a measured fix")) {
    return false;
  }

  const uint32_t fallbackRevision = snapshot.revision;
  store.markResolving();
  snapshot = store.snapshot();
  if (!expect(snapshot.resolving, "refresh is marked resolving") ||
      !expect(snapshot.valid, "last known fallback is retained") ||
      !expect(snapshot.revision > fallbackRevision,
        "resolving state changes revision")) {
    return false;
  }

  if (!expect(store.publishFix(
        53.4812f, -2.2431f,
        LocationSnapshotStore::Source::GoogleWifi,
        125.0f, true, 150),
        "valid Google Wi-Fi fix accepted")) {
    return false;
  }

  snapshot = store.snapshot();
  if (!expect(snapshot.valid, "measured fix is valid") ||
      !expect(snapshot.source == LocationSnapshotStore::Source::GoogleWifi,
        "Google Wi-Fi provenance retained") ||
      !expect(snapshot.hasAccuracyRadius &&
        fabsf(snapshot.accuracyRadiusMeters - 125.0f) < 0.01f,
        "provider accuracy retained") ||
      !expect(!snapshot.resolving, "coordinate publication ends location wait") ||
      !expect(store.hasMeasuredFix(), "measured fix distinguished from fallback")) {
    return false;
  }
  return true;
}

static bool testValidationAndAccuracySemantics() {
  LocationSnapshotStore store;
  store.initialiseFallback(53.4808f, -2.2426f, 10);
  const uint32_t revision = store.revision();

  if (!expect(!store.publishFix(
        91.0f, 0.0f, LocationSnapshotStore::Source::Gnss,
        3.0f, true, 20),
        "out-of-range latitude rejected") ||
      !expect(!store.publishFix(
        0.0f, 181.0f, LocationSnapshotStore::Source::Gnss,
        3.0f, true, 20),
        "out-of-range longitude rejected") ||
      !expect(!store.publishFix(
        0.0f, 0.0f, LocationSnapshotStore::Source::Gnss,
        -1.0f, true, 20),
        "negative accuracy rejected") ||
      !expect(store.revision() == revision,
        "rejected fixes do not alter snapshot")) {
    return false;
  }

  if (!expect(store.publishFix(
        0.0f, 0.0f,
        LocationSnapshotStore::Source::IpGeolocation,
        999.0f, false, 20),
        "coarse IP fix accepted without claiming accuracy")) {
    return false;
  }

  const LocationSnapshotStore::Snapshot snapshot = store.snapshot();
  return expect(snapshot.valid, "IP fix is valid") &&
         expect(!snapshot.hasAccuracyRadius,
           "IP geolocation does not claim accuracy") &&
         expect(snapshot.accuracyRadiusMeters == 0.0f,
           "unprovided accuracy is stored as zero");
}

static bool testDisplayNameRevisionDoesNotChangeFix() {
  LocationSnapshotStore store;
  store.initialiseFallback(1.0f, 2.0f, 100);
  store.publishFix(
    3.0f, 4.0f, LocationSnapshotStore::Source::GoogleWifi,
    80.0f, true, 120);

  const LocationSnapshotStore::Snapshot before = store.snapshot();
  if (!expect(store.publishDisplayName("Manchester"),
        "place name accepted")) {
    return false;
  }

  LocationSnapshotStore::Snapshot after = store.snapshot();
  if (!expect(strcmp(after.displayName, "Manchester") == 0,
        "place name copied") ||
      !expect(after.hasDisplayName, "place-name validity set") ||
      !expect(after.revision > before.revision,
        "place-name change increments revision") ||
      !expect(after.observedAtMs == before.observedAtMs,
        "place-name change preserves fix timestamp") ||
      !expect(after.latitude == before.latitude &&
        after.longitude == before.longitude &&
        after.source == before.source,
        "place-name change preserves coordinate fix")) {
    return false;
  }

  const uint32_t revision = after.revision;
  if (!expect(!store.publishDisplayName("Manchester"),
        "identical place name is a no-op") ||
      !expect(store.revision() == revision,
        "identical place name does not increment revision")) {
    return false;
  }

  if (!expect(store.publishDisplayName(""),
        "empty place name clears the previous value") ||
      !expect(!store.snapshot().hasDisplayName,
        "cleared place name is marked unavailable")) {
    return false;
  }

  char longName[80];
  memset(longName, 'X', sizeof(longName));
  longName[sizeof(longName) - 1] = '\0';
  store.publishDisplayName(longName);
  after = store.snapshot();
  return expect(strlen(after.displayName) ==
      LocationSnapshotStore::DisplayNameCapacity - 1,
      "place name is bounded and null terminated");
}

static bool testFailedRefreshRetainsLastKnownFix() {
  LocationSnapshotStore store;
  store.initialiseFallback(53.0f, -2.0f, 1);
  store.publishFix(
    51.5f, -0.12f, LocationSnapshotStore::Source::IpGeolocation,
    0.0f, false, 1000);

  const LocationSnapshotStore::Snapshot before = store.snapshot();
  store.markResolving();
  store.finishAttempt(false);
  const LocationSnapshotStore::Snapshot after = store.snapshot();

  return expect(after.valid, "failed refresh retains valid fix") &&
         expect(after.latitude == before.latitude &&
           after.longitude == before.longitude,
           "failed refresh retains coordinates") &&
         expect(after.source == before.source,
           "failed refresh retains source") &&
         expect(after.observedAtMs == before.observedAtMs,
           "failed refresh retains observation timestamp") &&
         expect(after.lastAttemptFailed,
           "failed refresh is recorded") &&
         expect(after.status == LocationSnapshotStore::Status::Ready,
           "last-known good fix remains ready") &&
         expect(!after.resolving, "failed refresh releases resolving state");
}

static bool testFreshnessUsesWrapSafeElapsedTime() {
  LocationSnapshotStore store;
  store.initialiseFallback(1.0f, 2.0f, 0xFFFFFFF0UL);

  return expect(!store.isStale(0x00000010UL, 40UL),
      "millisecond wrap does not make a fresh fix stale") &&
    expect(store.isStale(0x00000100UL, 40UL),
      "fix older than maximum age is stale");
}

static bool testGnssMetadataIsTypedIndependentAndMonotonic() {
  LocationSnapshotStore store;
  store.initialiseFallback(53.0f, -2.0f, 10);
  store.publishFix(
    53.1f, -2.1f, LocationSnapshotStore::Source::Gnss,
    0.0f, false, 100);

  const LocationSnapshotStore::Snapshot before = store.snapshot();
  LocationSnapshotStore::GnssMetadata metadata = {};
  metadata.hasGgaStatus = true;
  metadata.fixQuality = 1;
  metadata.satellitesUsed = 7;
  metadata.hasGgaHdop = true;
  metadata.ggaHdop = 1.75f;
  metadata.ggaObservedAtMs = 110;
  metadata.hasGsaStatus = true;
  metadata.fixType = 3;
  metadata.gsaSatelliteCount = 7;
  metadata.hasPdop = true;
  metadata.pdop = 2.65f;
  metadata.hasGsaHdop = true;
  metadata.gsaHdop = 1.75f;
  metadata.hasVdop = true;
  metadata.vdop = 2.00f;
  metadata.gsaObservedAtMs = 111;

  if (!expect(store.publishGnssMetadata(metadata),
        "valid GGA/GSA receiver metadata is accepted")) {
    return false;
  }

  LocationSnapshotStore::Snapshot after = store.snapshot();
  if (!expect(after.gnss.hasGgaStatus && after.gnss.fixQuality == 1,
        "GGA fix quality retained") ||
      !expect(after.gnss.satellitesUsed == 7 &&
        after.gnss.hasGgaHdop &&
        fabsf(after.gnss.ggaHdop - 1.75f) < 0.001f,
        "GGA satellite count and HDOP retained") ||
      !expect(after.gnss.hasGsaStatus && after.gnss.fixType == 3,
        "GSA 3D mode retained") ||
      !expect(after.gnss.gsaSatelliteCount == 7 &&
        after.gnss.hasPdop && after.gnss.hasGsaHdop && after.gnss.hasVdop,
        "GSA satellite count and DOP availability retained") ||
      !expect(fabsf(after.gnss.pdop - 2.65f) < 0.001f &&
        fabsf(after.gnss.gsaHdop - 1.75f) < 0.001f &&
        fabsf(after.gnss.vdop - 2.0f) < 0.001f,
        "GSA DOP values retained") ||
      !expect(after.gnss.ggaObservedAtMs == 110 &&
        after.gnss.gsaObservedAtMs == 111,
        "GGA and GSA keep separate observation times") ||
      !expect(after.observedAtMs == before.observedAtMs &&
        after.source == before.source &&
        !after.hasAccuracyRadius,
        "receiver metadata does not change coordinate provenance or accuracy") ||
      !expect(after.revision > before.revision,
        "receiver metadata increments snapshot revision")) {
    return false;
  }

  LocationSnapshotStore::GnssMetadata noFix = {};
  noFix.hasGgaStatus = true;
  noFix.fixQuality = 0;
  noFix.satellitesUsed = 0;
  noFix.ggaObservedAtMs = 120;
  noFix.hasGsaStatus = true;
  noFix.fixType = 1;
  noFix.gsaSatelliteCount = 0;
  noFix.gsaObservedAtMs = 121;
  if (!expect(store.publishGnssMetadata(noFix),
        "new no-fix receiver status is published")) {
    return false;
  }
  after = store.snapshot();
  if (!expect(after.valid && after.source == LocationSnapshotStore::Source::Gnss,
        "no-fix status retains last-known GNSS coordinates") ||
      !expect(after.gnss.fixQuality == 0 && after.gnss.fixType == 1,
        "no-fix state is visible in receiver metadata")) {
    return false;
  }

  LocationSnapshotStore::GnssMetadata older = {};
  older.hasGgaStatus = true;
  older.fixQuality = 1;
  older.satellitesUsed = 8;
  older.ggaObservedAtMs = 119;
  if (!expect(!store.publishGnssMetadata(older),
        "older GGA status cannot replace a newer no-fix status") ||
      !expect(store.snapshot().gnss.fixQuality == 0,
        "newer no-fix status remains intact")) {
    return false;
  }

  const uint32_t revision = store.revision();
  LocationSnapshotStore::GnssMetadata invalid = {};
  invalid.hasGsaStatus = true;
  invalid.fixType = 3;
  invalid.hasPdop = true;
  invalid.pdop = -1.0f;
  invalid.gsaObservedAtMs = 130;
  return expect(!store.publishGnssMetadata(invalid),
      "negative DOP is rejected") &&
    expect(store.revision() == revision,
      "invalid receiver metadata does not mutate the snapshot");
}

int main() {
  if (!testConfiguredFallbackAndMeasuredFix()) return EXIT_FAILURE;
  if (!testValidationAndAccuracySemantics()) return EXIT_FAILURE;
  if (!testDisplayNameRevisionDoesNotChangeFix()) return EXIT_FAILURE;
  if (!testFailedRefreshRetainsLastKnownFix()) return EXIT_FAILURE;
  if (!testFreshnessUsesWrapSafeElapsedTime()) return EXIT_FAILURE;
  if (!testGnssMetadataIsTypedIndependentAndMonotonic()) return EXIT_FAILURE;

  printf("LocationSnapshotStore tests passed.\n");
  return EXIT_SUCCESS;
}
