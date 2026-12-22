#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stdio.h>

#include "../apps/settings/SettingsLayout.h"
#include "../hardware/DisplayManager.h"
#include "../services/DeviceSettingsStore.h"
#include "HeaderRenderer.h"
#include "TextRenderer.h"
#include "Typography.h"

// Presentation-only Settings renderer. Full composition is reserved for app
// entry/resume; ordinary taps repaint only the affected control or page body.
class SettingsRenderer {
 public:
  struct Colours {
    uint16_t background;
    uint16_t panel;
    uint16_t ink;
    uint16_t muted;
    uint16_t accent;
    uint16_t selected;
  };

  SettingsRenderer(
      DisplayManager& displayManager,
      HeaderRenderer& headerRenderer,
      TextRenderer& textRenderer,
      const Colours& colours)
      : displayManager_(displayManager),
        headerRenderer_(headerRenderer),
        textRenderer_(textRenderer),
        colours_(colours) {}

  void drawBrightnessStatus(uint8_t currentBrightnessPercent) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) return;
    target->fillRect(118, SettingsLayout::DisplayRowTop + 2,
                     66, SettingsLayout::DisplayRowHeight - 4,
                     colours_.background);
    char statusText[12] = {};
    snprintf(statusText, sizeof(statusText), "OUT %u%%",
             static_cast<unsigned>(currentBrightnessPercent));
    textRenderer_.drawText(
        statusText, 122, SettingsLayout::DisplayRowTop + 7,
        1, colours_.ink);
  }

  void draw(
      SettingsLayout::Page page,
      const String& clock,
      const DeviceSettings& settings,
      uint8_t storageStatus,
      const char* message,
      bool resetConfirmation,
      const String& networkStatus,
      uint8_t currentBrightnessPercent) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) return;

    target->fillScreen(colours_.background);
    headerRenderer_.draw(
        "Settings", clock, colours_.background, colours_.ink, colours_.ink);
    drawTabs(page);
    drawPageContent(page, settings, storageStatus, message,
                    resetConfirmation, networkStatus,
                    currentBrightnessPercent);
  }

  // Incremental path for SettingsApp interactions. A page change preserves
  // the shared header and redraws only the area below it. A control change
  // updates only the selected row/card plus the compact feedback line.
  void drawUpdate(
      SettingsLayout::Page page,
      const DeviceSettings& settings,
      uint8_t storageStatus,
      const char* message,
      bool resetConfirmation,
      SettingsLayout::Action action,
      bool pageChanged,
      const String& networkStatus,
      uint8_t currentBrightnessPercent) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) return;

    if (pageChanged) {
      target->fillRect(
          0, SettingsLayout::HeaderHeight, displayManager_.width(),
          displayManager_.height() - SettingsLayout::HeaderHeight,
          colours_.background);
      drawTabs(page);
      drawPageContent(page, settings, storageStatus, message,
                      resetConfirmation, networkStatus,
                      currentBrightnessPercent);
      return;
    }

    switch (page) {
      case SettingsLayout::Page::Display:
        drawMessage(message, storageStatus);
        drawDisplayUpdate(
            settings, storageStatus, resetConfirmation, action,
            currentBrightnessPercent);
        break;
      case SettingsLayout::Page::Text:
        target->fillRect(
            8, 69, displayManager_.width() - 16,
            displayManager_.height() - 69, colours_.background);
        drawMessage(message, storageStatus);
        drawTextPage(settings);
        break;
      case SettingsLayout::Page::Network:
        target->fillRect(
            8, 69, displayManager_.width() - 16,
            displayManager_.height() - 69, colours_.background);
        drawMessage(message, storageStatus);
        drawNetworkPage(networkStatus);
        break;
    }
  }

 private:
  DisplayManager& displayManager_;
  HeaderRenderer& headerRenderer_;
  TextRenderer& textRenderer_;
  Colours colours_;

  void drawPageContent(
      SettingsLayout::Page page,
      const DeviceSettings& settings,
      uint8_t storageStatus,
      const char* message,
      bool resetConfirmation,
      const String& networkStatus,
      uint8_t currentBrightnessPercent) const {
    drawMessage(message, storageStatus);
    switch (page) {
      case SettingsLayout::Page::Display:
        drawDisplayPage(
            settings, storageStatus, resetConfirmation,
            currentBrightnessPercent);
        break;
      case SettingsLayout::Page::Text:
        drawTextPage(settings);
        break;
      case SettingsLayout::Page::Network:
        drawNetworkPage(networkStatus);
        break;
    }
  }

  void drawMessage(const char* message, uint8_t storageStatus) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) return;
    target->fillRect(
        8, 69, displayManager_.width() - 16, 9, colours_.background);
    if (message != nullptr && message[0] != '\0') {
      textRenderer_.drawText(message, 10, 69, 1, colours_.accent);
    } else if (storageStatus == 5 || storageStatus == 6 ||
               storageStatus == 4) {
      const char* warning = storageStatus == 6
          ? "Stored settings need migration"
          : (storageStatus == 5 ? "Stored settings are invalid"
                                : "Settings storage unavailable");
      textRenderer_.drawText(warning, 10, 69, 1, colours_.accent);
    }
  }

  void drawTabs(SettingsLayout::Page selected) const {
    for (uint8_t index = 0; index < 3; ++index) {
      const int x = SettingsLayout::TabLeft +
          index * (SettingsLayout::TabWidth + SettingsLayout::TabGap);
      const bool active = static_cast<uint8_t>(selected) == index;
      drawButton(
          index == 0 ? "DISPLAY" : (index == 1 ? "TEXT" : "NETWORK"),
          x, SettingsLayout::TabTop,
          SettingsLayout::TabWidth, SettingsLayout::TabHeight,
          active ? colours_.selected : colours_.background,
          colours_.ink);
    }
  }

  void drawDisplayPage(
      const DeviceSettings& settings,
      uint8_t storageStatus,
      bool resetConfirmation,
      uint8_t currentBrightnessPercent) const {
    for (uint8_t row = 0; row < 5; ++row) {
      drawDisplayRow(row, settings, currentBrightnessPercent);
    }
    drawResetButton(storageStatus, resetConfirmation);
  }

  void drawDisplayUpdate(
      const DeviceSettings& settings,
      uint8_t storageStatus,
      bool resetConfirmation,
      SettingsLayout::Action action,
      uint8_t currentBrightnessPercent) const {
    if (action == SettingsLayout::Action::None ||
        action == SettingsLayout::Action::ResetDefaults) {
      // Recovery and reset feedback can change both the settings and the
      // availability label, so repaint the Display body without touching the
      // header, tabs, or the other screen regions.
      Arduino_GFX* target = displayManager_.target();
      if (target == nullptr) return;
      target->fillRect(
          8, SettingsLayout::DisplayRowTop,
          displayManager_.width() - 16,
          SettingsLayout::ResetTop - SettingsLayout::DisplayRowTop +
              SettingsLayout::ResetHeight,
          colours_.background);
      drawDisplayPage(
          settings, storageStatus, resetConfirmation,
          currentBrightnessPercent);
      return;
    }

    const int row = displayRowForAction(action);
    if (row >= 0) {
      drawDisplayRow(
          static_cast<uint8_t>(row), settings, currentBrightnessPercent);
    }
  }

  static int displayRowForAction(SettingsLayout::Action action) {
    switch (action) {
      case SettingsLayout::Action::ModeManual:
      case SettingsLayout::Action::ModeAutomatic:
        return 0;
      case SettingsLayout::Action::ManualDown:
      case SettingsLayout::Action::ManualUp:
        return 1;
      case SettingsLayout::Action::MinimumDown:
      case SettingsLayout::Action::MinimumUp:
        return 2;
      case SettingsLayout::Action::MaximumDown:
      case SettingsLayout::Action::MaximumUp:
        return 3;
      case SettingsLayout::Action::TimeoutPrevious:
      case SettingsLayout::Action::TimeoutNext:
        return 4;
      default:
        return -1;
    }
  }

  void drawDisplayRow(
      uint8_t row,
      const DeviceSettings& settings,
      uint8_t currentBrightnessPercent) const {
    if (row > 4) return;
    const int top = SettingsLayout::DisplayRowTop +
        row * SettingsLayout::DisplayRowStep;

    if (row == 0) {
      drawRow(top, "Brightness mode");
      drawBrightnessStatus(currentBrightnessPercent);
      drawButton(
          "AUTO", 186, top + 1, 58, 21,
          settings.brightnessMode == DeviceSettings::BrightnessMode::Automatic
              ? colours_.selected : colours_.background,
          colours_.ink);
      drawButton(
          "MANUAL", 250, top + 1, 62, 21,
          settings.brightnessMode == DeviceSettings::BrightnessMode::Manual
              ? colours_.selected : colours_.background,
          colours_.ink);
      return;
    }

    switch (row) {
      case 1:
        drawStepperRow(top, "Manual brightness",
                       percentage(settings.manualBrightnessPercent));
        break;
      case 2:
        drawStepperRow(top, "Automatic minimum",
                       percentage(settings.minimumAutomaticBrightnessPercent));
        break;
      case 3:
        drawStepperRow(top, "Automatic maximum",
                       percentage(settings.maximumAutomaticBrightnessPercent));
        break;
      case 4:
        drawStepperRow(top, "Idle blackout",
                       timeoutLabel(settings.displayInactivityTimeoutMs));
        break;
    }
  }

  void drawResetButton(
      uint8_t storageStatus,
      bool resetConfirmation) const {
    const bool needsRecovery = storageStatus == 4 ||
        storageStatus == 5 || storageStatus == 6;
    drawButton(
        needsRecovery ? (resetConfirmation ? "CONFIRM RESTORE" : "RESTORE DEFAULTS")
                      : (resetConfirmation ? "CONFIRM RESET" : "RESET SETTINGS"),
        SettingsLayout::ResetLeft, SettingsLayout::ResetTop,
        SettingsLayout::ResetWidth, SettingsLayout::ResetHeight,
        resetConfirmation ? colours_.selected : colours_.background,
        colours_.ink);
    textRenderer_.drawText(
        "Tap reset again to confirm", 154, 222, 1, colours_.muted);
  }

  void drawTextPage(const DeviceSettings& settings) const {
    textRenderer_.drawCenteredText("GLOBAL TEXT SCALE", 80, 1, colours_.ink);
    const char* labels[3] = {"SMALL", "STANDARD", "LARGE"};
    for (uint8_t index = 0; index < 3; ++index) {
      const int x = SettingsLayout::TabLeft +
          index * (96 + SettingsLayout::TabGap);
      const bool active = static_cast<uint8_t>(settings.textScale) == index;
      Arduino_GFX* target = displayManager_.target();
      if (target == nullptr) return;
      target->fillRoundRect(
          x, SettingsLayout::TextChoiceTop, 96,
          SettingsLayout::TextChoiceHeight, 4,
          active ? colours_.selected : colours_.background);
      target->drawRoundRect(
          x, SettingsLayout::TextChoiceTop, 96,
          SettingsLayout::TextChoiceHeight, 4, colours_.ink);
      const char* label = labels[index];
      const int labelWidth = textRenderer_.measureTextWidth(label, 1);
      textRenderer_.drawText(
          label, x + (96 - labelWidth) / 2,
          SettingsLayout::TextChoiceTop + 7, 1, colours_.ink);
      // Keep each preview at its own absolute sample size so changing
      // the active scale does not distort the three choices being compared.
      target->setFont(nullptr);
      target->setTextSize(static_cast<uint8_t>(index + 1));
      target->setTextColor(colours_.ink);
      int16_t x1 = 0;
      int16_t y1 = 0;
      uint16_t sampleWidth = 0;
      uint16_t sampleHeight = 0;
      target->getTextBounds(
          "Aa", 0, 0, &x1, &y1, &sampleWidth, &sampleHeight);
      target->setCursor(
          x + (96 - static_cast<int>(sampleWidth)) / 2,
          SettingsLayout::TextChoiceTop + 30);
      target->print("Aa");
    }
    // Restore the selected device typeface after fixed-size comparison samples.
    Typography::apply(target, 1);
    textRenderer_.drawCenteredText(
        "Applies across Weather, Maps and Remote.", 171, 1, colours_.muted);
    textRenderer_.drawCenteredText(
        "Layout adapts to the selected scale.", 185, 1,
        colours_.muted);
  }

  void drawNetworkPage(const String& networkStatus) const {
    textRenderer_.drawText("WI-FI SETTINGS", 12, 84, 2, colours_.ink);
    textRenderer_.drawWrappedCenteredText(
        networkStatus.length() > 0 ? networkStatus : "Wi-Fi settings closed",
        displayManager_.width() / 2,
        displayManager_.width() - 32,
        111, 1, colours_.muted);
    textRenderer_.drawCenteredText(
        "Tap NETWORK to reopen Wi-Fi settings.", 178, 1, colours_.muted);
    textRenderer_.drawCenteredText(
        "Saved profiles and credentials stay separate.", 193, 1,
        colours_.muted);
  }

  void drawRow(int top, const char* label) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) return;
    target->fillRoundRect(
        8, top, displayManager_.width() - 16,
        SettingsLayout::DisplayRowHeight, 4, colours_.background);
    target->drawRoundRect(
        8, top, displayManager_.width() - 16,
        SettingsLayout::DisplayRowHeight, 4, colours_.ink);
    textRenderer_.drawText(label, 15, top + 7, 1, colours_.ink);
  }

  void drawStepperRow(
      int top, const char* label, const String& value) const {
    drawRow(top, label);
    textRenderer_.drawCenteredText(value, top + 8, 1, colours_.ink);
    drawButton(
        "-", SettingsLayout::StepperMinusLeft, top + 1,
        SettingsLayout::StepperButtonWidth,
        SettingsLayout::StepperButtonHeight,
        colours_.background, colours_.ink);
    drawButton(
        "+", SettingsLayout::StepperPlusLeft, top + 1,
        SettingsLayout::StepperButtonWidth,
        SettingsLayout::StepperButtonHeight,
        colours_.background, colours_.ink);
  }

  void drawButton(
      const char* label,
      int x, int y, int width, int height,
      uint16_t fill, uint16_t ink) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) return;
    target->fillRoundRect(x, y, width, height, 4, fill);
    target->drawRoundRect(x, y, width, height, 4, ink);

    const char* text = label != nullptr ? label : "";
    const int measuredWidth = textRenderer_.measureTextWidth(text, 1);
    const int measuredHeight = textRenderer_.measureTextHeight(text, 1);
    textRenderer_.drawText(
        text,
        x + (width - measuredWidth) / 2,
        y + (height - measuredHeight) / 2,
        1, ink);
  }

  static String percentage(uint8_t value) {
    return String(static_cast<unsigned int>(value)) + "%";
  }

  static String timeoutLabel(uint32_t milliseconds) {
    if (milliseconds == 0) return "OFF";
    const uint32_t seconds = milliseconds / 1000UL;
    if (seconds < 60) {
      return String(static_cast<unsigned long>(seconds)) + "s";
    }
    return String(static_cast<unsigned long>(seconds / 60UL)) + "m";
  }
};
