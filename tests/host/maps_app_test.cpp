#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/apps/maps/MapsApp.h"

static void check(bool condition, const char* expression, int line) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s (line %d)\n", expression, line);
    exit(EXIT_FAILURE);
  }
}
#define CHECK(expression) check((expression), #expression, __LINE__)

struct FakeView {
  uint32_t nowMs;
  int fullDrawCalls;
  int incrementalDrawCalls;
  uint8_t lastDirtyRegions;
  MapsApp::ViewState lastView;

  FakeView()
      : nowMs(0),
        fullDrawCalls(0),
        incrementalDrawCalls(0),
        lastDirtyRegions(MapsApp::DirtyNone),
        lastView() {}
};

static FakeView* gView = nullptr;

static uint32_t fakeMillis() {
  return gView != nullptr ? gView->nowMs : 0;
}

static void fakeDraw(const MapsApp::ViewState& view) {
  if (gView == nullptr) return;
  ++gView->fullDrawCalls;
  gView->lastView = view;
}

static void fakeDrawIncremental(
    const MapsApp::ViewState& view,
    uint8_t dirtyRegions) {
  if (gView == nullptr) return;
  ++gView->incrementalDrawCalls;
  gView->lastDirtyRegions = dirtyRegions;
  gView->lastView = view;
}

static ApplicationInputEvent tapEvent(
    bool started, bool released, int x, int y) {
  ApplicationInputEvent event;
  event.timestampMs = 100;
  event.displayWidth = 320;
  event.displayHeight = 240;
  event.x = static_cast<int16_t>(x);
  event.y = static_cast<int16_t>(y);
  event.hasPosition = true;
  event.touchStarted = started;
  event.touchReleased = released;
  event.touchPresent = !released;
  return event;
}

static void tapTrackingButton(MapsApp& app, int y = 210) {
  app.handleInput(tapEvent(true, false, 160, y));
  app.handleInput(tapEvent(false, true, 160, y));
}

static LocationDemandManager::ProviderCapabilities capabilities(bool tracking) {
  return LocationDemandManager::ProviderCapabilities(
      false,
      LocationAccuracyPreference::Balanced,
      tracking,
      LocationAccuracyPreference::Balanced);
}

static void publishGnss(
    LocationSnapshotStore& location,
    LocationTrackingPublisher& publisher,
    LocationDemandManager& demand,
    uint32_t observedAtMs,
    float latitude,
    float longitude) {
  CHECK(location.publishFix(
      latitude, longitude, LocationSnapshotStore::Source::Gnss,
      0.0f, false, observedAtMs));
  LocationOptions options;
  CHECK(demand.effectiveTrackingOptions(options));
  CHECK(publisher.update(
      true, options, location.snapshot(), observedAtMs,
      demand.trackingGeneration()));
}

