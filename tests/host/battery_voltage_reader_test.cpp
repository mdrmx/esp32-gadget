#include <stdio.h>
#include <stdlib.h>
#include "../../src/hardware/BatteryVoltageReader.h"
static void check(bool condition, const char* expression, int line) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s (line %d)\n", expression, line);
    exit(EXIT_FAILURE);
  }
}
#define CHECK(expression) check((expression), #expression, __LINE__)
int main() {
  BatteryVoltageReader reader;
  uint16_t adcMilliVolts = 0;
  CHECK(!reader.isStarted());
  CHECK(!reader.readIfDue(0, 0, adcMilliVolts));
  CHECK(hostAnalogReadMilliVoltsCalls() == 0U);
  hostSetAnalogReadMilliVoltsValue(1200);
  CHECK(reader.begin());
  CHECK(reader.isStarted());
  CHECK(!reader.hasSample());
  CHECK(hostAnalogReadMilliVoltsCalls() == 1U);
  const int32_t samples[] = {1200,1201,1202,1203,1204,1205,1206,1207};
  hostSetAnalogReadMilliVoltsSequence(samples, 8);
  CHECK(!reader.readIfDue(100, 500, adcMilliVolts));
  CHECK(reader.isSampling());
  CHECK(reader.burstSamplesCollected() == 1U);
  CHECK(hostAnalogReadMilliVoltsCalls() == 2U);
  CHECK(!reader.readIfDue(100, 1499, adcMilliVolts));
  CHECK(reader.burstSamplesCollected() == 1U);
  CHECK(!reader.readIfDue(101, 1500, adcMilliVolts));
  CHECK(reader.burstSamplesCollected() == 2U);
  bool completed = false;
  for (uint8_t index = 2; index < BatteryVoltageReader::BurstSampleCount; ++index) {
    completed = reader.readIfDue(
        101U + index, 1500U + static_cast<uint32_t>(index - 1U) * 1000U,
        adcMilliVolts);
  }
  CHECK(completed);
  CHECK(reader.hasSample());
  CHECK(!reader.isSampling());
  CHECK(reader.burstSamplesCollected() == BatteryVoltageReader::BurstSampleCount);
  CHECK(adcMilliVolts == 1204U);
  CHECK(reader.lastAdcMilliVolts() == 1204U);
  CHECK(reader.lastSampleMs() == 108U);
  CHECK(!reader.readIfDue(2107, 10000, adcMilliVolts));
  CHECK(!reader.isSampling());
  CHECK(!reader.readIfDue(2108, 10000, adcMilliVolts));
  CHECK(reader.isSampling());

  BatteryVoltageReader rolloverReader;
  CHECK(rolloverReader.begin());
  hostSetAnalogReadMilliVoltsValue(1300);
  const uint32_t startUs = 0xFFFFFF00UL;
  CHECK(!rolloverReader.readIfDue(0xFFFFFF00UL, startUs, adcMilliVolts));
  for (uint8_t index = 1; index < BatteryVoltageReader::BurstSampleCount; ++index) {
    const uint32_t nowUs =
        startUs + static_cast<uint32_t>(index) * 1000UL;
    const bool result = rolloverReader.readIfDue(
        0xFFFFFF00UL + index, nowUs, adcMilliVolts);
    CHECK(result == (index == BatteryVoltageReader::BurstSampleCount - 1U));
  }
  CHECK(adcMilliVolts == 1300U);

  // A pause longer than the signed 32-bit micros half-range must not leave
  // an in-progress burst permanently waiting.
  BatteryVoltageReader delayedReader;
  CHECK(delayedReader.begin());
  hostSetAnalogReadMilliVoltsValue(1250);
  const uint32_t beforePauseUs = 1000000UL;
  CHECK(!delayedReader.readIfDue(10, beforePauseUs, adcMilliVolts));
  const uint32_t afterPauseUs =
      beforePauseUs + 0x80000000UL + 2000UL;
  CHECK(!delayedReader.readIfDue(2200000UL, afterPauseUs, adcMilliVolts));
  CHECK(delayedReader.burstSamplesCollected() == 2U);

  printf("BatteryVoltageReader tests passed.\n");
  return EXIT_SUCCESS;
}
