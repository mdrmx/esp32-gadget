#include "IRNecCaptureService.h"

IRNecCaptureService::IRNecCaptureService()
    : receivePin_(-1),
      rmtReady_(false),
      startedAtMs_(0),
      frameAttempts_(0),
      symbolCount_(0),
      symbols_{},
      pulses_{},
      capturedCommand_{},
      state_(State::Unconfigured),
      error_(Error::ReceiverPinNotConfigured) {}

bool IRNecCaptureService::configure(int receivePin) {
  if (isCapturing()) {
    cancel();
  }

  if (receivePin < 0 || receivePin > 48) {
    receivePin_ = -1;
    finish(State::Unconfigured, Error::ReceiverPinNotConfigured);
    return false;
  }

  receivePin_ = receivePin;
  capturedCommand_ = NECDecodedCommand{};
  error_ = Error::None;
  state_ = State::Idle;
  return true;
}

bool IRNecCaptureService::isConfigured() const {
  return receivePin_ >= 0;
}

bool IRNecCaptureService::isCapturing() const {
  return state_ == State::Listening;
}

IRNecCaptureService::State IRNecCaptureService::state() const {
  return state_;
}

IRNecCaptureService::Error IRNecCaptureService::error() const {
  return error_;
}

const NECDecodedCommand& IRNecCaptureService::capturedCommand() const {
  return capturedCommand_;
}

uint16_t IRNecCaptureService::capturedAddress() const {
  return capturedCommand_.address;
}

uint16_t IRNecCaptureService::capturedValue() const {
  return capturedCommand_.command;
}

bool IRNecCaptureService::startCapture() {
  if (!isConfigured()) {
    finish(State::Unconfigured, Error::ReceiverPinNotConfigured);
    return false;
  }

  releaseRmt();
  capturedCommand_ = NECDecodedCommand{};
  frameAttempts_ = 0;
  startedAtMs_ = millis();
  error_ = Error::None;
  state_ = State::Listening;

  if (!startRmtRead()) {
    finish(State::Error, error_);
    return false;
  }
  return true;
}

void IRNecCaptureService::update() {
  if (state_ != State::Listening) {
    return;
  }

  if (static_cast<uint32_t>(millis() - startedAtMs_) >=
      CaptureTimeoutMs) {
    finish(State::TimedOut);
    return;
  }

  if (!rmtReady_ || !rmtReceiveCompleted(receivePin_)) {
    return;
  }

  const NECFrameDecoder::Result result = decodeReceivedSymbols();
  if (result == NECFrameDecoder::Result::Decoded) {
    finish(State::Captured);
    return;
  }

  // An empty receive window and a valid NEC repeat frame do not count as a
  // malformed command attempt. Keep listening until the overall deadline.
  if (result == NECFrameDecoder::Result::Invalid) {
    ++frameAttempts_;
    if (frameAttempts_ >= MaxFrameAttempts) {
      finish(State::NoValidFrame);
      return;
    }
  }

  // Only malformed full/headered frames consume the bounded attempt budget.
  // Empty windows and repeat frames re-arm within the same original deadline.
  if (!startRmtRead()) {
    finish(State::Error, error_);
  }
}

void IRNecCaptureService::cancel() {
  releaseRmt();
  capturedCommand_ = NECDecodedCommand{};
  frameAttempts_ = 0;
  error_ = Error::None;
  state_ = isConfigured() ? State::Idle : State::Unconfigured;
}

bool IRNecCaptureService::startRmtRead() {
  if (!isConfigured()) {
    error_ = Error::ReceiverPinNotConfigured;
    return false;
  }

  if (!rmtReady_) {
    if (!rmtInit(
            receivePin_,
            RMT_RX_MODE,
            RMT_MEM_NUM_BLOCKS_1,
            RmtTickFrequencyHz)) {
      error_ = Error::RmtInitialisationFailed;
      return false;
    }
    rmtReady_ = true;

    if (!rmtSetRxMinThreshold(
            receivePin_, static_cast<uint8_t>(RmtNoiseFilterUs)) ||
        !rmtSetRxMaxThreshold(
            receivePin_, static_cast<uint16_t>(RmtIdleThresholdUs))) {
      error_ = Error::RmtConfigurationFailed;
      releaseRmt();
      return false;
    }
  }

  symbolCount_ = RmtSymbolCapacity;
  if (!rmtReadAsync(receivePin_, symbols_, &symbolCount_)) {
    error_ = Error::ReceiveStartFailed;
    releaseRmt();
    return false;
  }
  return true;
}

void IRNecCaptureService::releaseRmt() {
  if (!rmtReady_) {
    return;
  }

  if (receivePin_ >= 0) {
    (void)rmtDeinit(receivePin_);
  }
  rmtReady_ = false;
}

void IRNecCaptureService::finish(State state, Error error) {
  releaseRmt();
  state_ = state;
  error_ = error;
}

NECFrameDecoder::Result IRNecCaptureService::decodeReceivedSymbols() {
  if (symbolCount_ == 0 || symbolCount_ > RmtSymbolCapacity) {
    return NECFrameDecoder::Result::NoFrame;
  }

  size_t pulseCount = 0;
  for (size_t i = 0; i < symbolCount_; ++i) {
    const rmt_data_t& symbol = symbols_[i];

    if (symbol.duration0 > 0 && pulseCount < PulseCapacity) {
      pulses_[pulseCount].durationUs = symbol.duration0;
      pulses_[pulseCount].level = static_cast<uint8_t>(symbol.level0);
      ++pulseCount;
    }
    if (symbol.duration1 > 0 && pulseCount < PulseCapacity) {
      pulses_[pulseCount].durationUs = symbol.duration1;
      pulses_[pulseCount].level = static_cast<uint8_t>(symbol.level1);
      ++pulseCount;
    }
  }

  return NECFrameDecoder::decode(
      pulses_, pulseCount, capturedCommand_);
}
