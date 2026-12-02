#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/IRNecCaptureService.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

FakeRmtState fakeRmtState = {};
uint32_t fakeMillisValue = 0;

static void resetFakeRmt() {
  memset(&fakeRmtState, 0, sizeof(fakeRmtState));
  fakeRmtState.initSucceeds = true;
  fakeRmtState.minThresholdSucceeds = true;
  fakeRmtState.maxThresholdSucceeds = true;
  fakeRmtState.readSucceeds = true;
  fakeRmtState.autoCompleteRead = true;
  fakeMillisValue = 1000;
}

bool rmtInit(
    int pin,
    rmt_ch_dir_t direction,
    rmt_reserve_memsize_t memoryBlocks,
    uint32_t frequencyHz) {
  ++fakeRmtState.initCalls;
  fakeRmtState.lastPin = pin;
  fakeRmtState.frequencyHz = frequencyHz;
  CHECK(direction == RMT_RX_MODE);
  CHECK(memoryBlocks == RMT_MEM_NUM_BLOCKS_1);
  return fakeRmtState.initSucceeds;
}

bool rmtSetRxMinThreshold(int pin, uint8_t threshold) {
  ++fakeRmtState.minThresholdCalls;
  fakeRmtState.lastPin = pin;
  fakeRmtState.minThreshold = threshold;
  return fakeRmtState.minThresholdSucceeds;
}

bool rmtSetRxMaxThreshold(int pin, uint16_t threshold) {
  ++fakeRmtState.maxThresholdCalls;
  fakeRmtState.lastPin = pin;
  fakeRmtState.maxThreshold = threshold;
  return fakeRmtState.maxThresholdSucceeds;
}

bool rmtReadAsync(int pin, rmt_data_t* data, size_t* symbolCount) {
  ++fakeRmtState.readCalls;
  fakeRmtState.lastPin = pin;
  if (!fakeRmtState.readSucceeds || data == nullptr ||
      symbolCount == nullptr) {
    return false;
  }

  size_t count = *symbolCount;
  if (count > fakeRmtState.inputCount) {
    count = fakeRmtState.inputCount;
  }
  memcpy(data, fakeRmtState.input, count * sizeof(rmt_data_t));
  *symbolCount = count;
  fakeRmtState.completed = fakeRmtState.autoCompleteRead;
  return true;
}

bool rmtReceiveCompleted(int pin) {
  ++fakeRmtState.receiveCompleteCalls;
  fakeRmtState.lastPin = pin;
  const bool completed = fakeRmtState.completed;
  fakeRmtState.completed = false;
  return completed;
}

bool rmtDeinit(int pin) {
  ++fakeRmtState.deinitCalls;
  fakeRmtState.lastPin = pin;
  return true;
}

static void appendPulse(
    uint32_t durations[],
    uint8_t levels[],
    size_t& count,
    uint32_t duration,
    uint8_t level) {
  CHECK(count < 70);
  durations[count] = duration;
  levels[count] = level;
  ++count;
}

static size_t makeNECFrame(
    uint16_t address,
    uint8_t command,
    rmt_data_t output[FAKE_RMT_SYMBOL_CAPACITY]) {
  uint32_t durations[70] = {};
  uint8_t levels[70] = {};
  size_t pulseCount = 0;

  const uint8_t addressLow = static_cast<uint8_t>(address & 0xFFU);
  const uint8_t addressHigh = static_cast<uint8_t>(~addressLow);
  const uint8_t commandInverse = static_cast<uint8_t>(~command);
  const uint32_t raw =
      static_cast<uint32_t>(addressLow) |
      (static_cast<uint32_t>(addressHigh) << 8) |
      (static_cast<uint32_t>(command) << 16) |
      (static_cast<uint32_t>(commandInverse) << 24);

  appendPulse(durations, levels, pulseCount, 9000, 0);
  appendPulse(durations, levels, pulseCount, 4500, 1);
  for (uint8_t bit = 0; bit < 32; ++bit) {
    appendPulse(durations, levels, pulseCount, 560, 0);
    appendPulse(
        durations, levels, pulseCount,
        (raw & (1UL << bit)) != 0 ? 1690 : 560,
        1);
  }
  appendPulse(durations, levels, pulseCount, 560, 0);

  size_t symbolCount = 0;
  for (size_t i = 0; i < pulseCount; i += 2) {
    rmt_data_t symbol = {};
    symbol.duration0 = durations[i];
    symbol.level0 = levels[i];
    if (i + 1 < pulseCount) {
      symbol.duration1 = durations[i + 1];
      symbol.level1 = levels[i + 1];
    }
    output[symbolCount++] = symbol;
  }
  return symbolCount;
}

