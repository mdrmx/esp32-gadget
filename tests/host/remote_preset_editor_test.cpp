#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/services/RemotePresetEditor.h"
#include "../../src/services/RemotePresetRuntime.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

class FakeLearningService {
 public:
  enum class State : uint8_t {
    Unconfigured = 0,
    Idle,
    Listening,
    Captured,
    TimedOut,
    NoValidFrame,
    Error
  };

  explicit FakeLearningService(bool configured = true)
      : configured_(configured),
        state_(configured ? State::Idle : State::Unconfigured),
        startCalls_(0),
        cancelCalls_(0),
        address_(0),
        command_(0) {}

  bool isConfigured() const { return configured_; }

  bool startCapture() {
    ++startCalls_;
    if (!configured_) {
      state_ = State::Unconfigured;
      return false;
    }
    state_ = State::Listening;
    return true;
  }

  void update() {}

  void cancel() {
    ++cancelCalls_;
    state_ = configured_ ? State::Idle : State::Unconfigured;
  }

  State state() const { return state_; }
  uint16_t capturedAddress() const { return address_; }
  uint16_t capturedValue() const { return command_; }
  int startCalls() const { return startCalls_; }
  int cancelCalls() const { return cancelCalls_; }

  void capture(uint16_t address, uint16_t command) {
    address_ = address;
    command_ = command;
    state_ = State::Captured;
  }

  void timeOut() { state_ = State::TimedOut; }
  void reject() { state_ = State::NoValidFrame; }
  void fail() { state_ = State::Error; }

 private:
  bool configured_;
  State state_;
  int startCalls_;
  int cancelCalls_;
  uint16_t address_;
  uint16_t command_;
};

typedef RemotePresetStore<class MemoryStorage> TestStore;
typedef RemotePresetRuntime<TestStore> TestRuntime;
typedef RemotePresetEditor<
    TestStore, TestRuntime, FakeLearningService> TestEditor;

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

  uint8_t bytes[RemotePresetStore<MemoryStorage>::MaxEncodedSize];
  size_t length;
  bool failRead;
  bool failWrite;
};

static void tap(TestEditor& editor, int x, int y) {
  CHECK(editor.handleTap(x, y, 320, 240));
}

static void tapTextKey(TestEditor& editor, uint8_t row, uint8_t column) {
  tap(
      editor,
      TestEditor::TextKeyboardX +
          column * (TestEditor::TextKeyWidth + TestEditor::TextKeyGapX) +
          TestEditor::TextKeyWidth / 2,
      TestEditor::TextKeyboardY +
          row * (TestEditor::TextKeyHeight + TestEditor::TextKeyGapY) +
          TestEditor::TextKeyHeight / 2);
}

static void tapHexKey(TestEditor& editor, uint8_t row, uint8_t column) {
  tap(
      editor,
      TestEditor::HexKeyboardX +
          column * (TestEditor::HexKeyWidth + TestEditor::HexKeyGapX) +
          TestEditor::HexKeyWidth / 2,
      TestEditor::HexKeyboardY +
          row * (TestEditor::HexKeyHeight + TestEditor::HexKeyGapY) +
          TestEditor::HexKeyHeight / 2);
}

static void addText(TestEditor& editor, const char* value) {
  bool shifted = false;
  for (const char* cursor = value; *cursor != '\0'; ++cursor) {
    const char key = *cursor;
    const bool uppercase = key >= 'A' && key <= 'Z';
    if (uppercase != shifted) {
      tap(editor, 32, TestEditor::TextFunctionTop + 10);
      shifted = uppercase;
    }
    const char lookup = uppercase
        ? static_cast<char>(key + ('a' - 'A'))
        : key;
    const char* rows[] = {
      "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm.,-"
    };
    bool found = false;
    for (uint8_t row = 0; row < 4 && !found; ++row) {
      for (uint8_t column = 0; column < 10; ++column) {
        if (rows[row][column] == lookup) {
          tapTextKey(editor, row, column);
          found = true;
          break;
        }
      }
    }
    CHECK(found);
  }
  if (shifted) {
    tap(editor, 32, TestEditor::TextFunctionTop + 10);
  }
}

