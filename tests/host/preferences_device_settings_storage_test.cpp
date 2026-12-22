#include <Preferences.h>

#include "../../src/services/DeviceSettingsStore.h"
#include "../../src/services/PreferencesDeviceSettingsStorage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t Preferences::storedBytes[1024] = {};
size_t Preferences::storedLength = 0;
bool Preferences::failBegin = false;
bool Preferences::namespaceExists = false;
bool Preferences::failRead = false;
bool Preferences::failWrite = false;
bool Preferences::lastBeginReadOnly = false;
unsigned int Preferences::beginCalls = 0;
unsigned int Preferences::endCalls = 0;
char Preferences::lastNamespace[16] = {};
char Preferences::lastKey[16] = {};

bool Preferences::begin(const char* name, bool readOnly) {
  if (failBegin || name == nullptr || strlen(name) >= sizeof(lastNamespace)) {
    return false;
  }
  if (readOnly && !namespaceExists) return false;
  if (!readOnly) namespaceExists = true;
  active_ = true;
  readOnly_ = readOnly;
  lastBeginReadOnly = readOnly;
  memset(lastNamespace, 0, sizeof(lastNamespace));
  memcpy(lastNamespace, name, strlen(name));
  ++beginCalls;
  return true;
}

size_t Preferences::getBytesLength(const char* key) {
  if (!active_ || key == nullptr || strlen(key) >= sizeof(lastKey)) return 0;
  memset(lastKey, 0, sizeof(lastKey));
  memcpy(lastKey, key, strlen(key));
  return storedLength;
}

size_t Preferences::getBytes(const char* key, void* destination, size_t length) {
  if (!active_ || failRead || key == nullptr ||
      strlen(key) >= sizeof(lastKey) || destination == nullptr ||
      length > storedLength) return 0;
  memset(lastKey, 0, sizeof(lastKey));
  memcpy(lastKey, key, strlen(key));
  memcpy(destination, storedBytes, length);
  return length;
}

size_t Preferences::putBytes(
    const char* key, const void* source, size_t length) {
  if (!active_ || readOnly_ || failWrite || key == nullptr ||
      strlen(key) >= sizeof(lastKey) || source == nullptr ||
      length > sizeof(storedBytes)) return 0;
  memset(lastKey, 0, sizeof(lastKey));
  memcpy(lastKey, key, strlen(key));
  memcpy(storedBytes, source, length);
  storedLength = length;
  return length;
}

void Preferences::end() {
  if (active_) {
    active_ = false;
    ++endCalls;
  }
}

void Preferences::reset() {
  memset(storedBytes, 0, sizeof(storedBytes));
  storedLength = 0;
  failBegin = false;
  namespaceExists = false;
  failRead = false;
  failWrite = false;
  lastBeginReadOnly = false;
  beginCalls = 0;
  endCalls = 0;
  memset(lastNamespace, 0, sizeof(lastNamespace));
  memset(lastKey, 0, sizeof(lastKey));
}

namespace {
int failures = 0;
#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    ++failures; \
  } \
} while (0)

void adapterUsesItsOwnNamespaceAndPersistsTheCompleteRecord() {
  Preferences::reset();
  PreferencesDeviceSettingsStorage backend;
  typedef DeviceSettingsStore<PreferencesDeviceSettingsStorage> Store;
  Store store(backend);
  CHECK(store.begin() == Store::Status::NotFound);
  CHECK(Preferences::namespaceExists);
  CHECK(!Preferences::lastBeginReadOnly);
  CHECK(strcmp(Preferences::lastNamespace, "device_settings") == 0);
  CHECK(strcmp(Preferences::lastKey, "settings") == 0);

  DeviceSettings changed = store.settings();
  changed.manualBrightnessPercent = 72;
  changed.textScale = DeviceSettings::TextScale::Small;
  CHECK(store.save(changed) == Store::Status::Success);
  CHECK(Preferences::storedLength == Store::MaxEncodedSize);
  CHECK(Preferences::endCalls == 2);

  Store reloaded(backend);
  CHECK(reloaded.begin() == Store::Status::Success);
  CHECK(reloaded.settings().manualBrightnessPercent == 72);
  CHECK(reloaded.settings().textScale == DeviceSettings::TextScale::Small);
  CHECK(strcmp(Preferences::lastNamespace, "device_settings") == 0);
}

void adapterReportsReadAndWriteFailures() {
  Preferences::reset();
  PreferencesDeviceSettingsStorage backend;
  uint8_t buffer[32] = {};
  size_t length = 0;

  Preferences::failBegin = true;
  CHECK(!backend.read(buffer, sizeof(buffer), length));
  CHECK(!backend.write(buffer, sizeof(buffer)));
  CHECK(Preferences::endCalls == 0);

  Preferences::failBegin = false;
  Preferences::failWrite = true;
  CHECK(!backend.write(buffer, sizeof(buffer)));
  CHECK(Preferences::endCalls == 1);

  Preferences::failWrite = false;
  CHECK(backend.write(buffer, sizeof(buffer)));
  Preferences::failRead = true;
  CHECK(!backend.read(buffer, sizeof(buffer), length));
  CHECK(Preferences::endCalls == 3);
}
}

int main() {
  adapterUsesItsOwnNamespaceAndPersistsTheCompleteRecord();
  adapterReportsReadAndWriteFailures();
  if (failures != 0) {
    fprintf(stderr, "PreferencesDeviceSettingsStorage tests failed: %d\n",
            failures);
    return EXIT_FAILURE;
  }
  printf("PreferencesDeviceSettingsStorage tests passed.\n");
  return EXIT_SUCCESS;
}
