#pragma once

#include <stdint.h>
#include <stdlib.h>

#include "../../input/ScrollController.h"
#include "../ApplicationInputEvent.h"
#include "WeatherInputState.h"
#include "WeatherViewState.h"

// Owns all Weather-specific foreground input policy: hit-testing, drag intent,
// interaction ownership, graph hold/quick-swipe handling, release snapping and
// controller-gesture suppression. Raw CST816 sampling and platform gesture
// arbitration remain outside this class. Rendering/animation are injected.
class WeatherInputController {
 public:
  struct Hooks {
    void* context;
    uint32_t (*millisNow)(void*);
    bool (*forecastAvailable)(void*);
    int (*forecastItemCount)(void*);

    void (*transitionTab)(void*, int targetTab, int direction);
    void (*animateMetricScroll)(void*, int direction);
    void (*animateForecastScroll)(void*, int direction);

    void (*drawMetricsAtScrollPosition)(void*, int pixels);
    void (*animateMetricsSnap)(void*, int startPixels, int targetOffset);
    void (*drawForecastAtScrollPosition)(void*, int pixels);
    void (*animateForecastSnap)(void*, int startPixels, int targetOffset);
    void (*drawForecastGraphAtScrollPosition)(void*, int pixels);
    void (*animateForecastGraphSnap)(void*, int startPixels, int targetPixels);
    void (*drawForecast)(void*);

    int displayWidth;
    int metricsPanelX;
    int metricsPanelTop;
    int metricsPanelBottom;
    int metricsRowStep;
    int metricsItemCount;
    int metricsVisibleCount;
    bool metricsCanvasAvailable;

    int forecastViewportLeftInset;
    int forecastViewportRightInset;
    int forecastViewportTop;
    int forecastViewportBottom;
    int forecastRowStep;
    int forecastVisibleCount;
    bool forecastCanvasAvailable;

    int graphPointCount;
    int graphPointSpacing;
    int forecastControlTop;
    int forecastControlBottom;
    int forecastControlHitTop;
    int forecastControlHitBottom;
    int forecastControlLeft;
    int forecastControlGraphLeft;
    int forecastControlRight;
    int forecastControlTapSlop;

    int dragIntentThresholdPx;
    int graphVerticalIntentThresholdPx;
    int graphDragStartThresholdPx;
    int graphTabSwipeThresholdPx;
    uint32_t graphHoldMs;
    uint32_t dragRenderIntervalMs;
    int scrollOverscrollMaxPx;
    int scrollOverscrollResistanceDivisor;

    Hooks()
        : context(nullptr),
          millisNow(nullptr),
          forecastAvailable(nullptr),
          forecastItemCount(nullptr),
          transitionTab(nullptr),
          animateMetricScroll(nullptr),
          animateForecastScroll(nullptr),
          drawMetricsAtScrollPosition(nullptr),
          animateMetricsSnap(nullptr),
          drawForecastAtScrollPosition(nullptr),
          animateForecastSnap(nullptr),
          drawForecastGraphAtScrollPosition(nullptr),
          animateForecastGraphSnap(nullptr),
          drawForecast(nullptr),
          displayWidth(0),
          metricsPanelX(0),
          metricsPanelTop(0),
          metricsPanelBottom(0),
          metricsRowStep(0),
          metricsItemCount(0),
          metricsVisibleCount(0),
          metricsCanvasAvailable(false),
          forecastViewportLeftInset(0),
          forecastViewportRightInset(0),
          forecastViewportTop(0),
          forecastViewportBottom(0),
          forecastRowStep(0),
          forecastVisibleCount(0),
          forecastCanvasAvailable(false),
          graphPointCount(0),
          graphPointSpacing(0),
          forecastControlTop(0),
          forecastControlBottom(0),
          forecastControlHitTop(0),
          forecastControlHitBottom(0),
          forecastControlLeft(0),
          forecastControlGraphLeft(0),
          forecastControlRight(0),
          forecastControlTapSlop(0),
          dragIntentThresholdPx(8),
          graphVerticalIntentThresholdPx(20),
          graphDragStartThresholdPx(4),
          graphTabSwipeThresholdPx(55),
          graphHoldMs(220UL),
          dragRenderIntervalMs(50UL),
          scrollOverscrollMaxPx(20),
          scrollOverscrollResistanceDivisor(3) {}
  };

