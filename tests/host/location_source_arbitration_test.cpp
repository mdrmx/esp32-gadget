#include <stdio.h>
#include <stdlib.h>

#include "../../src/services/LocationSnapshot.h"
#include "../../src/services/LocationSourceArbitration.h"

static bool expect(bool condition, const char* message) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s\n", message);
  }
  return condition;
}

static LocationSnapshotStore::Snapshot makeSnapshot(
  LocationSnapshotStore::Source source,
  uint32_t observedAtMs
) {
  LocationSnapshotStore store;
  store.initialiseFallback(53.0f, -2.0f, 1);
  store.publishFix(
    53.1f, -2.1f, source, 0.0f, false, observedAtMs);
  return store.snapshot();
}

static bool testFreshGnssBlocksLowerPrioritySources() {
  const LocationSnapshotStore::Snapshot gnss =
    makeSnapshot(LocationSnapshotStore::Source::Gnss, 1000);

  return expect(!LocationSourceArbitration::shouldAccept(
      gnss, LocationSnapshotStore::Source::GoogleWifi, 1200, 1200),
      "fresh GNSS blocks a newer Google Wi-Fi result") &&
    expect(!LocationSourceArbitration::shouldAccept(
      gnss, LocationSnapshotStore::Source::IpGeolocation, 1200, 1200),
      "fresh GNSS blocks IP geolocation") &&
    expect(LocationSnapshotStore::GnssFreshnessMs == 5000UL,
      "GNSS freshness window is five seconds");
}

static bool testStaleGnssAllowsNetworkFallback() {
  const LocationSnapshotStore::Snapshot gnss =
    makeSnapshot(LocationSnapshotStore::Source::Gnss, 1000);
  const uint32_t nowMs = 1000 + LocationSnapshotStore::GnssFreshnessMs + 1;

  return expect(LocationSourceArbitration::isStale(gnss, nowMs),
      "GNSS coordinate becomes stale after the configured freshness window") &&
    expect(LocationSourceArbitration::shouldAccept(
      gnss, LocationSnapshotStore::Source::GoogleWifi, nowMs, nowMs),
      "Google Wi-Fi may replace a stale GNSS coordinate") &&
    expect(LocationSourceArbitration::shouldAccept(
      gnss, LocationSnapshotStore::Source::IpGeolocation, nowMs, nowMs),
      "IP geolocation may replace stale GNSS when better providers fail");
}

static bool testGnssReacquisitionOverridesNetworkFix() {
  const LocationSnapshotStore::Snapshot wifi =
    makeSnapshot(LocationSnapshotStore::Source::GoogleWifi, 2000);

  return expect(LocationSourceArbitration::shouldAccept(
      wifi, LocationSnapshotStore::Source::Gnss, 2100, 2100),
      "a reacquired GNSS fix immediately replaces Wi-Fi positioning");
}

static bool testNetworkSourcePriorityAndFallbackRetention() {
  const LocationSnapshotStore::Snapshot wifi =
    makeSnapshot(LocationSnapshotStore::Source::GoogleWifi, 1000);
  const uint32_t staleAt =
    1000 + LocationSnapshotStore::NetworkFreshnessMs + 1;

  if (!expect(!LocationSourceArbitration::shouldAccept(
        wifi, LocationSnapshotStore::Source::IpGeolocation, 1200, 1200),
        "fresh Google Wi-Fi blocks lower-priority IP geolocation") ||
      !expect(LocationSourceArbitration::shouldAccept(
        wifi, LocationSnapshotStore::Source::IpGeolocation,
        staleAt, staleAt),
        "stale Google Wi-Fi may fall back to IP geolocation")) {
    return false;
  }

  const LocationSnapshotStore::Snapshot measured =
    makeSnapshot(LocationSnapshotStore::Source::IpGeolocation, 1000);
  return expect(!LocationSourceArbitration::shouldAccept(
      measured, LocationSnapshotStore::Source::ConfiguredFallback,
      staleAt, staleAt),
      "configured fallback never overwrites a measured position");
}

static bool testWrapSafeTimestampOrdering() {
  const LocationSnapshotStore::Snapshot wifi =
    makeSnapshot(LocationSnapshotStore::Source::GoogleWifi, 0xFFFFFFF0UL);

  return expect(!LocationSourceArbitration::isStale(wifi, 0x00000010UL),
      "freshness remains correct across millis wrap") &&
    expect(LocationSourceArbitration::shouldAccept(
      wifi, LocationSnapshotStore::Source::GoogleWifi,
      0x00000010UL, 0x00000010UL),
      "same-source newer timestamp is recognised across millis wrap");
}

static bool testPlaceNameMustMatchSelectedFix() {
  const LocationSnapshotStore::Snapshot wifi =
    makeSnapshot(LocationSnapshotStore::Source::GoogleWifi, 4000);

  return expect(LocationSourceArbitration::matchesSelectedFix(
      wifi, LocationSnapshotStore::Source::GoogleWifi, 4000),
      "place name for the selected Wi-Fi fix is accepted") &&
    expect(!LocationSourceArbitration::matchesSelectedFix(
      wifi, LocationSnapshotStore::Source::IpGeolocation, 4000),
      "place name from a rejected IP fix is rejected") &&
    expect(!LocationSourceArbitration::matchesSelectedFix(
      wifi, LocationSnapshotStore::Source::GoogleWifi, 3999),
      "place name from an older Wi-Fi fix is rejected") &&
    expect(!LocationSourceArbitration::matchesSelectedFix(
      wifi, LocationSnapshotStore::Source::GoogleWifi, 4001),
      "place name from a not-yet-selected Wi-Fi fix is rejected");
}

int main() {
  if (!testFreshGnssBlocksLowerPrioritySources()) return EXIT_FAILURE;
  if (!testStaleGnssAllowsNetworkFallback()) return EXIT_FAILURE;
  if (!testGnssReacquisitionOverridesNetworkFix()) return EXIT_FAILURE;
  if (!testNetworkSourcePriorityAndFallbackRetention()) return EXIT_FAILURE;
  if (!testWrapSafeTimestampOrdering()) return EXIT_FAILURE;
  if (!testPlaceNameMustMatchSelectedFix()) return EXIT_FAILURE;

  printf("LocationSourceArbitration tests passed.\n");
  return EXIT_SUCCESS;
}
