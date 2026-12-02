#ifndef ESP32_GADGET_REMOTE_PRESET_EDITOR_H
#define ESP32_GADGET_REMOTE_PRESET_EDITOR_H

#include <stdint.h>
#include <string.h>

#include "RemotePresetStore.h"
#include "../apps/remote/RemoteControlLayout.h"

// Touch-driven preset editor. NEC learning is supplied as an injected bounded
// capture capability; no receiver or Arduino dependencies enter the controller.
template <typename Store, typename Runtime, typename LearningService>
class RemotePresetEditor {
 public:
  typedef typename Store::Preset Preset;
  typedef typename Store::Status Status;
  typedef typename LearningService::State LearningState;

  enum {
    MaxPresets = Store::MaxPresets
  };

  enum class Page : uint8_t {
    Closed = 0,
    PresetList,
    Commands,
    CommandFields,
    TextInput,
    HexInput,
    Learning
  };

  enum class Field : uint8_t {
    None = 0,
    PresetName,
    CommandLabel,
    CommandAddress,
    CommandValue
  };

  // Bit flags describing the smallest view region invalidated by a tap.
  enum ViewChange : uint8_t {
    ViewUnchanged = 0,
    ViewPageChanged = 1 << 0,
    ViewPresetSelectionChanged = 1 << 1,
    ViewInputChanged = 1 << 2,
    ViewKeyboardChanged = 1 << 3,
    ViewConfirmationChanged = 1 << 4,
    ViewStatusChanged = 1 << 5,
    ViewLearningStateChanged = 1 << 6
  };

  enum {
    PresetListTop = 54,
    PresetListRowHeight = 34,
    PresetListActionTop = 204,
    PresetListActionHeight = 29,
    CommandActionTop = 213,
    CommandActionHeight = 25,
    CommandSaveLeft = 8,
    CommandSaveWidth = 72,
    CommandSaveAsLeft = 86,
    CommandSaveAsWidth = 72,
    CommandDiscardLeft = 164,
    CommandDiscardWidth = 72,
    CommandDeleteLeft = 242,
    CommandDeleteWidth = 70,
    DeleteDialogLeft = 24,
    DeleteDialogTop = 83,
    DeleteDialogWidth = 272,
    DeleteDialogHeight = 94,
    DeleteDialogCancelLeft = 40,
    DeleteDialogConfirmLeft = 168,
    DeleteDialogButtonTop = 137,
    DeleteDialogButtonWidth = 112,
    DeleteDialogButtonHeight = 25,
    FieldLabelTop = 55,
    FieldLabelHeight = 34,
    FieldAddressTop = 99,
    FieldValueTop = 143,
    FieldRowHeight = 34,
    FieldBackTop = 207,
    FieldBackHeight = 26,
    FieldBackLeft = 8,
    FieldBackWidth = 148,
    FieldLearnLeft = 164,
    FieldLearnWidth = 148,
    LearningActionTop = 207,
    LearningActionHeight = 26,
    LearningUseLeft = 8,
    LearningRetryLeft = 112,
    LearningCancelLeft = 216,
    LearningActionWidth = 96,
    TextKeyboardX = 8,
    TextKeyboardY = 99,
    TextKeyWidth = 28,
    TextKeyHeight = 20,
    TextKeyGapX = 3,
    TextKeyGapY = 2,
    TextFunctionTop = 190,
    TextFunctionHeight = 20,
    InputFooterTop = 214,
    InputFooterHeight = 25,
    HexKeyboardX = 8,
    HexKeyboardY = 98,
    HexKeyWidth = 72,
    HexKeyHeight = 18,
    HexKeyGapX = 8,
    HexKeyGapY = 4,
    HexFunctionTop = 188,
    HexFunctionHeight = 18
  };

  explicit RemotePresetEditor(
      Store& store, Runtime& runtime, LearningService& learning)
      : store_(store),
        runtime_(runtime),
        learning_(learning),
        page_(Page::Closed),
        returnPage_(Page::Commands),
        field_(Field::None),
        selectedPresetIndex_(0),
        selectedCommandIndex_(0),
        isNewDraft_(false),
        shifted_(false),
        deleteConfirmationOpen_(false),
        previousSelectedPresetIndex_(0),
        lastViewChanges_(ViewUnchanged),
        observedLearningState_(learning.state()),
        workingPreset_{},
        inputBuffer_{},
        inputLength_(0),
        lastStatus_(Status::Success) {}

