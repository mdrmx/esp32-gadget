#pragma once

#include <stdint.h>

#include "LocationOptions.h"

// Bounded, platform-neutral consumer demand for location acquisition.
//
// This class records demand; it does not access a provider, task, queue,
// snapshot store or application lifecycle. The platform composition root
// drains one-shot batches and applies the merged tracking options to whichever
// providers are currently available.
class LocationDemandManager {
public:
  typedef uint32_t LocationRequestId;
  typedef uint32_t LocationSessionId;
  typedef uint32_t TrackingGeneration;

  enum {
    MaxOneShotRequests = 4,
    MaxTrackingSessions = 4
  };

  enum class RequestStatus : uint8_t {
    Accepted = 0,
    ProviderUnavailable,
    UnsupportedAccuracy,
    InvalidOptions,
    CapacityReached
  };

  enum class SessionStatus : uint8_t {
    Accepted = 0,
    ProviderUnavailable,
    UnsupportedAccuracy,
    InvalidOptions,
    CapacityReached
  };

  struct OneShotRequestResult {
    RequestStatus status;
    LocationRequestId requestId;

    OneShotRequestResult(
      RequestStatus resultStatus = RequestStatus::ProviderUnavailable,
      LocationRequestId id = 0)
        : status(resultStatus), requestId(id) {}

    bool accepted() const {
      return status == RequestStatus::Accepted && requestId != 0;
    }
  };

  struct TrackingSessionResult {
    SessionStatus status;
    LocationSessionId sessionId;

    TrackingSessionResult(
      SessionStatus resultStatus = SessionStatus::ProviderUnavailable,
      LocationSessionId id = 0)
        : status(resultStatus), sessionId(id) {}

    bool accepted() const {
      return status == SessionStatus::Accepted && sessionId != 0;
    }
  };

  struct ProviderCapabilities {
    bool oneShotAvailable;
    LocationAccuracyPreference oneShotMaximumAccuracy;
    bool trackingAvailable;
    LocationAccuracyPreference trackingMaximumAccuracy;

    ProviderCapabilities()
        : oneShotAvailable(false),
          oneShotMaximumAccuracy(LocationAccuracyPreference::LowPower),
          trackingAvailable(false),
          trackingMaximumAccuracy(LocationAccuracyPreference::LowPower) {}

    ProviderCapabilities(
      bool supportsOneShot,
      LocationAccuracyPreference maximumOneShotAccuracy,
      bool supportsTracking,
      LocationAccuracyPreference maximumTrackingAccuracy)
        : oneShotAvailable(supportsOneShot),
          oneShotMaximumAccuracy(maximumOneShotAccuracy),
          trackingAvailable(supportsTracking),
          trackingMaximumAccuracy(maximumTrackingAccuracy) {}
  };

  LocationDemandManager()
      : capabilities_(),
        oneShotRequests_(),
        trackingSessions_(),
        nextRequestId_(1),
        nextSessionId_(1),
        trackingGeneration_(0),
        oneShotBatchInFlight_(false) {}

  explicit LocationDemandManager(
    const ProviderCapabilities& capabilities)
      : capabilities_(capabilities),
        oneShotRequests_(),
        trackingSessions_(),
        nextRequestId_(1),
        nextSessionId_(1),
        trackingGeneration_(0),
        oneShotBatchInFlight_(false) {}

  // Configure provider support after platform providers have successfully
  // initialised and before consumers submit demand. Refuse changes while any
  // request or session is active so accepted demand cannot lose its provider.
  bool configureProviderCapabilities(
    const ProviderCapabilities& capabilities) {
    if (oneShotRequestCount() != 0 || hasTrackingDemand()) {
      return false;
    }
    capabilities_ = capabilities;
    return true;
  }

  // Accepts immediately or returns an explicit reason for rejection. Accepted
  // requests remain platform-owned until a provider batch completes, even if
  // the requesting application is suspended or closed.
  OneShotRequestResult requestOneShot(const LocationOptions& options) {
    if (!LocationOptions::isValid(options)) {
      return OneShotRequestResult(RequestStatus::InvalidOptions);
    }
    if (!capabilities_.oneShotAvailable) {
      return OneShotRequestResult(RequestStatus::ProviderUnavailable);
    }
    if (!supportsAccuracy(
          options.preferredAccuracy,
          capabilities_.oneShotMaximumAccuracy)) {
      return OneShotRequestResult(RequestStatus::UnsupportedAccuracy);
    }

    OneShotSlot* slot = findFreeOneShotSlot();
    if (slot == nullptr) {
      return OneShotRequestResult(RequestStatus::CapacityReached);
    }

    const LocationRequestId id = allocateRequestId();
    if (id == 0) {
      return OneShotRequestResult(RequestStatus::CapacityReached);
    }

    slot->id = id;
    slot->state = OneShotState::Pending;
    slot->options = options;
    return OneShotRequestResult(RequestStatus::Accepted, id);
  }

