#pragma once

#include <stdint.h>

// Shared 320x240 Settings layout geometry. The app and renderer use the same
// bounds so every visible control has one matching hit target.
class SettingsLayout {
 public:
  enum class Page : uint8_t {
    Display = 0,
    Text = 1,
    Network = 2
  };

  enum class Action : uint8_t {
    None = 0,
    ModeManual,
    ModeAutomatic,
    ManualDown,
    ManualUp,
    MinimumDown,
    MinimumUp,
    MaximumDown,
    MaximumUp,
    TimeoutPrevious,
    TimeoutNext,
    ResetDefaults,
    TextSmall,
    TextStandard,
    TextLarge,
    OpenNetwork
  };

  enum {
    HeaderHeight = 36,
    TabTop = 42,
    TabHeight = 26,
    TabWidth = 96,
    TabGap = 8,
    TabLeft = 8,
    DisplayRowTop = 78,
    DisplayRowStep = 27,
    DisplayRowHeight = 23,
    StepperMinusLeft = 236,
    StepperPlusLeft = 272,
    StepperButtonWidth = 26,
    StepperButtonHeight = 21,
    ResetLeft = 8,
    ResetTop = 216,
    ResetWidth = 136,
    ResetHeight = 20,
    TextChoiceTop = 94,
    TextChoiceHeight = 56,
    NetworkButtonLeft = 16,
    NetworkButtonTop = 126,
    NetworkButtonWidth = 288,
    NetworkButtonHeight = 42
  };

  static bool pageAt(int x, int y, Page& page) {
    if (y < TabTop || y >= TabTop + TabHeight) return false;
    for (uint8_t index = 0; index < 3; ++index) {
      const int left = TabLeft +
          index * (TabWidth + TabGap);
      if (x >= left && x < left + TabWidth) {
        page = static_cast<Page>(index);
        return true;
      }
    }
    return false;
  }

  static Action displayActionAt(int x, int y) {
    if (inside(x, y, ResetLeft, ResetTop, ResetWidth, ResetHeight)) {
      return Action::ResetDefaults;
    }

    for (uint8_t row = 0; row < 5; ++row) {
      const int top = DisplayRowTop + row * DisplayRowStep;
      if (y < top || y >= top + DisplayRowHeight) continue;

      if (row == 0) {
        if (inside(x, y, 186, top + 1, 58, 21)) {
          return Action::ModeAutomatic;
        }
        if (inside(x, y, 250, top + 1, 62, 21)) {
          return Action::ModeManual;
        }
        return Action::None;
      }

      const int minusTop = top + 1;
      if (inside(x, y, StepperMinusLeft, minusTop,
                 StepperButtonWidth, StepperButtonHeight)) {
        switch (row) {
          case 1: return Action::ManualDown;
          case 2: return Action::MinimumDown;
          case 3: return Action::MaximumDown;
          case 4: return Action::TimeoutPrevious;
          default: return Action::None;
        }
      }
      if (inside(x, y, StepperPlusLeft, minusTop,
                 StepperButtonWidth, StepperButtonHeight)) {
        switch (row) {
          case 1: return Action::ManualUp;
          case 2: return Action::MinimumUp;
          case 3: return Action::MaximumUp;
          case 4: return Action::TimeoutNext;
          default: return Action::None;
        }
      }
      return Action::None;
    }
    return Action::None;
  }

  static Action textActionAt(int x, int y) {
    if (y < TextChoiceTop || y >= TextChoiceTop + TextChoiceHeight) {
      return Action::None;
    }
    const int choiceWidth = 96;
    for (uint8_t index = 0; index < 3; ++index) {
      const int left = TabLeft + index * (choiceWidth + TabGap);
      if (x >= left && x < left + choiceWidth) {
        return index == 0 ? Action::TextSmall
            : (index == 1 ? Action::TextStandard : Action::TextLarge);
      }
    }
    return Action::None;
  }

  static Action networkActionAt(int x, int y) {
    return inside(
        x, y, NetworkButtonLeft, NetworkButtonTop,
        NetworkButtonWidth, NetworkButtonHeight)
        ? Action::OpenNetwork : Action::None;
  }

 private:
  static bool inside(
      int x, int y, int left, int top, int width, int height) {
    return x >= left && x < left + width &&
        y >= top && y < top + height;
  }
};