static void addHex(TestEditor& editor, const char* value) {
  tap(editor, 230, TestEditor::HexFunctionTop + 7);
  const char* rows[] = {"0123", "4567", "89AB", "CDEF"};
  for (const char* cursor = value; *cursor != '\0'; ++cursor) {
    bool found = false;
    for (uint8_t row = 0; row < 4 && !found; ++row) {
      for (uint8_t column = 0; column < 4; ++column) {
        if (rows[row][column] == *cursor) {
          tapHexKey(editor, row, column);
          found = true;
          break;
        }
      }
    }
    CHECK(found);
  }
}

static void createFactoryRuntime(
    TestStore& store,
    TestRuntime& runtime) {
  CHECK(runtime.begin() == TestStore::Status::Success);
  CHECK(store.count() == 1);
  CHECK(strcmp(runtime.activeName(), "Default") == 0);
}

static void editLabelAndNecMappingThenSaveCurrent() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  CHECK(editor.page() == TestEditor::Page::PresetList);
  CHECK(editor.presetCount() == 1);

  // Edit the active Default preset.
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(!editor.isNewDraft());

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK(editor.selectedCommandIndex() == 0);

  // Replace the Power label with "vol".
  tap(editor, 120, TestEditor::FieldLabelTop + 10);
  CHECK(editor.page() == TestEditor::Page::TextInput);
  CHECK(editor.field() == TestEditor::Field::CommandLabel);
  tap(editor, 258, TestEditor::TextFunctionTop + 10);
  addText(editor, "vol");
  CHECK(strcmp(editor.inputText(), "vol") == 0);
  tap(editor, 200, TestEditor::InputFooterTop + 10);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK(strcmp(
      editor.workingPreset().commands[0].label, "vol") == 0);

  // NEC address is a 16-bit value entered as up to four hex digits.
  tap(editor, 120, TestEditor::FieldAddressTop + 10);
  CHECK(editor.page() == TestEditor::Page::HexInput);
  addHex(editor, "1234");
  tap(editor, 200, TestEditor::InputFooterTop + 10);
  CHECK(editor.workingPreset().commands[0].address == 0x1234);

  // The command value is independently editable as a 16-bit NEC value.
  tap(editor, 120, TestEditor::FieldValueTop + 10);
  CHECK(editor.page() == TestEditor::Page::HexInput);
  addHex(editor, "ABCD");
  tap(editor, 200, TestEditor::InputFooterTop + 10);
  CHECK(editor.workingPreset().commands[0].value == 0xABCD);

  tap(editor, 120, TestEditor::FieldBackTop + 5);
  CHECK(editor.page() == TestEditor::Page::Commands);
  tap(editor, 50, TestEditor::CommandActionTop + 8);
  CHECK(!editor.isOpen());
  CHECK(store.count() == 1);
  CHECK(strcmp(runtime.activeName(), "Default") == 0);

  RemoteCommand updated = {};
  CHECK(runtime.getCommand(0, updated));
  CHECK(strcmp(updated.label, "vol") == 0);
  CHECK(updated.address == 0x1234);
  CHECK(updated.command == 0xABCD);

  TestStore reloadedStore(storage);
  TestRuntime reloadedRuntime(reloadedStore);
  CHECK(reloadedRuntime.begin() == TestStore::Status::Success);
  CHECK(strcmp(reloadedRuntime.activeName(), "Default") == 0);
  RemoteCommand persisted = {};
  CHECK(reloadedRuntime.getCommand(0, persisted));
  CHECK(strcmp(persisted.label, "vol") == 0);
  CHECK(persisted.address == 0x1234);
  CHECK(persisted.command == 0xABCD);
}

