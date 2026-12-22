#include <stdint.h>
#include <stdio.h>

#include "src/services/AdaptiveBrightnessPolicy.h"

namespace {

int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

void testBeginAndValidation() {
  AdaptiveBrightnessPolicy policy;
  CHECK(!policy.isStarted());
  CHECK(!policy.begin(0, 0));
  CHECK(!policy.begin(0, 101));
  CHECK(policy.begin(100, 80));
  CHECK(policy.mode() == AdaptiveBrightnessPolicy::Mode::Manual);
  CHECK(policy.brightnessPercent() == 80);
  CHECK(policy.manualBrightnessPercent() == 80);
  CHECK(!policy.setManualBrightnessPercent(0));
  CHECK(!policy.setManualBrightnessPercent(101));
  CHECK(!policy.setAutomaticLimits(0, 100));
  CHECK(!policy.setAutomaticLimits(90, 20));
  CHECK(!policy.setCalibration(500, 500));
  CHECK(!policy.setCalibration(1000, 1050));
  CHECK(!policy.setCalibration(4000, 4096));
}

void testDefaultDarkEndpointUsesDarkerFloor() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 100, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(policy.minimumAutomaticBrightnessPercent() == 5);
  CHECK(policy.maximumAutomaticBrightnessPercent() == 95);
  CHECK(policy.darkAdc() == 415);
  CHECK(policy.brightAdc() == 3500);

  // The previously measured covered-sensor level should map to the new
  // minimum instead of sitting above the automatic dark endpoint.
  CHECK(!policy.update(100, true, 415));
  CHECK(policy.targetBrightnessPercent() == 5);
}

void testDarkAndBrightCalibrationEndpoints() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 100, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(policy.setAutomaticLimits(20, 90));
  CHECK(policy.setCalibration(400, 3400));

  CHECK(!policy.update(100, true, 400));
  CHECK(policy.hasReading());
  CHECK(policy.filteredAdc() == 400);
  CHECK(policy.targetBrightnessPercent() == 20);
  CHECK(policy.brightnessPercent() == 100);
  CHECK(policy.update(150, false, 0));
  CHECK(policy.brightnessPercent() == 99);

  // Repeated full-scale samples move the filtered input to the bright clamp.
  for (uint32_t now = 200; now <= 6200; now += 100) {
    policy.update(now, true, 4095);
  }
  CHECK(policy.targetBrightnessPercent() == 90);
}

void testMidpointMappingAndSmoothing() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 100, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(policy.setAutomaticLimits(20, 100));
  CHECK(policy.setCalibration(500, 3500));

  CHECK(!policy.update(100, true, 2000));
  CHECK(policy.targetBrightnessPercent() == 60);
  CHECK(policy.brightnessPercent() == 100);
  CHECK(policy.update(200, false, 0));
  CHECK(policy.brightnessPercent() == 99);

  // A sudden dark sample is filtered rather than causing an immediate jump.
  CHECK(policy.update(350, true, 500));
  CHECK(policy.brightnessPercent() == 98);
  CHECK(policy.filteredAdc() > 500);
  CHECK(policy.targetBrightnessPercent() > 20);
}

void testManualModeAndAutomaticModeTransitions() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 75));
  CHECK(policy.setManualBrightnessPercent(55));
  CHECK(policy.brightnessPercent() == 55);
  CHECK(policy.setMode(AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(!policy.update(100, true, 3500));
  CHECK(policy.targetBrightnessPercent() == 95);
  CHECK(policy.brightnessPercent() == 55);

  CHECK(policy.setManualBrightnessPercent(42));
  CHECK(policy.setMode(AdaptiveBrightnessPolicy::Mode::Manual));
  CHECK(policy.brightnessPercent() == 42);
  CHECK(!policy.update(1000, true, 250));
  CHECK(policy.brightnessPercent() == 42);
  CHECK(policy.manualBrightnessPercent() == 42);
}

void testLimitsAndCalibrationRecomputeTarget() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 100, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(policy.setAutomaticLimits(20, 100));
  CHECK(policy.setCalibration(500, 3500));
  CHECK(!policy.update(100, true, 2000));
  CHECK(policy.targetBrightnessPercent() == 60);

  CHECK(policy.setAutomaticLimits(30, 70));
  CHECK(policy.targetBrightnessPercent() == 50);
  CHECK(policy.setCalibration(1000, 3000));
  CHECK(policy.targetBrightnessPercent() == 50);
  CHECK(!policy.setAutomaticLimits(80, 70));
}