  // Cancels only work that has not entered a provider batch. In-flight work is
  // deliberately independent of the caller's lifecycle.
  bool cancelOneShotRequest(LocationRequestId requestId) {
    if (requestId == 0) return false;
    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      OneShotSlot& slot = oneShotRequests_[i];
      if (slot.id != requestId || slot.state != OneShotState::Pending) {
        continue;
      }
      clearOneShotSlot(slot);
      return true;
    }
    return false;
  }

  bool hasPendingOneShot() const {
    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      if (oneShotRequests_[i].state == OneShotState::Pending) {
        return true;
      }
    }
    return false;
  }

  bool hasOneShotBatchInFlight() const {
    return oneShotBatchInFlight_;
  }

  uint8_t oneShotRequestCount() const {
    uint8_t count = 0;
    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      if (oneShotRequests_[i].state != OneShotState::Free) {
        ++count;
      }
    }
    return count;
  }

  // Claims all requests currently pending as one provider batch. Concurrent
  // one-shot requests coalesce to the strongest requested accuracy; cadence
  // and movement thresholds apply only to ongoing tracking. Requests arriving
  // after this call remain pending for the next batch.
  bool beginOneShotBatch(LocationOptions& mergedOptions) {
    mergedOptions = LocationOptions();
    if (oneShotBatchInFlight_) {
      return false;
    }

    bool found = false;
    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      OneShotSlot& slot = oneShotRequests_[i];
      if (slot.state != OneShotState::Pending) {
        continue;
      }

      if (!found) {
        mergedOptions.preferredAccuracy = slot.options.preferredAccuracy;
        found = true;
      } else if (static_cast<uint8_t>(slot.options.preferredAccuracy) >
                 static_cast<uint8_t>(mergedOptions.preferredAccuracy)) {
        mergedOptions.preferredAccuracy = slot.options.preferredAccuracy;
      }
      slot.state = OneShotState::InFlight;
    }

    oneShotBatchInFlight_ = found;
    return found;
  }

  // Completes the current provider batch, releasing all request IDs it
  // contained. Provider success/failure is published separately in the shared
  // LocationSnapshotStore; request completion itself never fabricates a fix.
  bool completeOneShotBatch() {
    if (!oneShotBatchInFlight_) {
      return false;
    }

    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      if (oneShotRequests_[i].state == OneShotState::InFlight) {
        clearOneShotSlot(oneShotRequests_[i]);
      }
    }
    oneShotBatchInFlight_ = false;
    return true;
  }

  // Requeues a claimed batch if the platform could not submit it to its
  // provider worker. No request is lost or completed by a queue rejection.
  bool requeueOneShotBatch() {
    if (!oneShotBatchInFlight_) {
      return false;
    }

    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      if (oneShotRequests_[i].state == OneShotState::InFlight) {
        oneShotRequests_[i].state = OneShotState::Pending;
      }
    }
    oneShotBatchInFlight_ = false;
    return true;
  }

  // A live tracking provider must be explicitly advertised before sessions can
  // be accepted. The current P1 Wi-Fi/IP provider intentionally does not.
  TrackingSessionResult startTracking(const LocationOptions& options) {
    if (!LocationOptions::isValid(options)) {
      return TrackingSessionResult(SessionStatus::InvalidOptions);
    }
    if (!capabilities_.trackingAvailable) {
      return TrackingSessionResult(SessionStatus::ProviderUnavailable);
    }
    if (!supportsAccuracy(
          options.preferredAccuracy,
          capabilities_.trackingMaximumAccuracy)) {
      return TrackingSessionResult(SessionStatus::UnsupportedAccuracy);
    }

    TrackingSlot* slot = findFreeTrackingSlot();
    if (slot == nullptr) {
      return TrackingSessionResult(SessionStatus::CapacityReached);
    }

    const LocationSessionId id = allocateSessionId();
    if (id == 0) {
      return TrackingSessionResult(SessionStatus::CapacityReached);
    }

    const bool startsNewTrackingLifetime = !hasTrackingDemand();
    slot->id = id;
    slot->options = options;
    if (startsNewTrackingLifetime) {
      ++trackingGeneration_;
      if (trackingGeneration_ == 0) ++trackingGeneration_;
    }
    return TrackingSessionResult(SessionStatus::Accepted, id);
  }

  // Releasing a session is idempotence-safe: unknown, zero and already
  // released tokens return false without changing other consumers' demand.
  bool stopTracking(LocationSessionId sessionId) {
    if (sessionId == 0) return false;
    for (uint8_t i = 0; i < MaxTrackingSessions; ++i) {
      TrackingSlot& slot = trackingSessions_[i];
      if (slot.id != sessionId) {
        continue;
      }
      slot.id = 0;
      slot.options = LocationOptions();
      return true;
    }
    return false;
  }

  bool hasTrackingDemand() const {
    return trackingSessionCount() > 0;
  }

  uint8_t trackingSessionCount() const {
    uint8_t count = 0;
    for (uint8_t i = 0; i < MaxTrackingSessions; ++i) {
      if (trackingSessions_[i].id != 0) {
        ++count;
      }
    }
    return count;
  }

  TrackingGeneration trackingGeneration() const {
    return trackingGeneration_;
  }

  // Returns the options required to satisfy every active session. The
  // strongest accuracy, shortest interval and smallest movement threshold
  // win; releasing a token automatically relaxes the aggregate demand.
  bool effectiveTrackingOptions(LocationOptions& mergedOptions) const {
    mergedOptions = LocationOptions();
    bool found = false;
    for (uint8_t i = 0; i < MaxTrackingSessions; ++i) {
      const TrackingSlot& slot = trackingSessions_[i];
      if (slot.id == 0) {
        continue;
      }
      if (!found) {
        mergedOptions = slot.options;
        found = true;
      } else {
        mergeOptions(mergedOptions, slot.options);
      }
    }
    return found;
  }

  const ProviderCapabilities& providerCapabilities() const {
    return capabilities_;
  }

