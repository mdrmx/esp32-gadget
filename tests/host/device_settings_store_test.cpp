#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/DeviceSettingsStore.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

typedef DeviceSettingsStore<class MemoryStorage> Store;

class MemoryStorage {
 public:
  MemoryStorage() : length(0), failRead(false), failWrite(false) {
    memset(bytes, 0, sizeof(bytes));
  }

  bool read(uint8_t* destination, size_t capacity, size_t& outputLength) {
    outputLength = length;
    if (failRead || destination == nullptr || length > capacity) return false;
    if (length > 0) memcpy(destination, bytes, length);
    return true;
  }

  bool write(const uint8_t* source, size_t inputLength) {
    if (failWrite || source == nullptr || inputLength > sizeof(bytes)) {
      return false;
    }
    memset(bytes, 0, sizeof(bytes));
    memcpy(bytes, source, inputLength);
    length = inputLength;
    return true;
  }

  uint8_t bytes[Store::MaxEncodedSize];
  size_t length;
  bool failRead;
  bool failWrite;
};

static void defaultsAreAvailableOnFirstBoot() {
  MemoryStorage storage;
  Store store(storage);
  CHECK(store.begin() == Store::Status::NotFound);
  CHECK(store.isInitialized());
  CHECK(store.isWritable());
  CHECK(store.settings().brightnessMode ==
        DeviceSettings::BrightnessMode::Automatic);
  CHECK(store.settings().manualBrightnessPercent == 100);
  CHECK(store.settings().minimumAutomaticBrightnessPercent == 5);
  CHECK(store.settings().maximumAutomaticBrightnessPercent == 95);
  CHECK(store.settings().displayInactivityTimeoutMs == 60000UL);
  CHECK(store.settings().textScale == DeviceSettings::TextScale::Standard);
  CHECK(storage.length == 0);
}

static void settingsPersistAcrossReload() {
  MemoryStorage storage;
  Store store(storage);
  CHECK(store.begin() == Store::Status::NotFound);

  DeviceSettings changed = store.settings();
  changed.brightnessMode = DeviceSettings::BrightnessMode::Manual;
  changed.manualBrightnessPercent = 63;
  changed.minimumAutomaticBrightnessPercent = 8;
  changed.maximumAutomaticBrightnessPercent = 88;
  changed.displayInactivityTimeoutMs = 300000UL;
  changed.textScale = DeviceSettings::TextScale::Large;
  CHECK(store.save(changed) == Store::Status::Success);
  CHECK(storage.length == Store::MaxEncodedSize);

  Store reloaded(storage);
  CHECK(reloaded.begin() == Store::Status::Success);
  CHECK(reloaded.settings().brightnessMode ==
        DeviceSettings::BrightnessMode::Manual);
  CHECK(reloaded.settings().manualBrightnessPercent == 63);
  CHECK(reloaded.settings().minimumAutomaticBrightnessPercent == 8);
  CHECK(reloaded.settings().maximumAutomaticBrightnessPercent == 88);
  CHECK(reloaded.settings().displayInactivityTimeoutMs == 300000UL);
  CHECK(reloaded.settings().textScale == DeviceSettings::TextScale::Large);
}

static void invalidSettingsAreRejectedWithoutWriting() {
  MemoryStorage storage;
  Store store(storage);
  CHECK(store.begin() == Store::Status::NotFound);
  DeviceSettings invalid = store.settings();
  invalid.manualBrightnessPercent = 0;
  CHECK(store.save(invalid) == Store::Status::InvalidArgument);
  CHECK(storage.length == 0);

  invalid = store.settings();
  invalid.minimumAutomaticBrightnessPercent = 96;
  invalid.maximumAutomaticBrightnessPercent = 95;
  CHECK(store.save(invalid) == Store::Status::InvalidArgument);
  invalid = store.settings();
  invalid.displayInactivityTimeoutMs = 3600001UL;
  CHECK(store.save(invalid) == Store::Status::InvalidArgument);
  invalid = store.settings();
  invalid.textScale = static_cast<DeviceSettings::TextScale>(3);
  CHECK(store.save(invalid) == Store::Status::InvalidArgument);
}