void testHysteresisAndGradualOutput() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 50, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(policy.setAutomaticLimits(20, 100));
  CHECK(policy.setCalibration(0, 4000));

  CHECK(!policy.update(100, true, 1500));
  const uint8_t initialTarget = policy.targetBrightnessPercent();
  CHECK(initialTarget == 50);

  CHECK(!policy.update(150, true, 1520));
  CHECK(!policy.update(200, true, 1480));
  CHECK(policy.targetBrightnessPercent() == initialTarget);

  // A sustained brighter condition eventually moves the filtered target.
  uint32_t now = 200;
  for (uint8_t i = 0; i < 40; ++i) {
    now += 250U;
    policy.update(now, true, 4000);
  }
  CHECK(policy.targetBrightnessPercent() > initialTarget);
}


void testOutputSlewRate() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 50, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(policy.setAutomaticLimits(20, 100));
  CHECK(policy.setCalibration(0, 4000));

  // The first sample seeds the target immediately, while output advances
  // by one point no more often than every 150ms.
  CHECK(!policy.update(100, true, 4000));
  CHECK(policy.targetBrightnessPercent() == 100);
  CHECK(policy.brightnessPercent() == 50);
  CHECK(policy.update(150, false, 0));
  CHECK(policy.brightnessPercent() == 51);
  CHECK(!policy.update(299, false, 0));
  CHECK(policy.update(300, false, 0));
  CHECK(policy.brightnessPercent() == 52);
}

void testSensorNoiseDoesNotChaseBrightness() {
  AdaptiveBrightnessPolicy policy;
  CHECK(policy.begin(0, 82, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(policy.setAutomaticLimits(20, 95));
  CHECK(policy.setCalibration(400, 3500));
  CHECK(!policy.update(100, true, 2960));

  const uint8_t stableTarget = policy.targetBrightnessPercent();
  uint32_t now = 100;
  // Model sensor noise around a steady daylight level. The filtered target
  // and backlight should not follow these sample swings.
  for (uint8_t i = 0; i < 40; ++i) {
    now += 250U;
    const uint16_t noisySample = (i % 2U == 0U) ? 2760U : 3160U;
    policy.update(now, true, noisySample);
    CHECK(policy.targetBrightnessPercent() == stableTarget);
    CHECK(policy.brightnessPercent() == stableTarget);
  }

  // A sustained change in illumination must still move the target.
  for (uint8_t i = 0; i < 80; ++i) {
    now += 250U;
    policy.update(now, true, 1000U);
  }
  CHECK(policy.targetBrightnessPercent() < stableTarget);
}

void testAutomaticOutputRollover() {
  AdaptiveBrightnessPolicy policy;
  const uint32_t start = UINT32_MAX - 50U;
  CHECK(policy.begin(start, 100, AdaptiveBrightnessPolicy::Mode::Automatic));
  CHECK(!policy.update(start + 100U, true, 0));
  CHECK(policy.update(start + 150U, false, 0));
  CHECK(policy.brightnessPercent() == 99);
}

}  // namespace

int main() {
  testBeginAndValidation();
  testDefaultDarkEndpointUsesDarkerFloor();
  testDarkAndBrightCalibrationEndpoints();
  testMidpointMappingAndSmoothing();
  testManualModeAndAutomaticModeTransitions();
  testLimitsAndCalibrationRecomputeTarget();
  testHysteresisAndGradualOutput();
  testOutputSlewRate();
  testSensorNoiseDoesNotChaseBrightness();
  testAutomaticOutputRollover();

  if (failures != 0) {
    fprintf(stderr, "%d adaptive brightness test(s) failed.\n", failures);
    return 1;
  }

  puts("AdaptiveBrightnessPolicy tests passed.");
  return 0;
}
