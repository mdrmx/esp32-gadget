#ifndef ESP32_GADGET_REMOTE_CONTROL_RENDERER_H
#define ESP32_GADGET_REMOTE_CONTROL_RENDERER_H

#include <Arduino.h>
#include <Arduino_GFX_Library.h>

#include "../apps/remote/RemoteControlLayout.h"
#include "../services/RemoteCommandCatalog.h"
#include "../hardware/DisplayManager.h"
#include "Typography.h"

// Draws the 15 captured remote buttons below the platform-owned shared header.
// The renderer owns no command data, touch state or IR hardware.
class RemoteControlRenderer {
 public:
  typedef const char* (*CommandLabelProvider)(uint8_t commandIndex);

  struct Colours {
    uint16_t background;
    uint16_t buttonFill;
    uint16_t ink;
    uint16_t selected;
  };

  RemoteControlRenderer(
      DisplayManager& displayManager,
      const Colours& colours)
      : displayManager_(displayManager),
        colours_(colours) {}

  void draw(
      uint8_t highlightedCommandIndex,
      bool highlightActive,
      CommandLabelProvider labelProvider = nullptr) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) {
      return;
    }

    target->fillRect(
        0, HeaderBottom, displayManager_.width(),
        displayManager_.height() - HeaderBottom,
        colours_.background);

    for (uint8_t index = 0;
         index < RemoteCommandCatalog::Count;
         ++index) {
      const bool highlighted =
          highlightActive && index == highlightedCommandIndex;
      drawButton(target, index, highlighted, labelProvider);
    }
  }

  // The preset editor affordance sits below the 3x5 command grid. It is
  // deliberately outside every command hit target.
  void drawPresetFooter(const char* presetName) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) {
      return;
    }

    const int footerTop = RemoteControlLayout::PresetEditorTop;
    const int footerHeight = RemoteControlLayout::PresetEditorHeight;
    target->fillRect(
        0, footerTop, displayManager_.width(),
        displayManager_.height() - footerTop, colours_.background);

    target->fillRoundRect(8, footerTop, 214, footerHeight, 4,
                          colours_.buttonFill);
    target->drawRoundRect(8, footerTop, 214, footerHeight, 4,
                          colours_.ink);
    RemoteControlLayout::Rect presetBounds = {
      12, footerTop + 1, 206, footerHeight - 2
    };
    drawCenteredLabel(
        target,
        presetName != nullptr ? presetName : "Unavailable",
        presetBounds,
        colours_.ink);

    target->fillRoundRect(
        RemoteControlLayout::PresetEditorLeft,
        footerTop,
        RemoteControlLayout::PresetEditorWidth,
        footerHeight,
        4,
        colours_.selected);
    target->drawRoundRect(
        RemoteControlLayout::PresetEditorLeft,
        footerTop,
        RemoteControlLayout::PresetEditorWidth,
        footerHeight,
        4,
        colours_.ink);
    RemoteControlLayout::Rect settingsBounds = {
      RemoteControlLayout::PresetEditorLeft + 2,
      footerTop + 1,
      RemoteControlLayout::PresetEditorWidth - 4,
      footerHeight - 2
    };
    drawCenteredLabel(target, "SETTINGS", settingsBounds, colours_.ink);
  }

  // Update only the previous and current button states. The shared header and
  // every unrelated button remain untouched; there is no command-status footer.
  void updateSelection(
      uint8_t previousCommandIndex,
      bool hadPreviousHighlight,
      uint8_t highlightedCommandIndex,
      bool highlightActive,
      CommandLabelProvider labelProvider = nullptr) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) {
      return;
    }

    if (hadPreviousHighlight) {
      drawButton(target, previousCommandIndex, false, labelProvider);
    }

    if (highlightActive) {
      drawButton(target, highlightedCommandIndex, true, labelProvider);
    }
  }

 private:
  enum {
    HeaderBottom = 38,
    ButtonRadius = 5
  };

  DisplayManager& displayManager_;
  Colours colours_;

  void drawButton(
      Arduino_GFX* target,
      uint8_t index,
      bool highlighted,
      CommandLabelProvider labelProvider) const {
    if (target == nullptr) {
      return;
    }

    RemoteControlLayout::Rect bounds;
    if (!RemoteControlLayout::buttonBounds(
            index,
            displayManager_.width(),
            displayManager_.height(),
            bounds)) {
      return;
    }

    const uint16_t fill =
        highlighted ? colours_.selected : colours_.buttonFill;
    target->fillRoundRect(
        bounds.x, bounds.y, bounds.width, bounds.height,
        ButtonRadius, fill);
    target->drawRoundRect(
        bounds.x, bounds.y, bounds.width, bounds.height,
        ButtonRadius, colours_.ink);

    const RemoteCommand* command = RemoteCommandCatalog::get(index);
    const char* label = labelProvider != nullptr
        ? labelProvider(index)
        : nullptr;
    if (label == nullptr && command != nullptr) {
      label = command->label;
    }
    if (label != nullptr) {
      drawCenteredLabel(target, label, bounds, colours_.ink);
    }
  }

  static void drawCenteredLabel(
      Arduino_GFX* target,
      const char* label,
      const RemoteControlLayout::Rect& bounds,
      uint16_t colour) {
    if (target == nullptr || label == nullptr) {
      return;
    }

    target->setTextSize(Typography::resolveSize(1));
    target->setTextColor(colour);
    int16_t x1 = 0;
    int16_t y1 = 0;
    uint16_t textWidth = 0;
    uint16_t textHeight = 0;
    target->getTextBounds(
        label, 0, 0, &x1, &y1, &textWidth, &textHeight);

    int cursorX = 0;
    int cursorY = 0;
    RemoteControlLayout::centeredTextCursor(
        bounds,
        static_cast<int>(textWidth),
        static_cast<int>(textHeight),
        x1,
        y1,
        cursorX,
        cursorY);
    target->setCursor(cursorX, cursorY);
    target->print(label);
  }
};

#endif  // ESP32_GADGET_REMOTE_CONTROL_RENDERER_H
