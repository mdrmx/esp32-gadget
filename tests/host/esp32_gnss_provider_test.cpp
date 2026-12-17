#include <stdio.h>
#include <stdlib.h>
#include <string>

#include "../../src/services/Esp32GnssProvider.h"

static bool expect(bool condition, const char* message) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s\n", message);
  }
  return condition;
}

static std::string makeSentence(const char* payload) {
  uint8_t checksum = 0;
  for (const char* cursor = payload; *cursor != '\0'; ++cursor) {
    checksum ^= static_cast<uint8_t>(*cursor);
  }

  char line[160];
  snprintf(line, sizeof(line), "$%s*%02X\r\n", payload, checksum);
  return std::string(line);
}

static bool testReceiverStatusReportsOnlyNewRecords() {
  HardwareSerial serial;
  Esp32GnssProvider provider(serial);
  provider.begin();

  if (!expect(provider.isReady(), "provider initialises") ||
      !expect(serial.baudRate() == Esp32GnssProvider::BaudRate,
        "provider uses 9600 baud") ||
      !expect(serial.config() == SERIAL_8N1, "provider uses 8N1") ||
      !expect(serial.rxPin() == Esp32GnssProvider::RxPin &&
        serial.txPin() == Esp32GnssProvider::TxPin,
        "provider uses configured RX/TX pins")) {
    return false;
  }

  serial.feed(makeSentence(
    "GPGGA,235955.00,5331.71951,N,00216.05956,W,1,06,1.63,103.2,M,48.5,M,,"));
  provider.update(1000);

  Esp32GnssProvider::ReceiverStatus status = {};
  if (!expect(provider.takeReceiverStatus(status),
        "new GGA status is available") ||
      !expect(status.hasGga && !status.hasGsa,
        "first handoff contains only the newly received GGA record") ||
      !expect(status.gga.fixQuality == 1 &&
        status.gga.satellitesUsed == 6,
        "GGA quality and satellites are retained") ||
      !expect(status.ggaObservedAtMs == 1000,
        "GGA observation time is retained") ||
      !expect(!provider.takeReceiverStatus(status),
        "consumed status is not returned again")) {
    return false;
  }

  serial.feed(makeSentence(
    "GPGSA,A,3,01,03,17,32,19,22,,,,,,,2.32,1.63,1.65"));
  provider.update(2000);

  if (!expect(provider.takeReceiverStatus(status),
        "new GSA status is available") ||
      !expect(!status.hasGga && status.hasGsa,
        "GSA handoff does not replay the previously consumed GGA record") ||
      !expect(status.gsa.fixType == 3 && status.gsa.satelliteCount == 6,
        "GSA mode and satellite count are retained") ||
      !expect(status.gsaObservedAtMs == 2000,
        "GSA observation time is retained")) {
    return false;
  }

  serial.feed(makeSentence(
    "GPGGA,233334.00,,,,,0,00,99.99,,,,,,"));
  provider.update(3000);
  if (!expect(provider.takeReceiverStatus(status),
        "no-fix GGA status is still surfaced") ||
      !expect(status.hasGga && !status.hasGsa,
        "no-fix GGA handoff does not replay the older GSA record") ||
      !expect(status.gga.fixQuality == 0 && status.gga.satellitesUsed == 0,
        "zero-quality/no-satellite status is retained") ||
      !expect(status.ggaObservedAtMs == 3000,
        "no-fix GGA observation time is retained")) {
    return false;
  }

  gnss::Fix unusedFix = {};
  uint32_t observedAtMs = 0;
  return expect(!provider.takeFix(unusedFix, observedAtMs),
      "receiver status alone does not invent a coordinate fix");
}

int main() {
  if (!testReceiverStatusReportsOnlyNewRecords()) return EXIT_FAILURE;

  printf("ESP32 GNSS provider host tests passed.\n");
  return EXIT_SUCCESS;
}
