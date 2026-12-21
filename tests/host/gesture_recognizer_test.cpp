#include <stdint.h>
#include <stdio.h>

#include "src/input/GestureRecognizer.h"

namespace {

int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

TouchSample sample(uint8_t event, uint8_t fingers, uint8_t gesture) {
  TouchSample value = {};
  value.event = event;
  value.fingerCount = fingers;
  value.gesture = gesture;
  return value;
}

void testNormalContactLifecycle() {
  GestureRecognizer recognizer;

  GestureObservation observation = recognizer.update(sample(0, 1, 0x00));
  CHECK(observation.touchPresent);
  CHECK(observation.touchStarted);
  CHECK(!observation.touchReleased);

  observation = recognizer.update(sample(2, 1, 0x00));
  CHECK(observation.touchPresent);
  CHECK(!observation.touchStarted);
  CHECK(!observation.touchReleased);

  observation = recognizer.update(sample(1, 1, 0x00));
  CHECK(!observation.touchPresent);
  CHECK(!observation.touchStarted);
  CHECK(observation.touchReleased);
}

void testFreshDownRecoversAfterMissingUpSample() {
  GestureRecognizer recognizer;

  GestureObservation observation = recognizer.update(sample(0, 1, 0x00));
  CHECK(observation.touchStarted);
  observation = recognizer.update(sample(2, 1, 0x00));
  CHECK(!observation.touchStarted);
  CHECK(observation.touchPresent);

  // No UP event was observed. A subsequent explicit DOWN still marks a new
  // contact rather than leaving downstream wake suppression latched forever.
  observation = recognizer.update(sample(0, 1, 0x00));
  CHECK(observation.touchPresent);
  CHECK(observation.touchStarted);
  CHECK(!observation.touchReleased);
}

void testReleaseStillClearsContactAfterDownRecovery() {
  GestureRecognizer recognizer;
  recognizer.update(sample(0, 1, 0x00));
  recognizer.update(sample(2, 1, 0x00));

  GestureObservation observation = recognizer.update(sample(0, 1, 0x00));
  CHECK(observation.touchStarted);
  observation = recognizer.update(sample(1, 1, 0x00));
  CHECK(!observation.touchPresent);
  CHECK(observation.touchReleased);
}

}  // namespace

int main() {
  testNormalContactLifecycle();
  testFreshDownRecoversAfterMissingUpSample();
  testReleaseStillClearsContactAfterDownRecovery();

  if (failures != 0) {
    fprintf(stderr, "%d GestureRecognizer test(s) failed.\n", failures);
    return 1;
  }

  puts("GestureRecognizer tests passed.");
  return 0;
}
