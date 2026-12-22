#pragma once

#include <Preferences.h>
#include <stddef.h>
#include <stdint.h>

// Preferences/NVS adapter for DeviceSettingsStore. The key is isolated from
// Wi-Fi credentials and Remote presets and stores one complete bounded record.
class PreferencesDeviceSettingsStorage {
 public:
  bool read(uint8_t* destination, size_t capacity, size_t& outputLength) {
    outputLength = 0;
    // Open read/write so a missing namespace/key is reported as an empty
    // first-boot record. No bytes are written until the store saves settings.
    if (destination == nullptr ||
        !preferences_.begin(kNamespace(), false)) {
      return false;
    }

    const size_t storedLength = preferences_.getBytesLength(kKey());
    outputLength = storedLength;
    if (storedLength == 0) {
      preferences_.end();
      return true;
    }
    if (storedLength > capacity) {
      preferences_.end();
      return false;
    }

    const size_t bytesRead =
        preferences_.getBytes(kKey(), destination, storedLength);
    preferences_.end();
    return bytesRead == storedLength;
  }

  bool write(const uint8_t* source, size_t length) {
    if (source == nullptr || length == 0 ||
        !preferences_.begin(kNamespace(), false)) {
      return false;
    }

    const size_t bytesWritten =
        preferences_.putBytes(kKey(), source, length);
    preferences_.end();
    return bytesWritten == length;
  }

 private:
  static const char* kNamespace() { return "device_settings"; }
  static const char* kKey() { return "settings"; }

  Preferences preferences_;
};
