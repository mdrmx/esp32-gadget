#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/apps/weather/WeatherApp.h"

static char events[128];
static size_t eventCount = 0;
static uint32_t clockMs = 100;
static bool available = true;
static WeatherApp::View view = WeatherApp::View::Weather;
static bool fetchResult = true;
static bool connected = false;
static bool connectionPending = true;
static bool locationAvailable = true;
static LocationSnapshotStore locationSnapshot;
static LocationDemandManager locationDemand(
  LocationDemandManager::ProviderCapabilities(
    true,
    LocationAccuracyPreference::Balanced,
    false,
    LocationAccuracyPreference::LowPower));
static int applicationInputCalls = 0;
static int lastApplicationInputX = 0;
static int lastApplicationInputY = 0;
static WeatherApp* inputControllerTestApp = nullptr;
static int controllerTabTransitionCalls = 0;

static void record(char event) {
  if (eventCount < sizeof(events) - 1) {
    events[eventCount++] = event;
    events[eventCount] = '\0';
  }
}

static void clearEvents() {
  eventCount = 0;
  events[0] = '\0';
}

static void resetEnvironment() {
  clearEvents();
  clockMs = 100;
  available = true;
  view = WeatherApp::View::Weather;
  fetchResult = true;
  connected = false;
  connectionPending = true;
  locationAvailable = true;
  locationSnapshot.initialiseFallback(53.4808f, -2.2426f, clockMs);
}

static void processInput() { record('I'); }
static void handleApplicationInput(const ApplicationInputEvent& event) {
  ++applicationInputCalls;
  lastApplicationInputX = event.x;
  lastApplicationInputY = event.y;
}
static uint32_t millisNow() { return clockMs; }

static uint32_t controllerMillisNow(void*) {
  return clockMs;
}

static bool controllerForecastAvailable(void*) { return true; }
static int controllerForecastItemCount(void*) { return 7; }
static void controllerAnimateMetricScroll(void*, int) {}
static void controllerAnimateForecastScroll(void*, int) {}
static void controllerDrawMetrics(void*, int) {}
static void controllerSnapMetrics(void*, int, int) {}
static void controllerDrawForecastList(void*, int) {}
static void controllerSnapForecastList(void*, int, int) {}
static void controllerDrawForecastGraph(void*, int) {}
static void controllerSnapForecastGraph(void*, int, int) {}
static void controllerDrawForecast(void*) {}

static void controllerTransitionTab(void*, int targetTab, int) {
  ++controllerTabTransitionCalls;
  if (inputControllerTestApp != nullptr) {
    inputControllerTestApp->viewState().currentTab = targetTab;
  }
}

static WeatherInputController::Hooks makeInputControllerHooks() {
  WeatherInputController::Hooks hooks;
  hooks.millisNow = controllerMillisNow;
  hooks.forecastAvailable = controllerForecastAvailable;
  hooks.forecastItemCount = controllerForecastItemCount;
  hooks.transitionTab = controllerTransitionTab;
  hooks.animateMetricScroll = controllerAnimateMetricScroll;
  hooks.animateForecastScroll = controllerAnimateForecastScroll;
  hooks.drawMetricsAtScrollPosition = controllerDrawMetrics;
  hooks.animateMetricsSnap = controllerSnapMetrics;
  hooks.drawForecastAtScrollPosition = controllerDrawForecastList;
  hooks.animateForecastSnap = controllerSnapForecastList;
  hooks.drawForecastGraphAtScrollPosition = controllerDrawForecastGraph;
  hooks.animateForecastGraphSnap = controllerSnapForecastGraph;
  hooks.drawForecast = controllerDrawForecast;
  hooks.displayWidth = 320;
  hooks.metricsPanelX = 192;
  hooks.metricsPanelTop = 39;
  hooks.metricsPanelBottom = 216;
  hooks.metricsRowStep = 59;
  hooks.metricsItemCount = 6;
  hooks.metricsVisibleCount = 3;
  hooks.metricsCanvasAvailable = true;
  hooks.forecastViewportLeftInset = 8;
  hooks.forecastViewportRightInset = 8;
  hooks.forecastViewportTop = 72;
  hooks.forecastViewportBottom = 216;
  hooks.forecastRowStep = 48;
  hooks.forecastVisibleCount = 3;
  hooks.forecastCanvasAvailable = true;
  hooks.graphPointCount = 7;
  hooks.graphPointSpacing = 46;
  hooks.forecastControlTop = 38;
  hooks.forecastControlBottom = 70;
  hooks.forecastControlHitTop = 36;
  hooks.forecastControlHitBottom = 72;
  hooks.forecastControlLeft = 176;
  hooks.forecastControlGraphLeft = 247;
  hooks.forecastControlRight = 320;
  hooks.forecastControlTapSlop = 40;
  hooks.dragIntentThresholdPx = 8;
  hooks.graphVerticalIntentThresholdPx = 20;
  hooks.graphDragStartThresholdPx = 4;
  hooks.graphTabSwipeThresholdPx = 55;
  hooks.graphHoldMs = 220;
  hooks.dragRenderIntervalMs = 50;
  hooks.scrollOverscrollMaxPx = 20;
  hooks.scrollOverscrollResistanceDivisor = 3;
  return hooks;
}