  bool open() {
    learning_.cancel();
    observedLearningState_ = learning_.state();
    if (!store_.isLoaded() || !runtime_.isReady() ||
        store_.count() == 0) {
      lastStatus_ = Status::NotReady;
      return false;
    }

    selectedPresetIndex_ = store_.activeIndex();
    if (selectedPresetIndex_ >= store_.count()) {
      selectedPresetIndex_ = 0;
    }
    page_ = Page::PresetList;
    field_ = Field::None;
    isNewDraft_ = false;
    shifted_ = false;
    deleteConfirmationOpen_ = false;
    previousSelectedPresetIndex_ = selectedPresetIndex_;
    lastViewChanges_ = ViewUnchanged;
    clearInput();
    lastStatus_ = Status::Success;
    return true;
  }

  // A suspended application discards any unsaved draft and resumes on the
  // normal Remote grid. Persistent store contents are never changed here.
  void discardAndClose() {
    learning_.cancel();
    observedLearningState_ = learning_.state();
    page_ = Page::Closed;
    field_ = Field::None;
    isNewDraft_ = false;
    shifted_ = false;
    deleteConfirmationOpen_ = false;
    clearInput();
    workingPreset_ = Preset();
    lastStatus_ = Status::Success;
  }

  bool isOpen() const {
    return page_ != Page::Closed;
  }

  Page page() const {
    return page_;
  }

  Field field() const {
    return field_;
  }

  Status lastStatus() const {
    return lastStatus_;
  }

  const char* statusText() const {
    switch (lastStatus_) {
      case Status::Success: return "";
      case Status::NotFound: return "Preset not found";
      case Status::NotReady: return "Preset storage unavailable";
      case Status::InvalidArgument: return "Check the entered value";
      case Status::Full: return "Preset limit reached";
      case Status::PresetNotFound: return "Preset not found";
      case Status::PresetExists: return "Name already exists";
      case Status::StorageError: return "Could not save to storage";
      case Status::CorruptData: return "Stored preset data is invalid";
      case Status::UnsupportedVersion: return "Preset data version unsupported";
    }
    return "Preset operation failed";
  }

  uint8_t presetCount() const {
    return store_.count();
  }

  uint8_t selectedPresetIndex() const {
    return selectedPresetIndex_;
  }

  uint8_t activePresetIndex() const {
    return store_.activeIndex();
  }

  uint8_t selectedCommandIndex() const {
    return selectedCommandIndex_;
  }

  bool isNewDraft() const {
    return isNewDraft_;
  }

  bool deleteConfirmationOpen() const {
    return deleteConfirmationOpen_;
  }

  uint8_t lastViewChanges() const {
    return lastViewChanges_;
  }

  uint8_t previousSelectedPresetIndex() const {
    return previousSelectedPresetIndex_;
  }

  LearningState learningState() const {
    return learning_.state();
  }

  uint16_t learnedAddress() const {
    return learning_.capturedAddress();
  }

  uint16_t learnedValue() const {
    return learning_.capturedValue();
  }

  // Called by the foreground Remote app. The platform advances the bounded
  // receiver separately so its timeout continues while overlays own the UI.
  void update() {
    if (page_ != Page::Learning) {
      return;
    }
    const LearningState current = learning_.state();
    if (current != observedLearningState_) {
      observedLearningState_ = current;
      lastViewChanges_ |= ViewLearningStateChanged;
    }
  }

  void clearViewChanges() {
    lastViewChanges_ = ViewUnchanged;
  }

  bool canDeleteWorkingPreset() const {
    return !isNewDraft_ && page_ == Page::Commands &&
        workingPreset_.name[0] != '\0' && store_.count() > 1;
  }

  bool getPresetAt(uint8_t index, Preset& output) const {
    return store_.getAt(index, output);
  }

  const Preset& workingPreset() const {
    return workingPreset_;
  }