static void saveAsNewCreatesAndActivatesDistinctPreset() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  tap(editor, 40, TestEditor::PresetListActionTop + 10);
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(editor.isNewDraft());

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(1, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  tap(editor, 120, TestEditor::FieldLabelTop + 10);
  tap(editor, 258, TestEditor::TextFunctionTop + 10);
  addText(editor, "film");
  tap(editor, 200, TestEditor::InputFooterTop + 10);
  tap(editor, 120, TestEditor::FieldBackTop + 5);
  CHECK(editor.page() == TestEditor::Page::Commands);
  tap(editor, 120, TestEditor::CommandActionTop + 8);
  CHECK(editor.page() == TestEditor::Page::TextInput);
  CHECK(editor.field() == TestEditor::Field::PresetName);
  addText(editor, "Bedroom");
  tap(editor, 200, TestEditor::InputFooterTop + 10);

  CHECK(!editor.isOpen());
  CHECK(store.count() == 2);
  CHECK(strcmp(runtime.activeName(), "Bedroom") == 0);
  RemoteCommand changed = {};
  CHECK(runtime.getCommand(1, changed));
  CHECK(strcmp(changed.label, "film") == 0);

  TestStore reloadedStore(storage);
  TestRuntime reloadedRuntime(reloadedStore);
  CHECK(reloadedRuntime.begin() == TestStore::Status::Success);
  CHECK(strcmp(reloadedRuntime.activeName(), "Bedroom") == 0);
  CHECK(reloadedStore.count() == 2);
}

static void discardLeavesPersistedPresetUntouched() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  const size_t initialLength = storage.length;
  uint8_t originalBytes[TestStore::MaxEncodedSize] = {};
  memcpy(originalBytes, storage.bytes, sizeof(originalBytes));

  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  tap(editor, 120, TestEditor::FieldLabelTop + 10);
  addText(editor, "changed");
  tap(editor, 200, TestEditor::InputFooterTop + 10);
  CHECK(strcmp(editor.workingPreset().commands[0].label, "changed") == 0);

  tap(editor, 120, TestEditor::FieldBackTop + 5);
  CHECK(editor.page() == TestEditor::Page::Commands);
  tap(editor, 200, TestEditor::CommandActionTop + 8);
  CHECK(!editor.isOpen());
  CHECK(storage.length == initialLength);
  CHECK(memcmp(originalBytes, storage.bytes, sizeof(originalBytes)) == 0);

  RemoteCommand unchanged = {};
  CHECK(runtime.getCommand(0, unchanged));
  CHECK(strcmp(unchanged.label, "ON/OFF") == 0);
}

static void selectSavedPresetAndKeepSelectionAfterReload() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);

  TestStore::Preset second = {};
  CHECK(TestStore::makeFactoryPreset("Bedroom", second));
  second.commands[0].address = 0x1234;
  second.commands[0].value = 0x4321;
  CHECK(store.saveAsNew(second, false) == TestStore::Status::Success);

  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);
  CHECK(editor.open());
  tap(editor, 40, TestEditor::PresetListTop + TestEditor::PresetListRowHeight + 10);
  CHECK(editor.selectedPresetIndex() == 1);
  tap(editor, 200, TestEditor::PresetListActionTop + 10);
  CHECK(!editor.isOpen());
  CHECK(store.activeIndex() == 1);
  CHECK(strcmp(runtime.activeName(), "Bedroom") == 0);

  RemoteCommand active = {};
  CHECK(runtime.getCommand(0, active));
  CHECK(active.address == 0x1234);
  CHECK(active.command == 0x4321);
}

