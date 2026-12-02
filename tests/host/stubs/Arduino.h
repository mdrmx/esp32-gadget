#ifndef ESP32_GADGET_TEST_ARDUINO_H
#define ESP32_GADGET_TEST_ARDUINO_H

#include <stdint.h>

extern uint32_t fakeMillisValue;
inline uint32_t millis() {
  return fakeMillisValue;
}

#endif  // ESP32_GADGET_TEST_ARDUINO_H
