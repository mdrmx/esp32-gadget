#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../src/services/LocationTrackingPublisher.h"
#include "../../src/services/LocationDemandManager.h"

namespace {

int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

LocationSnapshotStore::Snapshot makeLocation(
  LocationSnapshotStore::Source source,
  float latitude,
  float longitude,
  uint32_t observedAtMs) {
  LocationSnapshotStore store;
  store.initialiseFallback(53.0f, -2.0f, 1);
  CHECK(store.publishFix(
    latitude, longitude, source, 0.0f, false, observedAtMs));
  return store.snapshot();
}

LocationOptions options(uint32_t intervalMs, uint32_t movementMeters) {
  LocationOptions value;
  value.preferredAccuracy = LocationAccuracyPreference::Balanced;
  value.updateIntervalMs = intervalMs;
  value.minimumMovementMeters = movementMeters;
  return value;
}

float longitudeAfterEastwardMovement(float latitude, float longitude,
                                     double metres) {
  const double pi = 3.14159265358979323846;
  const double metresPerDegree = 111320.0;
  const double latitudeRadians = static_cast<double>(latitude) * pi / 180.0;
  return static_cast<float>(
    static_cast<double>(longitude) +
    metres / (metresPerDegree * cos(latitudeRadians)));
}

void noDemandDoesNotPublishAndClearsTheTrackingStream() {
  LocationTrackingPublisher publisher;
  const LocationSnapshotStore::Snapshot fix = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);

  CHECK(!publisher.update(false, LocationOptions(), fix, 1000));
  LocationTrackingPublisher::Snapshot tracking = publisher.snapshot();
  CHECK(!tracking.active);
  CHECK(!tracking.hasSample);
  CHECK(!publisher.hasFreshSample(1000));
}

void firstFreshGnssFixIsPublishedImmediately() {
  LocationTrackingPublisher publisher;
  const LocationSnapshotStore::Snapshot fix = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);

  CHECK(publisher.update(true, options(5000, 25), fix, 1000));
  LocationTrackingPublisher::Snapshot tracking = publisher.snapshot();
  CHECK(tracking.active);
  CHECK(tracking.hasSample);
  CHECK(tracking.source == LocationSnapshotStore::Source::Gnss);
  CHECK(tracking.latitude == 53.0f);
  CHECK(tracking.longitude == -2.0f);
  CHECK(tracking.fixObservedAtMs == 1000);
  CHECK(tracking.publishedAtMs == 1000);
  CHECK(publisher.hasFreshSample(1000));

  CHECK(!publisher.update(true, options(5000, 25), fix, 2000));
  CHECK(publisher.snapshot().revision == tracking.revision);
}

void intervalAndMovementThresholdAreBothApplied() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(1000, 10);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  const float fourMetresEast = longitudeAfterEastwardMovement(
    53.0f, -2.0f, 4.0);
  const LocationSnapshotStore::Snapshot fourMetres = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, fourMetresEast, 2000);
  CHECK(!publisher.update(true, trackingOptions, fourMetres, 2000));

  const float sevenMetresEast = longitudeAfterEastwardMovement(
    53.0f, -2.0f, 7.0);
  const LocationSnapshotStore::Snapshot sevenMetres = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, sevenMetresEast, 3000);
  CHECK(!publisher.update(true, trackingOptions, sevenMetres, 3000));

  const float elevenMetresEast = longitudeAfterEastwardMovement(
    53.0f, -2.0f, 11.0);
  const LocationSnapshotStore::Snapshot elevenMetres = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, elevenMetresEast, 4000);
  CHECK(publisher.update(true, trackingOptions, elevenMetres, 4000));
  CHECK(publisher.snapshot().fixObservedAtMs == 4000);
}

void updateIntervalSuppressesSamplesEvenWhenTheDeviceMoves() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(5000, 0);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  const float moved = longitudeAfterEastwardMovement(53.0f, -2.0f, 100.0);
  const LocationSnapshotStore::Snapshot second = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, moved, 2000);
  CHECK(!publisher.update(true, trackingOptions, second, 2000));

  const LocationSnapshotStore::Snapshot third = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, moved, 6000);
  CHECK(publisher.update(true, trackingOptions, third, 6000));
}

