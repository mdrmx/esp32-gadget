#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/RemotePresetRuntime.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

typedef RemotePresetStore<class MemoryStorage> TestStore;
typedef RemotePresetRuntime<TestStore> TestRuntime;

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

static void firstBootPersistsFactoryPresetAndMapsAllCommands() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);

  CHECK(runtime.begin() == TestStore::Status::Success);
  CHECK(runtime.isReady());
  CHECK(strcmp(runtime.activeName(), "Default") == 0);
  CHECK(store.count() == 1);
  CHECK(store.activeIndex() == 0);
  CHECK(storage.length == TestStore::MaxEncodedSize);

  for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
    const RemoteCommand* catalogue = RemoteCommandCatalog::get(i);
    RemoteCommand active = {};
    CHECK(catalogue != nullptr);
    CHECK(runtime.getCommand(i, active));
    CHECK(strcmp(active.id, catalogue->id) == 0);
    CHECK(strcmp(active.label, catalogue->label) == 0);
    CHECK(active.address == catalogue->address);
    CHECK(active.command == catalogue->command);
    CHECK(strcmp(runtime.labelAt(i), catalogue->label) == 0);
  }

  RemoteCommand invalid = {};
  CHECK(!runtime.getCommand(RemoteCommandCatalog::Count, invalid));
  CHECK(runtime.labelAt(RemoteCommandCatalog::Count) == nullptr);
}

static void persistedActivePresetOverridesCommandAndLabel() {
  MemoryStorage storage;
  TestStore writer(storage);
  CHECK(writer.begin() == TestStore::Status::NotFound);

  TestStore::Preset preset = makePreset("Projector");
  preset.commands[0].address = 0x1234;
  preset.commands[0].value = 0x4321;
  strcpy(preset.commands[0].label, "BEAM");
  CHECK(writer.saveAsNew(preset, true) == TestStore::Status::Success);

  TestStore reloadedStore(storage);
  TestRuntime runtime(reloadedStore);
  CHECK(runtime.begin() == TestStore::Status::Success);
  CHECK(strcmp(runtime.activeName(), "Projector") == 0);

  RemoteCommand power = {};
  CHECK(runtime.getCommand(0, power));
  CHECK(strcmp(power.id, "power") == 0);
  CHECK(strcmp(power.label, "BEAM") == 0);
  CHECK(power.address == 0x1234);
  CHECK(power.command == 0x4321);

  RemoteCommand netflix = {};
  CHECK(runtime.getCommand(1, netflix));
  CHECK(strcmp(netflix.label, "NETFLIX") == 0);
  CHECK(netflix.address == 0x04);
  CHECK(netflix.command == 0x56);
}

static void activeSnapshotCanBeRefreshedAfterStoreChanges() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  CHECK(runtime.begin() == TestStore::Status::Success);

  CHECK(store.saveAsNew(makePreset("Bedroom"), true) ==
        TestStore::Status::Success);
  CHECK(runtime.refreshActivePreset());
  CHECK(strcmp(runtime.activeName(), "Bedroom") == 0);

  RemoteCommand power = {};
  CHECK(runtime.getCommand(0, power));
  CHECK(power.address == 0x04);
  CHECK(power.command == 0x08);
}

static void corruptStorageFailsClosedWithoutOverwriting() {
  MemoryStorage storage;
  TestStore writer(storage);
  TestRuntime initialRuntime(writer);
  CHECK(initialRuntime.begin() == TestStore::Status::Success);
  storage.bytes[storage.length - 1] ^= 0x40;
  const size_t corruptedLength = storage.length;
  const uint8_t corruptedByte = storage.bytes[storage.length - 1];

  TestStore reloadedStore(storage);
  TestRuntime runtime(reloadedStore);
  CHECK(runtime.begin() == TestStore::Status::CorruptData);
  CHECK(!runtime.isReady());
  CHECK(runtime.activeName() == nullptr);
  CHECK(storage.length == corruptedLength);
  CHECK(storage.bytes[storage.length - 1] == corruptedByte);

  RemoteCommand command = {};
  CHECK(!runtime.getCommand(0, command));
  CHECK(runtime.labelAt(0) == nullptr);
}

static void firstBootWriteFailureLeavesRuntimeUnavailable() {
  MemoryStorage storage;
  storage.failWrite = true;
  TestStore store(storage);
  TestRuntime runtime(store);

  CHECK(runtime.begin() == TestStore::Status::StorageError);
  CHECK(!runtime.isReady());
  CHECK(storage.length == 0);
}

static void storageReadFailureLeavesRuntimeUnavailable() {
  MemoryStorage storage;
  storage.failRead = true;
  TestStore store(storage);
  TestRuntime runtime(store);

  CHECK(runtime.begin() == TestStore::Status::StorageError);
  CHECK(!runtime.isReady());
}

int main() {
  firstBootPersistsFactoryPresetAndMapsAllCommands();
  persistedActivePresetOverridesCommandAndLabel();
  activeSnapshotCanBeRefreshedAfterStoreChanges();
  corruptStorageFailsClosedWithoutOverwriting();
  firstBootWriteFailureLeavesRuntimeUnavailable();
  storageReadFailureLeavesRuntimeUnavailable();
  printf("RemotePresetRuntime tests passed.\n");
  return EXIT_SUCCESS;
}
