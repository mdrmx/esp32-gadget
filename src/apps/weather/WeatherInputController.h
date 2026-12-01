#pragma once

#include <stdint.h>

#include "../../input/GestureRecognizer.h"
#include "../ApplicationInputEvent.h"
#include "../../input/TouchSample.h"
#include "WeatherInputState.h"
#include "WeatherViewState.h"

// Owns Weather-specific interpretation of normalised foreground input.
// Raw CST816 sampling, coarse gesture recognition, platform overlays and
// rendering stay outside this class. Coordinate-based drag hit-testing is
// temporarily injected so it can be extracted in a separate safe slice.
class WeatherInputController {
 public:
  struct Hooks {
    void* context;
    void (*updateTouchDrag)(void*, const TouchSample&, const GestureObservation&);
    uint32_t (*millisNow)(void*);
    void (*transitionTab)(void*, int targetTab, int direction);
    void (*animateMetricScroll)(void*, int direction);
    void (*animateForecastScroll)(void*, int direction);
    int (*forecastItemCount)(void*);
    int metricsItemCount;
    int metricsVisibleCount;
    int forecastVisibleCount;

    Hooks()
        : context(nullptr),
          updateTouchDrag(nullptr),
          millisNow(nullptr),
          transitionTab(nullptr),
          animateMetricScroll(nullptr),
          animateForecastScroll(nullptr),
          forecastItemCount(nullptr),
          metricsItemCount(0),
          metricsVisibleCount(0),
          forecastVisibleCount(0) {}
  };

  WeatherInputController() : hooks_(), configured_(false) {}

  bool configure(const Hooks& hooks) {
    if (configured_ ||
        hooks.updateTouchDrag == nullptr ||
        hooks.millisNow == nullptr ||
        hooks.transitionTab == nullptr ||
        hooks.animateMetricScroll == nullptr ||
        hooks.animateForecastScroll == nullptr ||
        hooks.forecastItemCount == nullptr ||
        hooks.metricsItemCount < 0 ||
        hooks.metricsVisibleCount < 0 ||
        hooks.forecastVisibleCount < 0) {
      return false;
    }
    hooks_ = hooks;
    configured_ = true;
    return true;
  }

  bool isConfigured() const {
    return configured_;
  }