static void failedSaveRetainsWorkingCopyAndDoesNotPublishIt() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  tap(editor, 120, TestEditor::FieldAddressTop + 10);
  addHex(editor, "1234");
  tap(editor, 200, TestEditor::InputFooterTop + 10);

  storage.failWrite = true;
  tap(editor, 50, TestEditor::FieldBackTop + 5);
  tap(editor, 50, TestEditor::CommandActionTop + 8);
  CHECK(editor.isOpen());
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(editor.lastStatus() == TestStore::Status::StorageError);
  CHECK(strcmp(runtime.activeName(), "Default") == 0);
  RemoteCommand active = {};
  CHECK(runtime.getCommand(0, active));
  CHECK(active.address == 0x04);
}

static void nameAndLabelLimitsAreEnforced() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  tap(editor, 40, TestEditor::PresetListActionTop + 10);
  tap(editor, 120, TestEditor::CommandActionTop + 8);
  CHECK(editor.page() == TestEditor::Page::TextInput);
  addText(editor, "ABCDEFGHIJKLMNOPQ");
  CHECK(strlen(editor.inputText()) == TestStore::MaxNameLength);
  tap(editor, 200, TestEditor::InputFooterTop + 10);
  CHECK(editor.lastStatus() == TestStore::Status::Success);
  CHECK(!editor.isOpen());
  CHECK(store.count() == 2);
}


static void deleteRequiresConfirmationAndPersistsRemoval() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);

  TestStore::Preset second = {};
  CHECK(TestStore::makeFactoryPreset("Bedroom", second));
  CHECK(store.saveAsNew(second, false) == TestStore::Status::Success);

  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);
  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListTop +
                   TestEditor::PresetListRowHeight + 10);
  CHECK(editor.selectedPresetIndex() == 1);
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(strcmp(editor.workingPreset().name, "Bedroom") == 0);
  CHECK(editor.canDeleteWorkingPreset());

  tap(editor, TestEditor::CommandDeleteLeft + 10,
      TestEditor::CommandActionTop + 8);
  CHECK(editor.deleteConfirmationOpen());
  CHECK(store.count() == 2);
  CHECK(store.getByName("Bedroom", second));

  tap(editor, TestEditor::DeleteDialogCancelLeft + 10,
      TestEditor::DeleteDialogButtonTop + 5);
  CHECK(!editor.deleteConfirmationOpen());
  CHECK(editor.isOpen());
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(store.count() == 2);
  CHECK(store.getByName("Bedroom", second));

  tap(editor, TestEditor::CommandDeleteLeft + 10,
      TestEditor::CommandActionTop + 8);
  CHECK(editor.deleteConfirmationOpen());
  tap(editor, TestEditor::DeleteDialogConfirmLeft + 10,
      TestEditor::DeleteDialogButtonTop + 5);
  CHECK(!editor.isOpen());
  CHECK(store.count() == 1);
  CHECK(!store.getByName("Bedroom", second));
  CHECK(strcmp(runtime.activeName(), "Default") == 0);

  TestStore reloadedStore(storage);
  TestRuntime reloadedRuntime(reloadedStore);
  CHECK(reloadedRuntime.begin() == TestStore::Status::Success);
  CHECK(reloadedStore.count() == 1);
  CHECK(!reloadedStore.getByName("Bedroom", second));
  CHECK(strcmp(reloadedRuntime.activeName(), "Default") == 0);
}

static void deletingActivePresetActivatesRemainingPreset() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);

  TestStore::Preset second = {};
  CHECK(TestStore::makeFactoryPreset("Bedroom", second));
  CHECK(store.saveAsNew(second, true) == TestStore::Status::Success);
  CHECK(runtime.refreshActivePreset());
  CHECK(strcmp(runtime.activeName(), "Bedroom") == 0);

  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);
  CHECK(editor.open());
  CHECK(editor.selectedPresetIndex() == 1);
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  CHECK(strcmp(editor.workingPreset().name, "Bedroom") == 0);

  tap(editor, TestEditor::CommandDeleteLeft + 10,
      TestEditor::CommandActionTop + 8);
  CHECK(editor.deleteConfirmationOpen());
  tap(editor, TestEditor::DeleteDialogConfirmLeft + 10,
      TestEditor::DeleteDialogButtonTop + 5);

  CHECK(!editor.isOpen());
  CHECK(store.count() == 1);
  CHECK(strcmp(runtime.activeName(), "Default") == 0);
  RemoteCommand active = {};
  CHECK(runtime.getCommand(0, active));
  CHECK(active.address == 0x04);
  CHECK(active.command == 0x08);
}

