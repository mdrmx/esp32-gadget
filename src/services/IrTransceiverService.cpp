#include <Arduino.h>

#include "IrTransceiverService.h"

// This translation unit is the sole owner of IRremote's implementation.
// NO_LED_SEND_FEEDBACK_CODE is required by IRremote 4.7.x; its second
// IrSender.begin() argument is an LED pin, not the old enable/disable bool.
// Keep IRremote isolated from PNGdec's global MATCH enum.
#define NO_LED_SEND_FEEDBACK_CODE
#include <IRremote.hpp>

IRTransceiverService::IRTransceiverService()
    : ready_(false) {}

bool IRTransceiverService::begin() {
  if (ready_) {
    return true;
  }

  // This application sends a fixed catalogue. Do not call IrReceiver.begin():
  // that starts IRremote's recurring 50 us receive-sampling timer interrupt.
  IrSender.begin(TransmitterPin);
  ready_ = true;
  return true;
}

bool IRTransceiverService::isReady() const {
  return ready_;
}

bool IRTransceiverService::sendCommand(uint8_t commandIndex) {
  const RemoteCommand* command = RemoteCommandCatalog::get(commandIndex);
  if (command == nullptr) {
    return false;
  }

  return sendNEC(command->address, command->command, 0);
}

bool IRTransceiverService::sendNEC(
    uint16_t address,
    uint16_t command,
    uint8_t repeats) {
  if (!ready_) {
    return false;
  }

  IrSender.sendNEC(address, command, repeats);
  return true;
}