static bool testMapsRegistrationAndExplicitTrackingLifecycle() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 100;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;

  CHECK(app.id() != nullptr);
  CHECK(strcmp(app.id(), "map") == 0);
  CHECK(app.configure(hooks));
  CHECK(app.configure(hooks)); // Hooks may be replaced before first activation.
  CHECK(app.begin());
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.incrementalDrawCalls == 0);
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());
  CHECK(view.lastView.location.valid);
  CHECK(view.lastView.location.source ==
        LocationSnapshotStore::Source::ConfiguredFallback);

  // A DOWN/UP-only drag must use the release coordinates when applying tap
  // slop, even though the release sample has touchPresent=false.
  app.handleInput(tapEvent(true, false, 160, 210));
  app.handleInput(tapEvent(false, true, 180, 210));
  CHECK(!app.isTracking());

  // A drag with an intermediate move also cannot start a tracking session.
  app.handleInput(tapEvent(true, false, 160, 210));
  app.handleInput(tapEvent(false, false, 180, 210));
  app.handleInput(tapEvent(false, true, 180, 210));
  CHECK(!app.isTracking());

  // The button is fully above the reserved bottom-edge gesture band.
  tapTrackingButton(app, MapsApp::TrackingControlTop - 1);
  CHECK(!app.isTracking());
  tapTrackingButton(app, 220);
  CHECK(!app.isTracking());

  // The upper and lower rows both toggle the same session without bypassing
  // MapsApp's token ownership.
  tapTrackingButton(app, MapsApp::TrackingControlTop);
  CHECK(app.isTracking());
  tapTrackingButton(app, MapsApp::TrackingControlBottom - 1);
  CHECK(!app.isTracking());
  tapTrackingButton(app, MapsApp::TrackingControlBottom - 1);
  CHECK(app.isTracking());
  CHECK(demand.hasTrackingDemand());
  CHECK(demand.trackingSessionCount() == 1);

  // Verify Maps requests the exact live-tracking policy, not merely that a
  // session token was accepted by the demand manager.
  LocationOptions mapsTrackingOptions;
  CHECK(demand.effectiveTrackingOptions(mapsTrackingOptions));
  CHECK(mapsTrackingOptions.preferredAccuracy ==
        LocationAccuracyPreference::Balanced);
  CHECK(mapsTrackingOptions.updateIntervalMs ==
        MapsApp::DefaultTrackingIntervalMs);
  CHECK(mapsTrackingOptions.minimumMovementMeters ==
        MapsApp::DefaultMinimumMovementMeters);

  CHECK(view.lastView.trackingSessionActive);
  CHECK(view.lastView.trackingStatus == MapsApp::TrackingStatus::Active);
  CHECK(!view.lastView.trackingSampleFresh);
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.incrementalDrawCalls > 0);
  CHECK((view.lastDirtyRegions & MapsApp::DirtyTrackingControl) != 0);

  // First GNSS fix is immediately visible through the platform publisher.
  publishGnss(
      location, publisher, demand, 200,
      53.528700f, -2.267600f);
  view.nowMs = 200;
  app.update();
  CHECK(view.lastView.tracking.hasSample);
  CHECK(view.lastView.trackingSampleFresh);
  CHECK(view.lastView.tracking.latitude == 53.528700f);
  CHECK(view.fullDrawCalls == 1);
  CHECK((view.lastDirtyRegions & MapsApp::DirtyLocation) != 0);
  CHECK((view.lastDirtyRegions & MapsApp::DirtyMap) != 0);
  CHECK((view.lastDirtyRegions & MapsApp::DirtyTracking) != 0);

  // A later sensor poll can advance revisions and timestamps without changing
  // any displayed text. It must not invoke either drawing path.
  const int incrementalBeforeQuietPoll = view.incrementalDrawCalls;
  CHECK(location.publishFix(
      53.528700f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 250));
  view.nowMs = 250;
  app.update();
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.incrementalDrawCalls == incrementalBeforeQuietPoll);

  // A displayed coordinate change repaints only the location region.
  CHECK(location.publishFix(
      53.528710f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 260));
  view.nowMs = 260;
  app.update();
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.lastDirtyRegions ==
        (MapsApp::DirtyLocation | MapsApp::DirtyMap));

  // Stop clears demand; the platform loop then deactivates the publisher.
  tapTrackingButton(app, MapsApp::TrackingControlBottom - 1);
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());
  CHECK(view.lastView.trackingStatus == MapsApp::TrackingStatus::Stopped);
  CHECK(!view.lastView.trackingSessionActive);
  CHECK(view.fullDrawCalls == 1);
  CHECK((view.lastDirtyRegions & MapsApp::DirtyTrackingControl) != 0);

  LocationOptions noOptions;
  CHECK(!demand.effectiveTrackingOptions(noOptions));
  CHECK(!publisher.update(
      false, noOptions, location.snapshot(), 300,
      demand.trackingGeneration()));
  view.nowMs = 300;
  app.update();
  // The view model tracks the latest platform snapshot even when the visible
  // STOPPED line is unchanged and therefore needs no additional draw call.
  CHECK(!app.viewState().tracking.active);
  CHECK(!app.viewState().tracking.hasSample);

  // A suspended Maps app releases the token, and resume starts stopped.
  tapTrackingButton(app, MapsApp::TrackingControlBottom - 1);
  CHECK(app.isTracking());
  const LocationDemandManager::LocationSessionId oldSession =
    app.trackingSessionId();
  app.suspend();
  CHECK(!app.isActive());
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());
  CHECK(!demand.stopTracking(oldSession));
  CHECK(app.resume());
  CHECK(app.isActive());
  CHECK(!app.isTracking());
  CHECK(view.lastView.trackingStatus == MapsApp::TrackingStatus::Stopped);
  CHECK(view.fullDrawCalls == 2);
  app.suspend();
  gView = nullptr;
  return true;
}