static void finalPresetCannotBeDeletedAndFailedRemovalIsSafe() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  CHECK(!editor.canDeleteWorkingPreset());
  tap(editor, TestEditor::CommandDeleteLeft + 10,
      TestEditor::CommandActionTop + 8);
  CHECK(!editor.deleteConfirmationOpen());
  CHECK(store.count() == 1);
  CHECK(editor.lastStatus() == TestStore::Status::InvalidArgument);

  TestStore::Preset second = {};
  CHECK(TestStore::makeFactoryPreset("Bedroom", second));
  CHECK(store.saveAsNew(second, false) == TestStore::Status::Success);
  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  CHECK(editor.canDeleteWorkingPreset());

  storage.failWrite = true;
  tap(editor, TestEditor::CommandDeleteLeft + 10,
      TestEditor::CommandActionTop + 8);
  CHECK(editor.deleteConfirmationOpen());
  tap(editor, TestEditor::DeleteDialogConfirmLeft + 10,
      TestEditor::DeleteDialogButtonTop + 5);

  CHECK(editor.isOpen());
  CHECK(!editor.deleteConfirmationOpen());
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(editor.lastStatus() == TestStore::Status::StorageError);
  CHECK(store.count() == 2);
  CHECK(strcmp(runtime.activeName(), "Default") == 0);
  RemoteCommand active = {};
  CHECK(runtime.getCommand(0, active));
  CHECK(active.address == 0x04);
}

static void viewChangesIdentifyOnlyTheTouchedRegion() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);

  TestStore::Preset second = {};
  CHECK(TestStore::makeFactoryPreset("Bedroom", second));
  CHECK(store.saveAsNew(second, false) == TestStore::Status::Success);

  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);
  CHECK(editor.open());
  CHECK(editor.lastViewChanges() == TestEditor::ViewUnchanged);

  // Selecting a preset invalidates only the previous and current rows.
  tap(editor, 100, TestEditor::PresetListTop +
                   TestEditor::PresetListRowHeight + 10);
  CHECK(editor.page() == TestEditor::Page::PresetList);
  CHECK(editor.previousSelectedPresetIndex() == 0);
  CHECK(editor.selectedPresetIndex() == 1);
  CHECK(editor.lastViewChanges() ==
        TestEditor::ViewPresetSelectionChanged);

  // Navigating to a different page is distinct from editing a control.
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(editor.lastViewChanges() == TestEditor::ViewPageChanged);

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK(editor.lastViewChanges() == TestEditor::ViewPageChanged);

  tap(editor, 120, TestEditor::FieldLabelTop + 10);
  CHECK(editor.page() == TestEditor::Page::TextInput);
  CHECK(editor.lastViewChanges() == TestEditor::ViewPageChanged);

  // A character tap invalidates only the value field.
  tapTextKey(editor, 1, 0);
  CHECK(editor.page() == TestEditor::Page::TextInput);
  CHECK(editor.lastViewChanges() == TestEditor::ViewInputChanged);

  // Shift invalidates the letter keyboard and its shift button only.
  tap(editor, 32, TestEditor::TextFunctionTop + 10);
  CHECK(editor.lastViewChanges() == TestEditor::ViewKeyboardChanged);

  // Navigate back and exercise the delete confirmation overlay.
  tap(editor, 50, TestEditor::InputFooterTop + 10);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK((editor.lastViewChanges() & TestEditor::ViewPageChanged) != 0);
  tap(editor, 120, TestEditor::FieldBackTop + 5);
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(editor.lastViewChanges() == TestEditor::ViewPageChanged);

  tap(editor, TestEditor::CommandDeleteLeft + 10,
      TestEditor::CommandActionTop + 8);
  CHECK(editor.deleteConfirmationOpen());
  CHECK(editor.lastViewChanges() == TestEditor::ViewConfirmationChanged);

  tap(editor, TestEditor::DeleteDialogCancelLeft + 10,
      TestEditor::DeleteDialogButtonTop + 5);
  CHECK(!editor.deleteConfirmationOpen());
  CHECK(editor.page() == TestEditor::Page::Commands);
  CHECK(editor.lastViewChanges() == TestEditor::ViewConfirmationChanged);

  // A blank tap is owned by the editor but requires no repaint.
  tap(editor, 4, 60);
  CHECK(editor.lastViewChanges() == TestEditor::ViewUnchanged);
}


