#ifndef ESP32_GADGET_IR_NEC_CAPTURE_SERVICE_H
#define ESP32_GADGET_IR_NEC_CAPTURE_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#include <Arduino.h>
#include <esp32-hal-rmt.h>

#include "NECFrameDecoder.h"

// Explicitly started, bounded NEC capture using the ESP32-S3 RMT RX channel.
// It does not create a periodic sampler and never starts Arduino-IRremote's
// receiver timer. The owner must call configure() with the wired GPIO.
class IRNecCaptureService {
 public:
  enum class State : uint8_t {
    Unconfigured = 0,
    Idle,
    Listening,
    Captured,
    TimedOut,
    NoValidFrame,
    Error
  };

  enum class Error : uint8_t {
    None = 0,
    ReceiverPinNotConfigured,
    RmtInitialisationFailed,
    RmtConfigurationFailed,
    ReceiveStartFailed
  };

  enum : uint32_t {
    CaptureTimeoutMs = 8000,
    RmtTickFrequencyHz = 1000000,
    RmtIdleThresholdUs = 12000,
    RmtNoiseFilterUs = 2,
    MaxFrameAttempts = 4,
    RmtSymbolCapacity = 48,
    PulseCapacity = RmtSymbolCapacity * 2
  };

  IRNecCaptureService();

  IRNecCaptureService(const IRNecCaptureService&) = delete;
  IRNecCaptureService& operator=(const IRNecCaptureService&) = delete;

  // Store the receive pin without starting reception. RMT is allocated only
  // after the user explicitly starts a learning session.
  bool configure(int receivePin);

  bool isConfigured() const;
  bool isCapturing() const;
  State state() const;
  Error error() const;
  const NECDecodedCommand& capturedCommand() const;
  uint16_t capturedAddress() const;
  uint16_t capturedValue() const;

  // Starts a new finite capture window. Repeated/invalid frames are ignored
  // up to MaxFrameAttempts or CaptureTimeoutMs, whichever comes first.
  bool startCapture();
  void update();
  void cancel();

 private:
  int receivePin_;
  bool rmtReady_;
  uint32_t startedAtMs_;
  uint8_t frameAttempts_;
  size_t symbolCount_;
  rmt_data_t symbols_[RmtSymbolCapacity];
  NECDecodedPulse pulses_[PulseCapacity];
  NECDecodedCommand capturedCommand_;
  State state_;
  Error error_;

  bool startRmtRead();
  void releaseRmt();
  void finish(State state, Error error = Error::None);
  NECFrameDecoder::Result decodeReceivedSymbols();
};

#endif  // ESP32_GADGET_IR_NEC_CAPTURE_SERVICE_H
