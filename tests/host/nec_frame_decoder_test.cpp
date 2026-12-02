#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/NECFrameDecoder.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

enum {
  MaxTestPulses = 80
};

static void appendPulse(
    NECDecodedPulse* pulses,
    size_t& count,
    uint32_t duration,
    uint8_t level) {
  CHECK(count < MaxTestPulses);
  pulses[count].durationUs = duration;
  pulses[count].level = level;
  ++count;
}

static uint32_t makeRawNEC(
    uint16_t address,
    uint8_t command,
    bool extendedAddress) {
  const uint8_t addressLow = static_cast<uint8_t>(address & 0xFFU);
  const uint8_t addressHigh = extendedAddress
      ? static_cast<uint8_t>((address >> 8) & 0xFFU)
      : static_cast<uint8_t>(~addressLow);
  const uint8_t commandInverse = static_cast<uint8_t>(~command);
  return static_cast<uint32_t>(addressLow) |
      (static_cast<uint32_t>(addressHigh) << 8) |
      (static_cast<uint32_t>(command) << 16) |
      (static_cast<uint32_t>(commandInverse) << 24);
}

static size_t appendNECFrame(
    NECDecodedPulse* pulses,
    uint16_t address,
    uint8_t command,
    bool extendedAddress,
    uint8_t markLevel = 0,
    bool corruptCommandInverse = false) {
  size_t count = 0;
  const uint8_t spaceLevel = static_cast<uint8_t>(markLevel == 0 ? 1 : 0);
  uint32_t raw = makeRawNEC(address, command, extendedAddress);
  if (corruptCommandInverse) {
    raw ^= (1UL << 24);
  }

  appendPulse(pulses, count, 9000, markLevel);
  appendPulse(pulses, count, 4500, spaceLevel);
  for (uint8_t bit = 0; bit < 32; ++bit) {
    appendPulse(pulses, count, 560, markLevel);
    appendPulse(
        pulses, count,
        (raw & (1UL << bit)) != 0 ? 1690 : 560,
        spaceLevel);
  }
  appendPulse(pulses, count, 560, markLevel);
  return count;
}

static void testStandardNECFrame() {
  NECDecodedPulse pulses[MaxTestPulses] = {};
  const size_t count = appendNECFrame(
      pulses, 0x0004, 0x08, false);
  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(pulses, count, output) ==
        NECFrameDecoder::Result::Decoded);
  CHECK(output.address == 0x0004);
  CHECK(output.command == 0x08);
  CHECK(output.rawData == makeRawNEC(0x0004, 0x08, false));
  CHECK(!output.extendedAddress);
}

static void testExtendedNECAddress() {
  NECDecodedPulse pulses[MaxTestPulses] = {};
  const size_t count = appendNECFrame(
      pulses, 0x1234, 0x56, true);
  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(pulses, count, output) ==
        NECFrameDecoder::Result::Decoded);
  CHECK(output.address == 0x1234);
  CHECK(output.command == 0x56);
  CHECK(output.extendedAddress);
}

static void testInvertedReceiverPolarity() {
  NECDecodedPulse pulses[MaxTestPulses] = {};
  const size_t count = appendNECFrame(
      pulses, 0x0004, 0x5C, false, 1);
  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(pulses, count, output) ==
        NECFrameDecoder::Result::Decoded);
  CHECK(output.address == 0x0004);
  CHECK(output.command == 0x5C);
}

static void testLeadingNoiseBeforeHeader() {
  NECDecodedPulse pulses[MaxTestPulses] = {};
  size_t count = 0;
  appendPulse(pulses, count, 140, 1);
  appendPulse(pulses, count, 220, 0);

  NECDecodedPulse frame[MaxTestPulses] = {};
  const size_t frameCount = appendNECFrame(
      frame, 0x0004, 0x44, false);
  for (size_t i = 0; i < frameCount; ++i) {
    appendPulse(
        pulses, count, frame[i].durationUs, frame[i].level);
  }

  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(pulses, count, output) ==
        NECFrameDecoder::Result::Decoded);
  CHECK(output.address == 0x0004);
  CHECK(output.command == 0x44);
}

static void testRepeatFrameDoesNotProduceCommand() {
  NECDecodedPulse pulses[3] = {
    {9000, 0},
    {2250, 1},
    {560, 0}
  };
  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(pulses, 3, output) ==
        NECFrameDecoder::Result::Repeat);
}

static void testCommandComplementIsRequired() {
  NECDecodedPulse pulses[MaxTestPulses] = {};
  const size_t count = appendNECFrame(
      pulses, 0x0004, 0x08, false, 0, true);
  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(pulses, count, output) ==
        NECFrameDecoder::Result::Invalid);
}

static void testTruncatedAndMalformedFramesAreRejected() {
  NECDecodedPulse pulses[MaxTestPulses] = {};
  const size_t count = appendNECFrame(
      pulses, 0x0004, 0x09, false);
  NECDecodedCommand output = {};

  CHECK(NECFrameDecoder::decode(pulses, count - 12, output) ==
        NECFrameDecoder::Result::Invalid);

  pulses[7].durationUs = 4200;
  CHECK(NECFrameDecoder::decode(pulses, count, output) ==
        NECFrameDecoder::Result::Invalid);
}

static void testTimingJitterWithinExpectedWindow() {
  NECDecodedPulse pulses[MaxTestPulses] = {};
  const size_t count = appendNECFrame(
      pulses, 0x0004, 0x02, false);
  pulses[0].durationUs = 8200;
  pulses[1].durationUs = 4100;
  pulses[2].durationUs = 510;
  pulses[3].durationUs = 610;
  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(pulses, count, output) ==
        NECFrameDecoder::Result::Decoded);
  CHECK(output.address == 0x0004);
  CHECK(output.command == 0x02);
}

static void testNullAndEmptyBuffersAreRejected() {
  NECDecodedCommand output = {};
  CHECK(NECFrameDecoder::decode(nullptr, 10, output) ==
        NECFrameDecoder::Result::NoFrame);
  CHECK(NECFrameDecoder::decode(nullptr, 0, output) ==
        NECFrameDecoder::Result::NoFrame);
  const NECDecodedPulse noSignal[] = {{900, 1}, {900, 0}};
  CHECK(NECFrameDecoder::decode(noSignal, 2, output) ==
        NECFrameDecoder::Result::NoFrame);
}

int main() {
  testStandardNECFrame();
  testExtendedNECAddress();
  testInvertedReceiverPolarity();
  testLeadingNoiseBeforeHeader();
  testRepeatFrameDoesNotProduceCommand();
  testCommandComplementIsRequired();
  testTruncatedAndMalformedFramesAreRejected();
  testTimingJitterWithinExpectedWindow();
  testNullAndEmptyBuffersAreRejected();
  printf("NECFrameDecoder tests passed.\n");
  return EXIT_SUCCESS;
}
