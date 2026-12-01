#include <stdio.h>

#include "../../src/apps/weather/WeatherInputController.h"

struct Fixture {
  WeatherViewState view;
  WeatherInputState state;
  uint32_t nowMs;
  int forecastCount;
  int dragUpdates;
  int tabTransitions;
  int metricScrollCalls;
  int forecastScrollCalls;
  int lastTab;
  int lastDirection;
  int lastMetricDirection;
  int lastForecastDirection;

  Fixture()
      : nowMs(1000),
        forecastCount(7),
        dragUpdates(0),
        tabTransitions(0),
        metricScrollCalls(0),
        forecastScrollCalls(0),
        lastTab(-1),
        lastDirection(0),
        lastMetricDirection(0),
        lastForecastDirection(0) {}
};

static void updateTouchDrag(
    void* context,
    const TouchSample&,
    const GestureObservation&) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->dragUpdates;
}

static uint32_t millisNow(void* context) {
  return static_cast<Fixture*>(context)->nowMs;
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
  const int maxOffset = WeatherScrollState::maximumOffset(6, 3);
  const int next = fixture->view.scroll.weatherMetricOffset + direction;
  fixture->view.scroll.weatherMetricOffset =
    next < 0 ? 0 : (next > maxOffset ? maxOffset : next);
}

static void animateForecastScroll(void* context, int direction) {
  Fixture* fixture = static_cast<Fixture*>(context);
  ++fixture->forecastScrollCalls;
  fixture->lastForecastDirection = direction;
  const int maxOffset = WeatherScrollState::maximumOffset(
    fixture->forecastCount, 3);
  const int next = fixture->view.scroll.forecastOffset + direction;
  fixture->view.scroll.forecastOffset =
    next < 0 ? 0 : (next > maxOffset ? maxOffset : next);
}

static int forecastItemCount(void* context) {
  return static_cast<Fixture*>(context)->forecastCount;
}

static WeatherInputController::Hooks makeHooks(Fixture& fixture) {
  WeatherInputController::Hooks hooks;
  hooks.context = &fixture;
  hooks.updateTouchDrag = updateTouchDrag;
  hooks.millisNow = millisNow;
  hooks.transitionTab = transitionTab;
  hooks.animateMetricScroll = animateMetricScroll;
  hooks.animateForecastScroll = animateForecastScroll;
  hooks.forecastItemCount = forecastItemCount;
  hooks.metricsItemCount = 6;
  hooks.metricsVisibleCount = 3;
  hooks.forecastVisibleCount = 3;
  return hooks;
}

static ApplicationInputEvent inputFor(GestureCode gesture) {
  ApplicationInputEvent input;
  input.rawGesture = static_cast<uint8_t>(gesture);
  input.gestureCode = static_cast<uint8_t>(gesture);
  input.touchPresent = false;
  input.touchReleased = false;
  return input;
}

static bool expect(bool condition, const char* message) {
  if (condition) return true;
  fprintf(stderr, "FAIL: %s\n", message);
  return false;
}

static bool testControllerConfigurationIsValidated() {
  Fixture fixture;
  WeatherInputController controller;
  WeatherInputController::Hooks incomplete;
  if (!expect(!controller.configure(incomplete),
              "reject missing action adapters")) return false;

  WeatherInputController::Hooks hooks = makeHooks(fixture);
  if (!expect(controller.configure(hooks), "accept complete adapter set")) {
    return false;
  }
  if (!expect(controller.isConfigured(), "controller reports configured")) {
    return false;
  }
  if (!expect(!controller.configure(hooks), "reject duplicate configuration")) {
    return false;
  }
  return true;
}

static bool testTabNavigationUsesAppOwnedViewState() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  ApplicationInputEvent toForecast = inputFor(GestureCode::ScreenRight);
  if (!controller.handleInput(toForecast, fixture.view, fixture.state)) {
    return expect(false, "configured controller accepts event");
  }
  if (!expect(fixture.view.currentTab == 1, "right gesture selects Forecast")) {
    return false;
  }
  if (!expect(fixture.tabTransitions == 1, "right gesture invokes one transition")) {
    return false;
  }
  if (!expect(fixture.lastTab == 1 && fixture.lastDirection == 1,
              "Forecast transition keeps target and direction")) return false;
  if (!expect(fixture.dragUpdates == 1, "drag adapter sees dispatched event")) {
    return false;
  }

  fixture.nowMs += 300;
  ApplicationInputEvent toWeather = inputFor(GestureCode::ScreenLeft);
  controller.handleInput(toWeather, fixture.view, fixture.state);
  if (!expect(fixture.view.currentTab == 0, "left gesture returns to Weather")) {
    return false;
  }
  return expect(fixture.tabTransitions == 2 &&
                fixture.lastTab == 0 && fixture.lastDirection == -1,
                "Weather transition keeps target and direction");
}