static void learningIsExplicitAndUpdatesOnlyTheWorkingCopy() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK(learning.startCalls() == 0);

  // LEARN explicitly starts exactly one bounded session.
  tap(editor, TestEditor::FieldLearnLeft + 10, TestEditor::FieldBackTop + 5);
  CHECK(editor.page() == TestEditor::Page::Learning);
  CHECK(learning.startCalls() == 1);
  CHECK(learning.state() == FakeLearningService::State::Listening);

  learning.capture(0x1234, 0xABCD);
  editor.update();
  CHECK((editor.lastViewChanges() &
         TestEditor::ViewLearningStateChanged) != 0);
  CHECK(editor.learnedAddress() == 0x1234);
  CHECK(editor.learnedValue() == 0xABCD);

  // USE copies the result to the unsaved command mapping only.
  tap(editor, TestEditor::LearningUseLeft + 10,
      TestEditor::LearningActionTop + 5);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK(editor.workingPreset().commands[0].address == 0x1234);
  CHECK(editor.workingPreset().commands[0].value == 0xABCD);

  TestStore::Preset persisted = {};
  CHECK(store.getActive(persisted));
  CHECK(persisted.commands[0].address == 0x04);
  CHECK(persisted.commands[0].value == 0x08);

  // The normal Save action is still required to commit learned data.
  tap(editor, 120, TestEditor::FieldBackTop + 5);
  CHECK(editor.page() == TestEditor::Page::Commands);
  tap(editor, TestEditor::CommandSaveLeft + 10,
      TestEditor::CommandActionTop + 5);
  CHECK(!editor.isOpen());
  CHECK(runtime.refreshActivePreset());
  RemoteCommand active = {};
  CHECK(runtime.getCommand(0, active));
  CHECK(active.address == 0x1234);
  CHECK(active.command == 0xABCD);
}

static void learningCanRetryAndCancelWithoutChangingMappings() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);

  tap(editor, TestEditor::FieldLearnLeft + 10, TestEditor::FieldBackTop + 5);
  CHECK(learning.startCalls() == 1);
  learning.timeOut();
  editor.update();
  CHECK((editor.lastViewChanges() &
         TestEditor::ViewLearningStateChanged) != 0);

  // Retry creates a new explicit capture window.
  tap(editor, TestEditor::LearningRetryLeft + 10,
      TestEditor::LearningActionTop + 5);
  CHECK(learning.startCalls() == 2);
  CHECK(learning.state() == FakeLearningService::State::Listening);

  // Cancel returns to the same button fields; no command mapping is changed.
  tap(editor, TestEditor::LearningCancelLeft + 10,
      TestEditor::LearningActionTop + 5);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK(learning.state() == FakeLearningService::State::Idle);
  CHECK(editor.workingPreset().commands[0].address == 0x04);
  CHECK(editor.workingPreset().commands[0].value == 0x08);
  CHECK(learning.cancelCalls() >= 1);
}

