#include <stdio.h>

#include "../../src/apps/weather/WeatherInputController.h"

struct Fixture {
  WeatherViewState view;
  WeatherInputState state;
  uint32_t nowMs;
  int forecastCount;
  bool forecastReady;
  int dragTransitions;
  int tabTransitions;
  int metricScrollCalls;
  int forecastScrollCalls;
  int metricDrawCalls;
  int metricSnapCalls;
  int forecastDrawCalls;
  int forecastSnapCalls;
  int graphDrawCalls;
  int graphSnapCalls;
  int forecastRedrawCalls;
  int lastTab;
  int lastDirection;
  int lastMetricDirection;
  int lastForecastDirection;
  int lastMetricPixels;
  int lastMetricSnapStart;
  int lastMetricSnapTarget;
  int lastForecastPixels;
  int lastForecastSnapStart;
  int lastForecastSnapTarget;
  int lastGraphPixels;
  int lastGraphSnapStart;
  int lastGraphSnapTarget;

  Fixture()
      : nowMs(1000),
        forecastCount(10),
        forecastReady(true),
        dragTransitions(0),
        tabTransitions(0),
        metricScrollCalls(0),
        forecastScrollCalls(0),
        metricDrawCalls(0),
        metricSnapCalls(0),
        forecastDrawCalls(0),
        forecastSnapCalls(0),
        graphDrawCalls(0),
        graphSnapCalls(0),
        forecastRedrawCalls(0),
        lastTab(-1),
        lastDirection(0),
        lastMetricDirection(0),
        lastForecastDirection(0),
        lastMetricPixels(0),
        lastMetricSnapStart(0),
        lastMetricSnapTarget(0),
        lastForecastPixels(0),
        lastForecastSnapStart(0),
        lastForecastSnapTarget(0),
        lastGraphPixels(0),
        lastGraphSnapStart(0),
        lastGraphSnapTarget(0) {}
};

static bool expect(bool condition, const char* message) {
  if (condition) return true;
  fprintf(stderr, "FAIL: %s\n", message);
  return false;
}

static uint32_t millisNow(void* context) {
  return static_cast<Fixture*>(context)->nowMs;
}

static bool forecastAvailable(void* context) {
  return static_cast<Fixture*>(context)->forecastReady;
}

static int forecastItemCount(void* context) {
  return static_cast<Fixture*>(context)->forecastCount;
}

static void transitionTab(void* context, int targetTab, int direction) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->tabTransitions;
  fixture->lastTab = targetTab;
  fixture->lastDirection = direction;
  fixture->view.currentTab = targetTab;
}

static void animateMetricScroll(void* context, int direction) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->metricScrollCalls;
  fixture->lastMetricDirection = direction;
}

static void animateForecastScroll(void* context, int direction) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->forecastScrollCalls;
  fixture->lastForecastDirection = direction;
}

static void drawMetricsAtScrollPosition(void* context, int pixels) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->metricDrawCalls;
  fixture->lastMetricPixels = pixels;
}

static void animateMetricsSnap(void* context, int startPixels, int targetOffset) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->metricSnapCalls;
  fixture->lastMetricSnapStart = startPixels;
  fixture->lastMetricSnapTarget = targetOffset;
  fixture->view.scroll.weatherMetricOffset = targetOffset;
}

static void drawForecastAtScrollPosition(void* context, int pixels) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->forecastDrawCalls;
  fixture->lastForecastPixels = pixels;
  const WeatherScrollState::ViewportPosition position =
    WeatherScrollState::forecastListViewportPosition(
      pixels, fixture->forecastCount, 3, 48, 20);
  fixture->view.scroll.forecastOffset = position.baseOffset;
}

static void animateForecastSnap(void* context, int startPixels, int targetOffset) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->forecastSnapCalls;
  fixture->lastForecastSnapStart = startPixels;
  fixture->lastForecastSnapTarget = targetOffset;
  fixture->view.scroll.forecastOffset = targetOffset;
}

static void drawForecastGraphAtScrollPosition(void* context, int pixels) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->graphDrawCalls;
  fixture->lastGraphPixels = pixels;
  const int maxScroll = WeatherScrollState::maximumScrollPixels(
    fixture->forecastCount, 7, 46);
  fixture->view.scroll.forecastGraphScrollPixels =
    ScrollController::clampElasticPosition(pixels, maxScroll, 20);
  fixture->view.scroll.forecastGraphOffset =
    WeatherScrollState::forecastGraphOffsetForPixels(
      fixture->view.scroll.forecastGraphScrollPixels,
      fixture->forecastCount, 7, 46);
}