void staleAndNetworkFixesAreNotPublishedAsTrackingSamples() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(1000, 0);
  const LocationSnapshotStore::Snapshot gnss = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, gnss, 1000));

  CHECK(!publisher.update(
    true, trackingOptions, gnss,
    1000 + LocationSnapshotStore::GnssFreshnessMs + 1));
  CHECK(!publisher.hasFreshSample(
    1000 + LocationSnapshotStore::GnssFreshnessMs + 1));

  const LocationSnapshotStore::Snapshot wifi = makeLocation(
    LocationSnapshotStore::Source::GoogleWifi, 53.1f, -2.1f, 7000);
  CHECK(!publisher.update(true, trackingOptions, wifi, 7000));
  CHECK(publisher.snapshot().fixObservedAtMs == 1000);
}

void wrapSafeCadenceAndStoppingDemandAreHandled() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(1000, 0);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 0xFFFFFF00UL);
  CHECK(publisher.update(
    true, trackingOptions, first, 0xFFFFFF00UL));

  const LocationSnapshotStore::Snapshot second = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 0x00000300UL);
  CHECK(publisher.update(true, trackingOptions, second, 0x00000300UL));

  CHECK(!publisher.update(false, trackingOptions, second, 0x00000301UL));
  CHECK(!publisher.snapshot().active);
  CHECK(!publisher.snapshot().hasSample);
  CHECK(!publisher.hasFreshSample(0x00000301UL));
}

void trackingSessionsDriveTheMergedProviderOptions() {
  const LocationDemandManager::ProviderCapabilities capabilities(
    true,
    LocationAccuracyPreference::Balanced,
    true,
    LocationAccuracyPreference::Balanced);
  LocationDemandManager demand(capabilities);
  LocationTrackingPublisher publisher;

  const LocationDemandManager::TrackingSessionResult slow =
    demand.startTracking(options(5000, 25));
  const LocationDemandManager::TrackingSessionResult responsive =
    demand.startTracking(options(2000, 10));
  CHECK(slow.accepted());
  CHECK(responsive.accepted());

  LocationOptions effective;
  CHECK(demand.effectiveTrackingOptions(effective));
  CHECK(effective.updateIntervalMs == 2000);
  CHECK(effective.minimumMovementMeters == 10);

  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(
    demand.hasTrackingDemand(), effective, first, 1000));

  const float fifteenMetresEast = longitudeAfterEastwardMovement(
    53.0f, -2.0f, 15.0);
  const LocationSnapshotStore::Snapshot second = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, fifteenMetresEast, 3000);
  CHECK(publisher.update(
    demand.hasTrackingDemand(), effective, second, 3000));

  CHECK(demand.stopTracking(responsive.sessionId));
  CHECK(demand.effectiveTrackingOptions(effective));
  CHECK(effective.updateIntervalMs == 5000);
  CHECK(effective.minimumMovementMeters == 25);

  const float thirtyMetresEast = longitudeAfterEastwardMovement(
    53.0f, -2.0f, 30.0);
  const LocationSnapshotStore::Snapshot third = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, thirtyMetresEast, 8000);
  CHECK(!publisher.update(
    demand.hasTrackingDemand(), effective, third, 8000));

  const float fortyMetresEast = longitudeAfterEastwardMovement(
    53.0f, -2.0f, 50.0);
  const LocationSnapshotStore::Snapshot fourth = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, fortyMetresEast, 9000);
  CHECK(publisher.update(
    demand.hasTrackingDemand(), effective, fourth, 9000));

  CHECK(demand.stopTracking(slow.sessionId));
  CHECK(!demand.hasTrackingDemand());
  CHECK(!publisher.update(
    demand.hasTrackingDemand(), effective, fourth, 10000));
  CHECK(!publisher.snapshot().active);
}

void anEarlyFixCanBeReconsideredWhenTheIntervalExpires() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(1000, 0);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  const LocationSnapshotStore::Snapshot early = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1990);
  CHECK(!publisher.update(true, trackingOptions, early, 1990));
  CHECK(publisher.update(true, trackingOptions, early, 2000));
  CHECK(publisher.snapshot().fixObservedAtMs == 1990);
}

