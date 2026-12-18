#ifndef ESP32_GADGET_MAPS_APP_H
#define ESP32_GADGET_MAPS_APP_H

#include <stdint.h>

#include "../Application.h"
#include "../../services/LocationSnapshot.h"
#include "../../services/LocationSourceArbitration.h"
#include "../../services/LocationDemandManager.h"
#include "../../services/LocationTrackingPublisher.h"

// First Maps consumer of the platform location contract. The app owns only
// its explicit tracking-session token and presentation state; GNSS ingestion,
// source arbitration and sample publication remain platform-owned.
class MapsApp : public Application {
 public:
  enum class TrackingStatus : uint8_t {
    Stopped = 0,
    Active,
    ProviderUnavailable,
    UnsupportedAccuracy,
    InvalidOptions,
    CapacityReached,
    ReleaseFailed
  };

  enum {
    DefaultTrackingIntervalMs = 1000UL,
    DefaultMinimumMovementMeters = 5UL,
    TapSlopPx = 12,
    TrackingControlLeft = 8,
    TrackingControlTop = 192,
    TrackingControlRight = 312,
    TrackingControlBottom = 232
  };

  struct ViewState {
    LocationSnapshotStore::Snapshot location;
    LocationTrackingPublisher::Snapshot tracking;
    TrackingStatus trackingStatus;
    bool locationFresh;
    bool trackingSessionActive;
    bool trackingSampleFresh;
    uint8_t trackingSessionCount;
    uint32_t nowMs;
    uint32_t locationAgeMs;
    uint32_t trackingInputAgeMs;
    uint32_t trackingSampleAgeMs;

    ViewState()
        : location(),
          tracking(),
          trackingStatus(TrackingStatus::Stopped),
          locationFresh(false),
          trackingSessionActive(false),
          trackingSampleFresh(false),
          trackingSessionCount(0),
          nowMs(0),
          locationAgeMs(0),
          trackingInputAgeMs(0),
          trackingSampleAgeMs(0) {}
  };

  struct Hooks {
    uint32_t (*millisNow)();
    void (*draw)(const ViewState&);

    Hooks() : millisNow(nullptr), draw(nullptr) {}
  };

  MapsApp(
      const LocationSnapshotStore& location,
      LocationDemandManager& demand,
      const LocationTrackingPublisher& trackingPublisher)
      : location_(location),
        demand_(demand),
        trackingPublisher_(trackingPublisher),
        hooks_(),
        configured_(false),
        hasStarted_(false),
        active_(false),
        trackingSessionId_(0),
        trackingStatus_(TrackingStatus::Stopped),
        touchActive_(false),
        touchMoved_(false),
        touchStartX_(0),
        touchStartY_(0),
        forceRedraw_(true),
        lastRenderMs_(0),
        lastLocationRevision_(0),
        lastTrackingRevision_(0),
        viewState_() {}

  const char* id() const override {
    return "map";
  }

  bool configure(const Hooks& hooks) {
    if (active_ || hooks.millisNow == nullptr || hooks.draw == nullptr) {
      return false;
    }
    hooks_ = hooks;
    configured_ = true;
    return true;
  }

  bool begin() override {
    if (active_ || hasStarted_ || !configured_) {
      return false;
    }
    hasStarted_ = true;
    active_ = true;
    resetTouch();
    trackingSessionId_ = 0;
    trackingStatus_ = TrackingStatus::Stopped;
    render(true);
    return true;
  }

  bool resume() override {
    if (active_ || !hasStarted_ || !configured_) {
      return false;
    }
    active_ = true;
    resetTouch();
    // Suspending Maps always releases its session. Live tracking is an
    // explicit foreground mode and must be started again after resuming.
    trackingSessionId_ = 0;
    trackingStatus_ = TrackingStatus::Stopped;
    render(true);
    return true;
  }

  void handleInput(const ApplicationInputEvent& event) override {
    if (!active_) {
      resetTouch();
      return;
    }

    if (event.touchStarted && event.hasPosition) {
      touchActive_ = true;
      touchMoved_ = false;
      touchStartX_ = event.x;
      touchStartY_ = event.y;
    }

    if (touchActive_ && event.touchPresent && event.hasPosition &&
        (absoluteDifference(event.x, touchStartX_) > TapSlopPx ||
         absoluteDifference(event.y, touchStartY_) > TapSlopPx)) {
      touchMoved_ = true;
    }

    if (touchActive_ && event.touchReleased) {
      if (!touchMoved_ && event.hasPosition &&
          isTrackingControl(touchStartX_, touchStartY_) &&
          isTrackingControl(event.x, event.y)) {
        toggleTracking();
      }
      resetTouch();
    }
  }

  void update() override {
    if (!active_) {
      return;
    }

    const uint32_t nowMs = hooks_.millisNow();
    const LocationSnapshotStore::Snapshot location = location_.snapshot();
    const LocationTrackingPublisher::Snapshot tracking =
      trackingPublisher_.snapshot();

    const bool locationChanged =
      location.revision != lastLocationRevision_;
    const bool trackingChanged =
      tracking.revision != lastTrackingRevision_;
    const bool freshnessRefreshDue =
      static_cast<uint32_t>(nowMs - lastRenderMs_) >= 1000UL;

    if (forceRedraw_ || locationChanged || trackingChanged ||
        freshnessRefreshDue) {
      render(true);
    }
  }

