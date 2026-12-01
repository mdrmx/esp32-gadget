#ifndef ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H
#define ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H

#include <stdint.h>

#include "RemoteCommandCatalog.h"

// Platform-owned infrared capability. The service owns the hardware lifecycle
// and remains active independently of which application is selected.
//
// IRremote is deliberately absent from this header. Its implementation is
// compiled in IrTransceiverService.cpp, a separate translation unit, so its
// global MATCH() helper cannot collide with PNGdec's global MATCH enum in the
// Arduino sketch translation unit.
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

  IRTransceiverService();

  IRTransceiverService(const IRTransceiverService&) = delete;
  IRTransceiverService& operator=(const IRTransceiverService&) = delete;

  // Call once from platform setup.
  bool begin();

  bool isReady() const;

  // Poll receive from the normal platform loop, not from an individual app.
  void update();

  bool takeReceivedFrame(ReceivedFrame& output);

  bool sendCommand(uint8_t commandIndex);

  bool sendNEC(
      uint16_t address,
      uint16_t command,
      uint8_t repeats = 0);

 private:
  bool ready_;
  bool receivedFramePending_;
  ReceivedFrame receivedFrame_;
};

#endif  // ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H