static void setMalformedNECFrame() {
  fakeRmtState.inputCount = makeNECFrame(
      0x0004, 0x08, fakeRmtState.input);
  // Flip one bit in the command-inverse byte while retaining valid timing.
  const size_t inverseBitSpacePulseIndex = 2 + 24 * 2 + 1;
  const size_t symbolIndex = inverseBitSpacePulseIndex / 2;
  const bool isSecondPulse = (inverseBitSpacePulseIndex % 2) != 0;
  if (isSecondPulse) {
    fakeRmtState.input[symbolIndex].duration1 = 560;
  } else {
    fakeRmtState.input[symbolIndex].duration0 = 560;
  }
}

static void testReceiverPinMustBeExplicitlyConfigured() {
  resetFakeRmt();
  IRNecCaptureService service;
  CHECK(!service.isConfigured());
  CHECK(!service.configure(-1));
  CHECK(service.state() == IRNecCaptureService::State::Unconfigured);
  CHECK(!service.startCapture());
  CHECK(service.state() == IRNecCaptureService::State::Unconfigured);
  CHECK(fakeRmtState.initCalls == 0);
  CHECK(fakeRmtState.readCalls == 0);
  CHECK(fakeRmtState.deinitCalls == 0);
}

static void testCaptureStartsOnlyOnUserRequestAndCancelReleasesRmt() {
  resetFakeRmt();
  IRNecCaptureService service;
  CHECK(service.configure(6));
  CHECK(service.state() == IRNecCaptureService::State::Idle);
  CHECK(fakeRmtState.initCalls == 0);
  CHECK(fakeRmtState.readCalls == 0);

  CHECK(service.startCapture());
  CHECK(service.state() == IRNecCaptureService::State::Listening);
  CHECK(fakeRmtState.initCalls == 1);
  CHECK(fakeRmtState.lastPin == 6);
  CHECK(fakeRmtState.frequencyHz ==
        IRNecCaptureService::RmtTickFrequencyHz);
  CHECK(fakeRmtState.minThresholdCalls == 1);
  CHECK(fakeRmtState.maxThresholdCalls == 1);
  CHECK(fakeRmtState.minThreshold == IRNecCaptureService::RmtNoiseFilterUs);
  CHECK(fakeRmtState.maxThreshold == IRNecCaptureService::RmtIdleThresholdUs);
  CHECK(fakeRmtState.readCalls == 1);
  CHECK(fakeRmtState.receiveCompleteCalls == 0);

  service.cancel();
  CHECK(service.state() == IRNecCaptureService::State::Idle);
  CHECK(fakeRmtState.deinitCalls == 1);
}

static void testOneShotReceiveDecodesAndReleases() {
  resetFakeRmt();
  fakeRmtState.inputCount = makeNECFrame(
      0x0004, 0x08, fakeRmtState.input);

  IRNecCaptureService service;
  CHECK(service.configure(7));
  CHECK(service.startCapture());
  service.update();

  CHECK(service.state() == IRNecCaptureService::State::Captured);
  CHECK(service.capturedAddress() == 0x0004);
  CHECK(service.capturedValue() == 0x08);
  CHECK(fakeRmtState.readCalls == 1);
  CHECK(fakeRmtState.receiveCompleteCalls == 1);
  CHECK(fakeRmtState.deinitCalls == 1);
}