void freshInputKeepsAStationarySampleAvailableAndRecoveryPublishesImmediately() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(20000, 25);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  const LocationSnapshotStore::Snapshot stationaryFresh = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 4000);
  // The platform loop observes the new GNSS epoch while the original sample
  // is still fresh; later polls keep its availability current without
  // publishing a stationary sample before the requested interval.
  CHECK(!publisher.update(
    true, trackingOptions, stationaryFresh, 4000));
  CHECK(!publisher.update(
    true, trackingOptions, stationaryFresh, 7000));
  CHECK(publisher.hasFreshSample(7000));
  CHECK(publisher.snapshot().fixObservedAtMs == 1000);
  CHECK(publisher.snapshot().currentGnssFixObservedAtMs == 4000);

  CHECK(!publisher.update(
    true, trackingOptions, stationaryFresh, 12001));
  CHECK(!publisher.hasFreshSample(12001));

  const LocationSnapshotStore::Snapshot reacquired = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 13000);
  CHECK(publisher.update(
    true, trackingOptions, reacquired, 13000));
  CHECK(publisher.hasFreshSample(13000));
  CHECK(publisher.snapshot().fixObservedAtMs == 13000);
  CHECK(publisher.snapshot().publishedAtMs == 13000);
  CHECK(!publisher.hasFreshSample(18001));
}

void aNewTrackingGenerationResetsThePublisherWithoutAnObservedGap() {
  const LocationDemandManager::ProviderCapabilities capabilities(
    false,
    LocationAccuracyPreference::LowPower,
    true,
    LocationAccuracyPreference::Balanced);
  LocationDemandManager demand(capabilities);
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(20000, 25);

  const LocationDemandManager::TrackingSessionResult firstSession =
    demand.startTracking(trackingOptions);
  CHECK(firstSession.accepted());
  const uint32_t firstGeneration = demand.trackingGeneration();
  const LocationSnapshotStore::Snapshot firstFix = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(
    demand.hasTrackingDemand(), trackingOptions, firstFix, 1000,
    firstGeneration));

  CHECK(demand.stopTracking(firstSession.sessionId));
  const LocationDemandManager::TrackingSessionResult restartedSession =
    demand.startTracking(trackingOptions);
  CHECK(restartedSession.accepted());
  CHECK(demand.trackingGeneration() != firstGeneration);

  const LocationSnapshotStore::Snapshot restartedFix = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 2000);
  CHECK(publisher.update(
    demand.hasTrackingDemand(), trackingOptions, restartedFix, 2000,
    demand.trackingGeneration()));
  CHECK(publisher.snapshot().fixObservedAtMs == 2000);
  CHECK(publisher.snapshot().publishedAtMs == 2000);

  CHECK(demand.stopTracking(restartedSession.sessionId));
  CHECK(!publisher.update(
    demand.hasTrackingDemand(), trackingOptions, restartedFix, 3000,
    demand.trackingGeneration()));
  const LocationDemandManager::TrackingSessionResult afterObservedGap =
    demand.startTracking(trackingOptions);
  CHECK(afterObservedGap.accepted());
  const LocationSnapshotStore::Snapshot afterGapFix = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 4000);
  CHECK(publisher.update(
    demand.hasTrackingDemand(), trackingOptions, afterGapFix, 4000,
    demand.trackingGeneration()));
  CHECK(publisher.snapshot().fixObservedAtMs == 4000);
}

void aFixPublishedAtTheIntervalBoundaryIsNotPublishedTwice() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(1000, 0);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  const LocationSnapshotStore::Snapshot early = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1990);
  CHECK(!publisher.update(true, trackingOptions, early, 1990));
  CHECK(publisher.update(true, trackingOptions, early, 2000));
  CHECK(!publisher.update(true, trackingOptions, early, 2001));
}

void aFreshFixAfterAnUnobservedStaleGapPublishesImmediately() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(20000, 25);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  // No publisher update occurs during the >5 second GNSS gap.
  const LocationSnapshotStore::Snapshot reacquired = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 7001);
  CHECK(publisher.update(true, trackingOptions, reacquired, 7001));
  CHECK(publisher.snapshot().fixObservedAtMs == 7001);
  CHECK(publisher.snapshot().publishedAtMs == 7001);
  CHECK(publisher.hasFreshSample(7001));
}

