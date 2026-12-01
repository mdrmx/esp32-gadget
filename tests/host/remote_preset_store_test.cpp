#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/RemotePresetStore.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

typedef RemotePresetStore<class MemoryStorage> TestStore;

class MemoryStorage {
 public:
  MemoryStorage() : length(0), failRead(false), failWrite(false) {
    memset(bytes, 0, sizeof(bytes));
  }

  bool read(uint8_t* destination, size_t capacity, size_t& outputLength) {
    outputLength = length;
    if (failRead || destination == nullptr || length > capacity) {
      return false;
    }
    if (length > 0) {
      memcpy(destination, bytes, length);
    }
    return true;
  }

  bool write(const uint8_t* source, size_t inputLength) {
    if (failWrite || source == nullptr ||
        inputLength > sizeof(bytes)) {
      return false;
    }
    memset(bytes, 0, sizeof(bytes));
    memcpy(bytes, source, inputLength);
    length = inputLength;
    return true;
  }

  uint8_t bytes[RemotePresetStore<MemoryStorage>::MaxEncodedSize];
  size_t length;
  bool failRead;
  bool failWrite;
};

static TestStore::Preset makePreset(const char* name) {
  TestStore::Preset preset = {};
  CHECK(TestStore::makeFactoryPreset(name, preset));
  return preset;
}

static void factoryPresetMatchesTheExistingCatalogue() {
  MemoryStorage storage;
  TestStore store(storage);
  CHECK(store.begin() == TestStore::Status::NotFound);
  CHECK(store.isLoaded());
  CHECK(store.count() == 0);
  CHECK(store.activeIndex() == TestStore::NoActivePreset);

  TestStore::Preset preset = makePreset("Living Room");
  CHECK(strcmp(preset.name, "Living Room") == 0);
  for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
    const RemoteCommand* original = RemoteCommandCatalog::get(i);
    CHECK(original != nullptr);
    CHECK(preset.commands[i].protocol == TestStore::Protocol::NEC);
    CHECK(preset.commands[i].address == original->address);
    CHECK(preset.commands[i].value == original->command);
    CHECK(preset.commands[i].label[0] == '\0');
  }

  CHECK(store.saveAsNew(preset, true) == TestStore::Status::Success);
  CHECK(store.count() == 1);
  CHECK(store.activeIndex() == 0);

  TestStore reloaded(storage);
  CHECK(reloaded.begin() == TestStore::Status::Success);
  TestStore::Preset active = {};
  CHECK(reloaded.getActive(active));
  CHECK(strcmp(active.name, "Living Room") == 0);
  CHECK(active.commands[0].address == 0x04);
  CHECK(active.commands[0].value == 0x08);
}

static void saveUpdatesByNameAndSaveAsNewDoesNotOverwrite() {
  MemoryStorage storage;
  TestStore store(storage);
  CHECK(store.begin() == TestStore::Status::NotFound);
  TestStore::Preset preset = makePreset("Office");
  CHECK(store.saveAsNew(preset, true) == TestStore::Status::Success);

  preset.commands[0].address = 0x1234;
  preset.commands[0].value = 0x4321;
  strcpy(preset.commands[0].label, "POWER");
  CHECK(store.save(preset) == TestStore::Status::Success);
  CHECK(store.count() == 1);

  TestStore::Preset updated = {};
  CHECK(store.getActive(updated));
  CHECK(updated.commands[0].address == 0x1234);
  CHECK(updated.commands[0].value == 0x4321);
  CHECK(strcmp(updated.commands[0].label, "POWER") == 0);

  CHECK(store.saveAsNew(preset) == TestStore::Status::PresetExists);
  CHECK(store.count() == 1);
}