static bool testReleaseOnlyDragExceedingTapSlop() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 100;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());

  // A release event has touchPresent=false but still carries final coords.
  app.handleInput(tapEvent(true, false, 160, MapsApp::TrackingControlTop + 8));
  app.handleInput(tapEvent(false, true, 180, MapsApp::TrackingControlTop + 8));
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());

  app.suspend();
  gView = nullptr;
  return true;
}

static bool testProviderUnavailableIsReportedAndDoesNotStartSession() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  LocationDemandManager demand(capabilities(false));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 100;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());

  tapTrackingButton(app, MapsApp::TrackingControlBottom - 1);
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());
  CHECK(view.lastView.trackingStatus ==
        MapsApp::TrackingStatus::ProviderUnavailable);
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.incrementalDrawCalls > 0);

  app.suspend();
  gView = nullptr;
  return true;
}

static bool testFreshnessExpiresWithoutNewPublisherRevision() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 100;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());
  tapTrackingButton(app, MapsApp::TrackingControlBottom - 1);
  publishGnss(location, publisher, demand, 200, 53.5287f, -2.2676f);
  view.nowMs = 200;
  app.update();
  CHECK(view.lastView.trackingSampleFresh);
  const int fullDrawsAfterFix = view.fullDrawCalls;

  // Current input goes stale after the five-second GNSS freshness window.
  view.nowMs = 5201;
  app.update();
  CHECK(!view.lastView.trackingSampleFresh);
  CHECK(view.lastView.trackingSessionActive);
  CHECK(view.fullDrawCalls == fullDrawsAfterFix);
  CHECK((view.lastDirtyRegions & MapsApp::DirtyTracking) != 0);
  app.suspend();
  gView = nullptr;
  return true;
}

static bool testGnssPollingDoesNotCauseFullScreenRedraw() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 100;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());
  CHECK(view.fullDrawCalls == 1);

  // A stream of receiver metadata/location revisions updates only the GNSS
  // and location rows; the static frame is never cleared again.
  LocationSnapshotStore::GnssMetadata metadata = {};
  metadata.hasGgaStatus = true;
  metadata.fixQuality = 1;
  metadata.satellitesUsed = 4;
  metadata.hasGgaHdop = true;
  metadata.ggaHdop = 2.3f;
  metadata.ggaObservedAtMs = 200;
  metadata.hasGsaStatus = true;
  metadata.fixType = 3;
  metadata.gsaSatelliteCount = 4;
  metadata.hasPdop = true;
  metadata.pdop = 3.4f;
  metadata.gsaObservedAtMs = 200;
  CHECK(location.publishGnssMetadata(metadata));
  view.nowMs = 200;
  app.update();
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.lastDirtyRegions == MapsApp::DirtyGnssStatus);

  const int partialBefore = view.incrementalDrawCalls;
  metadata.ggaObservedAtMs = 300;
  metadata.gsaObservedAtMs = 300;
  CHECK(location.publishGnssMetadata(metadata));
  view.nowMs = 300;
  app.update();
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.incrementalDrawCalls == partialBefore);

  // Time passing alone does not redraw a stationary, non-tracking Maps view.
  // The screen shows FRESH/STALE, not a continuously incrementing age counter.
  view.nowMs = 1300;
  app.update();
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.incrementalDrawCalls == partialBefore);

  // GNSS freshness expiry updates only the relevant labels, never the frame.
  view.nowMs = 5301;
  app.update();
  CHECK(view.fullDrawCalls == 1);
  CHECK((view.lastDirtyRegions & MapsApp::DirtyGnssStatus) != 0);
  app.suspend();
  gView = nullptr;
  return true;
}