void aCachedFixIsReconsideredWhenMergedMovementThresholdTightens() {
  const LocationDemandManager::ProviderCapabilities capabilities(
    false,
    LocationAccuracyPreference::LowPower,
    true,
    LocationAccuracyPreference::Balanced);
  LocationDemandManager demand(capabilities);
  LocationTrackingPublisher publisher;

  const LocationDemandManager::TrackingSessionResult relaxed =
    demand.startTracking(options(1000, 25));
  CHECK(relaxed.accepted());
  LocationOptions effective;
  CHECK(demand.effectiveTrackingOptions(effective));

  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, -2.0f, 1000);
  CHECK(publisher.update(
    demand.hasTrackingDemand(), effective, first, 1000,
    demand.trackingGeneration()));

  const float fifteenMetresEast = longitudeAfterEastwardMovement(
    53.0f, -2.0f, 15.0);
  const LocationSnapshotStore::Snapshot candidate = makeLocation(
    LocationSnapshotStore::Source::Gnss, 53.0f, fifteenMetresEast, 2000);
  CHECK(!publisher.update(
    demand.hasTrackingDemand(), effective, candidate, 2000,
    demand.trackingGeneration()));

  const LocationDemandManager::TrackingSessionResult tighter =
    demand.startTracking(options(1000, 10));
  CHECK(tighter.accepted());
  CHECK(demand.effectiveTrackingOptions(effective));
  CHECK(effective.minimumMovementMeters == 10);

  // No new GNSS epoch is required: the same current fix is re-evaluated
  // against the newly merged threshold.
  CHECK(publisher.update(
    demand.hasTrackingDemand(), effective, candidate, 2001,
    demand.trackingGeneration()));
  CHECK(publisher.snapshot().fixObservedAtMs == 2000);
}

void shortLatitudeMovementPreservesSubDegreePrecision() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(1000, 5);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 30.0f, 0.0f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  const LocationSnapshotStore::Snapshot second = makeLocation(
    LocationSnapshotStore::Source::Gnss, 30.000045776f, 0.0f, 2000);
  CHECK(publisher.update(true, trackingOptions, second, 2000));
}

void shortAntimeridianMovementUsesWrappedLongitudeDelta() {
  LocationTrackingPublisher publisher;
  const LocationOptions trackingOptions = options(1000, 3);
  const LocationSnapshotStore::Snapshot first = makeLocation(
    LocationSnapshotStore::Source::Gnss, 0.0f, 179.99998f, 1000);
  CHECK(publisher.update(true, trackingOptions, first, 1000));

  const LocationSnapshotStore::Snapshot second = makeLocation(
    LocationSnapshotStore::Source::Gnss, 0.0f, -179.99998f, 2000);
  CHECK(publisher.update(true, trackingOptions, second, 2000));
}

}  // namespace

int main() {
  noDemandDoesNotPublishAndClearsTheTrackingStream();
  firstFreshGnssFixIsPublishedImmediately();
  intervalAndMovementThresholdAreBothApplied();
  updateIntervalSuppressesSamplesEvenWhenTheDeviceMoves();
  staleAndNetworkFixesAreNotPublishedAsTrackingSamples();
  wrapSafeCadenceAndStoppingDemandAreHandled();
  trackingSessionsDriveTheMergedProviderOptions();
  anEarlyFixCanBeReconsideredWhenTheIntervalExpires();
  freshInputKeepsAStationarySampleAvailableAndRecoveryPublishesImmediately();
  aNewTrackingGenerationResetsThePublisherWithoutAnObservedGap();
  aFixPublishedAtTheIntervalBoundaryIsNotPublishedTwice();
  aFreshFixAfterAnUnobservedStaleGapPublishesImmediately();
  aCachedFixIsReconsideredWhenMergedMovementThresholdTightens();
  shortLatitudeMovementPreservesSubDegreePrecision();
  shortAntimeridianMovementUsesWrappedLongitudeDelta();

  if (failures != 0) {
    fprintf(stderr, "%d LocationTrackingPublisher test(s) failed.\n", failures);
    return EXIT_FAILURE;
  }

  printf("LocationTrackingPublisher tests passed.\n");
  return EXIT_SUCCESS;
}
