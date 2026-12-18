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
  int drawCalls;
  MapsApp::ViewState lastView;
};

static FakeView* gView = nullptr;

static uint32_t fakeMillis() {
  return gView != nullptr ? gView->nowMs : 0;
}

static void fakeDraw(const MapsApp::ViewState& view) {
  if (gView == nullptr) return;
  ++gView->drawCalls;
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

static void tapTrackingButton(MapsApp& app) {
  app.handleInput(tapEvent(true, false, 160, 210));
  app.handleInput(tapEvent(false, true, 160, 210));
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
  FakeView view = {100, 0, MapsApp::ViewState()};
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;

  CHECK(app.id() != nullptr);
  CHECK(strcmp(app.id(), "map") == 0);
  CHECK(app.configure(hooks));
  CHECK(app.configure(hooks)); // Hooks may be replaced before first activation.
  CHECK(app.begin());
  CHECK(view.drawCalls == 1);
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());
  CHECK(view.lastView.location.valid);
  CHECK(view.lastView.location.source ==
        LocationSnapshotStore::Source::ConfiguredFallback);

  // A drag and a tap outside the control must not start a session.
  app.handleInput(tapEvent(true, false, 160, 210));
  ApplicationInputEvent moved = tapEvent(false, false, 180, 210);
  app.handleInput(moved);
  app.handleInput(tapEvent(false, true, 180, 210));
  CHECK(!app.isTracking());
  app.handleInput(tapEvent(true, false, 160, 180));
  app.handleInput(tapEvent(false, true, 160, 180));
  CHECK(!app.isTracking());

  // The user explicitly starts tracking from the button.
  tapTrackingButton(app);
  CHECK(app.isTracking());
  CHECK(demand.hasTrackingDemand());
  CHECK(demand.trackingSessionCount() == 1);
  CHECK(view.lastView.trackingSessionActive);
  CHECK(view.lastView.trackingStatus == MapsApp::TrackingStatus::Active);
  CHECK(!view.lastView.trackingSampleFresh);

  // First GNSS fix is immediately visible through the platform publisher.
  publishGnss(
      location, publisher, demand, 200,
      53.528700f, -2.267600f);
  view.nowMs = 200;
  app.update();
  CHECK(view.lastView.tracking.hasSample);
  CHECK(view.lastView.trackingSampleFresh);
  CHECK(view.lastView.tracking.latitude == 53.528700f);

  // Stop clears demand; the platform loop then deactivates the publisher.
  tapTrackingButton(app);
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());
  CHECK(view.lastView.trackingStatus == MapsApp::TrackingStatus::Stopped);
  CHECK(!view.lastView.trackingSessionActive);

  LocationOptions noOptions;
  CHECK(!demand.effectiveTrackingOptions(noOptions));
  CHECK(!publisher.update(
      false, noOptions, location.snapshot(), 230,
      demand.trackingGeneration()));
  view.nowMs = 230;
  app.update();
  CHECK(!view.lastView.tracking.active);
  CHECK(!view.lastView.tracking.hasSample);

  // A suspended Maps app releases the token, and resume starts stopped.
  tapTrackingButton(app);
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
  FakeView view = {100, 0, MapsApp::ViewState()};
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  CHECK(app.configure(hooks));
  CHECK(app.begin());

  tapTrackingButton(app);
  CHECK(!app.isTracking());
  CHECK(!demand.hasTrackingDemand());
  CHECK(view.lastView.trackingStatus ==
        MapsApp::TrackingStatus::ProviderUnavailable);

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
  FakeView view = {100, 0, MapsApp::ViewState()};
  gView = &view;

  MapsApp::Hooks hooks;
  hooks.millisNow = fakeMillis;
  hooks.draw = fakeDraw;
  CHECK(app.configure(hooks));
  CHECK(app.begin());
  tapTrackingButton(app);
  publishGnss(location, publisher, demand, 200, 53.5287f, -2.2676f);
  view.nowMs = 200;
  app.update();
  CHECK(view.lastView.trackingSampleFresh);

  // Current input goes stale after the five-second GNSS freshness window.
  view.nowMs = 5201;
  app.update();
  CHECK(!view.lastView.trackingSampleFresh);
  CHECK(view.lastView.trackingSessionActive);
  app.suspend();
  gView = nullptr;
  return true;
}

int main() {
  CHECK(testMapsRegistrationAndExplicitTrackingLifecycle());
  CHECK(testProviderUnavailableIsReportedAndDoesNotStartSession());
  CHECK(testFreshnessExpiresWithoutNewPublisherRevision());
  printf("Maps app tests passed.\n");
  return EXIT_SUCCESS;
}