static bool isConnectionPending() { return connectionPending; }
static bool isConnected() { return connected; }
static bool locationAcquisitionComplete() { return locationAvailable; }

static bool fetchCurrentWeather() {
  record('W');
  return fetchResult;
}

static void fetchForecast() {
  record('F');
}

static void prepareWeatherAssets() { record('A'); }
static bool weatherAvailable() { return available; }
static WeatherApp::View activeView() { return view; }
static void drawLoading(const char*) { record('G'); }
static void drawWeather() { record('D'); }
static void drawForecast() { record('R'); }
static void drawError(const char*) { record('E'); }
static void refreshStarted() { record('X'); }

static WeatherApp::Hooks makeHooks(bool includeAssetHook = true) {
  WeatherApp::Hooks hooks;
  hooks.processInput = processInput;
  hooks.handleInput = handleApplicationInput;
  hooks.millisNow = millisNow;
  hooks.connectionPending = isConnectionPending;
  hooks.isConnected = isConnected;
  hooks.locationSnapshot = &locationSnapshot;
  hooks.locationDemand = &locationDemand;
  hooks.locationAcquisitionComplete = locationAcquisitionComplete;
  hooks.fetchCurrentWeather = fetchCurrentWeather;
  hooks.fetchForecast = fetchForecast;
  hooks.prepareWeatherAssets = includeAssetHook
    ? prepareWeatherAssets
    : nullptr;
  hooks.weatherAvailable = weatherAvailable;
  hooks.activeView = activeView;
  hooks.drawLoading = drawLoading;
  hooks.drawWeather = drawWeather;
  hooks.drawForecast = drawForecast;
  hooks.drawError = drawError;
  hooks.refreshStarted = refreshStarted;
  return hooks;
}

static bool expectEvents(const char* expected, const char* label) {
  if (strcmp(events, expected) == 0) {
    return true;
  }

  fprintf(stderr, "FAIL: %s events were %s, expected %s\n",
          label, events, expected);
  return false;
}

static bool completeSuccessfulStartup(WeatherApp& app) {
  connected = true;
  connectionPending = false;
  app.update(); // Connecting -> WaitingForLocation.
  app.update(); // Read the shared location snapshot.
  app.update(); // Current weather.
  app.update(); // Forecast.
  app.update(); // Assets + first render.
  return app.isReady();
}

