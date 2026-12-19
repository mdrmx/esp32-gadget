#ifndef ESP32_GADGET_MAPS_APP_H
#define ESP32_GADGET_MAPS_APP_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "MapViewport.h"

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

  enum DirtyRegion : uint8_t {
    DirtyNone = 0,
    DirtyLocation = 1 << 0,
    DirtyGnssStatus = 1 << 1,
    DirtyTracking = 1 << 2,
    DirtyTrackingControl = 1 << 3,
    DirtyMap = 1 << 4
  };

  enum {
    DefaultTrackingIntervalMs = 1000UL,
    DefaultMinimumMovementMeters = 5UL,
    TapSlopPx = 12,
    TrackingControlLeft = 8,
    TrackingControlTop = 182,
    TrackingControlRight = 312,
    TrackingControlBottom = 212,
    MapViewportLeft = 8,
    MapViewportTop = 44,
    MapViewportWidth = 304,
    MapViewportHeight = 128,
    MapZoomControlLeft = 280,
    MapZoomControlRight = 308,
    MapRecenterTop = 48,
    MapRecenterBottom = 70,
    MapZoomInTop = 73,
    MapZoomInBottom = 95,
    MapZoomOutTop = 98,
    MapZoomOutBottom = 120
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
    MapViewport::State mapViewport;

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
          trackingSampleAgeMs(0),
          mapViewport() {}
  };

  struct Hooks {
    uint32_t (*millisNow)();
    // Full draw is reserved for first activation, resume and explicit
    // display restoration (for example, after a platform modal).
    void (*draw)(const ViewState&);
    // Normal data changes draw only the visible regions that changed.
    void (*drawIncremental)(const ViewState&, uint8_t dirtyRegions);

    Hooks()
        : millisNow(nullptr),
          draw(nullptr),
          drawIncremental(nullptr) {}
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
        mapViewport_(),
        touchActive_(false),
        touchStartedInMap_(false),
        touchMoved_(false),
        touchStartX_(0),
        touchStartY_(0),
        viewState_() {}

  const char* id() const override {
    return "map";
  }

  bool configure(const Hooks& hooks) {
    if (active_ || hooks.millisNow == nullptr ||
        hooks.draw == nullptr || hooks.drawIncremental == nullptr) {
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
    renderFull();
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
    renderFull();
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
      touchStartedInMap_ = isMapDragSurface(event.x, event.y);
      touchStartX_ = event.x;
      touchStartY_ = event.y;
    }

    // GestureRecognizer marks release samples touchPresent=false, but retains
    // their final coordinates. Apply the total drag once on release so cached
    // PNGs are not decoded repeatedly during finger movement.
    if (touchActive_ && event.hasPosition &&
        (event.touchPresent || event.touchReleased) &&
        (absoluteDifference(event.x, touchStartX_) > TapSlopPx ||
         absoluteDifference(event.y, touchStartY_) > TapSlopPx)) {
      touchMoved_ = true;
    }

    if (touchActive_ && event.touchReleased) {
      if (touchMoved_ && touchStartedInMap_ && event.hasPosition) {
        if (mapViewport_.panByPixels(
              static_cast<int16_t>(event.x - touchStartX_),
              static_cast<int16_t>(event.y - touchStartY_))) {
          renderIncremental();
        }
      } else if (!touchMoved_ && event.hasPosition) {
        handleTap(touchStartX_, touchStartY_, event.x, event.y);
      }
      resetTouch();
    }
  }

  void update() override {
    if (active_) {
      renderIncremental();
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
      renderFull();
    }
  }

  void refreshMap() {
    if (!active_ || hooks_.drawIncremental == nullptr) return;
    viewState_ = buildViewState();
    hooks_.drawIncremental(viewState_, DirtyMap);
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
  MapViewport mapViewport_;
  bool touchActive_;
  bool touchStartedInMap_;
  bool touchMoved_;
  int16_t touchStartX_;
  int16_t touchStartY_;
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
    renderIncremental();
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
  }

  ViewState buildViewState() {
    ViewState next;
    const uint32_t nowMs = hooks_.millisNow();
    next.location = location_.snapshot();
    const MapViewport::State& currentMapViewport = mapViewport_.state();
    const bool locationCoordinatesChanged =
      !viewState_.location.valid ||
      next.location.latitude != viewState_.location.latitude ||
      next.location.longitude != viewState_.location.longitude;
    if (next.location.valid &&
        next.location.source !=
          LocationSnapshotStore::Source::ConfiguredFallback &&
        (!currentMapViewport.valid || locationCoordinatesChanged)) {
      // Projection uses several software-emulated double-precision
      // transcendental operations on ESP32-S3. Recompute only for a new
      // measured position, or when the first measured fix initialises the map.
      mapViewport_.followLocation(
          next.location.latitude, next.location.longitude);
    }
    next.mapViewport = mapViewport_.state();
    next.tracking = trackingPublisher_.snapshot();
    next.trackingStatus = trackingStatus_;
    next.locationFresh =
      next.location.valid &&
      !LocationSourceArbitration::isStale(next.location, nowMs);
    next.trackingSessionActive = trackingSessionId_ != 0;
    next.trackingSampleFresh =
      next.trackingSessionActive &&
      trackingPublisher_.hasFreshSample(nowMs);
    next.trackingSessionCount = demand_.trackingSessionCount();
    next.nowMs = nowMs;
    next.locationAgeMs = next.location.valid
      ? static_cast<uint32_t>(nowMs - next.location.observedAtMs)
      : 0;
    next.trackingInputAgeMs =
      next.tracking.hasCurrentGnssFix
        ? static_cast<uint32_t>(
            nowMs - next.tracking.currentGnssFixObservedAtMs)
        : 0;
    next.trackingSampleAgeMs = next.tracking.hasSample
      ? static_cast<uint32_t>(
          nowMs - next.tracking.fixObservedAtMs)
      : 0;
    return next;
  }

  void renderFull() {
    if (!active_ || hooks_.draw == nullptr) {
      return;
    }
    viewState_ = buildViewState();
    hooks_.draw(viewState_);
  }

  void renderIncremental() {
    if (!active_ || hooks_.drawIncremental == nullptr) {
      return;
    }

    const ViewState next = buildViewState();
    const uint8_t dirtyRegions = changedRegions(viewState_, next);
    viewState_ = next;
    if (dirtyRegions != DirtyNone) {
      hooks_.drawIncremental(viewState_, dirtyRegions);
    }
  }

  static uint8_t changedRegions(
      const ViewState& previous,
      const ViewState& next) {
    uint8_t dirty = DirtyNone;
    if (locationDisplayChanged(previous, next)) {
      dirty |= DirtyLocation;
      dirty |= DirtyMap;
    }
    if (!MapViewport::sameState(
          previous.mapViewport, next.mapViewport)) {
      dirty |= DirtyMap;
    }
    if (gnssDisplayChanged(previous, next)) {
      dirty |= DirtyGnssStatus;
    }
    if (trackingDisplayChanged(previous, next)) {
      dirty |= DirtyTracking;
    }
    if (previous.trackingSessionActive != next.trackingSessionActive ||
        previous.trackingStatus != next.trackingStatus) {
      dirty |= DirtyTrackingControl;
    }
    return dirty;
  }

  // Compare the exact text produced by the same printf conversion used by
  // MapsRenderer. Integer scaling does not preserve printf's signed-zero and
  // halfway-rounding behaviour, even when the source floats are promoted.
  static bool displayedNumberChanged(
      float previous,
      float next,
      const char* format) {
    char previousText[32];
    char nextText[32];
    const int previousLength = snprintf(
        previousText, sizeof(previousText), format,
        static_cast<double>(previous));
    const int nextLength = snprintf(
        nextText, sizeof(nextText), format,
        static_cast<double>(next));

    if (previousLength < 0 || nextLength < 0 ||
        previousLength >= static_cast<int>(sizeof(previousText)) ||
        nextLength >= static_cast<int>(sizeof(nextText))) {
      return previous != next;
    }
    return previousLength != nextLength ||
      strcmp(previousText, nextText) != 0;
  }

  static bool locationDisplayChanged(
      const ViewState& previous,
      const ViewState& next) {
    if (previous.location.valid != next.location.valid ||
        previous.location.source != next.location.source ||
        previous.locationFresh != next.locationFresh ||
        previous.location.hasAccuracyRadius !=
          next.location.hasAccuracyRadius) {
      return true;
    }
    if (!next.location.valid) {
      return false;
    }
    if (displayedNumberChanged(
            previous.location.latitude, next.location.latitude, "%.5f") ||
        displayedNumberChanged(
            previous.location.longitude, next.location.longitude, "%.5f")) {
      return true;
    }
    return next.location.hasAccuracyRadius &&
      displayedNumberChanged(
          previous.location.accuracyRadiusMeters,
          next.location.accuracyRadiusMeters, "%.0f");
  }

  static bool ggaFresh(const ViewState& view) {
    return view.location.gnss.hasGgaStatus &&
      static_cast<uint32_t>(
        view.nowMs - view.location.gnss.ggaObservedAtMs) <=
          LocationSnapshotStore::GnssFreshnessMs;
  }

  static bool gsaFresh(const ViewState& view) {
    return view.location.gnss.hasGsaStatus &&
      static_cast<uint32_t>(
        view.nowMs - view.location.gnss.gsaObservedAtMs) <=
          LocationSnapshotStore::GnssFreshnessMs;
  }

  static int ggaDisplayState(const ViewState& view) {
    if (!ggaFresh(view)) return -1;
    return view.location.gnss.fixQuality > 0 ? 1 : 0;
  }

  static int gsaDisplayState(const ViewState& view) {
    return gsaFresh(view) ? view.location.gnss.fixType : 0;
  }

  static int satelliteDisplayCount(const ViewState& view) {
    if (gsaFresh(view)) {
      return view.location.gnss.gsaSatelliteCount;
    }
    if (ggaFresh(view)) {
      return view.location.gnss.satellitesUsed;
    }
    return -1;
  }

  static bool hasDisplayedPdop(const ViewState& view) {
    return gsaFresh(view) && view.location.gnss.hasPdop;
  }

  static bool pdopDisplayChanged(
      const ViewState& previous,
      const ViewState& next) {
    const bool previousHasPdop = hasDisplayedPdop(previous);
    const bool nextHasPdop = hasDisplayedPdop(next);
    return previousHasPdop != nextHasPdop ||
      (nextHasPdop && displayedNumberChanged(
          previous.location.gnss.pdop,
          next.location.gnss.pdop, "%.1f"));
  }

  static bool gnssDisplayChanged(
      const ViewState& previous,
      const ViewState& next) {
    return ggaDisplayState(previous) != ggaDisplayState(next) ||
      gsaDisplayState(previous) != gsaDisplayState(next) ||
      satelliteDisplayCount(previous) != satelliteDisplayCount(next) ||
      pdopDisplayChanged(previous, next);
  }

  static bool trackingDisplayChanged(
      const ViewState& previous,
      const ViewState& next) {
    if (previous.trackingSessionActive != next.trackingSessionActive ||
        previous.trackingStatus != next.trackingStatus ||
        previous.trackingSampleFresh != next.trackingSampleFresh) {
      return true;
    }
    if (!next.trackingSessionActive || !next.trackingSampleFresh) {
      return next.trackingSessionActive &&
        !next.trackingSampleFresh &&
        previous.tracking.hasSample != next.tracking.hasSample;
    }
    return displayedNumberChanged(
            previous.tracking.latitude, next.tracking.latitude, "%.5f") ||
      displayedNumberChanged(
          previous.tracking.longitude, next.tracking.longitude, "%.5f");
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

  void handleTap(int startX, int startY, int x, int y) {
    if (isMapRecenter(startX, startY) && isMapRecenter(x, y)) {
      if (viewState_.location.valid &&
          viewState_.location.source !=
            LocationSnapshotStore::Source::ConfiguredFallback) {
        mapViewport_.recenter(
            viewState_.location.latitude,
            viewState_.location.longitude);
        renderIncremental();
      }
      return;
    }
    if (isMapZoomIn(startX, startY) && isMapZoomIn(x, y)) {
      if (mapViewport_.zoomIn()) renderIncremental();
      return;
    }
    if (isMapZoomOut(startX, startY) && isMapZoomOut(x, y)) {
      if (mapViewport_.zoomOut()) renderIncremental();
      return;
    }
    if (isTrackingControl(startX, startY) &&
        isTrackingControl(x, y)) {
      toggleTracking();
    }
  }

  static bool isMapViewport(int x, int y) {
    return x >= MapViewportLeft &&
      x < MapViewportLeft + MapViewportWidth &&
      y >= MapViewportTop &&
      y < MapViewportTop + MapViewportHeight;
  }

  static bool isMapZoomControl(int x, int y) {
    return x >= MapZoomControlLeft && x < MapZoomControlRight &&
      ((y >= MapRecenterTop && y < MapRecenterBottom) ||
       (y >= MapZoomInTop && y < MapZoomInBottom) ||
       (y >= MapZoomOutTop && y < MapZoomOutBottom));
  }

  static bool isMapDragSurface(int x, int y) {
    return isMapViewport(x, y) && !isMapZoomControl(x, y);
  }

  static bool isMapRecenter(int x, int y) {
    return x >= MapZoomControlLeft && x < MapZoomControlRight &&
      y >= MapRecenterTop && y < MapRecenterBottom;
  }

  static bool isMapZoomIn(int x, int y) {
    return x >= MapZoomControlLeft && x < MapZoomControlRight &&
      y >= MapZoomInTop && y < MapZoomInBottom;
  }

  static bool isMapZoomOut(int x, int y) {
    return x >= MapZoomControlLeft && x < MapZoomControlRight &&
      y >= MapZoomOutTop && y < MapZoomOutBottom;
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
    touchStartedInMap_ = false;
    touchMoved_ = false;
    touchStartX_ = 0;
    touchStartY_ = 0;
  }
};

#endif  // ESP32_GADGET_MAPS_APP_H
