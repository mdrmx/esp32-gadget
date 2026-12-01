#ifndef ESP32_GADGET_REMOTE_CONTROL_RENDERER_H
#define ESP32_GADGET_REMOTE_CONTROL_RENDERER_H

#include <Arduino.h>
#include <stdio.h>
#include <Arduino_GFX_Library.h>

#include "../apps/remote/RemoteControlLayout.h"
#include "../services/RemoteCommandCatalog.h"
#include "../hardware/DisplayManager.h"
#include "TextRenderer.h"

// Draws the 15 captured remote buttons below the platform-owned shared header.
// The renderer owns no command data, touch state or IR hardware.
class RemoteControlRenderer {
 public:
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
      uint8_t lastCommandIndex,
      bool hasLastCommand,
      bool lastSendSucceeded,
      bool serviceReady) const {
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
      const bool selected =
          hasLastCommand && lastSendSucceeded &&
          index == lastCommandIndex;
      drawButton(target, index, selected);
    }

    drawStatus(
        target,
        lastCommandIndex,
        hasLastCommand,
        lastSendSucceeded,
        serviceReady);
  }

  // Update only the two button states that may have changed and the compact
  // status strip. The shared header and all other pixels remain untouched.
  void updateSelection(
      uint8_t previousCommandIndex,
      bool hadPreviousCommand,
      uint8_t lastCommandIndex,
      bool hasLastCommand,
      bool lastSendSucceeded,
      bool serviceReady) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) {
      return;
    }

    if (hadPreviousCommand) {
      drawButton(target, previousCommandIndex, false);
    }

    if (hasLastCommand) {
      drawButton(
          target,
          lastCommandIndex,
          lastSendSucceeded);
    }

    drawStatus(
        target,
        lastCommandIndex,
        hasLastCommand,
        lastSendSucceeded,
        serviceReady);
  }

 private:
  enum {
    HeaderBottom = 38,
    ButtonRadius = 5,
    StatusTop = RemoteControlLayout::FooterTop
  };

  DisplayManager& displayManager_;
  Colours colours_;

  void drawButton(
      Arduino_GFX* target,
      uint8_t index,
      bool selected) const {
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
        selected ? colours_.selected : colours_.buttonFill;
    target->fillRoundRect(
        bounds.x, bounds.y, bounds.width, bounds.height,
        ButtonRadius, fill);
    target->drawRoundRect(
        bounds.x, bounds.y, bounds.width, bounds.height,
        ButtonRadius, colours_.ink);

    const RemoteCommand* command = RemoteCommandCatalog::get(index);
    if (command != nullptr) {
      drawCenteredLabel(target, command->label, bounds, colours_.ink);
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

    target->setTextSize(1);
    target->setTextColor(colour);
    int16_t x1 = 0;
    int16_t y1 = 0;
    uint16_t textWidth = 0;
    uint16_t textHeight = 0;
    target->getTextBounds(
        label, 0, 0, &x1, &y1, &textWidth, &textHeight);

    const int x =
        bounds.x + (bounds.width - static_cast<int>(textWidth)) / 2;
    const int y =
        bounds.y + (bounds.height - static_cast<int>(textHeight)) / 2;
    target->setCursor(x, y);
    target->print(label);
  }

  static void drawCenteredStatus(
      Arduino_GFX* target,
      const char* message,
      int y,
      int displayWidth,
      uint16_t colour) {
    if (target == nullptr || message == nullptr) {
      return;
    }

    target->setTextSize(1);
    target->setTextColor(colour);
    int16_t x1 = 0;
    int16_t y1 = 0;
    uint16_t textWidth = 0;
    uint16_t textHeight = 0;
    target->getTextBounds(
        message, 0, 0, &x1, &y1, &textWidth, &textHeight);

    const int x = (displayWidth - static_cast<int>(textWidth)) / 2;
    target->setCursor(x, y + (12 - static_cast<int>(textHeight)) / 2);
    target->print(message);
  }

  void drawStatus(
      Arduino_GFX* target,
      uint8_t lastCommandIndex,
      bool hasLastCommand,
      bool lastSendSucceeded,
      bool serviceReady) const {
    // Clear only the footer/status strip before writing the new message.
    target->fillRect(
        0,
        StatusTop - 5,
        displayManager_.width(),
        displayManager_.height() - (StatusTop - 5),
        colours_.background);

    char message[32];
    if (!serviceReady) {
      snprintf(message, sizeof(message), "IR SERVICE UNAVAILABLE");
    } else if (!hasLastCommand) {
      snprintf(message, sizeof(message), "TAP A BUTTON TO SEND");
    } else if (!lastSendSucceeded) {
      snprintf(message, sizeof(message), "TRANSMIT FAILED");
    } else {
      const RemoteCommand* command =
          RemoteCommandCatalog::get(lastCommandIndex);
      snprintf(
          message, sizeof(message), "SENT: %s",
          command != nullptr ? command->label : "COMMAND");
    }

    target->drawFastHLine(
        SideMargin, StatusTop - 3,
        displayManager_.width() - SideMargin * 2,
        colours_.ink);
    drawCenteredStatus(
        target, message, StatusTop,
        displayManager_.width(), colours_.ink);
  }

  enum {
    SideMargin = 8
  };
};

#endif  // ESP32_GADGET_REMOTE_CONTROL_RENDERER_H