  const char* inputText() const {
    return inputBuffer_;
  }

  bool isShifted() const {
    return shifted_;
  }

  Field activeInputField() const {
    return field_;
  }

  // Returns true for taps belonging to the editor, including taps on blank
  // space within one of its pages. The app therefore never treats editor input
  // as a Remote command transmission.
  bool handleTap(int x, int y, int displayWidth, int displayHeight) {
    lastViewChanges_ = ViewUnchanged;
    if (!isOpen()) {
      return false;
    }

    const Page previousPage = page_;
    previousSelectedPresetIndex_ = selectedPresetIndex_;
    const bool previousConfirmationOpen = deleteConfirmationOpen_;
    const bool previousShifted = shifted_;
    const LearningState previousLearningState = learning_.state();
    const Status previousStatus = lastStatus_;
    char previousInput[Store::NameBufferSize] = {};
    memcpy(previousInput, inputBuffer_, sizeof(previousInput));

    if (deleteConfirmationOpen_) {
      handleDeleteConfirmationTap(x, y);
    } else {
      switch (page_) {
        case Page::PresetList:
          handlePresetListTap(x, y);
          break;
        case Page::Commands:
          handleCommandsTap(x, y, displayWidth, displayHeight);
          break;
        case Page::CommandFields:
          handleCommandFieldsTap(x, y);
          break;
        case Page::Learning:
          handleLearningTap(x, y);
          break;
        case Page::TextInput:
          handleTextInputTap(x, y);
          break;
        case Page::HexInput:
          handleHexInputTap(x, y);
          break;
        case Page::Closed:
        default:
          return false;
      }
    }

    if (page_ != previousPage) {
      lastViewChanges_ |= ViewPageChanged;
    }
    if (selectedPresetIndex_ != previousSelectedPresetIndex_) {
      lastViewChanges_ |= ViewPresetSelectionChanged;
    }
    if (deleteConfirmationOpen_ != previousConfirmationOpen) {
      lastViewChanges_ |= ViewConfirmationChanged;
    }
    if (shifted_ != previousShifted) {
      lastViewChanges_ |= ViewKeyboardChanged;
    }
    if (strcmp(inputBuffer_, previousInput) != 0) {
      lastViewChanges_ |= ViewInputChanged;
    }
    if (lastStatus_ != previousStatus) {
      lastViewChanges_ |= ViewStatusChanged;
    }
    if (learning_.state() != previousLearningState) {
      observedLearningState_ = learning_.state();
      lastViewChanges_ |= ViewLearningStateChanged;
    }
    return true;
  }

 private:
  Store& store_;
  Runtime& runtime_;
  LearningService& learning_;
  Page page_;
  Page returnPage_;
  Field field_;
  uint8_t selectedPresetIndex_;
  uint8_t selectedCommandIndex_;
  bool isNewDraft_;
  bool shifted_;
  bool deleteConfirmationOpen_;
  uint8_t previousSelectedPresetIndex_;
  uint8_t lastViewChanges_;
  LearningState observedLearningState_;
  Preset workingPreset_;
  char inputBuffer_[Store::NameBufferSize];
  size_t inputLength_;
  Status lastStatus_;

  static const size_t InputBufferCapacity = Store::NameBufferSize;

  void handlePresetListTap(int x, int y) {
    if (y >= PresetListTop &&
        y < PresetListTop +
                Store::MaxPresets * PresetListRowHeight) {
      const uint8_t index = static_cast<uint8_t>(
          (y - PresetListTop) / PresetListRowHeight);
      if (index < store_.count()) {
        selectedPresetIndex_ = index;
        lastStatus_ = Status::Success;
      }
      return;
    }

    if (y < PresetListActionTop ||
        y >= PresetListActionTop + PresetListActionHeight) {
      return;
    }

    if (x >= 8 && x < 80) {
      beginNewDraft();
    } else if (x >= 86 && x < 158) {
      beginEditSelectedPreset();
    } else if (x >= 164 && x < 236) {
      activateSelectedPreset();
    } else if (x >= 242 && x < 312) {
      discardAndClose();
    }
  }