static void animateForecastGraphSnap(
    void* context, int startPixels, int targetPixels) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->graphSnapCalls;
  fixture->lastGraphSnapStart = startPixels;
  fixture->lastGraphSnapTarget = targetPixels;
  fixture->view.scroll.forecastGraphScrollPixels = targetPixels;
  fixture->view.scroll.forecastGraphOffset =
    WeatherScrollState::forecastGraphOffsetForPixels(
      targetPixels, fixture->forecastCount, 7, 46);
}

static void drawForecast(void* context) {
  ++static_cast<Fixture*>(context)->forecastRedrawCalls;
}

static WeatherInputController::Hooks makeHooks(Fixture& fixture) {
  WeatherInputController::Hooks hooks;
  hooks.context = &fixture;
  hooks.millisNow = millisNow;
  hooks.forecastAvailable = forecastAvailable;
  hooks.forecastItemCount = forecastItemCount;
  hooks.transitionTab = transitionTab;
  hooks.animateMetricScroll = animateMetricScroll;
  hooks.animateForecastScroll = animateForecastScroll;
  hooks.drawMetricsAtScrollPosition = drawMetricsAtScrollPosition;
  hooks.animateMetricsSnap = animateMetricsSnap;
  hooks.drawForecastAtScrollPosition = drawForecastAtScrollPosition;
  hooks.animateForecastSnap = animateForecastSnap;
  hooks.drawForecastGraphAtScrollPosition = drawForecastGraphAtScrollPosition;
  hooks.animateForecastGraphSnap = animateForecastGraphSnap;
  hooks.drawForecast = drawForecast;

  hooks.displayWidth = 320;
  hooks.metricsPanelX = 192;
  hooks.metricsPanelTop = 39;
  hooks.metricsPanelBottom = 216;
  hooks.metricsRowStep = 59;
  hooks.metricsItemCount = 7;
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

static ApplicationInputEvent gestureEvent(GestureCode gesture) {
  ApplicationInputEvent input;
  input.gestureCode = static_cast<uint8_t>(gesture);
  input.rawGesture = static_cast<uint8_t>(gesture);
  return input;
}

static ApplicationInputEvent touchStart(int x, int y) {
  ApplicationInputEvent input;
  input.x = static_cast<int16_t>(x);
  input.y = static_cast<int16_t>(y);
  input.hasPosition = true;
  input.touchStarted = true;
  input.touchPresent = true;
  input.touchEvent = 0;
  return input;
}

static ApplicationInputEvent touchMove(int x, int y) {
  ApplicationInputEvent input;
  input.x = static_cast<int16_t>(x);
  input.y = static_cast<int16_t>(y);
  input.hasPosition = true;
  input.touchPresent = true;
  input.touchEvent = 2;
  return input;
}

static ApplicationInputEvent touchEnd() {
  ApplicationInputEvent input;
  input.touchReleased = true;
  input.touchPresent = false;
  input.touchEvent = 1;
  return input;
}

static bool testControllerConfigurationIsValidated() {
  Fixture fixture;
  WeatherInputController controller;
  WeatherInputController::Hooks incomplete;
  if (!expect(!controller.configure(incomplete),
              "reject missing input/action adapters")) return false;

  WeatherInputController::Hooks zeroMetricsVisible = makeHooks(fixture);
  zeroMetricsVisible.metricsVisibleCount = 0;
  WeatherInputController rejectsZeroMetricsVisible;
  if (!expect(!rejectsZeroMetricsVisible.configure(zeroMetricsVisible),
              "reject zero metrics visible count")) return false;

  WeatherInputController::Hooks zeroForecastVisible = makeHooks(fixture);
  zeroForecastVisible.forecastVisibleCount = 0;
  WeatherInputController rejectsZeroForecastVisible;
  if (!expect(!rejectsZeroForecastVisible.configure(zeroForecastVisible),
              "reject zero forecast visible count")) return false;

  WeatherInputController::Hooks hooks = makeHooks(fixture);
  if (!expect(controller.configure(hooks), "accept complete adapter set")) {
    return false;
  }
  if (!expect(controller.isConfigured(), "controller reports configured")) {
    return false;
  }
  return expect(!controller.configure(hooks), "reject duplicate configuration");
}

static bool testTabNavigationUsesAppOwnedViewState() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  ApplicationInputEvent toForecast = gestureEvent(GestureCode::ScreenRight);
  controller.handleInput(toForecast, fixture.view, fixture.state);
  if (!expect(fixture.view.currentTab == 1, "right gesture selects Forecast")) {
    return false;
  }
  if (!expect(fixture.tabTransitions == 1, "right gesture invokes one transition")) {
    return false;
  }
  if (!expect(fixture.lastTab == 1 && fixture.lastDirection == 1,
              "Forecast transition keeps target and direction")) return false;

  fixture.nowMs += 300;
  ApplicationInputEvent toWeather = gestureEvent(GestureCode::ScreenLeft);
  controller.handleInput(toWeather, fixture.view, fixture.state);
  return expect(fixture.tabTransitions == 2 &&
                fixture.view.currentTab == 0 &&
                fixture.lastTab == 0 && fixture.lastDirection == -1,
                "left gesture returns to Weather with matching direction");
}