  // Called only after ApplicationManager has dispatched input to Weather.
  bool handleInput(
      const ApplicationInputEvent& input,
      WeatherViewState& view,
      WeatherInputState& state) {
    if (!configured_) return false;

    TouchSample sample = {};
    sample.gesture = input.rawGesture;
    sample.fingerCount = input.touchPresent ? 1 : 0;
    sample.event = input.touchEvent;
    sample.rawX = input.rawX;
    sample.rawY = input.rawY;

    GestureObservation observation = {};
    observation.rawGesture = input.rawGesture;
    observation.previousRawGesture = input.previousRawGesture;
    observation.gesture = static_cast<GestureCode>(input.gestureCode);
    observation.rawGestureChanged = input.rawGestureChanged;
    observation.touchPresent = input.touchPresent;
    observation.touchStarted = input.touchStarted;
    observation.touchReleased = input.touchReleased;

    // Existing coordinate-based drag/hit-testing remains an injected
    // composition-root adapter in this first extraction.
    hooks_.updateTouchDrag(hooks_.context, sample, observation);

    const GestureCode gesture = observation.gesture;
    const uint32_t nowMs = hooks_.millisNow(hooks_.context);
    const bool metricReleaseGestureSuppressed =
      state.suppressMetricGesture &&
      (nowMs - state.metricsGestureSuppressionStartedMs < 300UL);
    const bool forecastReleaseGestureSuppressed =
      state.suppressForecastGesture &&
      (nowMs - state.forecastGestureSuppressionStartedMs < 300UL);
    const bool releaseGestureSuppressed =
      metricReleaseGestureSuppressed || forecastReleaseGestureSuppressed;

    // A graph-originated contact owns its controller gesture even if finger
    // tracking briefly disappears. Clear this latch only after a sustained zero.
    bool graphControllerGestureSuppressed = false;
    if (state.suppressGraphControllerGestureAfterTouch) {
      if (gesture == GestureCode::None) {
        if (!state.graphGestureQuietPeriodActive) {
          state.graphGestureQuietPeriodActive = true;
          state.graphGestureQuietStartedMs = nowMs;
        }
        if (nowMs - state.graphGestureSuppressionStartedMs >= 450UL &&
            nowMs - state.graphGestureQuietStartedMs >= 250UL) {
          state.suppressGraphControllerGestureAfterTouch = false;
          state.graphGestureQuietPeriodActive = false;
        } else {
          graphControllerGestureSuppressed = true;
        }
      } else {
        state.graphGestureQuietPeriodActive = false;
        state.graphGestureQuietStartedMs = 0;
        graphControllerGestureSuppressed = true;
        state.lastHandledGesture = gesture;
      }
    }

    if (state.suppressMetricGesture && !metricReleaseGestureSuppressed) {
      state.suppressMetricGesture = false;
    }
    if (state.suppressForecastGesture && !forecastReleaseGestureSuppressed) {
      state.suppressForecastGesture = false;
    }

    if (state.interactionArbiter.suppressesControllerGesture() ||
        graphControllerGestureSuppressed ||
        releaseGestureSuppressed) {
      state.lastHandledGesture =
        gesture != GestureCode::None ? gesture : GestureCode::None;
      return true;
    }

    if (gesture == GestureCode::None) {
      state.lastHandledGesture = GestureCode::None;
      return true;
    }
    if (gesture == GestureCode::Unknown) return true;
    if (gesture == state.lastHandledGesture) return true;

    state.lastHandledGesture = gesture;

    // Vertical gestures are accepted only when contact began in the matching
    // view region. Horizontal tab navigation remains independent of that gate.
    if (view.currentTab == 0 &&
        (gesture == GestureCode::ScreenUp ||
         gesture == GestureCode::ScreenDown) &&
        !state.metricsGestureStartedInsidePanel) {
      state.metricsGestureStartedInsidePanel = false;
      return true;
    }

    if (view.currentTab == 1 &&
        (gesture == GestureCode::ScreenUp ||
         gesture == GestureCode::ScreenDown) &&
        view.forecastGraphView) {
      state.forecastGestureStartedInsideViewport = false;
      state.metricsGestureStartedInsidePanel = false;
      return true;
    }

    if (view.currentTab == 1 &&
        (gesture == GestureCode::ScreenUp ||
         gesture == GestureCode::ScreenDown) &&
        !state.forecastGestureStartedInsideViewport) {
      state.forecastGestureStartedInsideViewport = false;
      state.metricsGestureStartedInsidePanel = false;
      return true;
    }

    handleGesture(gesture, view, state, nowMs);
    state.forecastGestureStartedInsideViewport = false;
    state.metricsGestureStartedInsidePanel = false;
    return true;
  }

 private:
  void handleGesture(
      GestureCode gesture,
      WeatherViewState& view,
      WeatherInputState& state,
      uint32_t nowMs) {
    if (nowMs - state.lastGestureTime < 250UL) return;
    state.lastGestureTime = nowMs;

    if (gesture == GestureCode::ScreenRight) {
      if (view.currentTab == 0) {
        view.scroll.forecastOffset = 0;
        hooks_.transitionTab(hooks_.context, 1, 1);
      }
      return;
    }

    if (gesture == GestureCode::ScreenLeft) {
      if (view.currentTab == 1) {
        hooks_.transitionTab(hooks_.context, 0, -1);
      }
      return;
    }

    if (view.currentTab == 0) {
      if (gesture == GestureCode::ScreenUp) {
        const int maxOffset = WeatherScrollState::maximumOffset(
          hooks_.metricsItemCount, hooks_.metricsVisibleCount);
        if (view.scroll.weatherMetricOffset < maxOffset) {
          hooks_.animateMetricScroll(hooks_.context, 1);
        }
      } else if (gesture == GestureCode::ScreenDown) {
        if (view.scroll.weatherMetricOffset > 0) {
          hooks_.animateMetricScroll(hooks_.context, -1);
        }
      }
      return;
    }

    if (view.currentTab == 1 && view.forecastGraphView) {
      // Graph movement is owned by coordinate-tracked hold-and-drag.
      return;
    }

    const int maxOffset = WeatherScrollState::maximumOffset(
      hooks_.forecastItemCount(hooks_.context), hooks_.forecastVisibleCount);
    if (gesture == GestureCode::ScreenUp) {
      if (view.scroll.forecastOffset < maxOffset) {
        hooks_.animateForecastScroll(hooks_.context, 1);
      }
    } else if (gesture == GestureCode::ScreenDown) {
      if (view.scroll.forecastOffset > 0) {
        hooks_.animateForecastScroll(hooks_.context, -1);
      }
    }
  }

  Hooks hooks_;
  bool configured_;
};
