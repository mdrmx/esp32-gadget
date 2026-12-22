#include <stdint.h>
#include <stdio.h>

#include "src/hardware/PhotoresistorReader.h"

namespace {

int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
    ++failures; \
  } \
} while (0)

void testPinAndCadence() {
  PhotoresistorReader reader;
  uint16_t raw = 0;
  CHECK(PhotoresistorReader::SensorPin == 2);
  CHECK(!reader.readIfDue(0, 0, raw));
  hostSetAnalogReadValue(1234);
  const unsigned int beforeBegin = hostAnalogReadCalls();
  CHECK(reader.begin());
  CHECK(reader.isStarted());
  CHECK(!reader.hasSample());
  CHECK(hostAnalogReadCalls() == beforeBegin + 1U);

  for (uint8_t i = 0; i < PhotoresistorReader::BurstSampleCount; ++i) {
    const bool completed = reader.readIfDue(
        100U + i, 100000UL + static_cast<uint32_t>(i) * 1000UL, raw);
    CHECK(completed == (i + 1U == PhotoresistorReader::BurstSampleCount));
  }
  CHECK(raw == 1234);
  CHECK(reader.lastSampleMs() == 120);
  CHECK(hostAnalogReadCalls() ==
      beforeBegin + 1U + PhotoresistorReader::BurstSampleCount);

  hostSetAnalogReadValue(2048);
  CHECK(!reader.readIfDue(369, 369000, raw));
  CHECK(raw == 1234);
  CHECK(hostAnalogReadCalls() ==
      beforeBegin + 1U + PhotoresistorReader::BurstSampleCount);
  for (uint8_t i = 0; i < PhotoresistorReader::BurstSampleCount; ++i) {
    const bool completed = reader.readIfDue(
        370U + i, 370000UL + static_cast<uint32_t>(i) * 1000UL, raw);
    CHECK(completed == (i + 1U == PhotoresistorReader::BurstSampleCount));
  }
  CHECK(raw == 2048);
  CHECK(hostAnalogReadCalls() ==
      beforeBegin + 1U + 2U * PhotoresistorReader::BurstSampleCount);
}


void testBurstAverageRejectsInstantaneousVariation() {
  PhotoresistorReader reader;
  uint16_t raw = 0;
  CHECK(reader.begin());

  // Alternating readings represent an intentionally exaggerated flickering
  // light waveform. The full 20ms burst should return its mean.
  const uint16_t samples[PhotoresistorReader::BurstSampleCount] = {
    1800, 2200, 1800, 2200, 1800, 2200, 1800,
    2200, 1800, 2200, 1800, 2200, 1800, 2200,
    1800, 2200, 1800, 2200, 1800, 2200, 1800
  };
  hostSetAnalogReadSequence(
      samples, PhotoresistorReader::BurstSampleCount);
  const unsigned int beforeCalls = hostAnalogReadCalls();

  for (uint8_t i = 0; i < PhotoresistorReader::BurstSampleCount; ++i) {
    const bool completed = reader.readIfDue(
        100U + i, 100000UL + static_cast<uint32_t>(i) * 1000UL, raw);
    CHECK(completed == (i + 1U == PhotoresistorReader::BurstSampleCount));
  }
  CHECK(raw == 1990);
  CHECK(hostAnalogReadCalls() ==
      beforeCalls + PhotoresistorReader::BurstSampleCount);
}

void testRolloverAndInputClamp() {
  PhotoresistorReader reader;
  uint16_t raw = 0;
  CHECK(reader.begin());
  hostSetAnalogReadValue(4095);
  const uint32_t start = UINT32_MAX - 10U;
  for (uint8_t i = 0; i < PhotoresistorReader::BurstSampleCount; ++i) {
    reader.readIfDue(
        start + i,
        start * 1000UL + static_cast<uint32_t>(i) * 1000UL,
        raw);
  }
  CHECK(reader.hasSample());
  CHECK(raw == 4095);
  hostSetAnalogReadValue(5000);
  CHECK(!reader.readIfDue(258U, 258000UL, raw));
  for (uint8_t i = 0; i < PhotoresistorReader::BurstSampleCount; ++i) {
    reader.readIfDue(
        259U + i, 259000UL + static_cast<uint32_t>(i) * 1000UL, raw);
  }
  CHECK(raw == 4095);
}

}  // namespace

int main() {
  testPinAndCadence();
  testBurstAverageRejectsInstantaneousVariation();
  testRolloverAndInputClamp();
  if (failures != 0) {
    fprintf(stderr, "%d photoresistor reader test(s) failed.\n", failures);
    return 1;
  }
  puts("PhotoresistorReader tests passed.");
  return 0;
}
