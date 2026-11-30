#ifndef ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H
#define ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H

#include <stdint.h>

// IRremote.hpp is included from a project header rather than the sketch's
// primary translation unit. This is the library's documented plain-include
// mode, which avoids defining its implementation more than once.
#ifndef USE_IRREMOTE_HPP_AS_PLAIN_INCLUDE
#define USE_IRREMOTE_HPP_AS_PLAIN_INCLUDE
#endif
#include <IRremote.hpp>

#include "RemoteCommandCatalog.h"

// Platform-owned infrared capability. The service owns the hardware lifecycle
// and remains active independently of which application is selected.
class IRTransceiverService {
 public:
  enum : uint8_t {
    ReceiverPin = 2,
    TransmitterPin = 18
  };

  struct ReceivedFrame {
    uint8_t protocol;
    uint16_t address;
    uint16_t command;
    uint64_t rawData;
    uint16_t bits;
    uint8_t flags;
  };

  IRTransceiverService()
      : ready_(false),
        receivedFramePending_(false),
        receivedFrame_() {}

  IRTransceiverService(const IRTransceiverService&) = delete;
  IRTransceiverService& operator=(const IRTransceiverService&) = delete;

  // Call once from platform setup. The pins match the separately validated
  // receiver (GPIO 2) and transmitter (GPIO 18) wiring on the Waveshare board.
  bool begin() {
    if (ready_) {
      return true;
    }

    IrReceiver.begin(ReceiverPin, DISABLE_LED_FEEDBACK);
    IrSender.begin(TransmitterPin, DISABLE_LED_FEEDBACK);
    ready_ = true;
    return true;
  }

  bool isReady() const {
    return ready_;
  }

  // Poll receiving from the normal platform loop, not from an individual app.
  // Only the most recent non-repeat decoded frame is retained for a future
  // learn/capture UI. This first app slice uses the fixed command catalog.
  void update() {
    if (!ready_ || !IrReceiver.decode()) {
      return;
    }

    const auto& data = IrReceiver.decodedIRData;
    if ((data.flags & IRDATA_FLAGS_IS_REPEAT) == 0 &&
        (data.flags & IRDATA_FLAGS_WAS_OVERFLOW) == 0) {
      receivedFrame_.protocol = static_cast<uint8_t>(data.protocol);
      receivedFrame_.address = data.address;
      receivedFrame_.command = data.command;
      receivedFrame_.rawData = static_cast<uint64_t>(data.decodedRawData);
      receivedFrame_.bits = data.numberOfBits;
      receivedFrame_.flags = data.flags;
      receivedFramePending_ = true;
    }

    IrReceiver.resume();
  }

  bool takeReceivedFrame(ReceivedFrame& output) {
    if (!receivedFramePending_) {
      return false;
    }

    output = receivedFrame_;
    receivedFramePending_ = false;
    return true;
  }

  bool sendCommand(uint8_t commandIndex) {
    const RemoteCommand* command = RemoteCommandCatalog::get(commandIndex);
    if (command == nullptr) {
      return false;
    }

    return sendNEC(command->address, command->command, 0);
  }

  bool sendNEC(
      uint16_t address,
      uint16_t command,
      uint8_t repeats = 0) {
    if (!ready_) {
      return false;
    }

    // Stop sampling while the local IR LED transmits so its own output cannot
    // be mistaken for an incoming remote frame. Restart reception afterwards.
    IrReceiver.stop();
    IrSender.sendNEC(address, command, repeats);
    IrReceiver.start();
    IrReceiver.resume();
    return true;
  }

 private:
  bool ready_;
  bool receivedFramePending_;
  ReceivedFrame receivedFrame_;
};

#endif  // ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H
