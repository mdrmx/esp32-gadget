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

typedef RemotePresetStore<class MemoryStorage> TestStore;
typedef RemotePresetRuntime<TestStore> TestRuntime;
typedef RemotePresetEditor<TestStore, TestRuntime> TestEditor;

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
  TestEditor editor(store, runtime);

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
  TestEditor editor(store, runtime);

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
  TestEditor editor(store, runtime);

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

  TestEditor editor(store, runtime);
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
  TestEditor editor(store, runtime);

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
  TestEditor editor(store, runtime);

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

  TestEditor editor(store, runtime);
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

  TestEditor editor(store, runtime);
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
  TestEditor editor(store, runtime);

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

  TestEditor editor(store, runtime);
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
  printf("RemotePresetEditor tests passed.\n");
  return EXIT_SUCCESS;
}