  void beginNewDraft() {
    if (store_.count() >= Store::MaxPresets) {
      lastStatus_ = Status::Full;
      return;
    }

    Preset source = {};
    if (!store_.getAt(selectedPresetIndex_, source)) {
      lastStatus_ = Status::PresetNotFound;
      return;
    }

    workingPreset_ = source;
    memset(workingPreset_.name, 0, sizeof(workingPreset_.name));
    selectedCommandIndex_ = 0;
    isNewDraft_ = true;
    lastStatus_ = Status::Success;
    page_ = Page::Commands;
  }

  void beginEditSelectedPreset() {
    if (!store_.getAt(selectedPresetIndex_, workingPreset_)) {
      lastStatus_ = Status::PresetNotFound;
      return;
    }

    selectedCommandIndex_ = 0;
    isNewDraft_ = false;
    lastStatus_ = Status::Success;
    page_ = Page::Commands;
  }

  void activateSelectedPreset() {
    Preset selected = {};
    if (!store_.getAt(selectedPresetIndex_, selected)) {
      lastStatus_ = Status::PresetNotFound;
      return;
    }

    lastStatus_ = store_.setActive(selected.name);
    if (lastStatus_ != Status::Success) {
      return;
    }
    if (!runtime_.refreshActivePreset()) {
      lastStatus_ = Status::NotReady;
      return;
    }
    discardAndClose();
  }

  void handleCommandsTap(
      int x,
      int y,
      int displayWidth,
      int displayHeight) {
    uint8_t commandIndex = 0;
    if (RemoteControlLayout::commandAt(
            x, y, displayWidth, displayHeight, commandIndex)) {
      selectedCommandIndex_ = commandIndex;
      page_ = Page::CommandFields;
      lastStatus_ = Status::Success;
      return;
    }

    if (y < CommandActionTop ||
        y >= CommandActionTop + CommandActionHeight) {
      return;
    }

    if (x >= CommandSaveLeft &&
        x < CommandSaveLeft + CommandSaveWidth) {
      if (isNewDraft_) {
        beginInput(Field::PresetName, "", Page::Commands);
      } else {
        saveCurrent();
      }
    } else if (x >= CommandSaveAsLeft &&
               x < CommandSaveAsLeft + CommandSaveAsWidth) {
      beginInput(Field::PresetName, "", Page::Commands);
    } else if (x >= CommandDiscardLeft &&
               x < CommandDiscardLeft + CommandDiscardWidth) {
      discardAndClose();
    } else if (x >= CommandDeleteLeft &&
               x < CommandDeleteLeft + CommandDeleteWidth) {
      if (canDeleteWorkingPreset()) {
        deleteConfirmationOpen_ = true;
        lastStatus_ = Status::Success;
      } else {
        lastStatus_ = Status::InvalidArgument;
      }
    }
  }

  void handleDeleteConfirmationTap(int x, int y) {
    if (y < DeleteDialogButtonTop ||
        y >= DeleteDialogButtonTop + DeleteDialogButtonHeight) {
      return;
    }

    if (x >= DeleteDialogCancelLeft &&
        x < DeleteDialogCancelLeft + DeleteDialogButtonWidth) {
      deleteConfirmationOpen_ = false;
      lastStatus_ = Status::Success;
    } else if (x >= DeleteDialogConfirmLeft &&
               x < DeleteDialogConfirmLeft + DeleteDialogButtonWidth) {
      deleteConfirmationOpen_ = false;
      deleteWorkingPreset();
    }
  }

  void deleteWorkingPreset() {
    if (!canDeleteWorkingPreset()) {
      lastStatus_ = Status::InvalidArgument;
      return;
    }

    lastStatus_ = store_.remove(workingPreset_.name);
    if (lastStatus_ != Status::Success) {
      return;
    }

    selectedPresetIndex_ = store_.activeIndex();
    if (!runtime_.refreshActivePreset()) {
      lastStatus_ = Status::NotReady;
      return;
    }
    discardAndClose();
  }

  void saveCurrent() {
    lastStatus_ = store_.save(workingPreset_, true);
    if (lastStatus_ != Status::Success) {
      return;
    }
    if (!runtime_.refreshActivePreset()) {
      lastStatus_ = Status::NotReady;
      return;
    }
    discardAndClose();
  }