  WeatherInputController() : hooks_(), configured_(false) {}

  bool configure(const Hooks& hooks) {
    if (configured_ ||
        hooks.millisNow == nullptr ||
        hooks.forecastAvailable == nullptr ||
        hooks.forecastItemCount == nullptr ||
        hooks.transitionTab == nullptr ||
        hooks.animateMetricScroll == nullptr ||
        hooks.animateForecastScroll == nullptr ||
        hooks.drawMetricsAtScrollPosition == nullptr ||
        hooks.animateMetricsSnap == nullptr ||
        hooks.drawForecastAtScrollPosition == nullptr ||
        hooks.animateForecastSnap == nullptr ||
        hooks.drawForecastGraphAtScrollPosition == nullptr ||
        hooks.animateForecastGraphSnap == nullptr ||
        hooks.drawForecast == nullptr ||
        hooks.displayWidth <= 0 ||
        hooks.metricsPanelX < 0 ||
        hooks.metricsPanelTop < 0 ||
        hooks.metricsPanelBottom <= hooks.metricsPanelTop ||
        hooks.metricsRowStep <= 0 ||
        hooks.metricsItemCount < 0 ||
        hooks.metricsVisibleCount < 0 ||
        hooks.forecastViewportLeftInset < 0 ||
        hooks.forecastViewportRightInset < 0 ||
        hooks.forecastViewportBottom <= hooks.forecastViewportTop ||
        hooks.forecastRowStep <= 0 ||
        hooks.forecastVisibleCount < 0 ||
        hooks.graphPointCount <= 0 ||
        hooks.graphPointSpacing <= 0 ||
        hooks.forecastControlHitBottom <= hooks.forecastControlHitTop ||
        hooks.forecastControlGraphLeft <= hooks.forecastControlLeft ||
        hooks.forecastControlRight <= hooks.forecastControlGraphLeft ||
        hooks.forecastControlTapSlop < 0 ||
        hooks.dragIntentThresholdPx <= 0 ||
        hooks.graphVerticalIntentThresholdPx <= 0 ||
        hooks.graphDragStartThresholdPx <= 0 ||
        hooks.graphTabSwipeThresholdPx <= 0 ||
        hooks.graphHoldMs == 0 ||
        hooks.dragRenderIntervalMs == 0 ||
        hooks.scrollOverscrollMaxPx < 0 ||
        hooks.scrollOverscrollResistanceDivisor < 0) {
      return false;
    }
    hooks_ = hooks;
    configured_ = true;
    return true;
  }

  bool isConfigured() const {
    return configured_;
  }

  // Called only after ApplicationManager has dispatched the normalised sample
  // to Weather. ApplicationInputEvent coordinates are already in logical
  // display orientation, so this controller has no dependency on the raw
  // touch reader or the platform's coordinate transform.
  bool handleInput(
      const ApplicationInputEvent& input,
      WeatherViewState& view,
      WeatherInputState& state) {
    if (!configured_) return false;

    const uint32_t nowMs = hooks_.millisNow(hooks_.context);
    const bool touchPresent = input.touchPresent;
    const bool touchJustStarted = input.touchStarted;
    const bool touchEnded = !touchPresent || input.touchEvent == 1;
    const int touchX = touchPresent ? input.x : 0;
    const int touchY = touchPresent ? input.y : 0;

    updateTouchInteraction(
      input, view, state, touchPresent, touchJustStarted, touchEnded,
      touchX, touchY, nowMs);
    handleControllerGesture(
      static_cast<GestureCode>(input.gestureCode), view, state, nowMs);
    return true;
  }

 private:
  int forecastItemCount() const {
    const int count = hooks_.forecastItemCount(hooks_.context);
    return count > 0 ? count : 0;
  }

  int maxMetricsScrollPixels() const {
    return WeatherScrollState::maximumScrollPixels(
      hooks_.metricsItemCount,
      hooks_.metricsVisibleCount,
      hooks_.metricsRowStep);
  }

  int maxForecastScrollPixels() const {
    return WeatherScrollState::maximumScrollPixels(
      forecastItemCount(),
      hooks_.forecastVisibleCount,
      hooks_.forecastRowStep);
  }