static bool testMetricDragIntentMovementSnapAndReleaseGrace() {
  Fixture fixture;
  fixture.view.scroll.weatherMetricOffset = 1;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(210, 130), fixture.view, fixture.state);
  if (!expect(fixture.state.metricsTouchCandidate,
              "touch inside metrics panel begins as candidate")) return false;
  if (!expect(fixture.state.interactionArbiter.owner() == InteractionOwner::None,
              "metrics candidate does not claim interaction before intent")) {
    return false;
  }

  fixture.nowMs += 20;
  controller.handleInput(touchMove(214, 70), fixture.view, fixture.state);
  if (!expect(fixture.state.metricsTouchDragActive,
              "vertical intent activates metrics drag")) return false;
  if (!expect(fixture.state.interactionArbiter.owner() == InteractionOwner::MetricPanel,
              "metrics drag claims interaction ownership")) return false;
  if (!expect(fixture.metricDrawCalls == 1 && fixture.lastMetricPixels == 119,
              "metrics drag applies finger delta to pixel scroll")) return false;

  fixture.nowMs += 20;
  controller.handleInput(touchEnd(), fixture.view, fixture.state);
  if (!expect(fixture.metricSnapCalls == 1 &&
              fixture.lastMetricSnapStart == 119 &&
              fixture.lastMetricSnapTarget == 2,
              "metrics release snaps to nearest metric row")) return false;
  if (!expect(fixture.view.scroll.weatherMetricOffset == 2,
              "metrics snap persists canonical item offset")) return false;
  if (!expect(fixture.state.suppressMetricGesture,
              "metrics release arms duplicate controller-gesture suppression")) {
    return false;
  }
  if (!expect(fixture.state.interactionArbiter.owner() == InteractionOwner::None,
              "metrics release frees contact ownership")) return false;

  fixture.nowMs += 100;
  controller.handleInput(
    gestureEvent(GestureCode::ScreenUp), fixture.view, fixture.state);
  return expect(fixture.metricScrollCalls == 0,
                "post-drag controller gesture is suppressed during grace period");
}

static bool testMetricHorizontalIntentLeavesTabGestureAvailable() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(210, 130), fixture.view, fixture.state);
  controller.handleInput(touchMove(230, 132), fixture.view, fixture.state);
  if (!expect(!fixture.state.metricsTouchCandidate &&
              !fixture.state.metricsTouchDragActive,
              "horizontal intent cancels metrics drag candidate")) return false;
  if (!expect(fixture.state.interactionArbiter.owner() == InteractionOwner::None,
              "horizontal metric contact remains unclaimed")) return false;

  fixture.nowMs += 300;
  controller.handleInput(
    gestureEvent(GestureCode::ScreenRight), fixture.view, fixture.state);
  return expect(fixture.view.currentTab == 1 && fixture.tabTransitions == 1,
                "horizontal metric swipe can still navigate tabs");
}