static bool testDisplayedCoordinatePrecisionMatchesRendererFormatting() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 200;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());

  // These coordinates render as 53.52871 and 53.52872 respectively. Their
  // float-scaled 100000 keys can collide, so the view must compare using
  // enough precision to match the five-decimal text renderer.
  CHECK(location.publishFix(
      53.52871322631836f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 200));
  app.update();
  CHECK(view.lastDirtyRegions & MapsApp::DirtyLocation);
  const int drawsAfterFirstCoordinate = view.incrementalDrawCalls;

  CHECK(location.publishFix(
      53.528717041015625f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 200));
  app.update();
  CHECK(view.incrementalDrawCalls == drawsAfterFirstCoordinate + 1);
  CHECK(view.lastDirtyRegions & MapsApp::DirtyLocation);
  CHECK(view.fullDrawCalls == 1);

  // A sign change can be visible even when both values round to zero.
  CHECK(location.publishFix(
      -0.000001f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 220));
  view.nowMs = 220;
  app.update();
  const int afterNegativeZeroDisplay = view.incrementalDrawCalls;
  CHECK(location.publishFix(
      0.000001f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 230));
  view.nowMs = 230;
  app.update();
  CHECK(view.incrementalDrawCalls == afterNegativeZeroDisplay + 1);
  CHECK(view.lastDirtyRegions & MapsApp::DirtyLocation);

  // These values straddle a printf halfway-rounding boundary:
  // 53.015625 -> 53.01562 and 53.0156288... -> 53.01563.
  CHECK(location.publishFix(
      53.015625f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 240));
  view.nowMs = 240;
  app.update();
  const int beforeHalfwayCoordinate = view.incrementalDrawCalls;
  CHECK(location.publishFix(
      53.015628814697266f, -2.267600f,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 250));
  view.nowMs = 250;
  app.update();
  CHECK(view.incrementalDrawCalls == beforeHalfwayCoordinate + 1);
  CHECK(view.lastDirtyRegions & MapsApp::DirtyLocation);
  CHECK(view.fullDrawCalls == 1);

  app.suspend();
  gView = nullptr;
  return true;
}

static bool testAccuracyAndPdopCompareRendererFormatting() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 200;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());

  // The renderer uses %.0f for provider radius. These values display as
  // 12 m and 13 m, although the previous integer key rounded both to 13.
  CHECK(location.publishFix(
      53.48f, -2.24f, LocationSnapshotStore::Source::GoogleWifi,
      12.5f, true, 200));
  view.nowMs = 200;
  app.update();
  const int afterFirstRadius = view.incrementalDrawCalls;
  CHECK(location.publishFix(
      53.48f, -2.24f, LocationSnapshotStore::Source::GoogleWifi,
      12.500001f, true, 210));
  view.nowMs = 210;
  app.update();
  CHECK(view.incrementalDrawCalls == afterFirstRadius + 1);
  CHECK(view.lastDirtyRegions & MapsApp::DirtyLocation);

  LocationSnapshotStore::GnssMetadata metadata = {};
  metadata.hasGsaStatus = true;
  metadata.fixType = 3;
  metadata.gsaSatelliteCount = 7;
  metadata.hasPdop = true;
  metadata.pdop = 3.25f;
  metadata.gsaObservedAtMs = 300;
  CHECK(location.publishGnssMetadata(metadata));
  view.nowMs = 300;
  app.update();
  const int afterFirstPdop = view.incrementalDrawCalls;

  // The renderer uses %.1f for PDOP: 3.25 -> 3.2 and
  // 3.2500002 -> 3.3. Integer tenths previously merged these values.
  metadata.pdop = 3.2500002f;
  metadata.gsaObservedAtMs = 310;
  CHECK(location.publishGnssMetadata(metadata));
  view.nowMs = 310;
  app.update();
  CHECK(view.incrementalDrawCalls == afterFirstPdop + 1);
  CHECK(view.lastDirtyRegions & MapsApp::DirtyGnssStatus);
  CHECK(view.fullDrawCalls == 1);

  app.suspend();
  gView = nullptr;
  return true;
}

