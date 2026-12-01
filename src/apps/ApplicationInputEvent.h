#ifndef ESP32_GADGET_APPLICATION_INPUT_EVENT_H
#define ESP32_GADGET_APPLICATION_INPUT_EVENT_H

#include <stdint.h>

// Normalised input delivered to the currently active application. Platform
// gestures (launcher swipe), platform overlays and the raw touch driver remain
// outside this event path. Coordinates use the logical display orientation.
struct ApplicationInputEvent {
  uint32_t timestampMs;
  uint16_t rawX;
  uint16_t rawY;
  uint16_t displayWidth;
  uint16_t displayHeight;
  int16_t x;
  int16_t y;
  uint8_t touchEvent;
  uint8_t rawGesture;
  uint8_t previousRawGesture;
  uint8_t gestureCode;
  bool hasPosition;
  bool touchStarted;
  bool touchPresent;
  bool touchReleased;
  bool rawGestureChanged;

  ApplicationInputEvent()
      : timestampMs(0),
        rawX(0),
        rawY(0),
        displayWidth(0),
        displayHeight(0),
        x(0),
        y(0),
        touchEvent(0),
        rawGesture(0),
        previousRawGesture(0),
        gestureCode(0),
        hasPosition(false),
        touchStarted(false),
        touchPresent(false),
        touchReleased(false),
        rawGestureChanged(false) {}
};

#endif  // ESP32_GADGET_APPLICATION_INPUT_EVENT_H
