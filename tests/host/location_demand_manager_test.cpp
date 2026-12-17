#include "src/services/LocationDemandManager.h"

#include <stdint.h>
#include <stdio.h>

namespace {
int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

LocationDemandManager::ProviderCapabilities networkProvider() {
  return LocationDemandManager::ProviderCapabilities(
    true,
    LocationAccuracyPreference::Balanced,
    false,
    LocationAccuracyPreference::LowPower);
}

LocationDemandManager::ProviderCapabilities trackingProvider() {
  return LocationDemandManager::ProviderCapabilities(
    true,
    LocationAccuracyPreference::HighAccuracy,
    true,
    LocationAccuracyPreference::HighAccuracy);
}

LocationOptions options(
  LocationAccuracyPreference accuracy,
  uint32_t intervalMs,
  uint32_t movementMeters) {
  LocationOptions value;
  value.preferredAccuracy = accuracy;
  value.updateIntervalMs = intervalMs;
  value.minimumMovementMeters = movementMeters;
  return value;
}

void absentProvidersRejectDemandExplicitly() {
  LocationDemandManager manager;
  const LocationDemandManager::OneShotRequestResult oneShot =
    manager.requestOneShot(LocationOptions());
  const LocationDemandManager::TrackingSessionResult tracking =
    manager.startTracking(LocationOptions());

  CHECK(oneShot.status ==
        LocationDemandManager::RequestStatus::ProviderUnavailable);
  CHECK(oneShot.requestId == 0);
  CHECK(tracking.status ==
        LocationDemandManager::SessionStatus::ProviderUnavailable);
  CHECK(tracking.sessionId == 0);
  CHECK(!manager.hasPendingOneShot());
  CHECK(!manager.hasTrackingDemand());
}

void providerCapabilitiesAreLockedWhileDemandIsActive() {
  LocationDemandManager manager;
  CHECK(manager.configureProviderCapabilities(networkProvider()));

  const LocationDemandManager::OneShotRequestResult request =
    manager.requestOneShot(LocationOptions());
  CHECK(request.accepted());
  CHECK(!manager.configureProviderCapabilities(
    LocationDemandManager::ProviderCapabilities()));

  CHECK(manager.cancelOneShotRequest(request.requestId));
  CHECK(manager.configureProviderCapabilities(
    LocationDemandManager::ProviderCapabilities()));
  CHECK(manager.requestOneShot(LocationOptions()).status ==
        LocationDemandManager::RequestStatus::ProviderUnavailable);
}

void oneShotRequestsAreBoundedAndReturnDistinctTokens() {
  LocationDemandManager manager(networkProvider());
  LocationDemandManager::OneShotRequestResult requests[
    LocationDemandManager::MaxOneShotRequests];

  for (uint8_t i = 0; i < LocationDemandManager::MaxOneShotRequests; ++i) {
    requests[i] = manager.requestOneShot(LocationOptions());
    CHECK(requests[i].accepted());
    CHECK(requests[i].requestId != 0);
    for (uint8_t j = 0; j < i; ++j) {
      CHECK(requests[i].requestId != requests[j].requestId);
    }
  }

  const LocationDemandManager::OneShotRequestResult overflow =
    manager.requestOneShot(LocationOptions());
  CHECK(overflow.status ==
        LocationDemandManager::RequestStatus::CapacityReached);
  CHECK(overflow.requestId == 0);
  CHECK(manager.oneShotRequestCount() ==
        LocationDemandManager::MaxOneShotRequests);
}

void oneShotRequestsCoalesceAndNewRequestsWaitForNextBatch() {
  LocationDemandManager manager(networkProvider());
  const LocationDemandManager::OneShotRequestResult lowPower =
    manager.requestOneShot(options(
      LocationAccuracyPreference::LowPower, 5000UL, 20UL));
  const LocationDemandManager::OneShotRequestResult balanced =
    manager.requestOneShot(options(
      LocationAccuracyPreference::Balanced, 2000UL, 5UL));

  CHECK(lowPower.accepted());
  CHECK(balanced.accepted());

  LocationOptions merged;
  CHECK(manager.beginOneShotBatch(merged));
  CHECK(merged.preferredAccuracy ==
        LocationAccuracyPreference::Balanced);
  CHECK(merged.updateIntervalMs == LocationOptions::MinUpdateIntervalMs);
  CHECK(merged.minimumMovementMeters == 0UL);
  CHECK(manager.hasOneShotBatchInFlight());
  CHECK(!manager.beginOneShotBatch(merged));

  const LocationDemandManager::OneShotRequestResult later =
    manager.requestOneShot(options(
      LocationAccuracyPreference::LowPower, 3000UL, 10UL));
  CHECK(later.accepted());
  CHECK(manager.hasPendingOneShot());
  CHECK(!manager.cancelOneShotRequest(lowPower.requestId));

  CHECK(manager.completeOneShotBatch());
  CHECK(!manager.hasOneShotBatchInFlight());
  CHECK(manager.oneShotRequestCount() == 1);
  CHECK(manager.beginOneShotBatch(merged));
  CHECK(merged.preferredAccuracy ==
        LocationAccuracyPreference::LowPower);
  CHECK(merged.updateIntervalMs == LocationOptions::MinUpdateIntervalMs);
  CHECK(merged.minimumMovementMeters == 0UL);
  CHECK(manager.completeOneShotBatch());
  CHECK(manager.oneShotRequestCount() == 0);
  CHECK(!manager.completeOneShotBatch());
}

void rejectedWorkerSubmissionCanRequeueTheSameBatch() {
  LocationDemandManager manager(networkProvider());
  const LocationDemandManager::OneShotRequestResult request =
    manager.requestOneShot(LocationOptions());
  CHECK(request.accepted());

  LocationOptions merged;
  CHECK(manager.beginOneShotBatch(merged));
  CHECK(manager.requeueOneShotBatch());
  CHECK(!manager.hasOneShotBatchInFlight());
  CHECK(manager.hasPendingOneShot());

  CHECK(manager.beginOneShotBatch(merged));
  CHECK(manager.completeOneShotBatch());
  CHECK(manager.oneShotRequestCount() == 0);
}

void pendingRequestsCanBeCancelledWithoutCancellingInFlightWork() {
  LocationDemandManager manager(networkProvider());
  const LocationDemandManager::OneShotRequestResult request =
    manager.requestOneShot(LocationOptions());
  CHECK(request.accepted());
  CHECK(manager.cancelOneShotRequest(request.requestId));
  CHECK(!manager.cancelOneShotRequest(request.requestId));
  CHECK(!manager.hasPendingOneShot());

  const LocationDemandManager::OneShotRequestResult inFlight =
    manager.requestOneShot(LocationOptions());
  CHECK(inFlight.accepted());
  LocationOptions merged;
  CHECK(manager.beginOneShotBatch(merged));
  CHECK(!manager.cancelOneShotRequest(inFlight.requestId));
  CHECK(manager.completeOneShotBatch());
}

void unsupportedAccuracyAndInvalidOptionsAreRejected() {
  LocationDemandManager manager(networkProvider());
  const LocationDemandManager::OneShotRequestResult tooAccurate =
    manager.requestOneShot(options(
      LocationAccuracyPreference::HighAccuracy, 1000UL, 0UL));
  CHECK(tooAccurate.status ==
        LocationDemandManager::RequestStatus::UnsupportedAccuracy);

  LocationOptions invalidInterval;
  invalidInterval.updateIntervalMs =
    LocationOptions::MinUpdateIntervalMs - 1UL;
  CHECK(manager.requestOneShot(invalidInterval).status ==
        LocationDemandManager::RequestStatus::InvalidOptions);

  LocationOptions longInterval;
  longInterval.updateIntervalMs =
    LocationOptions::MaxUpdateIntervalMs + 1UL;
  CHECK(manager.requestOneShot(longInterval).status ==
        LocationDemandManager::RequestStatus::InvalidOptions);

  LocationOptions longMovement;
  longMovement.minimumMovementMeters =
    LocationOptions::MaxMinimumMovementMeters + 1UL;
  CHECK(manager.requestOneShot(longMovement).status ==
        LocationDemandManager::RequestStatus::InvalidOptions);

  LocationOptions invalidAccuracy;
  invalidAccuracy.preferredAccuracy =
    static_cast<LocationAccuracyPreference>(99);
  CHECK(manager.requestOneShot(invalidAccuracy).status ==
        LocationDemandManager::RequestStatus::InvalidOptions);
  CHECK(manager.oneShotRequestCount() == 0);
}

void trackingDemandMergesAndRelaxesWhenSessionsStop() {
  LocationDemandManager manager(trackingProvider());
  const LocationDemandManager::TrackingSessionResult lowPower =
    manager.startTracking(options(
      LocationAccuracyPreference::LowPower, 5000UL, 25UL));
  const LocationDemandManager::TrackingSessionResult highAccuracy =
    manager.startTracking(options(
      LocationAccuracyPreference::HighAccuracy, 2000UL, 10UL));
  const LocationDemandManager::TrackingSessionResult balanced =
    manager.startTracking(options(
      LocationAccuracyPreference::Balanced, 1500UL, 5UL));

  CHECK(lowPower.accepted());
  CHECK(highAccuracy.accepted());
  CHECK(balanced.accepted());
  CHECK(manager.hasTrackingDemand());
  CHECK(manager.trackingSessionCount() == 3);

  LocationOptions merged;
  CHECK(manager.effectiveTrackingOptions(merged));
  CHECK(merged.preferredAccuracy ==
        LocationAccuracyPreference::HighAccuracy);
  CHECK(merged.updateIntervalMs == 1500UL);
  CHECK(merged.minimumMovementMeters == 5UL);

  CHECK(manager.stopTracking(highAccuracy.sessionId));
  CHECK(!manager.stopTracking(highAccuracy.sessionId));
  CHECK(manager.trackingSessionCount() == 2);
  CHECK(manager.effectiveTrackingOptions(merged));
  CHECK(merged.preferredAccuracy ==
        LocationAccuracyPreference::Balanced);
  CHECK(merged.updateIntervalMs == 1500UL);
  CHECK(merged.minimumMovementMeters == 5UL);

  CHECK(manager.stopTracking(balanced.sessionId));
  CHECK(manager.effectiveTrackingOptions(merged));
  CHECK(merged.preferredAccuracy ==
        LocationAccuracyPreference::LowPower);
  CHECK(merged.updateIntervalMs == 5000UL);
  CHECK(merged.minimumMovementMeters == 25UL);

  CHECK(manager.stopTracking(lowPower.sessionId));
  CHECK(!manager.hasTrackingDemand());
  CHECK(!manager.effectiveTrackingOptions(merged));
  CHECK(manager.trackingSessionCount() == 0);
}

void trackingCapacityAndProviderLimitsAreEnforced() {
  LocationDemandManager manager(trackingProvider());
  LocationDemandManager::TrackingSessionResult sessions[
    LocationDemandManager::MaxTrackingSessions];

  for (uint8_t i = 0; i < LocationDemandManager::MaxTrackingSessions; ++i) {
    sessions[i] = manager.startTracking(LocationOptions());
    CHECK(sessions[i].accepted());
  }

  const LocationDemandManager::TrackingSessionResult overflow =
    manager.startTracking(LocationOptions());
  CHECK(overflow.status ==
        LocationDemandManager::SessionStatus::CapacityReached);
  CHECK(overflow.sessionId == 0);

  LocationDemandManager balancedOnly(networkProvider());
  const LocationDemandManager::TrackingSessionResult unsupported =
    balancedOnly.startTracking(LocationOptions());
  CHECK(unsupported.status ==
        LocationDemandManager::SessionStatus::ProviderUnavailable);
}

void trackingAccuracyLimitIsCheckedSeparately() {
  const LocationDemandManager::ProviderCapabilities balancedTracking(
    true,
    LocationAccuracyPreference::Balanced,
    true,
    LocationAccuracyPreference::Balanced);
  LocationDemandManager manager(balancedTracking);

  const LocationDemandManager::TrackingSessionResult tooAccurate =
    manager.startTracking(options(
      LocationAccuracyPreference::HighAccuracy, 1000UL, 0UL));
  CHECK(tooAccurate.status ==
        LocationDemandManager::SessionStatus::UnsupportedAccuracy);

  const LocationDemandManager::TrackingSessionResult accepted =
    manager.startTracking(options(
      LocationAccuracyPreference::Balanced, 1000UL, 0UL));
  CHECK(accepted.accepted());
  CHECK(manager.stopTracking(accepted.sessionId));
}

void trackingGenerationMarksOnlyNewDemandLifetimes() {
  LocationDemandManager manager(trackingProvider());
  CHECK(manager.trackingGeneration() == 0);

  const LocationDemandManager::TrackingSessionResult first =
    manager.startTracking(LocationOptions());
  CHECK(first.accepted());
  const uint32_t firstGeneration = manager.trackingGeneration();
  CHECK(firstGeneration != 0);

  const LocationDemandManager::TrackingSessionResult second =
    manager.startTracking(LocationOptions());
  CHECK(second.accepted());
  CHECK(manager.trackingGeneration() == firstGeneration);

  CHECK(manager.stopTracking(first.sessionId));
  CHECK(manager.trackingGeneration() == firstGeneration);
  CHECK(manager.stopTracking(second.sessionId));

  const LocationDemandManager::TrackingSessionResult restarted =
    manager.startTracking(LocationOptions());
  CHECK(restarted.accepted());
  CHECK(manager.trackingGeneration() != firstGeneration);
}

}  // namespace

int main() {
  absentProvidersRejectDemandExplicitly();
  providerCapabilitiesAreLockedWhileDemandIsActive();
  oneShotRequestsAreBoundedAndReturnDistinctTokens();
  oneShotRequestsCoalesceAndNewRequestsWaitForNextBatch();
  rejectedWorkerSubmissionCanRequeueTheSameBatch();
  pendingRequestsCanBeCancelledWithoutCancellingInFlightWork();
  unsupportedAccuracyAndInvalidOptionsAreRejected();
  trackingDemandMergesAndRelaxesWhenSessionsStop();
  trackingCapacityAndProviderLimitsAreEnforced();
  trackingAccuracyLimitIsCheckedSeparately();
  trackingGenerationMarksOnlyNewDemandLifetimes();

  if (failures != 0) {
    fprintf(stderr, "%d LocationDemandManager test(s) failed.\n", failures);
    return 1;
  }
  printf("LocationDemandManager tests passed.\n");
  return 0;
}
