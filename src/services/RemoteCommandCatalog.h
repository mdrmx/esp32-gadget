#ifndef ESP32_GADGET_REMOTE_COMMAND_CATALOG_H
#define ESP32_GADGET_REMOTE_COMMAND_CATALOG_H

#include <stdint.h>

// Platform-neutral representation of one named command captured from the
// user's original NEC remote. No Arduino or IRremote types are required.
struct RemoteCommand {
  const char* id;
  const char* label;
  uint16_t address;
  uint16_t command;
};

class RemoteCommandCatalog {
 public:
  enum : uint8_t {
    Count = 15
  };

  // Stable index order is used by the Remote Control app, host tests and
  // platform-owned IRTransceiverService.
  static const RemoteCommand* get(uint8_t index) {
    static const RemoteCommand commands[Count] = {
      {"power", "ON/OFF", 0x04, 0x08},
      {"netflix", "NETFLIX", 0x04, 0x56},
      {"amazon", "AMAZON", 0x04, 0x5C},
      {"home", "HOME", 0x04, 0x7C},
      {"back", "BACK", 0x04, 0x28},
      {"exit", "EXIT", 0x04, 0x5B},
      {"info", "INFO", 0x04, 0xAA},
      {"up", "UP", 0x04, 0x40},
      {"down", "DOWN", 0x04, 0x41},
      {"left", "LEFT", 0x04, 0x07},
      {"right", "RIGHT", 0x04, 0x06},
      {"ok", "OK", 0x04, 0x44},
      {"mute", "MUTE", 0x04, 0x09},
      {"volume-up", "VOL UP", 0x04, 0x02},
      {"volume-down", "VOL DOWN", 0x04, 0x03}
    };

    return index < Count ? &commands[index] : nullptr;
  }
};

#endif  // ESP32_GADGET_REMOTE_COMMAND_CATALOG_H