static bool testMetricGestureRequiresPanelOriginAndHonoursBounds() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  // A vertical controller gesture that did not originate in the metric panel
  // must not trigger a scroll.
  ApplicationInputEvent up = inputFor(GestureCode::ScreenUp);
  controller.handleInput(up, fixture.view, fixture.state);
  if (!expect(fixture.metricScrollCalls == 0,
              "metric gesture outside panel is ignored")) return false;

  fixture.nowMs += 300;
  ApplicationInputEvent neutral = inputFor(GestureCode::None);
  controller.handleInput(neutral, fixture.view, fixture.state);
  fixture.state.metricsGestureStartedInsidePanel = true;
  controller.handleInput(up, fixture.view, fixture.state);
  if (!expect(fixture.metricScrollCalls == 1 &&
              fixture.lastMetricDirection == 1,
              "panel-originated up gesture scrolls forward")) return false;
  if (!expect(fixture.view.scroll.weatherMetricOffset == 1,
              "metric scroll adapter owns animated offset update")) return false;

  // Clear duplicate-gesture suppression as the recognizer would on its zero
  // register sample, then verify that the upper edge is respected.
  fixture.nowMs += 50;
  ApplicationInputEvent none = inputFor(GestureCode::None);
  controller.handleInput(none, fixture.view, fixture.state);
  fixture.nowMs += 300;
  fixture.view.scroll.weatherMetricOffset = 3;
  fixture.state.metricsGestureStartedInsidePanel = true;
  controller.handleInput(up, fixture.view, fixture.state);
  return expect(fixture.metricScrollCalls == 1,
                "metric gesture at final offset does not scroll past end");
}

static bool testForecastListGestureUsesForecastRange() {
  Fixture fixture;
  fixture.view.currentTab = 1;
  fixture.state.forecastGestureStartedInsideViewport = true;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  ApplicationInputEvent up = inputFor(GestureCode::ScreenUp);
  controller.handleInput(up, fixture.view, fixture.state);
  if (!expect(fixture.forecastScrollCalls == 1 &&
              fixture.lastForecastDirection == 1,
              "Forecast List up gesture advances one entry")) return false;
  if (!expect(fixture.view.scroll.forecastOffset == 1,
              "forecast scroll adapter owns offset update")) return false;

  fixture.nowMs += 50;
  ApplicationInputEvent none = inputFor(GestureCode::None);
  controller.handleInput(none, fixture.view, fixture.state);
  fixture.nowMs += 300;
  fixture.view.scroll.forecastOffset = 4; // Seven records, three visible.
  fixture.state.forecastGestureStartedInsideViewport = true;
  controller.handleInput(up, fixture.view, fixture.state);
  return expect(fixture.forecastScrollCalls == 1,
                "Forecast List gesture respects maximum offset");
}

static bool testGraphVerticalGestureAndOwnedContactsAreSuppressed() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  fixture.view.currentTab = 1;
  fixture.view.forecastGraphView = true;
  fixture.state.forecastGestureStartedInsideViewport = true;
  ApplicationInputEvent up = inputFor(GestureCode::ScreenUp);
  controller.handleInput(up, fixture.view, fixture.state);
  if (!expect(fixture.forecastScrollCalls == 0,
              "graph mode ignores controller vertical gestures")) return false;

  fixture.nowMs += 300;
  fixture.view.forecastGraphView = false;
  fixture.state.interactionArbiter.beginContact();
  fixture.state.interactionArbiter.claim(InteractionOwner::ForecastList);
  ApplicationInputEvent left = inputFor(GestureCode::ScreenLeft);
  controller.handleInput(left, fixture.view, fixture.state);
  if (!expect(fixture.tabTransitions == 0,
              "claimed coordinate interaction suppresses controller gesture")) {
    return false;
  }
  return expect(fixture.dragUpdates == 2,
                "drag adapter still receives samples before arbitration");
}

static bool testReleaseGraceAndGestureDebounceRemainEffective() {
  Fixture fixture;
  WeatherInputController controller;
  if (!controller.configure(makeHooks(fixture))) return false;

  fixture.state.metricsGestureStartedInsidePanel = true;
  fixture.state.suppressMetricGesture = true;
  fixture.state.metricsGestureSuppressionStartedMs = fixture.nowMs - 100;
  ApplicationInputEvent up = inputFor(GestureCode::ScreenUp);
  controller.handleInput(up, fixture.view, fixture.state);
  if (!expect(fixture.metricScrollCalls == 0,
              "metric release grace suppresses duplicate swipe")) return false;

  fixture.nowMs += 400;
  fixture.state.suppressMetricGesture = false;
  ApplicationInputEvent none = inputFor(GestureCode::None);
  controller.handleInput(none, fixture.view, fixture.state);
  fixture.state.metricsGestureStartedInsidePanel = true;
  fixture.state.lastGestureTime = fixture.nowMs - 100;
  controller.handleInput(up, fixture.view, fixture.state);
  return expect(fixture.metricScrollCalls == 0,
                "250 ms gesture debounce remains in force");
}

int main() {
  if (!testControllerConfigurationIsValidated()) return 1;
  if (!testTabNavigationUsesAppOwnedViewState()) return 1;
  if (!testMetricGestureRequiresPanelOriginAndHonoursBounds()) return 1;
  if (!testForecastListGestureUsesForecastRange()) return 1;
  if (!testGraphVerticalGestureAndOwnedContactsAreSuppressed()) return 1;
  if (!testReleaseGraceAndGestureDebounceRemainEffective()) return 1;

  puts("WeatherInputController tests passed.");
  return 0;
}