  void handleCommandFieldsTap(int x, int y) {
    if (y >= FieldLabelTop &&
        y < FieldLabelTop + FieldRowHeight) {
      beginInput(
          Field::CommandLabel,
          workingPreset_.commands[selectedCommandIndex_].label,
          Page::CommandFields);
      return;
    }
    if (y >= FieldAddressTop &&
        y < FieldAddressTop + FieldRowHeight) {
      char value[5] = {};
      formatHex(
          workingPreset_.commands[selectedCommandIndex_].address,
          value);
      beginInput(Field::CommandAddress, value, Page::CommandFields);
      return;
    }
    if (y >= FieldValueTop &&
        y < FieldValueTop + FieldRowHeight) {
      char value[5] = {};
      formatHex(
          workingPreset_.commands[selectedCommandIndex_].value,
          value);
      beginInput(Field::CommandValue, value, Page::CommandFields);
      return;
    }
    if (y >= FieldBackTop &&
        y < FieldBackTop + FieldBackHeight) {
      if (x >= FieldLearnLeft &&
          x < FieldLearnLeft + FieldLearnWidth) {
        beginLearning();
      } else if (x >= FieldBackLeft &&
                 x < FieldBackLeft + FieldBackWidth) {
        page_ = Page::Commands;
        lastStatus_ = Status::Success;
      }
    }
  }

  void beginLearning() {
    if (learning_.isConfigured()) {
      (void)learning_.startCapture();
    }
    observedLearningState_ = learning_.state();
    page_ = Page::Learning;
    lastStatus_ = Status::Success;
  }

  void handleLearningTap(int x, int y) {
    if (y < LearningActionTop ||
        y >= LearningActionTop + LearningActionHeight) {
      return;
    }

    const LearningState state = learning_.state();
    if (state == LearningState::Captured) {
      if (x >= LearningUseLeft &&
          x < LearningUseLeft + LearningActionWidth) {
        // USE updates only the unsaved working copy. The user still chooses SAVE.
        workingPreset_.commands[selectedCommandIndex_].address =
            learning_.capturedAddress();
        workingPreset_.commands[selectedCommandIndex_].value =
            learning_.capturedValue();
        learning_.cancel();
        observedLearningState_ = learning_.state();
        page_ = Page::CommandFields;
        lastStatus_ = Status::Success;
      } else if (x >= LearningRetryLeft &&
                 x < LearningRetryLeft + LearningActionWidth) {
        beginLearning();
      } else if (x >= LearningCancelLeft &&
                 x < LearningCancelLeft + LearningActionWidth) {
        cancelLearning();
      }
      return;
    }

    if (state == LearningState::Listening) {
      if (x >= LearningCancelLeft &&
          x < LearningCancelLeft + LearningActionWidth) {
        cancelLearning();
      }
      return;
    }

    // An absent GPIO is a configuration error, not a retryable capture.
    // USE is also unavailable until a valid complete frame has been decoded.
    if (state == LearningState::Unconfigured) {
      if (x >= LearningCancelLeft &&
          x < LearningCancelLeft + LearningActionWidth) {
        cancelLearning();
      }
      return;
    }

    // Timed out, invalid frame or hardware error: retry or return to fields.
    if (x >= LearningRetryLeft &&
        x < LearningRetryLeft + LearningActionWidth) {
      beginLearning();
    } else if (x >= LearningCancelLeft &&
               x < LearningCancelLeft + LearningActionWidth) {
      cancelLearning();
    }
  }

  void cancelLearning() {
    learning_.cancel();
    observedLearningState_ = learning_.state();
    page_ = Page::CommandFields;
    lastStatus_ = Status::Success;
  }

  void beginInput(Field field, const char* initial, Page returnPage) {
    field_ = field;
    returnPage_ = returnPage;
    shifted_ = false;
    clearInput();
    if (initial != nullptr) {
      const size_t maximum = inputLimit();
      while (inputLength_ < maximum &&
             inputLength_ < InputBufferCapacity - 1 &&
             initial[inputLength_] != '\0') {
        inputBuffer_[inputLength_] = initial[inputLength_];
        ++inputLength_;
      }
      inputBuffer_[inputLength_] = '\0';
    }
    page_ = isHexField(field) ? Page::HexInput : Page::TextInput;
    lastStatus_ = Status::Success;
  }