  int maxForecastGraphScrollPixels() const {
    return WeatherScrollState::maximumScrollPixels(
      forecastItemCount(),
      hooks_.graphPointCount,
      hooks_.graphPointSpacing);
  }

  static int absolute(int value) {
    return value < 0 ? -value : value;
  }

  void updateTouchInteraction(
      const ApplicationInputEvent& input,
      WeatherViewState& view,
      WeatherInputState& state,
      bool touchPresent,
      bool touchJustStarted,
      bool touchEnded,
      int touchX,
      int touchY,
      uint32_t nowMs) {
    if (touchJustStarted) {
      state.interactionArbiter.beginContact();

      state.metricsGestureStartedInsidePanel =
        view.currentTab == 0 &&
        touchX >= hooks_.metricsPanelX &&
        touchX < hooks_.displayWidth &&
        touchY >= hooks_.metricsPanelTop &&
        touchY < hooks_.metricsPanelBottom;
      state.forecastGestureStartedInsideViewport =
        view.currentTab == 1 &&
        !view.forecastGraphView &&
        touchX >= hooks_.forecastViewportLeftInset &&
        touchX < hooks_.displayWidth - hooks_.forecastViewportRightInset &&
        touchY >= hooks_.forecastViewportTop &&
        touchY < hooks_.forecastViewportBottom;

      state.suppressMetricGesture = false;
      state.suppressForecastGesture = false;

      if (state.suppressGraphControllerGestureAfterTouch) {
        state.suppressGraphControllerGestureAfterTouch = false;
        state.graphGestureQuietPeriodActive = false;
        state.graphGestureSuppressionStartedMs = 0;
        state.graphGestureQuietStartedMs = 0;
        state.lastHandledGesture =
          static_cast<GestureCode>(input.gestureCode);
      } else {
        state.lastHandledGesture = GestureCode::None;
      }

      // Forecast selector hit-testing is intentionally independent of the
      // List/Graph data viewport below it.
      state.forecastControlTouch = 0;
      if (view.currentTab == 1 &&
          touchY >= hooks_.forecastControlHitTop &&
          touchY < hooks_.forecastControlHitBottom) {
        if (touchX >= hooks_.forecastControlLeft &&
            touchX < hooks_.forecastControlGraphLeft) {
          state.forecastControlTouch = 3;
        } else if (touchX >= hooks_.forecastControlGraphLeft &&
                   touchX < hooks_.forecastControlRight) {
          state.forecastControlTouch = 4;
        }

        if (state.forecastControlTouch != 0) {
          state.forecastControlStartX = touchX;
          state.forecastControlStartY = touchY;
          state.interactionArbiter.claim(InteractionOwner::ForecastControl);
        }
      }

      state.forecastGraphTouchOwned =
        view.currentTab == 1 &&
        view.forecastGraphView &&
        touchX >= 0 &&
        touchX < hooks_.displayWidth &&
        touchY >= hooks_.forecastControlBottom + 2 &&
        touchY < hooks_.forecastViewportBottom;
      if (state.forecastGraphTouchOwned) {
        state.interactionArbiter.claim(InteractionOwner::ForecastGraph);
      }
      state.forecastGraphTouchCandidate = state.forecastGraphTouchOwned;
      state.forecastGraphQuickSwipeCandidate = false;
      state.forecastGraphQuickSwipeReady = false;
      state.forecastGraphTouchStartedMs = nowMs;
      state.forecastGraphTouchStartX = touchX;
      state.forecastGraphTouchStartY = touchY;
      state.forecastGraphTouchLastX = touchX;
      state.forecastGraphTouchLastY = touchY;
      state.forecastGraphTouchStartScroll =
        view.scroll.forecastGraphScrollPixels;
      state.forecastGraphDragActive = false;
      state.forecastGraphDragMoved = false;
      state.forecastGraphDragHasRendered = false;
      state.forecastGraphLastRenderedScroll = -1;
      state.forecastGraphDragStartX = touchX;
      state.forecastGraphDragStartScroll =
        view.scroll.forecastGraphScrollPixels;
      state.forecastGraphDragCurrentScroll =
        view.scroll.forecastGraphScrollPixels;
    }

    // Metrics drag begins as a candidate. A horizontal movement keeps the
    // sample available for the controller's normal tab-navigation gesture.
    if (!state.metricsTouchDragActive &&
        !state.metricsTouchCandidate &&
        touchJustStarted &&
        view.currentTab == 0 &&
        hooks_.metricsCanvasAvailable) {
      const bool insideMetricsPanel =
        touchX >= hooks_.metricsPanelX &&
        touchY >= hooks_.metricsPanelTop &&
        touchY < hooks_.metricsPanelBottom;

      if (insideMetricsPanel) {
        state.metricsTouchCandidate = true;
        state.metricsTouchDragMoved = false;
        state.metricsDragStartX = touchX;
        state.metricsDragStartY = touchY;
        state.metricsDragStartScroll =
          view.scroll.weatherMetricOffset * hooks_.metricsRowStep;
        state.metricsDragCurrentScroll = state.metricsDragStartScroll;
      }
    }

    // Moving far enough cancels the selector press; the contact is then free
    // for the normal horizontal tab-swipe recogniser.
    if (state.forecastControlTouch != 0 && touchPresent &&
        (absolute(touchX - state.forecastControlStartX) >
             hooks_.forecastControlTapSlop ||
         absolute(touchY - state.forecastControlStartY) >
             hooks_.forecastControlTapSlop)) {
      state.forecastControlTouch = 0;
      state.interactionArbiter.release(InteractionOwner::ForecastControl);
    }

    // List drags start only when the list canvas and hourly data are present.
    if (!view.forecastGraphView &&
        !state.forecastTouchDragActive &&
        !state.forecastTouchCandidate &&
        state.forecastControlTouch == 0 &&
        touchJustStarted &&
        view.currentTab == 1 &&
        hooks_.forecastCanvasAvailable &&
        hooks_.forecastAvailable(hooks_.context) &&
        forecastItemCount() > hooks_.forecastVisibleCount &&
        touchX >= hooks_.forecastViewportLeftInset &&
        touchX < hooks_.displayWidth - hooks_.forecastViewportRightInset &&
        touchY >= hooks_.forecastViewportTop &&
        touchY < hooks_.forecastViewportBottom) {
      state.forecastTouchCandidate = true;
      state.forecastTouchDragMoved = false;
      state.forecastDragHasRendered = false;
      state.lastForecastDragRenderMs = 0;
      state.forecastDragLastRenderedScroll = -1;
      state.forecastDragStartX = touchX;
      state.forecastDragStartY = touchY;
      state.forecastDragStartScroll =
        view.scroll.forecastOffset * hooks_.forecastRowStep;
      state.forecastDragCurrentScroll = state.forecastDragStartScroll;
    }

    // Resolve metric drag intent after the configured axis threshold.
    if (state.metricsTouchCandidate && touchPresent) {
      const int deltaX = touchX - state.metricsDragStartX;
      const int deltaY = touchY - state.metricsDragStartY;
      const int absX = absolute(deltaX);
      const int absY = absolute(deltaY);

      if (absX >= hooks_.dragIntentThresholdPx && absX > absY) {
        state.metricsTouchCandidate = false;
      } else if (absY >= hooks_.dragIntentThresholdPx && absY >= absX) {
        state.metricsTouchCandidate = false;
        state.metricsTouchDragActive = true;
        state.interactionArbiter.claim(InteractionOwner::MetricPanel);
      }
    }

    if (state.metricsTouchDragActive && touchPresent) {
      const int nextScroll = ScrollController::elasticPosition(
        ScrollController::applyDragDelta(
          state.metricsDragStartScroll,
          state.metricsDragStartY,
          touchY),
        maxMetricsScrollPixels(),
        hooks_.scrollOverscrollMaxPx,
        hooks_.scrollOverscrollResistanceDivisor);

      if (nextScroll != state.metricsDragCurrentScroll) {
        if (absolute(nextScroll - state.metricsDragStartScroll) >= 3) {
          state.metricsTouchDragMoved = true;
        }
        state.metricsDragCurrentScroll = nextScroll;
        hooks_.drawMetricsAtScrollPosition(
          hooks_.context, state.metricsDragCurrentScroll);
      }
    }

    if (state.metricsTouchDragActive && touchEnded) {
      const int targetOffset =
        ScrollController::snapToStep(
          state.metricsDragCurrentScroll,
          hooks_.metricsRowStep,
          maxMetricsScrollPixels()) /
        hooks_.metricsRowStep;
      hooks_.animateMetricsSnap(
        hooks_.context, state.metricsDragCurrentScroll, targetOffset);
      state.metricsTouchDragActive = false;
      state.metricsGestureSuppressionStartedMs = nowMs;
      state.suppressMetricGesture = true;
    }

    // Forecast List uses the same axis arbitration but moves the wider hourly
    // viewport by its Y displacement.
    if (state.forecastTouchCandidate && touchPresent) {
      const int deltaX = touchX - state.forecastDragStartX;
      const int deltaY = touchY - state.forecastDragStartY;
      const int absX = absolute(deltaX);
      const int absY = absolute(deltaY);

      if (absX >= hooks_.dragIntentThresholdPx && absX > absY) {
        state.forecastTouchCandidate = false;
      } else if (absY >= hooks_.dragIntentThresholdPx && absY >= absX) {
        state.forecastTouchCandidate = false;
        state.forecastTouchDragActive = true;
        state.interactionArbiter.claim(InteractionOwner::ForecastList);
      }
    }

    // Preserve the last valid graph coordinates in case tracking drops at
    // release. Never infer tab changes from a missing release coordinate.
    if (state.forecastGraphTouchOwned && touchPresent) {
      state.forecastGraphTouchLastX = touchX;
      state.forecastGraphTouchLastY = touchY;
    }

    if (state.forecastGraphTouchCandidate && touchPresent &&
        !state.forecastGraphDragActive) {
      const int deltaX =
        touchX - state.forecastGraphTouchStartX;
      const int deltaY =
        touchY - state.forecastGraphTouchStartY;
      const int absX = absolute(deltaX);
      const int absY = absolute(deltaY);
      const uint32_t heldMs = nowMs - state.forecastGraphTouchStartedMs;

      if (heldMs < hooks_.graphHoldMs &&
          absX >= hooks_.graphTabSwipeThresholdPx &&
          absX > absY) {
        state.forecastGraphTouchCandidate = false;
        state.forecastGraphQuickSwipeCandidate = true;
        state.forecastGraphQuickSwipeReady = true;
      } else if (heldMs >= hooks_.graphHoldMs &&
                 absX >= hooks_.graphDragStartThresholdPx &&
                 absX > absY) {
        state.forecastGraphTouchCandidate = false;
        state.forecastGraphQuickSwipeCandidate = false;
        state.forecastGraphQuickSwipeReady = false;
        state.forecastGraphDragActive = true;
        state.forecastGraphDragMoved = false;
        state.forecastGraphDragHasRendered = false;
        state.forecastGraphLastRenderedScroll = -1;
        state.forecastGraphDragStartX =
          state.forecastGraphTouchStartX;
        state.forecastGraphDragStartScroll =
          state.forecastGraphTouchStartScroll;
        state.forecastGraphDragCurrentScroll =
          state.forecastGraphTouchStartScroll;
      } else if (heldMs < hooks_.graphHoldMs &&
                 absY >= hooks_.graphVerticalIntentThresholdPx &&
                 absY > absX) {
        state.forecastGraphTouchCandidate = false;
        state.forecastGraphQuickSwipeCandidate = false;
      }
    }

    if (state.forecastGraphQuickSwipeCandidate && touchPresent) {
      const int deltaX =
        touchX - state.forecastGraphTouchStartX;
      const int deltaY =
        touchY - state.forecastGraphTouchStartY;
      const uint32_t heldMs = nowMs - state.forecastGraphTouchStartedMs;
      state.forecastGraphQuickSwipeReady =
        heldMs < hooks_.graphHoldMs &&
        absolute(deltaX) >= hooks_.graphTabSwipeThresholdPx &&
        absolute(deltaX) > absolute(deltaY);
      if (heldMs >= hooks_.graphHoldMs) {
        state.forecastGraphQuickSwipeCandidate = false;
        state.forecastGraphQuickSwipeReady = false;
      }
    }

    if (state.forecastGraphDragActive && touchPresent) {
      const int nextScroll = ScrollController::elasticPosition(
        ScrollController::applyDragDelta(
          state.forecastGraphDragStartScroll,
          state.forecastGraphDragStartX,
          touchX),
        maxForecastGraphScrollPixels(),
        hooks_.scrollOverscrollMaxPx,
        hooks_.scrollOverscrollResistanceDivisor);

      if (nextScroll != state.forecastGraphDragCurrentScroll) {
        state.forecastGraphDragMoved =
          state.forecastGraphDragMoved ||
          absolute(nextScroll - state.forecastGraphDragStartScroll) >= 3;
        state.forecastGraphDragCurrentScroll = nextScroll;
      }

      const bool positionNeedsRender =
        state.forecastGraphLastRenderedScroll !=
        state.forecastGraphDragCurrentScroll;
      const bool renderDue =
        !state.forecastGraphDragHasRendered ||
        nowMs - state.lastForecastGraphDragRenderMs >=
          hooks_.dragRenderIntervalMs;
      if (positionNeedsRender && renderDue) {
        hooks_.drawForecastGraphAtScrollPosition(
          hooks_.context, state.forecastGraphDragCurrentScroll);
        state.lastForecastGraphDragRenderMs = nowMs;
        state.forecastGraphDragHasRendered = true;
        state.forecastGraphLastRenderedScroll =
          state.forecastGraphDragCurrentScroll;
      }
    }

    if (state.forecastTouchDragActive && touchPresent) {
      const int nextScroll = ScrollController::elasticPosition(
        ScrollController::applyDragDelta(
          state.forecastDragStartScroll,
          state.forecastDragStartY,
          touchY),
        maxForecastScrollPixels(),
        hooks_.scrollOverscrollMaxPx,
        hooks_.scrollOverscrollResistanceDivisor);

      if (nextScroll != state.forecastDragCurrentScroll) {
        state.forecastTouchDragMoved =
          state.forecastTouchDragMoved ||
          absolute(nextScroll - state.forecastDragStartScroll) >= 3;
        state.forecastDragCurrentScroll = nextScroll;
      }

      // Check redraw cadence even while the finger is stationary. This
      // guarantees the final throttled position is eventually painted.
      const bool positionNeedsRender =
        state.forecastDragLastRenderedScroll !=
        state.forecastDragCurrentScroll;
      const bool renderDue =
        !state.forecastDragHasRendered ||
        nowMs - state.lastForecastDragRenderMs >=
          hooks_.dragRenderIntervalMs;
      if (positionNeedsRender && renderDue) {
        hooks_.drawForecastAtScrollPosition(
          hooks_.context, state.forecastDragCurrentScroll);
        state.lastForecastDragRenderMs = nowMs;
        state.forecastDragHasRendered = true;
        state.forecastDragLastRenderedScroll =
          state.forecastDragCurrentScroll;
      }
    }

    if (state.forecastTouchDragActive && touchEnded) {
      const int targetOffset =
        ScrollController::snapToStep(
          state.forecastDragCurrentScroll,
          hooks_.forecastRowStep,
          maxForecastScrollPixels()) /
        hooks_.forecastRowStep;
      hooks_.animateForecastSnap(
        hooks_.context, state.forecastDragCurrentScroll, targetOffset);
      state.forecastTouchDragActive = false;
      state.forecastGestureSuppressionStartedMs = nowMs;
      state.suppressForecastGesture = true;
    }

    if (state.forecastGraphDragActive && touchEnded) {
      const int targetScroll = ScrollController::snapToStep(
        state.forecastGraphDragCurrentScroll,
        hooks_.graphPointSpacing,
        maxForecastGraphScrollPixels());
      hooks_.animateForecastGraphSnap(
        hooks_.context,
        state.forecastGraphDragCurrentScroll,
        targetScroll);
      state.forecastGraphDragActive = false;
      state.forecastGraphTouchCandidate = false;
      state.forecastGraphQuickSwipeCandidate = false;
      state.forecastGraphQuickSwipeReady = false;
      state.forecastGestureSuppressionStartedMs = nowMs;
      state.suppressForecastGesture = true;
    }

    if (state.forecastGraphTouchOwned && touchEnded) {
      const int deltaX =
        state.forecastGraphTouchLastX -
        state.forecastGraphTouchStartX;
      const int deltaY =
        state.forecastGraphTouchLastY -
        state.forecastGraphTouchStartY;
      const bool confirmedQuickSwipe =
        !state.forecastGraphDragMoved &&
        !state.forecastGraphDragActive &&
        state.forecastGraphQuickSwipeReady &&
        absolute(deltaX) >= hooks_.graphTabSwipeThresholdPx &&
        absolute(deltaX) > absolute(deltaY) &&
        nowMs - state.forecastGraphTouchStartedMs < hooks_.graphHoldMs;

      state.forecastGraphTouchOwned = false;
      state.forecastGraphTouchCandidate = false;
      state.forecastGraphQuickSwipeCandidate = false;
      state.forecastGraphQuickSwipeReady = false;

      if (confirmedQuickSwipe && view.currentTab == 1 && deltaX > 0) {
        hooks_.transitionTab(hooks_.context, 0, -1);
      }

      // Keep suppressing the controller gesture until its register returns
      // to zero for a quiet interval. Tracking loss alone must not switch tabs.
      state.suppressGraphControllerGestureAfterTouch = true;
      state.graphGestureQuietPeriodActive = false;
      state.graphGestureSuppressionStartedMs = nowMs;
      state.graphGestureQuietStartedMs = 0;
      state.forecastGestureSuppressionStartedMs = nowMs;
      state.suppressForecastGesture = true;
    }

    if (state.forecastGraphTouchCandidate && touchEnded) {
      state.forecastGraphTouchCandidate = false;
    }
    if (state.forecastTouchCandidate && touchEnded) {
      state.forecastTouchCandidate = false;
    }
    if (state.metricsTouchCandidate && touchEnded) {
      state.metricsTouchCandidate = false;
    }

    if (state.forecastControlTouch != 0 && touchEnded) {
      const uint8_t control = state.forecastControlTouch;
      state.forecastControlTouch = 0;
      if (control == 3 || control == 4) {
        view.selectForecastMode(control == 4);
        state.forecastGraphDragCurrentScroll = 0;
        state.forecastGestureSuppressionStartedMs = nowMs;
        state.suppressForecastGesture = true;
        hooks_.drawForecast(hooks_.context);
      }
    }

    if (!touchPresent) {
      state.interactionArbiter.releaseContact();
    }
  }

