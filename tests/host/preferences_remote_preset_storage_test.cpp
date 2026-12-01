#include <Preferences.h>

#include "../../src/services/PreferencesRemotePresetStorage.h"
#include "../../src/services/RemotePresetStore.h"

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
  if (readOnly && !namespaceExists) {
    return false;
  }
  if (!readOnly) {
    namespaceExists = true;
  }
  active_ = true;
  readOnly_ = readOnly;
  lastBeginReadOnly = readOnly;
  memset(lastNamespace, 0, sizeof(lastNamespace));
  memcpy(lastNamespace, name, strlen(name));
  ++beginCalls;
  return true;
}

size_t Preferences::getBytesLength(const char* key) {
  if (!active_ || key == nullptr || strlen(key) >= sizeof(lastKey)) {
    return 0;
  }
  memset(lastKey, 0, sizeof(lastKey));
  memcpy(lastKey, key, strlen(key));
  return storedLength;
}

size_t Preferences::getBytes(
    const char* key,
    void* destination,
    size_t length) {
  if (!active_ || failRead || key == nullptr ||
      strlen(key) >= sizeof(lastKey) || destination == nullptr ||
      length > storedLength) {
    return 0;
  }
  memset(lastKey, 0, sizeof(lastKey));
  memcpy(lastKey, key, strlen(key));
  memcpy(destination, storedBytes, length);
  return length;
}

size_t Preferences::putBytes(
    const char* key,
    const void* source,
    size_t length) {
  if (!active_ || readOnly_ || failWrite || key == nullptr ||
      strlen(key) >= sizeof(lastKey) || source == nullptr ||
      length > sizeof(storedBytes)) {
    return 0;
  }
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

void adapterUsesAnIsolatedPreferencesNamespace() {
  Preferences::reset();
  PreferencesRemotePresetStorage backend;
  typedef RemotePresetStore<PreferencesRemotePresetStorage> Store;
  Store store(backend);
  // The namespace is absent on first boot, so storage must create/open it
  // writable before an empty key can be reported as NotFound.
  CHECK(store.begin() == Store::Status::NotFound);
  CHECK(!Preferences::lastBeginReadOnly);
  CHECK(Preferences::namespaceExists);
  CHECK(strcmp(Preferences::lastNamespace, "remote_presets") == 0);
  CHECK(strcmp(Preferences::lastKey, "presets") == 0);

  Store::Preset preset = {};
  CHECK(Store::makeFactoryPreset("Living Room", preset));
  CHECK(store.saveAsNew(preset, true) == Store::Status::Success);
  CHECK(Preferences::storedLength == Store::MaxEncodedSize);
  CHECK(!Preferences::lastBeginReadOnly);
  CHECK(Preferences::endCalls == 2);

  Store reloaded(backend);
  CHECK(reloaded.begin() == Store::Status::Success);
  Store::Preset active = {};
  CHECK(reloaded.getActive(active));
  CHECK(strcmp(active.name, "Living Room") == 0);
  CHECK(!Preferences::lastBeginReadOnly);
  CHECK(strcmp(Preferences::lastNamespace, "remote_presets") == 0);
}

void adapterFailuresAreReported() {
  Preferences::reset();
  PreferencesRemotePresetStorage backend;
  uint8_t bytes[8] = {};
  size_t length = 0;

  Preferences::failBegin = true;
  CHECK(!backend.read(bytes, sizeof(bytes), length));
  CHECK(!backend.write(bytes, sizeof(bytes)));
  CHECK(Preferences::endCalls == 0);

  Preferences::failBegin = false;
  Preferences::failWrite = true;
  CHECK(!backend.write(bytes, sizeof(bytes)));
  CHECK(Preferences::endCalls == 1);
  Preferences::failWrite = false;

  CHECK(backend.write(bytes, sizeof(bytes)));
  Preferences::failRead = true;
  CHECK(!backend.read(bytes, sizeof(bytes), length));
  CHECK(Preferences::endCalls == 3);
}
}

int main() {
  adapterUsesAnIsolatedPreferencesNamespace();
  adapterFailuresAreReported();
  if (failures != 0) {
    fprintf(stderr, "%d PreferencesRemotePresetStorage test(s) failed.\n",
            failures);
    return EXIT_FAILURE;
  }
  printf("PreferencesRemotePresetStorage tests passed.\n");
  return EXIT_SUCCESS;
}