  size_t inputLimit() const {
    switch (field_) {
      case Field::PresetName:
        return Store::MaxNameLength;
      case Field::CommandLabel:
        return Store::MaxLabelLength;
      case Field::CommandAddress:
      case Field::CommandValue:
        return 4;
      case Field::None:
      default:
        return 0;
    }
  }

  static bool isHexField(Field field) {
    return field == Field::CommandAddress ||
           field == Field::CommandValue;
  }

  void handleTextInputTap(int x, int y) {
    static const char* alphaRows[] = {
      "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm.,-"
    };

    if (y >= TextKeyboardY &&
        y < TextKeyboardY +
                4 * (TextKeyHeight + TextKeyGapY)) {
      const int relativeY = y - TextKeyboardY;
      const int rowStep = TextKeyHeight + TextKeyGapY;
      const int columnStep = TextKeyWidth + TextKeyGapX;
      const int relativeX = x - TextKeyboardX;
      if (relativeX < 0 ||
          relativeY % rowStep >= TextKeyHeight ||
          relativeX % columnStep >= TextKeyWidth) {
        return;
      }

      const uint8_t row = static_cast<uint8_t>(relativeY / rowStep);
      const uint8_t column = static_cast<uint8_t>(
          relativeX / columnStep);
      if (column >= 10) {
        return;
      }
      if (row == 2 && column == 9) {
        backspace();
        return;
      }

      char selected = alphaRows[row][column];
      if (shifted_ && row > 0 && selected >= 'a' && selected <= 'z') {
        selected = static_cast<char>(selected - ('a' - 'A'));
      }
      appendCharacter(selected);
      return;
    }

    if (y >= TextFunctionTop &&
        y < TextFunctionTop + TextFunctionHeight) {
      if (x >= 8 && x < 68) {
        shifted_ = !shifted_;
      } else if (x >= 74 && x < 134) {
        appendCharacter(' ');
      } else if (x >= 140 && x < 200) {
        backspace();
      } else if (x >= 206 && x < 312) {
        clearInput();
      }
      return;
    }

    if (y >= InputFooterTop &&
        y < InputFooterTop + InputFooterHeight) {
      if (x >= 8 && x < 156) {
        cancelInput();
      } else if (x >= 164 && x < 312) {
        applyTextInput();
      }
    }
  }

  void handleHexInputTap(int x, int y) {
    static const char* hexRows[] = {
      "0123", "4567", "89AB", "CDEF"
    };

    if (y >= HexKeyboardY &&
        y < HexKeyboardY +
                4 * (HexKeyHeight + HexKeyGapY)) {
      const int relativeX = x - HexKeyboardX;
      const int relativeY = y - HexKeyboardY;
      const int columnStep = HexKeyWidth + HexKeyGapX;
      const int rowStep = HexKeyHeight + HexKeyGapY;
      if (relativeX < 0 ||
          relativeY % rowStep >= HexKeyHeight ||
          relativeX % columnStep >= HexKeyWidth) {
        return;
      }

      const uint8_t row = static_cast<uint8_t>(relativeY / rowStep);
      const uint8_t column = static_cast<uint8_t>(
          relativeX / columnStep);
      if (column >= 4 || row >= 4) {
        return;
      }
      appendCharacter(hexRows[row][column]);
      return;
    }

    if (y >= HexFunctionTop &&
        y < HexFunctionTop + HexFunctionHeight) {
      if (x >= 8 && x < 156) {
        backspace();
      } else if (x >= 164 && x < 312) {
        clearInput();
      }
      return;
    }

    if (y >= InputFooterTop &&
        y < InputFooterTop + InputFooterHeight) {
      if (x >= 8 && x < 156) {
        cancelInput();
      } else if (x >= 164 && x < 312) {
        applyHexInput();
      }
    }
  }