static bool testMeasuredFixMatchingFallbackInitialisesMapViewport() {
  LocationSnapshotStore location;
  const float fallbackLatitude = 53.48f;
  const float fallbackLongitude = -2.24f;
  location.initialiseFallback(fallbackLatitude, fallbackLongitude, 1);
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 200;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());
  CHECK(!app.viewState().mapViewport.valid);

  // The first measured fix may be numerically identical to the configured
  // fallback. It must still initialise the map's geographic centre.
  CHECK(location.publishFix(
      fallbackLatitude, fallbackLongitude,
      LocationSnapshotStore::Source::Gnss,
      0.0f, false, 200));
  app.update();
  CHECK(app.viewState().mapViewport.valid);
  CHECK(app.viewState().mapViewport.following);
  CHECK(view.lastDirtyRegions & MapsApp::DirtyMap);

  const int drawsAfterMeasuredFix = view.incrementalDrawCalls;
  view.nowMs = 210;
  app.update();
  CHECK(view.incrementalDrawCalls == drawsAfterMeasuredFix);

  app.suspend();
  gView = nullptr;
  return true;
}

static bool testMapGesturesPanZoomFollowAndRecenter() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  CHECK(location.publishFix(
      53.5000f, -2.2000f, LocationSnapshotStore::Source::Gnss,
      0.0f, false, 100));
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 100;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());
  CHECK(app.viewState().mapViewport.valid);
  CHECK(app.viewState().mapViewport.following);
  CHECK(app.viewState().mapViewport.zoom == MapViewport::DefaultZoom);

  const double originalCenterX = app.viewState().mapViewport.centerX;
  const double originalCenterY = app.viewState().mapViewport.centerY;
  app.handleInput(tapEvent(true, false, 150, 100));
  app.handleInput(tapEvent(false, false, 170, 90));
  CHECK(view.incrementalDrawCalls == 0);
  app.handleInput(tapEvent(false, true, 200, 80));
  CHECK(view.incrementalDrawCalls == 1);
  CHECK(view.lastDirtyRegions == MapsApp::DirtyMap);
  CHECK(!app.viewState().mapViewport.following);
  CHECK(app.viewState().mapViewport.centerX == originalCenterX - 50.0);
  CHECK(app.viewState().mapViewport.centerY == originalCenterY + 20.0);

  // Incoming live fixes still update the marker, but do not move a manually
  // panned map until the recenter target is tapped.
  CHECK(location.publishFix(
      53.5100f, -2.2100f, LocationSnapshotStore::Source::Gnss,
      0.0f, false, 200));
  view.nowMs = 200;
  app.update();
  const double pannedCenterX = app.viewState().mapViewport.centerX;
  const double pannedCenterY = app.viewState().mapViewport.centerY;
  CHECK(!app.viewState().mapViewport.following);

  app.handleInput(tapEvent(
      true, false, 290, MapsApp::MapRecenterTop + 5));
  app.handleInput(tapEvent(
      false, true, 290, MapsApp::MapRecenterTop + 5));
  CHECK(app.viewState().mapViewport.following);
  CHECK(app.viewState().mapViewport.centerX != pannedCenterX ||
        app.viewState().mapViewport.centerY != pannedCenterY);
  int markerX = 0;
  int markerY = 0;
  CHECK(MapViewport::locationPosition(
      app.viewState().mapViewport, 53.5100, -2.2100,
      MapsApp::MapViewportWidth, MapsApp::MapViewportHeight,
      markerX, markerY));
  CHECK(markerX == 152 && markerY == 64);

  app.handleInput(tapEvent(
      true, false, 290, MapsApp::MapZoomInTop + 5));
  app.handleInput(tapEvent(
      false, true, 290, MapsApp::MapZoomInTop + 5));
  CHECK(app.viewState().mapViewport.zoom ==
        MapViewport::DefaultZoom + 1);
  CHECK(app.viewState().mapViewport.following);
  CHECK(MapViewport::locationPosition(
      app.viewState().mapViewport, 53.5100, -2.2100,
      MapsApp::MapViewportWidth, MapsApp::MapViewportHeight,
      markerX, markerY));
  CHECK(markerX == 152 && markerY == 64);

  app.handleInput(tapEvent(
      true, false, 290, MapsApp::MapZoomOutTop + 5));
  app.handleInput(tapEvent(
      false, true, 290, MapsApp::MapZoomOutTop + 5));
  CHECK(app.viewState().mapViewport.zoom == MapViewport::DefaultZoom);

  // The same app returns to follow mode after recenter and follows the next
  // location publication until the user pans again.
  CHECK(location.publishFix(
      53.5200f, -2.2200f, LocationSnapshotStore::Source::Gnss,
      0.0f, false, 300));
  view.nowMs = 300;
  app.update();
  CHECK(app.viewState().mapViewport.following);
  CHECK(MapViewport::locationPosition(
      app.viewState().mapViewport, 53.5200, -2.2200,
      MapsApp::MapViewportWidth, MapsApp::MapViewportHeight,
      markerX, markerY));
  CHECK(markerX == 152 && markerY == 64);

  // A near-edge movement into a control is not accepted as a tap unless both
  // DOWN and UP belong to that same control.
  app.handleInput(tapEvent(true, false, 270, MapsApp::MapZoomInTop + 5));
  app.handleInput(tapEvent(false, true, 281, MapsApp::MapZoomInTop + 5));
  CHECK(app.viewState().mapViewport.zoom == MapViewport::DefaultZoom);

  app.suspend();
  gView = nullptr;
  return true;
}

