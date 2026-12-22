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
  CHECK(!reader.readIfDue(0, raw));
  hostSetAnalogReadValue(1234);
  const unsigned int beforeBegin = hostAnalogReadCalls();
  CHECK(reader.begin());
  CHECK(reader.isStarted());
  CHECK(!reader.hasSample());
  CHECK(hostAnalogReadCalls() == beforeBegin + 1U);

  CHECK(reader.readIfDue(100, raw));
  CHECK(raw == 1234);
  CHECK(reader.lastSampleMs() == 100);
  CHECK(hostAnalogReadCalls() ==
      beforeBegin + 1U + PhotoresistorReader::BurstSampleCount);
  CHECK(hostDelayMicrosecondsTotal() ==
      (PhotoresistorReader::BurstSampleCount - 1U) *
      PhotoresistorReader::BurstSampleSpacingUs);

  hostSetAnalogReadValue(2048);
  CHECK(!reader.readIfDue(349, raw));
  CHECK(raw == 1234);
  CHECK(hostAnalogReadCalls() ==
      beforeBegin + 1U + PhotoresistorReader::BurstSampleCount);
  CHECK(reader.readIfDue(350, raw));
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
  const uint32_t beforeDelay = hostDelayMicrosecondsTotal();

  CHECK(reader.readIfDue(100, raw));
  CHECK(raw == 1990);
  CHECK(hostAnalogReadCalls() ==
      beforeCalls + PhotoresistorReader::BurstSampleCount);
  CHECK(hostDelayMicrosecondsTotal() - beforeDelay ==
      (PhotoresistorReader::BurstSampleCount - 1U) *
      PhotoresistorReader::BurstSampleSpacingUs);
}

void testRolloverAndInputClamp() {
  PhotoresistorReader reader;
  uint16_t raw = 0;
  CHECK(reader.begin());
  hostSetAnalogReadValue(4095);
  const uint32_t start = UINT32_MAX - 100U;
  CHECK(reader.readIfDue(start, raw));
  CHECK(raw == 4095);
  hostSetAnalogReadValue(5000);
  CHECK(!reader.readIfDue(148U, raw));
  CHECK(reader.readIfDue(149U, raw));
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
