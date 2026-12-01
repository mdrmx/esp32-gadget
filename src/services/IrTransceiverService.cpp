#include <Arduino.h>

#include "IrTransceiverService.h"

// This translation unit is the sole owner of IRremote's implementation and
// global IrReceiver / IrSender instances. Keep IRremote isolated from PNGdec,
// whose inflate.h currently declares a global enum value named MATCH.
#include <IRremote.hpp>

IRTransceiverService::IRTransceiverService()
    : ready_(false),
      receivedFramePending_(false),
      receivedFrame_() {}

bool IRTransceiverService::begin() {
  if (ready_) {
    return true;
  }

  IrReceiver.begin(ReceiverPin, DISABLE_LED_FEEDBACK);
  IrSender.begin(TransmitterPin, DISABLE_LED_FEEDBACK);
  ready_ = true;
  return true;
}

bool IRTransceiverService::isReady() const {
  return ready_;
}

void IRTransceiverService::update() {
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

bool IRTransceiverService::takeReceivedFrame(ReceivedFrame& output) {
  if (!receivedFramePending_) {
    return false;
  }

  output = receivedFrame_;
  receivedFramePending_ = false;
  return true;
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

  // Stop sampling while the local IR LED transmits so its own output cannot
  // be mistaken for an incoming remote frame. Restart reception afterwards.
  IrReceiver.stop();
  IrSender.sendNEC(address, command, repeats);
  IrReceiver.start();
  IrReceiver.resume();
  return true;
}