static bool testForecastListDragThrottleAndSnap() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  fixture.view.scroll.forecastOffset = 1;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(120, 130), fixture.view, fixture.state);
  if (!expect(fixture.state.forecastTouchCandidate,
              "Forecast List touch starts as candidate")) return false;

  fixture.nowMs += 10;
  controller.handleInput(touchMove(120, 70), fixture.view, fixture.state);
  if (!expect(fixture.state.forecastTouchDragActive,
              "vertical intent activates Forecast List drag")) return false;
  if (!expect(fixture.state.interactionArbiter.owner() == InteractionOwner::ForecastList,
              "Forecast List drag claims interaction")) return false;
  if (!expect(fixture.forecastDrawCalls == 1,
              "first Forecast List drag frame renders immediately")) return false;
  if (!expect(fixture.lastForecastPixels == 108,
              "Forecast List drag applies vertical finger delta")) return false;

  fixture.nowMs += 10;
  controller.handleInput(touchMove(120, 60), fixture.view, fixture.state);
  if (!expect(fixture.forecastDrawCalls == 1,
              "Forecast List redraw is throttled inside interval")) return false;

  fixture.nowMs += 40;
  controller.handleInput(touchMove(120, 60), fixture.view, fixture.state);
  if (!expect(fixture.forecastDrawCalls == 2,
              "stationary finger still flushes pending throttled position")) {
    return false;
  }

  fixture.nowMs += 10;
  controller.handleInput(touchEnd(), fixture.view, fixture.state);
  if (!expect(fixture.forecastSnapCalls == 1 &&
              fixture.lastForecastSnapTarget == 2,
              "Forecast List release snaps to nearest row")) return false;
  return expect(fixture.state.suppressForecastGesture,
                "Forecast List release suppresses duplicate gesture");
}

static bool testForecastListRequiresAvailableDataAndCanvas() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  fixture.forecastReady = false;
  WeatherInputController controller;
  WeatherInputController::Hooks hooks = makeHooks(fixture);
  hooks.forecastCanvasAvailable = false;
  if (!controller.configure(hooks)) return false;

  controller.handleInput(touchStart(120, 130), fixture.view, fixture.state);
  return expect(!fixture.state.forecastTouchCandidate &&
                !fixture.state.forecastTouchDragActive,
                "Forecast List drag is disabled without canvas/data");
}

static bool testForecastGraphHoldDragAndSnap() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  fixture.view.forecastGraphView = true;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(120, 130), fixture.view, fixture.state);
  if (!expect(fixture.state.forecastGraphTouchOwned &&
              fixture.state.forecastGraphTouchCandidate,
              "graph body claims contact on touch-down")) return false;

  fixture.nowMs += 230;
  controller.handleInput(touchMove(60, 130), fixture.view, fixture.state);
  if (!expect(fixture.state.forecastGraphDragActive,
              "held horizontal movement becomes graph drag")) return false;
  if (!expect(fixture.graphDrawCalls == 1 && fixture.lastGraphPixels == 60,
              "graph drag renders continuous horizontal position")) return false;

  fixture.nowMs += 20;
  controller.handleInput(touchEnd(), fixture.view, fixture.state);
  if (!expect(fixture.graphSnapCalls == 1 &&
              fixture.lastGraphSnapTarget == 46,
              "graph release snaps to nearest forecast point")) return false;
  if (!expect(!fixture.state.forecastGraphTouchOwned &&
              !fixture.state.forecastGraphDragActive,
              "graph release clears owned drag state")) return false;
  return expect(fixture.state.suppressGraphControllerGestureAfterTouch &&
                fixture.state.suppressForecastGesture,
                "graph release suppresses the coarse controller gesture");
}

static bool testForecastGraphQuickSwipeReturnsToWeather() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  fixture.view.forecastGraphView = true;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(100, 130), fixture.view, fixture.state);
  fixture.nowMs += 100;
  controller.handleInput(touchMove(160, 130), fixture.view, fixture.state);
  if (!expect(fixture.state.forecastGraphQuickSwipeReady,
              "fast horizontal graph movement arms quick swipe")) return false;

  fixture.nowMs += 10;
  controller.handleInput(touchEnd(), fixture.view, fixture.state);
  return expect(fixture.view.currentTab == 0 &&
                fixture.tabTransitions == 1 &&
                fixture.lastDirection == -1,
                "confirmed quick rightward graph swipe returns to Weather");
}

static bool testForecastGraphVerticalIntentCancelsPanWithoutTabSwitch() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  fixture.view.forecastGraphView = true;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(100, 110), fixture.view, fixture.state);
  fixture.nowMs += 50;
  controller.handleInput(touchMove(102, 140), fixture.view, fixture.state);
  if (!expect(!fixture.state.forecastGraphTouchCandidate &&
              !fixture.state.forecastGraphDragActive,
              "strong vertical intent cancels graph pan")) return false;

  fixture.nowMs += 10;
  controller.handleInput(touchEnd(), fixture.view, fixture.state);
  return expect(fixture.tabTransitions == 0 &&
                fixture.state.suppressGraphControllerGestureAfterTouch,
                "vertical graph contact cannot become a controller tab swipe");
}

