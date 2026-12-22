#ifndef ESP32_GADGET_REMOTE_PRESET_EDITOR_RENDERER_H
#define ESP32_GADGET_REMOTE_PRESET_EDITOR_RENDERER_H

#include <Arduino.h>
#include <Arduino_GFX_Library.h>

#include "../apps/remote/RemoteControlLayout.h"
#include "../hardware/DisplayManager.h"
#include "HeaderRenderer.h"
#include "Typography.h"

// Paints the Remote preset editor. All editing/storage policy stays in the
// platform-neutral RemotePresetEditor controller.
class RemotePresetEditorRenderer {
 public:
  struct Colours {
    uint16_t background;
    uint16_t buttonFill;
    uint16_t ink;
    uint16_t selected;
    uint16_t muted;
  };

  RemotePresetEditorRenderer(
      DisplayManager& displayManager,
      HeaderRenderer& headerRenderer,
      const Colours& colours)
      : displayManager_(displayManager),
        headerRenderer_(headerRenderer),
        colours_(colours) {}

  template <typename Editor>
  void draw(Editor& editor, const String& clock) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr || !editor.isOpen()) {
      return;
    }
    drawPage(target, editor, clock, true);
  }

  template <typename Editor>
  void updateAfterTap(Editor& editor, const String& clock) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr || !editor.isOpen()) {
      return;
    }

    const uint8_t changes = editor.lastViewChanges();
    if (changes == Editor::ViewUnchanged) {
      return;
    }

    if ((changes & Editor::ViewPageChanged) != 0) {
      // Page transitions retain the physical header and repaint only the body.
      drawPage(target, editor, clock, false);
      return;
    }

    if ((changes & Editor::ViewConfirmationChanged) != 0) {
      if (editor.deleteConfirmationOpen()) {
        drawDeleteConfirmation(target, editor);
      } else {
        restoreCommandGridBehindConfirmation(target, editor);
      }
    }

    if ((changes & Editor::ViewPresetSelectionChanged) != 0 &&
        editor.page() == Editor::Page::PresetList) {
      drawPresetListRow(target, editor, editor.previousSelectedPresetIndex());
      drawPresetListRow(target, editor, editor.selectedPresetIndex());
    }

    if ((changes & Editor::ViewKeyboardChanged) != 0 &&
        editor.page() == Editor::Page::TextInput) {
      drawTextKeyboard(target, editor);
      drawTextShiftButton(target, editor);
    }

    if ((changes & Editor::ViewInputChanged) != 0 &&
        (editor.page() == Editor::Page::TextInput ||
         editor.page() == Editor::Page::HexInput)) {
      drawInputValueField(target, editor);
    }

    if ((changes & Editor::ViewStatusChanged) != 0) {
      drawStatusForCurrentPage(target, editor);
    }

    if ((changes & Editor::ViewLearningStateChanged) != 0 &&
        editor.page() == Editor::Page::Learning) {
      drawLearningPage(target, editor);
    }
  }

 private:
  template <typename Editor>
  void drawPage(
      Arduino_GFX* target,
      Editor& editor,
      const String& clock,
      bool clearFullScreen) const {
    if (clearFullScreen) {
      target->fillScreen(colours_.background);
    } else {
      // HeaderRenderer owns y=0..37. Preserve it; clear the page body only.
      target->fillRect(
          0, 38, displayManager_.width(), displayManager_.height() - 38,
          colours_.background);
    }

    const char* title = "Presets";
    if (editor.page() == Editor::Page::Commands) {
      title = "Edit Remote";
    } else if (editor.page() == Editor::Page::CommandFields) {
      title = "Edit Button";
    } else if (editor.page() == Editor::Page::TextInput ||
               editor.page() == Editor::Page::HexInput) {
      title = "Edit Value";
    } else if (editor.page() == Editor::Page::Learning) {
      title = "Learn NEC";
    }
    headerRenderer_.draw(
        title, clock, colours_.background, colours_.ink, colours_.ink);

    switch (editor.page()) {
      case Editor::Page::PresetList:
        drawPresetList(target, editor);
        break;
      case Editor::Page::Commands:
        drawCommandGrid(target, editor);
        break;
      case Editor::Page::CommandFields:
        drawCommandFields(target, editor);
        break;
      case Editor::Page::TextInput:
        drawTextInput(target, editor);
        break;
      case Editor::Page::HexInput:
        drawHexInput(target, editor);
        break;
      case Editor::Page::Learning:
        drawLearningPage(target, editor);
        break;
      case Editor::Page::Closed:
      default:
        break;
    }

    if (editor.deleteConfirmationOpen()) {
      drawDeleteConfirmation(target, editor);
    }
  }

  DisplayManager& displayManager_;
  HeaderRenderer& headerRenderer_;
  Colours colours_;

  static void drawText(
      Arduino_GFX* target,
      const char* value,
      int x,
      int y,
      uint8_t size,
      uint16_t colour) {
    if (target == nullptr || value == nullptr) {
      return;
    }
    target->setTextSize(Typography::resolveSize(size));
    target->setTextColor(colour);
    target->setCursor(x, y);
    target->print(value);
  }

  static void drawCentered(
      Arduino_GFX* target,
      const char* value,
      const RemoteControlLayout::Rect& bounds,
      uint8_t size,
      uint16_t colour) {
    if (target == nullptr || value == nullptr) {
      return;
    }
    target->setTextSize(Typography::resolveSize(size));
    target->setTextColor(colour);
    int16_t x1 = 0;
    int16_t y1 = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    target->getTextBounds(value, 0, 0, &x1, &y1, &width, &height);
    int cursorX = 0;
    int cursorY = 0;
    RemoteControlLayout::centeredTextCursor(
        bounds, width, height, x1, y1, cursorX, cursorY);
    target->setCursor(cursorX, cursorY);
    target->print(value);
  }

  void drawButton(
      Arduino_GFX* target,
      const char* label,
      int x,
      int y,
      int width,
      int height,
      bool selected = false,
      bool disabled = false) const {
    const uint16_t fill = disabled
        ? colours_.background
        : selected ? colours_.selected : colours_.buttonFill;
    target->fillRoundRect(x, y, width, height, 4, fill);
    target->drawRoundRect(x, y, width, height, 4, colours_.ink);
    RemoteControlLayout::Rect bounds = {
      x + 2, y + 1, width - 4, height - 2
    };
    drawCentered(
        target, label, bounds, 1,
        disabled ? colours_.muted : colours_.ink);
  }

  void drawStatus(Arduino_GFX* target, const char* status, int y) const {
    if (target == nullptr) {
      return;
    }
    target->fillRect(
        8, y, displayManager_.width() - 16, 16, colours_.background);
    if (status != nullptr && status[0] != '\0') {
      drawCentered(
          target, status,
          RemoteControlLayout::Rect{
            8, y, displayManager_.width() - 16, 16
          },
          1, colours_.muted);
    }
  }

  template <typename Editor>
  void drawStatusForCurrentPage(Arduino_GFX* target, Editor& editor) const {
    switch (editor.page()) {
      case Editor::Page::PresetList:
        drawStatus(target, editor.statusText(), 186);
        break;
      case Editor::Page::Commands:
        drawCommandStatus(target, editor.statusText());
        break;
      case Editor::Page::CommandFields:
        drawStatus(target, editor.statusText(), 187);
        break;
      case Editor::Page::TextInput:
      case Editor::Page::HexInput:
        drawStatus(target, editor.statusText(), 82);
        break;
      case Editor::Page::Closed:
      default:
        break;
    }
  }

  void drawCommandStatus(Arduino_GFX* target, const char* status) const {
    const int statusLeft = 145;
    const int statusTop = 39;
    const int statusWidth = displayManager_.width() - statusLeft;
    target->fillRect(
        statusLeft, statusTop, statusWidth, 16, colours_.background);
    if (status != nullptr && status[0] != '\0') {
      drawCentered(
          target, status,
          RemoteControlLayout::Rect{
            statusLeft, statusTop, statusWidth, 16
          },
          1, colours_.muted);
    }
  }

  template <typename Editor>
  void drawPresetListRow(
      Arduino_GFX* target, Editor& editor, uint8_t index) const {
    if (index >= editor.presetCount()) {
      return;
    }
    typename Editor::Preset preset = {};
    if (!editor.getPresetAt(index, preset)) {
      return;
    }
    const int y = Editor::PresetListTop +
        index * Editor::PresetListRowHeight;
    const bool selected = index == editor.selectedPresetIndex();
    const bool active = presetIsActive(editor, index);
    target->fillRoundRect(
        8, y, displayManager_.width() - 16, 30, 4,
        selected ? colours_.selected : colours_.buttonFill);
    target->drawRoundRect(
        8, y, displayManager_.width() - 16, 30, 4, colours_.ink);
    drawText(target, preset.name, 16, y + 11, 1, colours_.ink);
    const char* tag = active ? "ACTIVE" : "SAVED";
    RemoteControlLayout::Rect tagBounds = {
      displayManager_.width() - 76, y + 4, 60, 22
    };
    drawCentered(target, tag, tagBounds, 1, colours_.ink);
  }

  template <typename Editor>
  void drawPresetList(Arduino_GFX* target, Editor& editor) const {
    drawText(target, "SAVED REMOTES", 10, 43, 1, colours_.ink);
    for (uint8_t index = 0; index < editor.presetCount(); ++index) {
      drawPresetListRow(target, editor, index);
    }

    drawStatus(target, editor.statusText(), 186);
    drawButton(target, "NEW", 8, Editor::PresetListActionTop, 70,
               Editor::PresetListActionHeight,
               false, editor.presetCount() >= Editor::MaxPresets);
    drawButton(target, "EDIT", 86, Editor::PresetListActionTop, 72,
               Editor::PresetListActionHeight);
    drawButton(target, "USE", 164, Editor::PresetListActionTop, 72,
               Editor::PresetListActionHeight);
    drawButton(target, "BACK", 242, Editor::PresetListActionTop, 70,
               Editor::PresetListActionHeight);
  }

  template <typename Editor>
  static bool presetIsActive(Editor& editor, uint8_t index) {
    return index == editor.activePresetIndex();
  }

  template <typename Editor>
  void drawCommandButton(
      Arduino_GFX* target, Editor& editor, uint8_t index) const {
    RemoteControlLayout::Rect bounds;
    if (!RemoteControlLayout::buttonBounds(
            index, displayManager_.width(), displayManager_.height(),
            bounds)) {
      return;
    }
    target->fillRoundRect(
        bounds.x, bounds.y, bounds.width, bounds.height, 5,
        colours_.buttonFill);
    target->drawRoundRect(
        bounds.x, bounds.y, bounds.width, bounds.height, 5,
        colours_.ink);
    const typename Editor::Preset& preset = editor.workingPreset();
    const char* label = preset.commands[index].label;
    if (label[0] == '\0') {
      const RemoteCommand* catalogue = RemoteCommandCatalog::get(index);
      label = catalogue != nullptr ? catalogue->label : "";
    }
    RemoteControlLayout::Rect labelBounds = {
      bounds.x + 2, bounds.y + 1, bounds.width - 4, bounds.height - 2
    };
    drawCentered(target, label, labelBounds, 1, colours_.ink);
  }

  template <typename Editor>
  void restoreCommandGridBehindConfirmation(
      Arduino_GFX* target, Editor& editor) const {
    const int left = Editor::DeleteDialogLeft;
    const int top = Editor::DeleteDialogTop;
    const int right = left + Editor::DeleteDialogWidth;
    const int bottom = top + Editor::DeleteDialogHeight;
    target->fillRect(
        left, top, Editor::DeleteDialogWidth, Editor::DeleteDialogHeight,
        colours_.background);

    for (uint8_t index = 0; index < RemoteCommandCatalog::Count; ++index) {
      RemoteControlLayout::Rect bounds;
      if (!RemoteControlLayout::buttonBounds(
              index, displayManager_.width(), displayManager_.height(),
              bounds)) {
        continue;
      }
      const bool intersects = bounds.x < right &&
          bounds.x + bounds.width > left &&
          bounds.y < bottom && bounds.y + bounds.height > top;
      if (intersects) {
        drawCommandButton(target, editor, index);
      }
    }
  }

  template <typename Editor>
  void drawCommandGrid(Arduino_GFX* target, Editor& editor) const {
    const typename Editor::Preset& preset = editor.workingPreset();
    const char* name = preset.name[0] != '\0'
        ? preset.name
        : "NEW PRESET";
    // Keep the preset name and any save error on the header row above the
    // 3x5 grid; status text must never overwrite the bottom command buttons.
    drawText(target, name, 10, 42, 1, colours_.ink);
    drawCommandStatus(target, editor.statusText());

    for (uint8_t index = 0; index < RemoteCommandCatalog::Count; ++index) {
      drawCommandButton(target, editor, index);
    }

    drawButton(
        target, "SAVE",
        Editor::CommandSaveLeft, Editor::CommandActionTop,
        Editor::CommandSaveWidth, Editor::CommandActionHeight);
    drawButton(
        target, "SAVE AS",
        Editor::CommandSaveAsLeft, Editor::CommandActionTop,
        Editor::CommandSaveAsWidth, Editor::CommandActionHeight);
    drawButton(
        target, "DISCARD",
        Editor::CommandDiscardLeft, Editor::CommandActionTop,
        Editor::CommandDiscardWidth, Editor::CommandActionHeight);
    drawButton(
        target, "DELETE",
        Editor::CommandDeleteLeft, Editor::CommandActionTop,
        Editor::CommandDeleteWidth, Editor::CommandActionHeight,
        false, !editor.canDeleteWorkingPreset());
  }

  template <typename Editor>
  void drawDeleteConfirmation(Arduino_GFX* target, Editor& editor) const {
    const int left = Editor::DeleteDialogLeft;
    const int top = Editor::DeleteDialogTop;
    target->fillRoundRect(
        left, top, Editor::DeleteDialogWidth, Editor::DeleteDialogHeight,
        8, colours_.buttonFill);
    target->drawRoundRect(
        left, top, Editor::DeleteDialogWidth, Editor::DeleteDialogHeight,
        8, colours_.selected);

    drawCentered(
        target, "DELETE PRESET?",
        RemoteControlLayout::Rect{left + 8, top + 8,
                                  Editor::DeleteDialogWidth - 16, 16},
        1, colours_.ink);
    drawCentered(
        target, editor.workingPreset().name,
        RemoteControlLayout::Rect{left + 8, top + 28,
                                  Editor::DeleteDialogWidth - 16, 16},
        1, colours_.muted);

    drawButton(
        target, "CANCEL",
        Editor::DeleteDialogCancelLeft, Editor::DeleteDialogButtonTop,
        Editor::DeleteDialogButtonWidth, Editor::DeleteDialogButtonHeight);
    drawButton(
        target, "DELETE",
        Editor::DeleteDialogConfirmLeft, Editor::DeleteDialogButtonTop,
        Editor::DeleteDialogButtonWidth, Editor::DeleteDialogButtonHeight,
        true);
  }

  template <typename Editor>
  void drawCommandFields(Arduino_GFX* target, Editor& editor) const {
    const typename Editor::Preset& preset = editor.workingPreset();
    const uint8_t index = editor.selectedCommandIndex();
    const RemoteCommand* catalogue = RemoteCommandCatalog::get(index);
    const char* fallback = catalogue != nullptr ? catalogue->label : "BUTTON";
    const char* label = preset.commands[index].label[0] != '\0'
        ? preset.commands[index].label
        : fallback;

    drawCentered(
        target, label,
        RemoteControlLayout::Rect{8, 40, displayManager_.width() - 16, 14},
        1, colours_.ink);
    char address[7] = "0x0000";
    char value[7] = "0x0000";
    formatHex(preset.commands[index].address, address + 2);
    formatHex(preset.commands[index].value, value + 2);

    drawFieldRow(target, "LABEL", label, Editor::FieldLabelTop);
    drawFieldRow(target, "ADDRESS", address, Editor::FieldAddressTop);
    drawFieldRow(target, "COMMAND", value, Editor::FieldValueTop);
    drawButton(
        target, "BACK", Editor::FieldBackLeft, Editor::FieldBackTop,
        Editor::FieldBackWidth, Editor::FieldBackHeight);
    drawButton(
        target, "LEARN", Editor::FieldLearnLeft, Editor::FieldBackTop,
        Editor::FieldLearnWidth, Editor::FieldBackHeight,
        true, false);
    drawStatus(target, editor.statusText(), 187);
  }

  void drawFieldRow(
      Arduino_GFX* target,
      const char* field,
      const char* value,
      int y) const {
    const int width = displayManager_.width() - 16;
    target->fillRoundRect(8, y, width, EditorRowHeight, 4,
                          colours_.buttonFill);
    target->drawRoundRect(8, y, width, EditorRowHeight, 4, colours_.ink);
    drawText(target, field, 16, y + 12, 1, colours_.muted);
    drawText(target, value, 130, y + 12, 1, colours_.ink);
  }

  template <typename Editor>
  void drawInputValueField(Arduino_GFX* target, const Editor& editor) const {
    target->fillRoundRect(8, 57, displayManager_.width() - 16, 22, 4,
                          colours_.buttonFill);
    target->drawRoundRect(8, 57, displayManager_.width() - 16, 22, 4,
                          colours_.ink);
    drawText(target, editor.inputText(), 14, 64, 1, colours_.ink);
  }

  template <typename Editor>
  void drawTextKeyboard(Arduino_GFX* target, const Editor& editor) const {
    static const char* alphaRows[] = {
      "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm.,-"
    };
    for (uint8_t row = 0; row < 4; ++row) {
      for (uint8_t column = 0; column < 10; ++column) {
        const int x = Editor::TextKeyboardX +
            column * (Editor::TextKeyWidth + Editor::TextKeyGapX);
        const int y = Editor::TextKeyboardY +
            row * (Editor::TextKeyHeight + Editor::TextKeyGapY);
        target->fillRoundRect(
            x, y, Editor::TextKeyWidth, Editor::TextKeyHeight, 3,
            colours_.buttonFill);
        target->drawRoundRect(
            x, y, Editor::TextKeyWidth, Editor::TextKeyHeight, 3,
            colours_.ink);
        char label[2] = {alphaRows[row][column], '\0'};
        if (editor.isShifted() && row > 0 &&
            label[0] >= 'a' && label[0] <= 'z') {
          label[0] = static_cast<char>(label[0] - ('a' - 'A'));
        }
        if (row == 2 && column == 9) {
          label[0] = '<';
        }
        drawCentered(
            target, label,
            RemoteControlLayout::Rect{
              x + 1, y + 1, Editor::TextKeyWidth - 2,
              Editor::TextKeyHeight - 2
            },
            1, colours_.ink);
      }
    }
  }

  template <typename Editor>
  void drawTextShiftButton(Arduino_GFX* target, const Editor& editor) const {
    drawButton(
        target, editor.isShifted() ? "SHIFT*" : "SHIFT",
        8, Editor::TextFunctionTop, 60, Editor::TextFunctionHeight);
  }

  template <typename Editor>
  void drawTextFunctionActions(Arduino_GFX* target, const Editor& editor) const {
    drawTextShiftButton(target, editor);
    drawButton(
        target, "SPACE", 74, Editor::TextFunctionTop,
        60, Editor::TextFunctionHeight);
    drawButton(
        target, "DELETE", 140, Editor::TextFunctionTop,
        60, Editor::TextFunctionHeight);
    drawButton(
        target, "CLEAR", 206, Editor::TextFunctionTop,
        106, Editor::TextFunctionHeight);
    drawButton(
        target, "CANCEL", 8, Editor::InputFooterTop, 148,
        Editor::InputFooterHeight);
    drawButton(
        target, "DONE", 164, Editor::InputFooterTop, 148,
        Editor::InputFooterHeight, true);
  }

  template <typename Editor>
  void drawTextInput(Arduino_GFX* target, Editor& editor) const {
    drawInputHeading(target, editor);
    drawInputValueField(target, editor);
    drawTextKeyboard(target, editor);
    drawTextFunctionActions(target, editor);
    drawStatus(target, editor.statusText(), 82);
  }

  template <typename Editor>
  void drawHexInput(Arduino_GFX* target, Editor& editor) const {
    drawInputHeading(target, editor);
    drawInputValueField(target, editor);

    static const char* hexRows[] = {
      "0123", "4567", "89AB", "CDEF"
    };
    for (uint8_t row = 0; row < 4; ++row) {
      for (uint8_t column = 0; column < 4; ++column) {
        const int x = Editor::HexKeyboardX +
            column * (Editor::HexKeyWidth + Editor::HexKeyGapX);
        const int y = Editor::HexKeyboardY +
            row * (Editor::HexKeyHeight + Editor::HexKeyGapY);
        target->fillRoundRect(
            x, y, Editor::HexKeyWidth, Editor::HexKeyHeight, 3,
            colours_.buttonFill);
        target->drawRoundRect(
            x, y, Editor::HexKeyWidth, Editor::HexKeyHeight, 3,
            colours_.ink);
        char label[2] = {hexRows[row][column], '\0'};
        drawCentered(
            target, label,
            RemoteControlLayout::Rect{
              x + 1, y + 1, Editor::HexKeyWidth - 2,
              Editor::HexKeyHeight - 2
            },
            1, colours_.ink);
      }
    }

    drawButton(
        target, "DELETE", 8, Editor::HexFunctionTop,
        148, Editor::HexFunctionHeight);
    drawButton(
        target, "CLEAR", 164, Editor::HexFunctionTop,
        148, Editor::HexFunctionHeight);
    drawButton(
        target, "CANCEL", 8, Editor::InputFooterTop, 148,
        Editor::InputFooterHeight);
    drawButton(
        target, "DONE", 164, Editor::InputFooterTop, 148,
        Editor::InputFooterHeight, true);
    drawStatus(target, editor.statusText(), 82);
  }

  template <typename Editor>
  void drawLearningPage(Arduino_GFX* target, const Editor& editor) const {
    // Update only the learning content and leave the shared header untouched.
    target->fillRect(
        8, 46, displayManager_.width() - 16, 151, colours_.background);

    const typename Editor::LearningState state = editor.learningState();
    const char* heading = "READY TO CAPTURE";
    const char* detail = "PRESS RETRY TO START";
    bool captured = false;

    switch (state) {
      case Editor::LearningState::Listening:
        heading = "LISTENING FOR NEC";
        detail = "PRESS A BUTTON ON THE";
        drawCentered(
            target, detail,
            RemoteControlLayout::Rect{12, 82, displayManager_.width() - 24, 20},
            1, colours_.muted);
        drawCentered(
            target, "ORIGINAL REMOTE",
            RemoteControlLayout::Rect{12, 103, displayManager_.width() - 24, 20},
            1, colours_.muted);
        drawCentered(
            target, "CAPTURE ENDS AFTER 8 SECONDS",
            RemoteControlLayout::Rect{12, 132, displayManager_.width() - 24, 18},
            1, colours_.muted);
        break;

      case Editor::LearningState::Captured: {
        heading = "NEC FRAME CAPTURED";
        char address[16] = {};
        char command[16] = {};
        formatHex(editor.learnedAddress(), address);
        formatHex(editor.learnedValue(), command);
        drawCentered(
            target, "ADDRESS",
            RemoteControlLayout::Rect{22, 88, 90, 18},
            1, colours_.muted);
        drawCentered(
            target, address,
            RemoteControlLayout::Rect{112, 88, 174, 18},
            2, colours_.ink);
        drawCentered(
            target, "COMMAND",
            RemoteControlLayout::Rect{22, 120, 90, 18},
            1, colours_.muted);
        drawCentered(
            target, command,
            RemoteControlLayout::Rect{112, 120, 174, 18},
            2, colours_.ink);
        captured = true;
        break;
      }

      case Editor::LearningState::TimedOut:
        heading = "CAPTURE TIMED OUT";
        detail = "NO SIGNAL RECEIVED";
        break;

      case Editor::LearningState::NoValidFrame:
        heading = "NO VALID NEC FRAME";
        detail = "TRY AGAIN OR CANCEL";
        break;

      case Editor::LearningState::Error:
        heading = "RECEIVER ERROR";
        detail = "CHECK RECEIVER WIRING";
        break;

      case Editor::LearningState::Unconfigured:
        heading = "RECEIVER NOT CONFIGURED";
        detail = "SET THE INPUT GPIO FIRST";
        break;

      case Editor::LearningState::Idle:
      default:
        break;
    }

    drawCentered(
        target, heading,
        RemoteControlLayout::Rect{12, 53, displayManager_.width() - 24, 22},
        1, colours_.ink);

    if (!captured && state != Editor::LearningState::Listening) {
      drawCentered(
          target, detail,
          RemoteControlLayout::Rect{12, 94, displayManager_.width() - 24, 20},
          1, colours_.muted);
    }

    const bool canRetry =
        state != Editor::LearningState::Listening &&
        state != Editor::LearningState::Unconfigured;

    drawButton(
        target, "USE",
        Editor::LearningUseLeft, Editor::LearningActionTop,
        Editor::LearningActionWidth, Editor::LearningActionHeight,
        true, !captured);
    drawButton(
        target, state == Editor::LearningState::Listening ? "WAIT" : "RETRY",
        Editor::LearningRetryLeft, Editor::LearningActionTop,
        Editor::LearningActionWidth, Editor::LearningActionHeight,
        false, !canRetry);
    drawButton(
        target, "CANCEL",
        Editor::LearningCancelLeft, Editor::LearningActionTop,
        Editor::LearningActionWidth, Editor::LearningActionHeight);
  }

  template <typename Editor>
  void drawInputHeading(Arduino_GFX* target, const Editor& editor) const {
    const char* label = "VALUE";
    switch (editor.field()) {
      case Editor::Field::PresetName: label = "NEW PRESET NAME"; break;
      case Editor::Field::CommandLabel: label = "BUTTON LABEL"; break;
      case Editor::Field::CommandAddress: label = "NEC ADDRESS (HEX)"; break;
      case Editor::Field::CommandValue: label = "NEC COMMAND (HEX)"; break;
      case Editor::Field::None:
      default: break;
    }
    drawText(target, label, 10, 43, 1, colours_.ink);
  }

  static void formatHex(uint16_t value, char output[5]) {
    static const char digits[] = "0123456789ABCDEF";
    for (int index = 3; index >= 0; --index) {
      output[index] = digits[value & 0x0F];
      value = static_cast<uint16_t>(value >> 4);
    }
    output[4] = '\0';
  }

  enum {
    EditorRowHeight = 34
  };
};

#endif  // ESP32_GADGET_REMOTE_PRESET_EDITOR_RENDERER_H
