#include <stdint.h>
#include <stdio.h>

#include "src/hardware/PhotoresistorReader.h"

namespace {

int failures = 0;

#define CHECK(condition) do { \
  if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\\n", __LINE__, #condition); \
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
  CHECK(hostAnalogReadCalls() == beforeBegin + 2U);

  hostSetAnalogReadValue(2048);
  CHECK(!reader.readIfDue(349, raw));
  CHECK(raw == 1234);
  CHECK(hostAnalogReadCalls() == beforeBegin + 2U);
  CHECK(reader.readIfDue(350, raw));
  CHECK(raw == 2048);
  CHECK(hostAnalogReadCalls() == beforeBegin + 3U);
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
  testRolloverAndInputClamp();
  if (failures != 0) {
    fprintf(stderr, "%d photoresistor reader test(s) failed.\\n", failures);
    return 1;
  }
  puts("PhotoresistorReader tests passed.");
  return 0;
}
