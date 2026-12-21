#ifndef ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H
#define ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H

#include <stdint.h>

#include "RemoteCommandCatalog.h"
#include "../hardware/IRHardwareConfig.h"

// Platform-owned infrared transmit capability. This first Remote Control
// slice sends the fixed, already-captured command catalogue only. It does not
// start the IR receiver's continuously running sampling timer, so infrared
// polling cannot interfere with the shared touch/application loop.
class IRTransceiverService {
 public:
  static constexpr int TransmitterPin =
      IRHardwareConfig::IR_TRANSMITTER_OUTPUT_PIN;

  IRTransceiverService();

  IRTransceiverService(const IRTransceiverService&) = delete;
  IRTransceiverService& operator=(const IRTransceiverService&) = delete;

  // Call once from platform setup.
  bool begin();

  bool isReady() const;

  bool sendCommand(uint8_t commandIndex);

  bool sendNEC(
      uint16_t address,
      uint16_t command,
      uint8_t repeats = 0);

 private:
  bool ready_;
};

#endif  // ESP32_GADGET_IR_TRANSCEIVER_SERVICE_H