static bool testStartupAdvancesWithoutWaitingForConnection() {
  resetEnvironment();
  WeatherApp app(50);

  if (!app.begin(makeHooks())) {
    fprintf(stderr, "FAIL: async startup begin\n");
    return false;
  }
  if (!expectEvents("G", "startup begin")) return false;
  if (app.state() != WeatherApp::State::Connecting) {
    fprintf(stderr, "FAIL: startup did not wait in Connecting\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("I", "pending connection loop")) return false;
  if (app.state() != WeatherApp::State::Connecting) {
    fprintf(stderr, "FAIL: app left Connecting while connection was pending\n");
    return false;
  }

  clearEvents();
  connected = true;
  connectionPending = false;
  app.update();
  if (!expectEvents("I", "connection completed")) return false;
  if (app.state() != WeatherApp::State::WaitingForLocation) {
    fprintf(stderr, "FAIL: connection completion did not advance to shared location wait\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("I", "location snapshot ready")) return false;
  if (app.state() != WeatherApp::State::FetchingCurrentWeather) {
    fprintf(stderr, "FAIL: ready location snapshot did not advance to current weather\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("IW", "current weather stage")) return false;
  if (app.state() != WeatherApp::State::FetchingForecast) {
    fprintf(stderr, "FAIL: current weather stage did not advance to forecast\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("IF", "forecast stage")) return false;
  if (app.state() != WeatherApp::State::PreparingStartupAssets) {
    fprintf(stderr, "FAIL: forecast stage did not advance to assets\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("IAD", "startup render")) return false;
  if (!app.isReady()) {
    fprintf(stderr, "FAIL: startup did not become Ready\n");
    return false;
  }
  if (app.lastRefreshMs() != clockMs) {
    fprintf(stderr, "FAIL: refresh cadence was not anchored after startup\n");
    return false;
  }

  app.end();
  if (app.state() != WeatherApp::State::Ready || app.isActive()) {
    fprintf(stderr, "FAIL: end did not suspend while retaining app state\n");
    return false;
  }
  return true;
}

static bool testUnavailableNetworkFallsBackWithoutWaiting() {
  resetEnvironment();
  connectionPending = false;
  connected = false;
  available = false;

  WeatherApp app(50);
  if (!app.begin(makeHooks())) {
    fprintf(stderr, "FAIL: offline startup begin\n");
    return false;
  }

  clearEvents();
  app.update();
  if (app.state() != WeatherApp::State::WaitingForLocation) {
    fprintf(stderr, "FAIL: failed connection did not progress to fallback snapshot\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("I", "offline fallback snapshot")) return false;

  clearEvents();
  app.update();
  if (!expectEvents("IW", "offline current weather")) return false;

  clearEvents();
  app.update();
  if (!expectEvents("IF", "offline forecast")) return false;

  clearEvents();
  app.update();
  if (!expectEvents("IE", "offline startup error")) return false;
  if (!app.isReady()) {
    fprintf(stderr, "FAIL: offline startup did not settle into Ready\n");
    return false;
  }
  return true;
}

static bool testWeatherWaitsForPlatformSnapshotWithoutStartingAcquisition() {
  resetEnvironment();
  connected = true;
  connectionPending = false;
  locationAvailable = false;

  WeatherApp app(50);
  if (!app.begin(makeHooks())) {
    fprintf(stderr, "FAIL: snapshot-wait app begin\n");
    return false;
  }
  if (app.state() != WeatherApp::State::WaitingForLocation) {
    fprintf(stderr, "FAIL: connected Weather did not wait for the shared snapshot\n");
    return false;
  }
  if (!app.sharedLocationSnapshot()->hasFix()) {
    fprintf(stderr, "FAIL: Weather cannot read the configured fallback snapshot\n");
    return false;
  }
  if (app.sharedLocationDemandManager() != &locationDemand) {
    fprintf(stderr, "FAIL: Weather cannot access the platform location demand API\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("I", "location snapshot pending")) return false;
  if (app.state() != WeatherApp::State::WaitingForLocation) {
    fprintf(stderr, "FAIL: Weather advanced before a location fix was published\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("I", "location snapshot still pending")) return false;
  if (app.state() != WeatherApp::State::WaitingForLocation) {
    fprintf(stderr, "FAIL: Weather did not remain non-blockingly in the snapshot wait\n");
    return false;
  }

  locationSnapshot.publishFix(
    53.4812f, -2.2431f, LocationSnapshotStore::Source::GoogleWifi,
    120.0f, true, clockMs + 50);
  const LocationSnapshotStore::Snapshot published =
    app.sharedLocationSnapshot()->snapshot();
  if (published.source != LocationSnapshotStore::Source::GoogleWifi ||
      published.latitude < 53.48f || published.latitude > 53.49f) {
    fprintf(stderr, "FAIL: another app could not read the published measured fix\n");
    return false;
  }

  // Coordinates are visible before reverse geocoding releases the network.
  clearEvents();
  app.update();
  if (!expectEvents("I", "published coordinates while lookup is finishing")) {
    return false;
  }
  if (app.state() != WeatherApp::State::WaitingForLocation) {
    fprintf(stderr, "FAIL: Weather started HTTP before location workflow completed\n");
    return false;
  }

  locationAvailable = true;
  clearEvents();
  app.update();
  if (!expectEvents("I", "location workflow complete")) return false;
  if (app.state() != WeatherApp::State::FetchingCurrentWeather) {
    fprintf(stderr, "FAIL: Weather did not advance after provider workflow completed\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("IW", "weather fetch after shared snapshot")) return false;
  return true;
}

static bool testRefreshWaitsForConnectionAndPreservesViewOrdering() {
  resetEnvironment();
  WeatherApp app(50);

  if (!app.begin(makeHooks())) {
    fprintf(stderr, "FAIL: refresh app begin\n");
    return false;
  }
  if (!completeSuccessfulStartup(app)) {
    fprintf(stderr, "FAIL: refresh app startup did not complete\n");
    return false;
  }

  clearEvents();
  view = WeatherApp::View::Forecast;
  connected = false;
  connectionPending = true;
  clockMs = 151;
  app.update();
  if (!expectEvents("IX", "refresh connection wait")) return false;
  if (app.state() != WeatherApp::State::RefreshConnecting) {
    fprintf(stderr, "FAIL: refresh did not enter its connection wait stage\n");
    return false;
  }

  clearEvents();
  app.update();
  if (!expectEvents("I", "refresh pending connection")) return false;
  if (app.state() != WeatherApp::State::RefreshConnecting) {
    fprintf(stderr, "FAIL: refresh advanced before network connection completed\n");
    return false;
  }

  clearEvents();
  connected = true;
  connectionPending = false;
  app.update();
  if (!expectEvents("I", "refresh connection completed")) return false;

  clearEvents();
  app.update();
  if (!expectEvents("IW", "refresh current weather")) return false;

  clearEvents();
  app.update();
  if (!expectEvents("IF", "refresh forecast")) return false;

  clearEvents();
  app.update();
  if (!expectEvents("IR", "forecast render without weather asset fetch")) return false;
  if (!app.isReady()) {
    fprintf(stderr, "FAIL: refresh did not return to Ready\n");
    return false;
  }
  return true;
}

static bool testWeatherRefreshPreparesAssetsAndRetainsStaleWeather() {
  resetEnvironment();
  WeatherApp app(50);
  if (!app.begin(makeHooks())) {
    fprintf(stderr, "FAIL: Weather refresh app begin\n");
    return false;
  }
  if (!completeSuccessfulStartup(app)) {
    fprintf(stderr, "FAIL: Weather refresh startup did not complete\n");
    return false;
  }

  clearEvents();
  view = WeatherApp::View::Weather;
  clockMs = 151;
  app.update(); // Start the periodic refresh.
  connected = true;
  connectionPending = false;
  app.update(); // Advance past connection state.
  clearEvents();

  fetchResult = false;
  available = true; // Last known weather remains usable.
  app.update(); // Fetch current weather.
  if (!expectEvents("IW", "Weather refresh current fetch")) return false;

  clearEvents();
  app.update(); // Fetch forecast.
  if (!expectEvents("IF", "Weather refresh forecast fetch")) return false;

  clearEvents();
  app.update(); // Prepare icon and redraw stale-but-available Weather.
  if (!expectEvents("IAD", "Weather refresh asset/render")) return false;
  return app.isReady();
}

static bool testInputEventsAreForwardedOnlyWhileWeatherIsActive() {
  resetEnvironment();
  applicationInputCalls = 0;
  lastApplicationInputX = 0;
  lastApplicationInputY = 0;

  WeatherApp app;
  if (!app.configure(makeHooks()) || !app.begin()) {
    fprintf(stderr, "FAIL: input-forwarding app startup\n");
    return false;
  }

  ApplicationInputEvent event;
  event.x = 123;
  event.y = 45;
  event.hasPosition = true;
  app.handleInput(event);
  if (applicationInputCalls != 1 ||
      lastApplicationInputX != 123 ||
      lastApplicationInputY != 45) {
    fprintf(stderr, "FAIL: WeatherApp did not forward the active input event\n");
    return false;
  }

  app.end();
  app.handleInput(event);
  if (applicationInputCalls != 1) {
    fprintf(stderr, "FAIL: suspended WeatherApp accepted an input event\n");
    return false;
  }
  return true;
}


static bool testWeatherDispatchesThroughItsOwnedInputController() {
  resetEnvironment();
  applicationInputCalls = 0;
  controllerTabTransitionCalls = 0;

  WeatherApp app;
  inputControllerTestApp = &app;
  if (!app.configureInputController(makeInputControllerHooks())) {
    fprintf(stderr, "FAIL: Weather input-controller configuration\\n");
    inputControllerTestApp = nullptr;
    return false;
  }
  if (!app.configure(makeHooks()) || !app.begin()) {
    fprintf(stderr, "FAIL: Weather app startup with owned input controller\\n");
    inputControllerTestApp = nullptr;
    return false;
  }

  clearEvents();
  clockMs = 1000;
  ApplicationInputEvent event;
  event.rawGesture = static_cast<uint8_t>(GestureCode::ScreenRight);
  event.gestureCode = static_cast<uint8_t>(GestureCode::ScreenRight);
  app.handleInput(event);

  if (controllerTabTransitionCalls != 1 ||
      app.viewState().currentTab != 1) {
    fprintf(stderr, "FAIL: Weather did not route the event through its owned controller\\n");
    inputControllerTestApp = nullptr;
    return false;
  }
  if (applicationInputCalls != 0) {
    fprintf(stderr, "FAIL: legacy sketch input callback ran despite the owned controller\\n");
    inputControllerTestApp = nullptr;
    return false;
  }

  app.suspend();
  app.handleInput(event);
  inputControllerTestApp = nullptr;
  if (!expectEvents("", "controller dispatch does not alter app workflow events")) {
    return false;
  }
  if (controllerTabTransitionCalls != 1) {
    fprintf(stderr, "FAIL: suspended Weather app accepted an input-controller event\\n");
    return false;
  }
  return true;
}

static bool testWeatherOwnsViewAndAssetStateAcrossSuspendResume() {
  resetEnvironment();

  WeatherApp app;
  if (!app.configure(makeHooks())) {
    fprintf(stderr, "FAIL: Weather-owned state app startup\n");
    return false;
  }
  if (app.resume()) {
    fprintf(stderr, "FAIL: Weather resumed before its first begin\n");
    return false;
  }
  if (!app.begin() || app.begin()) {
    fprintf(stderr, "FAIL: Weather first-start lifecycle was not enforced\n");
    return false;
  }

  app.viewState().currentTab = 1;
  app.viewState().forecastGraphView = true;
  app.viewState().scroll.weatherMetricOffset = 2;
  app.viewState().scroll.forecastOffset = 3;
  app.viewState().scroll.forecastGraphOffset = 4;
  app.viewState().scroll.forecastGraphScrollPixels = 185;

  app.inputState().metricsTouchDragActive = true;
  app.inputState().metricsTouchCandidate = true;
  app.inputState().suppressMetricGesture = true;
  app.inputState().forecastTouchDragActive = true;
  app.inputState().forecastGraphTouchOwned = true;
  app.inputState().forecastGraphDragActive = true;
  app.inputState().forecastControlTouch = 4;
  if (!app.inputState().interactionArbiter.claim(InteractionOwner::MetricPanel)) {
    fprintf(stderr, "FAIL: Weather interaction arbiter claim\n");
    return false;
  }

  uint8_t* png = static_cast<uint8_t*>(malloc(9));
  if (png == nullptr) {
    fprintf(stderr, "FAIL: Weather icon test allocation\n");
    return false;
  }
  memset(png, 0, 9);
  png[0] = 0x89;
  png[1] = 0x50;
  png[2] = 0x4E;
  png[3] = 0x47;
  if (!app.assetCache().store("01d", png, 9)) {
    free(png);
    fprintf(stderr, "FAIL: Weather app did not accept a valid cached icon\n");
    return false;
  }

  app.suspend();
  if (app.inputState().metricsTouchDragActive ||
      app.inputState().metricsTouchCandidate ||
      app.inputState().suppressMetricGesture ||
      app.inputState().forecastTouchDragActive ||
      app.inputState().forecastGraphTouchOwned ||
      app.inputState().forecastGraphDragActive ||
      app.inputState().forecastControlTouch != 0 ||
      app.inputState().interactionArbiter.owner() != InteractionOwner::None) {
    fprintf(stderr, "FAIL: Weather suspend retained transient touch/gesture state\n");
    return false;
  }
  if (app.viewState().currentTab != 1 ||
      !app.viewState().forecastGraphView ||
      app.viewState().scroll.weatherMetricOffset != 2 ||
      app.viewState().scroll.forecastOffset != 3 ||
      app.viewState().scroll.forecastGraphOffset != 4 ||
      app.viewState().scroll.forecastGraphScrollPixels != 185 ||
      !app.assetCache().contains("01d")) {
    fprintf(stderr, "FAIL: Weather suspend discarded app-owned state/cache\n");
    return false;
  }

  if (app.begin()) {
    fprintf(stderr, "FAIL: Weather begin restarted an already-started app\n");
    return false;
  }
  if (!app.resume()) {
    fprintf(stderr, "FAIL: Weather app resume failed\n");
    return false;
  }
  if (app.inputState().metricsTouchDragActive ||
      app.inputState().metricsTouchCandidate ||
      app.inputState().suppressMetricGesture ||
      app.inputState().forecastTouchDragActive ||
      app.inputState().forecastGraphTouchOwned ||
      app.inputState().forecastGraphDragActive ||
      app.inputState().forecastControlTouch != 0) {
    fprintf(stderr, "FAIL: Weather resume restored stale touch/gesture state\n");
    return false;
  }
  if (app.viewState().currentTab != 1 ||
      !app.viewState().forecastGraphView ||
      app.viewState().scroll.weatherMetricOffset != 2 ||
      app.viewState().scroll.forecastOffset != 3 ||
      app.viewState().scroll.forecastGraphOffset != 4 ||
      app.viewState().scroll.forecastGraphScrollPixels != 185 ||
      !app.assetCache().contains("01d")) {
    fprintf(stderr, "FAIL: Weather resume did not retain app-owned state/cache\n");
    return false;
  }

  app.suspend();
  return true;
}

int main() {
  if (!testInputEventsAreForwardedOnlyWhileWeatherIsActive()) return EXIT_FAILURE;
  if (!testWeatherDispatchesThroughItsOwnedInputController()) return EXIT_FAILURE;
  if (!testWeatherOwnsViewAndAssetStateAcrossSuspendResume()) return EXIT_FAILURE;
  if (!testStartupAdvancesWithoutWaitingForConnection()) return EXIT_FAILURE;
  if (!testUnavailableNetworkFallsBackWithoutWaiting()) return EXIT_FAILURE;
  if (!testWeatherWaitsForPlatformSnapshotWithoutStartingAcquisition()) return EXIT_FAILURE;
  if (!testRefreshWaitsForConnectionAndPreservesViewOrdering()) return EXIT_FAILURE;
  if (!testWeatherRefreshPreparesAssetsAndRetainsStaleWeather()) return EXIT_FAILURE;

  printf("WeatherApp state and asset preparation tests passed.\n");
  return EXIT_SUCCESS;
}
