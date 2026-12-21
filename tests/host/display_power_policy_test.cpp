#include <stdint.h>
#include <stdio.h>

#include "src/services/DisplayPowerPolicy.h"

namespace {

int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

void testBeginAndBrightnessBounds() {
  DisplayPowerPolicy policy;
  CHECK(!policy.isStarted());
  CHECK(!policy.begin(10, 60000UL, 0));
  CHECK(!policy.begin(10, 60000UL, 101));
  CHECK(policy.begin(10, 60000UL, 80));
  CHECK(policy.isAwake());
  CHECK(policy.brightnessPercent() == 80);
  CHECK(policy.lastActivityMs() == 10);
  CHECK(policy.setBrightnessPercent(25));
  CHECK(policy.brightnessPercent() == 25);
  CHECK(!policy.setBrightnessPercent(0));
  CHECK(!policy.setBrightnessPercent(101));
}

void testInactivityBlackoutAndTimeoutReset() {
  DisplayPowerPolicy policy;
  CHECK(policy.begin(100, 1000UL, 100));
  CHECK(!policy.update(1099));
  CHECK(!policy.update(1099));
  CHECK(!policy.handleTouch(true, true, false, 900));
  CHECK(policy.lastActivityMs() == 900);
  CHECK(!policy.update(1899));
  CHECK(policy.update(1900));
  CHECK(!policy.isAwake());
  CHECK(!policy.update(5000));
}

void testWakeContactIsConsumedUntilRelease() {
  DisplayPowerPolicy policy;
  CHECK(policy.begin(0, 1000UL, 75));
  CHECK(policy.update(1000));
  CHECK(!policy.isAwake());

  CHECK(policy.handleTouch(true, true, false, 1100));
  CHECK(policy.isAwake());
  CHECK(policy.wakeTouchActive());
  CHECK(policy.brightnessPercent() == 75);

  CHECK(policy.handleTouch(false, true, false, 1120));
  CHECK(policy.handleTouch(false, true, false, 1140));
  CHECK(policy.handleTouch(false, false, true, 1160));
  CHECK(!policy.wakeTouchActive());

  // The next independent contact is normal application input.
  CHECK(!policy.handleTouch(true, true, false, 1200));
  CHECK(policy.lastActivityMs() == 1200);
}

void testWakeFromPresentSampleWithoutStartEdge() {
  DisplayPowerPolicy policy;
  CHECK(policy.begin(0, 100UL, 60));
  CHECK(policy.update(100));
  CHECK(policy.handleTouch(false, true, false, 120));
  CHECK(policy.isAwake());
  CHECK(policy.wakeTouchActive());
  CHECK(policy.handleTouch(false, false, true, 130));
  CHECK(!policy.wakeTouchActive());
}

void testWakeSuppressionRecoversAfterMissedRelease() {
  DisplayPowerPolicy policy;
  CHECK(policy.begin(0, 100UL, 80));
  CHECK(policy.update(100));

  // Initial wake contact is consumed, but its UP event is lost.
  CHECK(policy.handleTouch(true, true, false, 120));
  CHECK(policy.wakeTouchActive());

  // The next explicit DOWN edge is treated as a new contact and is delivered.
  CHECK(!policy.handleTouch(true, true, false, 500));
  CHECK(!policy.wakeTouchActive());
  CHECK(policy.lastActivityMs() == 500);
}

void testBrightnessCanChangeDuringBlackout() {
  DisplayPowerPolicy policy;
  CHECK(policy.begin(0, 100UL, 100));
  CHECK(policy.update(100));
  CHECK(!policy.isAwake());
  CHECK(policy.setBrightnessPercent(42));
  CHECK(!policy.isAwake());
  CHECK(policy.brightnessPercent() == 42);
  CHECK(policy.handleTouch(true, true, false, 120));
  CHECK(policy.isAwake());
  CHECK(policy.brightnessPercent() == 42);
}

void testTimeoutCanBeDisabled() {
  DisplayPowerPolicy policy;
  CHECK(policy.begin(0, 100UL, 100));
  CHECK(policy.setInactivityTimeoutMs(0));
  CHECK(!policy.update(1000000UL));
  CHECK(policy.isAwake());
  CHECK(policy.inactivityTimeoutMs() == 0);
}

void testMillisRollover() {
  DisplayPowerPolicy policy;
  const uint32_t start = UINT32_MAX - 100U;
  CHECK(policy.begin(start, 200UL, 100));
  CHECK(!policy.update(50U));  // 151 ms elapsed after rollover.
  CHECK(policy.update(99U));   // 200 ms elapsed.
  CHECK(!policy.isAwake());
}

}  // namespace

int main() {
  testBeginAndBrightnessBounds();
  testInactivityBlackoutAndTimeoutReset();
  testWakeContactIsConsumedUntilRelease();
  testWakeFromPresentSampleWithoutStartEdge();
  testWakeSuppressionRecoversAfterMissedRelease();
  testBrightnessCanChangeDuringBlackout();
  testTimeoutCanBeDisabled();
  testMillisRollover();

  if (failures != 0) {
    fprintf(stderr, "%d display power policy test(s) failed.\n", failures);
    return 1;
  }

  puts("DisplayPowerPolicy tests passed.");
  return 0;
}