static void corruptAndUnsupportedRecordsRemainUntouchedUntilReset() {
  MemoryStorage storage;
  Store store(storage);
  CHECK(store.begin() == Store::Status::NotFound);
  DeviceSettings changed = store.settings();
  changed.manualBrightnessPercent = 45;
  CHECK(store.save(changed) == Store::Status::Success);

  storage.bytes[storage.length - 1] ^= 0x40;
  uint8_t original[Store::MaxEncodedSize] = {};
  memcpy(original, storage.bytes, sizeof(original));
  const size_t originalLength = storage.length;
  Store corrupted(storage);
  CHECK(corrupted.begin() == Store::Status::CorruptData);
  CHECK(!corrupted.isWritable());
  CHECK(corrupted.settings().manualBrightnessPercent == 100);
  CHECK(corrupted.save(changed) == Store::Status::NotReady);
  CHECK(storage.length == originalLength);
  CHECK(memcmp(original, storage.bytes, sizeof(original)) == 0);

  CHECK(corrupted.resetToDefaults() == Store::Status::Success);
  CHECK(corrupted.isWritable());
  CHECK(storage.length == Store::MaxEncodedSize);
  Store restored(storage);
  CHECK(restored.begin() == Store::Status::Success);
  CHECK(restored.settings().manualBrightnessPercent == 100);

  // A well-formed but unknown version is also preserved until an explicit reset.
  storage.bytes[4] = 2;
  storage.bytes[5] = 0;
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < Store::MaxEncodedSize - Store::EncodedChecksumSize; ++i) {
    crc ^= storage.bytes[i];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      crc = (crc & 1UL) ? (crc >> 1) ^ 0xEDB88320UL : crc >> 1;
    }
  }
  crc ^= 0xFFFFFFFFUL;
  storage.bytes[Store::MaxEncodedSize - 4] = static_cast<uint8_t>(crc);
  storage.bytes[Store::MaxEncodedSize - 3] = static_cast<uint8_t>(crc >> 8);
  storage.bytes[Store::MaxEncodedSize - 2] = static_cast<uint8_t>(crc >> 16);
  storage.bytes[Store::MaxEncodedSize - 1] = static_cast<uint8_t>(crc >> 24);
  Store unsupported(storage);
  CHECK(unsupported.begin() == Store::Status::UnsupportedVersion);
  CHECK(!unsupported.isWritable());
  CHECK(unsupported.resetToDefaults() == Store::Status::Success);
}

static void storageFailuresDoNotPublishChangedValues() {
  MemoryStorage storage;
  Store store(storage);
  CHECK(store.begin() == Store::Status::NotFound);
  DeviceSettings changed = store.settings();
  changed.manualBrightnessPercent = 55;
  storage.failWrite = true;
  CHECK(store.save(changed) == Store::Status::StorageError);
  CHECK(store.settings().manualBrightnessPercent == 100);
  CHECK(storage.length == 0);
  storage.failWrite = false;
  CHECK(store.save(changed) == Store::Status::Success);
  CHECK(store.settings().manualBrightnessPercent == 55);

  MemoryStorage readFailure;
  readFailure.failRead = true;
  Store failed(readFailure);
  CHECK(failed.begin() == Store::Status::StorageError);
  CHECK(!failed.isWritable());
  CHECK(failed.resetToDefaults() == Store::Status::Success);
}

int main() {
  defaultsAreAvailableOnFirstBoot();
  settingsPersistAcrossReload();
  invalidSettingsAreRejectedWithoutWriting();
  corruptAndUnsupportedRecordsRemainUntouchedUntilReset();
  storageFailuresDoNotPublishChangedValues();
  printf("DeviceSettingsStore tests passed.\n");
  return EXIT_SUCCESS;
}