static bool testForecastControlTapSwitchesPresentationAndRedraws() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  fixture.view.scroll.forecastOffset = 2;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(270, 50), fixture.view, fixture.state);
  if (!expect(fixture.state.forecastControlTouch == 4 &&
              fixture.state.interactionArbiter.owner() ==
                InteractionOwner::ForecastControl,
              "Graph selector hit-test claims selector")) return false;

  fixture.nowMs += 20;
  controller.handleInput(touchEnd(), fixture.view, fixture.state);
  if (!expect(fixture.view.forecastGraphView,
              "selector tap switches WeatherViewState to Graph")) return false;
  if (!expect(fixture.view.scroll.forecastOffset == 0 &&
              fixture.view.scroll.forecastGraphScrollPixels == 0,
              "selector resets the forecast presentation scroll state")) return false;
  if (!expect(fixture.forecastRedrawCalls == 1,
              "selector redraws Forecast after presentation switch")) return false;
  return expect(fixture.state.suppressForecastGesture,
                "selector tap suppresses duplicate controller gesture");
}

static bool testSelectorMovementCancelsTap() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(touchStart(200, 50), fixture.view, fixture.state);
  fixture.nowMs += 10;
  controller.handleInput(touchMove(250, 50), fixture.view, fixture.state);
  if (!expect(fixture.state.forecastControlTouch == 0,
              "selector movement beyond tap slop cancels control")) return false;

  controller.handleInput(touchEnd(), fixture.view, fixture.state);
  return expect(!fixture.view.forecastGraphView &&
                fixture.forecastRedrawCalls == 0,
                "cancelled selector contact does not change presentation");
}

static bool testCoarseGestureOriginGatingAndBoundsRemainEffective() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  controller.handleInput(
    gestureEvent(GestureCode::ScreenUp), fixture.view, fixture.state);
  if (!expect(fixture.metricScrollCalls == 0,
              "metric swipe outside panel is ignored")) return false;

  fixture.nowMs += 300;
  controller.handleInput(gestureEvent(GestureCode::None),
                         fixture.view, fixture.state);
  fixture.state.metricsGestureStartedInsidePanel = true;
  fixture.view.scroll.weatherMetricOffset = 4;
  controller.handleInput(gestureEvent(GestureCode::ScreenUp),
                         fixture.view, fixture.state);
  if (!expect(fixture.metricScrollCalls == 0,
              "metric swipe respects final item bound")) return false;

  fixture.nowMs += 300;
  fixture.view.currentTab = 1;
  fixture.view.forecastGraphView = false;
  fixture.state.forecastGestureStartedInsideViewport = true;
  fixture.view.scroll.forecastOffset = 7;
  controller.handleInput(gestureEvent(GestureCode::ScreenUp),
                         fixture.view, fixture.state);
  return expect(fixture.forecastScrollCalls == 0,
                "Forecast List swipe respects maximum offset");
}

static bool testGraphGestureQuietPeriodReleasesSuppression() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  fixture.state.suppressGraphControllerGestureAfterTouch = true;
  fixture.state.graphGestureSuppressionStartedMs = fixture.nowMs - 500;
  controller.handleInput(gestureEvent(GestureCode::None),
                         fixture.view, fixture.state);
  if (!expect(fixture.state.graphGestureQuietPeriodActive,
              "zero gesture starts graph quiet period")) return false;

  fixture.nowMs += 251;
  controller.handleInput(gestureEvent(GestureCode::None),
                         fixture.view, fixture.state);
  return expect(!fixture.state.suppressGraphControllerGestureAfterTouch,
                "sustained zero gesture clears graph suppression latch");
}

int main() {
  if (!testControllerConfigurationIsValidated()) return 1;
  if (!testTabNavigationUsesAppOwnedViewState()) return 1;
  if (!testMetricDragIntentMovementSnapAndReleaseGrace()) return 1;
  if (!testMetricHorizontalIntentLeavesTabGestureAvailable()) return 1;
  if (!testForecastListDragThrottleAndSnap()) return 1;
  if (!testForecastListRequiresAvailableDataAndCanvas()) return 1;
  if (!testForecastGraphHoldDragAndSnap()) return 1;
  if (!testForecastGraphQuickSwipeReturnsToWeather()) return 1;
  if (!testForecastGraphVerticalIntentCancelsPanWithoutTabSwitch()) return 1;
  if (!testForecastControlTapSwitchesPresentationAndRedraws()) return 1;
  if (!testSelectorMovementCancelsTap()) return 1;
  if (!testCoarseGestureOriginGatingAndBoundsRemainEffective()) return 1;
  if (!testGraphGestureQuietPeriodReleasesSuppression()) return 1;

  puts("WeatherInputController tests passed.");
  return 0;
}
