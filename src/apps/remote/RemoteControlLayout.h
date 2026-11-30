#ifndef ESP32_GADGET_REMOTE_CONTROL_LAYOUT_H
#define ESP32_GADGET_REMOTE_CONTROL_LAYOUT_H

#include <stdint.h>

#include "../../services/RemoteCommandCatalog.h"

// Display-size-independent hit geometry shared by the UI renderer and host
// tests. Commands are placed in a familiar directional cross where possible.
class RemoteControlLayout {
 public:
  struct Rect {
    int x;
    int y;
    int width;
    int height;

    bool contains(int pointX, int pointY) const {
      return pointX >= x && pointX < x + width &&
             pointY >= y && pointY < y + height;
    }
  };

  enum {
    SideMargin = 8,
    ColumnGap = 5,
    GridTop = 43,
    ButtonHeight = 30,
    RowGap = 4,
    FooterTop = 218,
    ColumnCount = 3,
    RowCount = 5
  };

  static bool buttonBounds(
      uint8_t commandIndex,
      int displayWidth,
      int displayHeight,
      Rect& output) {
    if (commandIndex >= RemoteCommandCatalog::Count ||
        displayWidth <= SideMargin * 2 + ColumnGap * 2 ||
        displayHeight <= GridTop) {
      return false;
    }

    uint8_t gridPosition = 0;
    if (!gridPositionForCommand(commandIndex, gridPosition)) {
      return false;
    }

    const int usableWidth =
        displayWidth - SideMargin * 2 - ColumnGap * (ColumnCount - 1);
    const int buttonWidth = usableWidth / ColumnCount;
    const int row = gridPosition / ColumnCount;
    const int column = gridPosition % ColumnCount;
    const int top = GridTop + row * (ButtonHeight + RowGap);

    if (top + ButtonHeight > displayHeight) {
      return false;
    }

    output.x = SideMargin + column * (buttonWidth + ColumnGap);
    output.y = top;
    output.width = buttonWidth;
    output.height = ButtonHeight;
    return true;
  }

  static bool commandAt(
      int x,
      int y,
      int displayWidth,
      int displayHeight,
      uint8_t& commandIndex) {
    for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
      Rect bounds;
      if (buttonBounds(i, displayWidth, displayHeight, bounds) &&
          bounds.contains(x, y)) {
        commandIndex = i;
        return true;
      }
    }
    return false;
  }

 private:
  static bool gridPositionForCommand(
      uint8_t commandIndex,
      uint8_t& gridPosition) {
    // Row 0: Power / Home / Exit
    // Row 1: Netflix / Amazon / Info
    // Row 2: Back / Up / Mute
    // Row 3: Left / OK / Right
    // Row 4: Volume Down / Down / Volume Up
    static const uint8_t commandByGridPosition[
        RemoteCommandCatalog::Count] = {
      0, 3, 5,
      1, 2, 6,
      4, 7, 12,
      9, 11, 10,
      14, 8, 13
    };

    for (uint8_t position = 0;
         position < RemoteCommandCatalog::Count;
         ++position) {
      if (commandByGridPosition[position] == commandIndex) {
        gridPosition = position;
        return true;
      }
    }
    return false;
  }
};

#endif  // ESP32_GADGET_REMOTE_CONTROL_LAYOUT_H