static bool testFullRestoreAndMapOnlyRefreshUseSeparateDrawPaths() {
  LocationSnapshotStore location;
  location.initialiseFallback(53.48f, -2.24f, 1);
  CHECK(location.publishFix(
      53.5000f, -2.2000f, LocationSnapshotStore::Source::Gnss,
      0.0f, false, 100));
  LocationDemandManager demand(capabilities(true));
  LocationTrackingPublisher publisher;
  MapsApp app(location, demand, publisher);
  FakeView view;
  view.nowMs = 100;
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  hooks.drawIncremental = fakeDrawIncremental;
  CHECK(app.configure(hooks));
  CHECK(app.begin());
  CHECK(view.fullDrawCalls == 1);
  CHECK(view.incrementalDrawCalls == 0);

  // Modal restoration uses refreshDisplay(): all screen regions, including
  // the live-tracking footer, must be redrawn after a full-screen overlay.
  app.refreshDisplay();
  CHECK(view.fullDrawCalls == 2);
  CHECK(view.incrementalDrawCalls == 0);

  // Tile arrival uses refreshMap(): do not repaint the status/footer regions.
  app.refreshMap();
  CHECK(view.fullDrawCalls == 2);
  CHECK(view.incrementalDrawCalls == 1);
  CHECK(view.lastDirtyRegions == MapsApp::DirtyMap);

  app.suspend();
  gView = nullptr;
  return true;
}

int main() {
  CHECK(testMapsRegistrationAndExplicitTrackingLifecycle());
  CHECK(testReleaseOnlyDragExceedingTapSlop());
  CHECK(testProviderUnavailableIsReportedAndDoesNotStartSession());
  CHECK(testFreshnessExpiresWithoutNewPublisherRevision());
  CHECK(testGnssPollingDoesNotCauseFullScreenRedraw());
  CHECK(testDisplayedCoordinatePrecisionMatchesRendererFormatting());
  CHECK(testAccuracyAndPdopCompareRendererFormatting());
  CHECK(testMeasuredFixMatchingFallbackInitialisesMapViewport());
  CHECK(testMapGesturesPanZoomFollowAndRecenter());
  CHECK(testFullRestoreAndMapOnlyRefreshUseSeparateDrawPaths());
  printf("Maps app tests passed.\n");
  return EXIT_SUCCESS;
}