  void suspend() override {
    releaseTrackingSession();
    active_ = false;
    resetTouch();
  }

  void end() override {
    suspend();
  }

  void refreshDisplay() {
    if (active_) {
      render(true);
    }
  }

  bool isActive() const {
    return active_;
  }

  bool isTracking() const {
    return trackingSessionId_ != 0;
  }

  LocationDemandManager::LocationSessionId trackingSessionId() const {
    return trackingSessionId_;
  }

  const ViewState& viewState() const {
    return viewState_;
  }

 private:
  const LocationSnapshotStore& location_;
  LocationDemandManager& demand_;
  const LocationTrackingPublisher& trackingPublisher_;
  Hooks hooks_;
  bool configured_;
  bool hasStarted_;
  bool active_;
  LocationDemandManager::LocationSessionId trackingSessionId_;
  TrackingStatus trackingStatus_;
  bool touchActive_;
  bool touchMoved_;
  int16_t touchStartX_;
  int16_t touchStartY_;
  bool forceRedraw_;
  uint32_t lastRenderMs_;
  uint32_t lastLocationRevision_;
  uint32_t lastTrackingRevision_;
  ViewState viewState_;

  void toggleTracking() {
    if (trackingSessionId_ != 0) {
      releaseTrackingSession();
    } else {
      LocationOptions options;
      options.preferredAccuracy = LocationAccuracyPreference::Balanced;
      options.updateIntervalMs = DefaultTrackingIntervalMs;
      options.minimumMovementMeters = DefaultMinimumMovementMeters;

      const LocationDemandManager::TrackingSessionResult result =
        demand_.startTracking(options);
      if (result.accepted()) {
        trackingSessionId_ = result.sessionId;
        trackingStatus_ = TrackingStatus::Active;
      } else {
        trackingStatus_ = mapSessionStatus(result.status);
      }
    }
    render(true);
  }

  void releaseTrackingSession() {
    if (trackingSessionId_ == 0) {
      trackingStatus_ = TrackingStatus::Stopped;
      return;
    }

    const bool released = demand_.stopTracking(trackingSessionId_);
    trackingSessionId_ = 0;
    trackingStatus_ = released
      ? TrackingStatus::Stopped
      : TrackingStatus::ReleaseFailed;
    forceRedraw_ = true;
  }

  void render(bool force) {
    if (!active_ || hooks_.draw == nullptr) {
      return;
    }

    const uint32_t nowMs = hooks_.millisNow();
    viewState_.location = location_.snapshot();
    viewState_.tracking = trackingPublisher_.snapshot();
    viewState_.trackingStatus = trackingStatus_;
    viewState_.locationFresh =
      viewState_.location.valid &&
      !LocationSourceArbitration::isStale(viewState_.location, nowMs);
    viewState_.trackingSessionActive = trackingSessionId_ != 0;
    viewState_.trackingSampleFresh =
      viewState_.trackingSessionActive &&
      trackingPublisher_.hasFreshSample(nowMs);
    viewState_.trackingSessionCount = demand_.trackingSessionCount();
    viewState_.nowMs = nowMs;
    viewState_.locationAgeMs = viewState_.location.valid
      ? static_cast<uint32_t>(nowMs - viewState_.location.observedAtMs)
      : 0;
    viewState_.trackingInputAgeMs =
      viewState_.tracking.hasCurrentGnssFix
        ? static_cast<uint32_t>(
            nowMs - viewState_.tracking.currentGnssFixObservedAtMs)
        : 0;
    viewState_.trackingSampleAgeMs = viewState_.tracking.hasSample
      ? static_cast<uint32_t>(
          nowMs - viewState_.tracking.fixObservedAtMs)
      : 0;

    hooks_.draw(viewState_);
    lastRenderMs_ = nowMs;
    lastLocationRevision_ = viewState_.location.revision;
    lastTrackingRevision_ = viewState_.tracking.revision;
    forceRedraw_ = !force;
  }

  static TrackingStatus mapSessionStatus(
      LocationDemandManager::SessionStatus status) {
    switch (status) {
      case LocationDemandManager::SessionStatus::ProviderUnavailable:
        return TrackingStatus::ProviderUnavailable;
      case LocationDemandManager::SessionStatus::UnsupportedAccuracy:
        return TrackingStatus::UnsupportedAccuracy;
      case LocationDemandManager::SessionStatus::InvalidOptions:
        return TrackingStatus::InvalidOptions;
      case LocationDemandManager::SessionStatus::CapacityReached:
        return TrackingStatus::CapacityReached;
      case LocationDemandManager::SessionStatus::Accepted:
      default:
        return TrackingStatus::Stopped;
    }
  }

  static bool isTrackingControl(int x, int y) {
    return x >= TrackingControlLeft && x < TrackingControlRight &&
           y >= TrackingControlTop && y < TrackingControlBottom;
  }

  static int absoluteDifference(int left, int right) {
    const int difference = left - right;
    return difference < 0 ? -difference : difference;
  }

  void resetTouch() {
    touchActive_ = false;
    touchMoved_ = false;
    touchStartX_ = 0;
    touchStartY_ = 0;
  }
};

#endif  // ESP32_GADGET_MAPS_APP_H