static void testCaptureTimeoutIsBoundedAcrossMillisWrap() {
  resetFakeRmt();
  fakeRmtState.autoCompleteRead = false;
  fakeMillisValue = 0xFFFFFF00UL;

  IRNecCaptureService service;
  CHECK(service.configure(8));
  CHECK(service.startCapture());

  fakeMillisValue += IRNecCaptureService::CaptureTimeoutMs - 1;
  service.update();
  CHECK(service.state() == IRNecCaptureService::State::Listening);
  CHECK(fakeRmtState.deinitCalls == 0);

  fakeMillisValue += 1;
  service.update();
  CHECK(service.state() == IRNecCaptureService::State::TimedOut);
  CHECK(fakeRmtState.deinitCalls == 1);
  CHECK(fakeRmtState.readCalls == 1);
}

static void testInvalidFramesAreBoundedToFourAttempts() {
  resetFakeRmt();
  setMalformedNECFrame();

  IRNecCaptureService service;
  CHECK(service.configure(9));
  CHECK(service.startCapture());

  for (uint8_t attempt = 0;
       attempt < IRNecCaptureService::MaxFrameAttempts;
       ++attempt) {
    service.update();
  }

  CHECK(service.state() == IRNecCaptureService::State::NoValidFrame);
  CHECK(fakeRmtState.readCalls ==
        IRNecCaptureService::MaxFrameAttempts);
  CHECK(fakeRmtState.receiveCompleteCalls ==
        IRNecCaptureService::MaxFrameAttempts);
  CHECK(fakeRmtState.initCalls == 1);
  CHECK(fakeRmtState.deinitCalls == 1);
}

static void testFailedRmtReadReleasesChannelAndReportsError() {
  resetFakeRmt();
  fakeRmtState.readSucceeds = false;

  IRNecCaptureService service;
  CHECK(service.configure(10));
  CHECK(!service.startCapture());
  CHECK(service.state() == IRNecCaptureService::State::Error);
  CHECK(service.error() == IRNecCaptureService::Error::ReceiveStartFailed);
  CHECK(fakeRmtState.deinitCalls == 1);
}


static void testEmptyReceiveWindowsDoNotConsumeFrameAttempts() {
  resetFakeRmt();
  fakeRmtState.inputCount = 0;

  IRNecCaptureService service;
  CHECK(service.configure(11));
  CHECK(service.startCapture());

  for (uint8_t window = 0; window < 6; ++window) {
    service.update();
    CHECK(service.state() == IRNecCaptureService::State::Listening);
  }
  CHECK(fakeRmtState.readCalls == 7);
  CHECK(fakeRmtState.deinitCalls == 0);

  fakeMillisValue += IRNecCaptureService::CaptureTimeoutMs;
  service.update();
  CHECK(service.state() == IRNecCaptureService::State::TimedOut);
  CHECK(fakeRmtState.deinitCalls == 1);
}

static void testRepeatFramesDoNotConsumeFrameAttempts() {
  resetFakeRmt();
  fakeRmtState.inputCount = 2;
  fakeRmtState.input[0].duration0 = 9000;
  fakeRmtState.input[0].level0 = 0;
  fakeRmtState.input[0].duration1 = 2250;
  fakeRmtState.input[0].level1 = 1;
  fakeRmtState.input[1].duration0 = 560;
  fakeRmtState.input[1].level0 = 0;

  IRNecCaptureService service;
  CHECK(service.configure(12));
  CHECK(service.startCapture());
  for (uint8_t repeat = 0; repeat < 6; ++repeat) {
    service.update();
    CHECK(service.state() == IRNecCaptureService::State::Listening);
  }
  CHECK(fakeRmtState.readCalls == 7);
  CHECK(fakeRmtState.deinitCalls == 0);
  service.cancel();
  CHECK(service.state() == IRNecCaptureService::State::Idle);
  CHECK(fakeRmtState.deinitCalls == 1);
}

int main() {
  testReceiverPinMustBeExplicitlyConfigured();
  testCaptureStartsOnlyOnUserRequestAndCancelReleasesRmt();
  testOneShotReceiveDecodesAndReleases();
  testCaptureTimeoutIsBoundedAcrossMillisWrap();
  testInvalidFramesAreBoundedToFourAttempts();
  testEmptyReceiveWindowsDoNotConsumeFrameAttempts();
  testRepeatFramesDoNotConsumeFrameAttempts();
  testFailedRmtReadReleasesChannelAndReportsError();
  printf("IRNecCaptureService tests passed.\\n");
  return EXIT_SUCCESS;
}