static void learningRejectsInvalidFramesAndUnconfiguredReceiver() {
  MemoryStorage storage;
  TestStore store(storage);
  TestRuntime runtime(store);
  createFactoryRuntime(store, runtime);
  FakeLearningService learning;
  TestEditor editor(store, runtime, learning);

  CHECK(editor.open());
  tap(editor, 120, TestEditor::PresetListActionTop + 10);
  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  tap(editor, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
  tap(editor, TestEditor::FieldLearnLeft + 10, TestEditor::FieldBackTop + 5);

  learning.reject();
  editor.update();
  CHECK(editor.learningState() == FakeLearningService::State::NoValidFrame);
  CHECK((editor.lastViewChanges() &
         TestEditor::ViewLearningStateChanged) != 0);

  tap(editor, TestEditor::LearningCancelLeft + 10,
      TestEditor::LearningActionTop + 5);
  CHECK(editor.page() == TestEditor::Page::CommandFields);
  CHECK(editor.workingPreset().commands[0].address == 0x04);
  CHECK(editor.workingPreset().commands[0].value == 0x08);

  // An absent receiver pin must fail visibly and cannot start a session.
  MemoryStorage unavailableStorage;
  TestStore unavailableStore(unavailableStorage);
  TestRuntime unavailableRuntime(unavailableStore);
  CHECK(unavailableRuntime.begin() == TestStore::Status::NotFound);
  TestStore::Preset factory = {};
  CHECK(TestStore::makeFactoryPreset("Default", factory));
  CHECK(unavailableStore.saveAsNew(factory, true) == TestStore::Status::Success);
  CHECK(unavailableRuntime.begin() == TestStore::Status::Success);
  FakeLearningService unavailableLearning(false);
  TestEditor unavailableEditor(
      unavailableStore, unavailableRuntime, unavailableLearning);
  CHECK(unavailableEditor.open());
  tap(unavailableEditor, 120, TestEditor::PresetListActionTop + 10);
  tap(unavailableEditor, bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2);
  tap(unavailableEditor,
      TestEditor::FieldLearnLeft + 10, TestEditor::FieldBackTop + 5);
  CHECK(unavailableEditor.page() == TestEditor::Page::Learning);
  CHECK(unavailableEditor.learningState() ==
        FakeLearningService::State::Unconfigured);
  CHECK(unavailableLearning.startCalls() == 0);
  // The disabled USE and RETRY actions cannot start an unconfigured receiver.
  tap(unavailableEditor, TestEditor::LearningUseLeft + 10,
      TestEditor::LearningActionTop + 5);
  tap(unavailableEditor, TestEditor::LearningRetryLeft + 10,
      TestEditor::LearningActionTop + 5);
  CHECK(unavailableLearning.startCalls() == 0);
  CHECK(unavailableEditor.learningState() ==
        FakeLearningService::State::Unconfigured);
  tap(unavailableEditor, TestEditor::LearningCancelLeft + 10,
      TestEditor::LearningActionTop + 5);
  CHECK(unavailableEditor.page() == TestEditor::Page::CommandFields);
}

int main() {
  editLabelAndNecMappingThenSaveCurrent();
  saveAsNewCreatesAndActivatesDistinctPreset();
  discardLeavesPersistedPresetUntouched();
  selectSavedPresetAndKeepSelectionAfterReload();
  failedSaveRetainsWorkingCopyAndDoesNotPublishIt();
  nameAndLabelLimitsAreEnforced();
  deleteRequiresConfirmationAndPersistsRemoval();
  deletingActivePresetActivatesRemainingPreset();
  finalPresetCannotBeDeletedAndFailedRemovalIsSafe();
  viewChangesIdentifyOnlyTheTouchedRegion();
  learningIsExplicitAndUpdatesOnlyTheWorkingCopy();
  learningCanRetryAndCancelWithoutChangingMappings();
  learningRejectsInvalidFramesAndUnconfiguredReceiver();
  printf("RemotePresetEditor tests passed.\n");
  return EXIT_SUCCESS;
}