  void handleControllerGesture(
      GestureCode gesture,
      WeatherViewState& view,
      WeatherInputState& state,
      uint32_t nowMs) {
    const bool metricReleaseGestureSuppressed =
      state.suppressMetricGesture &&
      (nowMs - state.metricsGestureSuppressionStartedMs < 300UL);
    const bool forecastReleaseGestureSuppressed =
      state.suppressForecastGesture &&
      (nowMs - state.forecastGestureSuppressionStartedMs < 300UL);
    const bool releaseGestureSuppressed =
      metricReleaseGestureSuppressed || forecastReleaseGestureSuppressed;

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
      return;
    }

    if (gesture == GestureCode::None) {
      state.lastHandledGesture = GestureCode::None;
      return;
    }
    if (gesture == GestureCode::Unknown) return;
    if (gesture == state.lastHandledGesture) return;

    state.lastHandledGesture = gesture;

    if (view.currentTab == 0 &&
        (gesture == GestureCode::ScreenUp ||
         gesture == GestureCode::ScreenDown) &&
        !state.metricsGestureStartedInsidePanel) {
      state.metricsGestureStartedInsidePanel = false;
      return;
    }

    if (view.currentTab == 1 &&
        (gesture == GestureCode::ScreenUp ||
         gesture == GestureCode::ScreenDown) &&
        view.forecastGraphView) {
      state.forecastGestureStartedInsideViewport = false;
      state.metricsGestureStartedInsidePanel = false;
      return;
    }

    if (view.currentTab == 1 &&
        (gesture == GestureCode::ScreenUp ||
         gesture == GestureCode::ScreenDown) &&
        !state.forecastGestureStartedInsideViewport) {
      state.forecastGestureStartedInsideViewport = false;
      state.metricsGestureStartedInsidePanel = false;
      return;
    }

    handleGesture(gesture, view, state, nowMs);
    state.forecastGestureStartedInsideViewport = false;
    state.metricsGestureStartedInsidePanel = false;
  }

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
      return;
    }

    const int maxOffset = WeatherScrollState::maximumOffset(
      forecastItemCount(), hooks_.forecastVisibleCount);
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
