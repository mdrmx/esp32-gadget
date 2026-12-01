#pragma once

#include <stdint.h>

#include "../../input/GestureCode.h"
#include "../../input/InteractionArbiter.h"

// Weather-specific in-flight touch/gesture state. The platform owns the raw
// touch reader and coarse gesture recognizer; this state belongs to the
// foreground Weather application and is cleared whenever Weather suspends.
struct WeatherInputState {
  InteractionArbiter interactionArbiter;

  GestureCode lastHandledGesture = GestureCode::None;
  unsigned long lastGestureTime = 0;

  bool metricsTouchDragActive = false;
  bool metricsTouchCandidate = false;
  bool metricsTouchDragMoved = false;
  bool metricsGestureStartedInsidePanel = false;
  int metricsDragStartX = 0;
  int metricsDragStartY = 0;
  int metricsDragStartScroll = 0;
  int metricsDragCurrentScroll = 0;
  bool suppressMetricGesture = false;
  unsigned long metricsGestureSuppressionStartedMs = 0;

  bool forecastTouchDragActive = false;
  bool forecastTouchCandidate = false;
  bool forecastGestureStartedInsideViewport = false;
  bool forecastTouchDragMoved = false;
  bool forecastDragHasRendered = false;
  unsigned long lastForecastDragRenderMs = 0;
  int forecastDragLastRenderedScroll = -1;
  int forecastDragStartX = 0;
  int forecastDragStartY = 0;
  int forecastDragStartScroll = 0;
  int forecastDragCurrentScroll = 0;

  bool forecastGraphTouchOwned = false;
  bool forecastGraphTouchCandidate = false;
  bool forecastGraphQuickSwipeCandidate = false;
  bool forecastGraphQuickSwipeReady = false;
  bool suppressGraphControllerGestureAfterTouch = false;
  bool graphGestureQuietPeriodActive = false;
  unsigned long graphGestureSuppressionStartedMs = 0;
  unsigned long graphGestureQuietStartedMs = 0;
  bool forecastGraphDragActive = false;
  bool forecastGraphDragMoved = false;
  bool forecastGraphDragHasRendered = false;
  unsigned long forecastGraphTouchStartedMs = 0;
  unsigned long lastForecastGraphDragRenderMs = 0;
  int forecastGraphTouchStartX = 0;
  int forecastGraphTouchStartY = 0;
  int forecastGraphTouchLastX = 0;
  int forecastGraphTouchLastY = 0;
  int forecastGraphTouchStartScroll = 0;
  int forecastGraphDragStartX = 0;
  int forecastGraphDragStartScroll = 0;
  int forecastGraphDragCurrentScroll = 0;
  int forecastGraphLastRenderedScroll = -1;
  bool suppressForecastGesture = false;
  unsigned long forecastGestureSuppressionStartedMs = 0;

  uint8_t forecastControlTouch = 0;
  int forecastControlStartX = 0;
  int forecastControlStartY = 0;

  void reset() {
    interactionArbiter.releaseContact();

    lastHandledGesture = GestureCode::None;
    lastGestureTime = 0;

    metricsTouchDragActive = false;
    metricsTouchCandidate = false;
    metricsTouchDragMoved = false;
    metricsGestureStartedInsidePanel = false;
    metricsDragStartX = 0;
    metricsDragStartY = 0;
    metricsDragStartScroll = 0;
    metricsDragCurrentScroll = 0;
    suppressMetricGesture = false;
    metricsGestureSuppressionStartedMs = 0;

    forecastTouchDragActive = false;
    forecastTouchCandidate = false;
    forecastGestureStartedInsideViewport = false;
    forecastTouchDragMoved = false;
    forecastDragHasRendered = false;
    lastForecastDragRenderMs = 0;
    forecastDragLastRenderedScroll = -1;
    forecastDragStartX = 0;
    forecastDragStartY = 0;
    forecastDragStartScroll = 0;
    forecastDragCurrentScroll = 0;

    forecastGraphTouchOwned = false;
    forecastGraphTouchCandidate = false;
    forecastGraphQuickSwipeCandidate = false;
    forecastGraphQuickSwipeReady = false;
    suppressGraphControllerGestureAfterTouch = false;
    graphGestureQuietPeriodActive = false;
    graphGestureSuppressionStartedMs = 0;
    graphGestureQuietStartedMs = 0;
    forecastGraphDragActive = false;
    forecastGraphDragMoved = false;
    forecastGraphDragHasRendered = false;
    forecastGraphTouchStartedMs = 0;
    lastForecastGraphDragRenderMs = 0;
    forecastGraphTouchStartX = 0;
    forecastGraphTouchStartY = 0;
    forecastGraphTouchLastX = 0;
    forecastGraphTouchLastY = 0;
    forecastGraphTouchStartScroll = 0;
    forecastGraphDragStartX = 0;
    forecastGraphDragStartScroll = 0;
    forecastGraphDragCurrentScroll = 0;
    forecastGraphLastRenderedScroll = -1;
    suppressForecastGesture = false;
    forecastGestureSuppressionStartedMs = 0;

    forecastControlTouch = 0;
    forecastControlStartX = 0;
    forecastControlStartY = 0;
  }
};