  void appendCharacter(char character) {
    const size_t maximum = inputLimit();
    if (inputLength_ >= maximum ||
        inputLength_ >= InputBufferCapacity - 1) {
      return;
    }
    if (field_ == Field::CommandLabel ||
        field_ == Field::PresetName) {
      if (character == ' ' && inputLength_ == 0) {
        return;
      }
    }
    inputBuffer_[inputLength_++] = character;
    inputBuffer_[inputLength_] = '\0';
    lastStatus_ = Status::Success;
  }

  void backspace() {
    if (inputLength_ == 0) {
      return;
    }
    inputBuffer_[--inputLength_] = '\0';
    lastStatus_ = Status::Success;
  }

  void clearInput() {
    memset(inputBuffer_, 0, sizeof(inputBuffer_));
    inputLength_ = 0;
  }

  void cancelInput() {
    page_ = returnPage_;
    field_ = Field::None;
    clearInput();
    lastStatus_ = Status::Success;
  }

  void applyTextInput() {
    if (field_ == Field::PresetName) {
      if (inputLength_ == 0 ||
          inputLength_ > Store::MaxNameLength) {
        lastStatus_ = Status::InvalidArgument;
        return;
      }
      memset(workingPreset_.name, 0, sizeof(workingPreset_.name));
      memcpy(workingPreset_.name, inputBuffer_, inputLength_);
      saveAsNew();
      return;
    }

    if (field_ == Field::CommandLabel) {
      typename Store::Command& command =
          workingPreset_.commands[selectedCommandIndex_];
      memset(command.label, 0, sizeof(command.label));
      if (inputLength_ > 0) {
        memcpy(command.label, inputBuffer_, inputLength_);
      }
      finishFieldInput();
      return;
    }

    lastStatus_ = Status::InvalidArgument;
  }

  void applyHexInput() {
    uint16_t parsed = 0;
    if (!parseHex(inputBuffer_, inputLength_, parsed)) {
      lastStatus_ = Status::InvalidArgument;
      return;
    }

    typename Store::Command& command =
        workingPreset_.commands[selectedCommandIndex_];
    if (field_ == Field::CommandAddress) {
      command.address = parsed;
    } else if (field_ == Field::CommandValue) {
      command.value = parsed;
    } else {
      lastStatus_ = Status::InvalidArgument;
      return;
    }
    finishFieldInput();
  }

  void finishFieldInput() {
    page_ = Page::CommandFields;
    field_ = Field::None;
    clearInput();
    lastStatus_ = Status::Success;
  }

  void saveAsNew() {
    lastStatus_ = store_.saveAsNew(workingPreset_, true);
    if (lastStatus_ != Status::Success) {
      return;
    }
    if (!runtime_.refreshActivePreset()) {
      lastStatus_ = Status::NotReady;
      return;
    }
    discardAndClose();
  }

  static void formatHex(uint16_t value, char output[5]) {
    static const char digits[] = "0123456789ABCDEF";
    char reverse[4] = {};
    uint8_t count = 0;
    do {
      reverse[count++] = digits[value & 0x0F];
      value = static_cast<uint16_t>(value >> 4);
    } while (value > 0 && count < 4);

    for (uint8_t i = 0; i < count; ++i) {
      output[i] = reverse[count - i - 1];
    }
    output[count] = '\0';
  }

  static bool parseHex(
      const char* input,
      size_t length,
      uint16_t& output) {
    if (input == nullptr || length == 0 || length > 4) {
      return false;
    }
    uint16_t result = 0;
    for (size_t i = 0; i < length; ++i) {
      const char value = input[i];
      uint8_t digit = 0;
      if (value >= '0' && value <= '9') {
        digit = static_cast<uint8_t>(value - '0');
      } else if (value >= 'A' && value <= 'F') {
        digit = static_cast<uint8_t>(value - 'A' + 10);
      } else if (value >= 'a' && value <= 'f') {
        digit = static_cast<uint8_t>(value - 'a' + 10);
      } else {
        return false;
      }
      result = static_cast<uint16_t>(
          static_cast<uint16_t>(result << 4) | digit);
    }
    output = result;
    return true;
  }
};

#endif  // ESP32_GADGET_REMOTE_PRESET_EDITOR_H