static void activeSelectionAndRemovalKeepIndicesConsistent() {
  MemoryStorage storage;
  TestStore store(storage);
  CHECK(store.begin() == TestStore::Status::NotFound);

  CHECK(store.saveAsNew(makePreset("TV One"), true) ==
        TestStore::Status::Success);
  CHECK(store.saveAsNew(makePreset("TV Two")) ==
        TestStore::Status::Success);
  CHECK(store.saveAsNew(makePreset("TV Three")) ==
        TestStore::Status::Success);
  CHECK(store.setActive("TV Three") == TestStore::Status::Success);
  CHECK(store.activeIndex() == 2);

  CHECK(store.remove("TV One") == TestStore::Status::Success);
  CHECK(store.activeIndex() == 1);
  TestStore::Preset active = {};
  CHECK(store.getActive(active));
  CHECK(strcmp(active.name, "TV Three") == 0);

  CHECK(store.remove("TV Three") == TestStore::Status::Success);
  CHECK(store.activeIndex() == 0);
  CHECK(store.getActive(active));
  CHECK(strcmp(active.name, "TV Two") == 0);
}

static void capacityAndValidationAreBounded() {
  MemoryStorage storage;
  TestStore store(storage);
  CHECK(store.begin() == TestStore::Status::NotFound);

  CHECK(store.saveAsNew(makePreset("One"), true) == TestStore::Status::Success);
  CHECK(store.saveAsNew(makePreset("Two")) == TestStore::Status::Success);
  CHECK(store.saveAsNew(makePreset("Three")) == TestStore::Status::Success);
  CHECK(store.saveAsNew(makePreset("Four")) == TestStore::Status::Success);
  CHECK(store.count() == TestStore::MaxPresets);
  CHECK(store.saveAsNew(makePreset("Five")) == TestStore::Status::Full);

  TestStore::Preset invalid = makePreset("Invalid");
  invalid.commands[0].protocol = static_cast<TestStore::Protocol>(2);
  CHECK(store.saveAsNew(invalid) == TestStore::Status::InvalidArgument);

  invalid = {};
  CHECK(!TestStore::makeFactoryPreset("", invalid));
  CHECK(!TestStore::makeFactoryPreset(
      "Name longer than 16", invalid));
}

static void failedWritesDoNotChangeTheInMemoryPresetSet() {
  MemoryStorage storage;
  TestStore store(storage);
  CHECK(store.begin() == TestStore::Status::NotFound);
  CHECK(store.saveAsNew(makePreset("Study"), true) ==
        TestStore::Status::Success);

  TestStore::Preset changed = {};
  CHECK(store.getActive(changed));
  changed.commands[1].value = 0x7777;
  storage.failWrite = true;
  CHECK(store.save(changed) == TestStore::Status::StorageError);

  TestStore::Preset stillCurrent = {};
  CHECK(store.getActive(stillCurrent));
  CHECK(stillCurrent.commands[1].value == 0x56);
  CHECK(store.count() == 1);
}

static void corruptRecordsAreRejectedWithoutResettingStorage() {
  MemoryStorage storage;
  TestStore store(storage);
  CHECK(store.begin() == TestStore::Status::NotFound);
  CHECK(store.saveAsNew(makePreset("Den"), true) ==
        TestStore::Status::Success);

  storage.bytes[storage.length - 1] ^= 0x80;
  const size_t corruptedLength = storage.length;
  TestStore reloaded(storage);
  CHECK(reloaded.begin() == TestStore::Status::CorruptData);
  CHECK(!reloaded.isLoaded());
  CHECK(storage.length == corruptedLength);
}

int main() {
  factoryPresetMatchesTheExistingCatalogue();
  saveUpdatesByNameAndSaveAsNewDoesNotOverwrite();
  activeSelectionAndRemovalKeepIndicesConsistent();
  capacityAndValidationAreBounded();
  failedWritesDoNotChangeTheInMemoryPresetSet();
  corruptRecordsAreRejectedWithoutResettingStorage();
  printf("RemotePresetStore tests passed.\n");
  return EXIT_SUCCESS;
}
