#ifndef ESP32_GADGET_PREFERENCES_REMOTE_PRESET_STORAGE_H
#define ESP32_GADGET_PREFERENCES_REMOTE_PRESET_STORAGE_H

#include <Preferences.h>
#include <stddef.h>
#include <stdint.h>

// Preferences/NVS adapter for RemotePresetStore. A complete versioned preset
// set is replaced as one bounded blob in a namespace separate from Wi-Fi.
class PreferencesRemotePresetStorage {
 public:
  bool read(uint8_t* destination, size_t capacity, size_t& outputLength) {
    outputLength = 0;
    // A read-only open fails when the namespace has not yet been created.
    // Open read/write so first boot can observe a missing key as an empty store;
    // no bytes are written until RemotePresetStore commits its factory record.
    if (destination == nullptr || !preferences_.begin(kNamespace(), false)) {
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
  static const char* kNamespace() {
    return "remote_presets";
  }

  static const char* kKey() {
    return "presets";
  }

  Preferences preferences_;
};

#endif  // ESP32_GADGET_PREFERENCES_REMOTE_PRESET_STORAGE_H