private:
  enum class OneShotState : uint8_t {
    Free = 0,
    Pending,
    InFlight
  };

  struct OneShotSlot {
    LocationRequestId id;
    OneShotState state;
    LocationOptions options;
    OneShotSlot()
        : id(0), state(OneShotState::Free), options() {}
  };

  struct TrackingSlot {
    LocationSessionId id;
    LocationOptions options;
    TrackingSlot() : id(0), options() {}
  };

  ProviderCapabilities capabilities_;
  OneShotSlot oneShotRequests_[MaxOneShotRequests];
  TrackingSlot trackingSessions_[MaxTrackingSessions];
  LocationRequestId nextRequestId_;
  LocationSessionId nextSessionId_;
  TrackingGeneration trackingGeneration_;
  bool oneShotBatchInFlight_;

  static bool supportsAccuracy(
    LocationAccuracyPreference requested,
    LocationAccuracyPreference maximum) {
    return LocationOptions::isValidAccuracy(requested) &&
           LocationOptions::isValidAccuracy(maximum) &&
           static_cast<uint8_t>(requested) <=
             static_cast<uint8_t>(maximum);
  }

  static void mergeOptions(
    LocationOptions& target,
    const LocationOptions& incoming) {
    if (static_cast<uint8_t>(incoming.preferredAccuracy) >
        static_cast<uint8_t>(target.preferredAccuracy)) {
      target.preferredAccuracy = incoming.preferredAccuracy;
    }
    if (incoming.updateIntervalMs < target.updateIntervalMs) {
      target.updateIntervalMs = incoming.updateIntervalMs;
    }
    if (incoming.minimumMovementMeters <
        target.minimumMovementMeters) {
      target.minimumMovementMeters = incoming.minimumMovementMeters;
    }
  }

  OneShotSlot* findFreeOneShotSlot() {
    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      if (oneShotRequests_[i].state == OneShotState::Free) {
        return &oneShotRequests_[i];
      }
    }
    return nullptr;
  }

  TrackingSlot* findFreeTrackingSlot() {
    for (uint8_t i = 0; i < MaxTrackingSessions; ++i) {
      if (trackingSessions_[i].id == 0) {
        return &trackingSessions_[i];
      }
    }
    return nullptr;
  }

  bool requestIdInUse(LocationRequestId id) const {
    for (uint8_t i = 0; i < MaxOneShotRequests; ++i) {
      if (oneShotRequests_[i].id == id) return true;
    }
    return false;
  }

  bool sessionIdInUse(LocationSessionId id) const {
    for (uint8_t i = 0; i < MaxTrackingSessions; ++i) {
      if (trackingSessions_[i].id == id) return true;
    }
    return false;
  }

  LocationRequestId allocateRequestId() {
    for (;;) {
      LocationRequestId candidate = nextRequestId_++;
      if (nextRequestId_ == 0) nextRequestId_ = 1;
      if (candidate != 0 && !requestIdInUse(candidate)) {
        return candidate;
      }
    }
  }

  LocationSessionId allocateSessionId() {
    for (;;) {
      LocationSessionId candidate = nextSessionId_++;
      if (nextSessionId_ == 0) nextSessionId_ = 1;
      if (candidate != 0 && !sessionIdInUse(candidate)) {
        return candidate;
      }
    }
  }

  static void clearOneShotSlot(OneShotSlot& slot) {
    slot.id = 0;
    slot.state = OneShotState::Free;
    slot.options = LocationOptions();
  }
};
