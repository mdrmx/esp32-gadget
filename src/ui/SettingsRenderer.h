#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stdio.h>

#include "../apps/settings/SettingsLayout.h"
#include "../hardware/DisplayManager.h"
#include "../services/DeviceSettingsStore.h"
#include "HeaderRenderer.h"
#include "TextRenderer.h"

// Presentation-only Settings renderer. SettingsApp owns the page, controls and
// persistence; the platform owns the display, header, Wi-Fi modal and services.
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
    if (displayManager_.target() == nullptr) return;

    Arduino_GFX* target = displayManager_.target();
    target->fillScreen(colours_.background);
    headerRenderer_.draw(
        "Settings", clock, colours_.background, colours_.ink, colours_.ink);
    drawTabs(page);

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

 private:
  DisplayManager& displayManager_;
  HeaderRenderer& headerRenderer_;
  TextRenderer& textRenderer_;
  Colours colours_;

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
          active ? colours_.ink : colours_.ink);
    }
  }

  void drawDisplayPage(
      const DeviceSettings& settings,
      uint8_t storageStatus,
      bool resetConfirmation,
      uint8_t currentBrightnessPercent) const {
    const int rowTop = SettingsLayout::DisplayRowTop;
    drawRow(rowTop, "Brightness mode");
    drawBrightnessStatus(currentBrightnessPercent);
    drawButton(
        "AUTO", 186, rowTop + 1, 58, 21,
        settings.brightnessMode == DeviceSettings::BrightnessMode::Automatic
            ? colours_.selected : colours_.background,
        colours_.ink);
    drawButton(
        "MANUAL", 250, rowTop + 1, 62, 21,
        settings.brightnessMode == DeviceSettings::BrightnessMode::Manual
            ? colours_.selected : colours_.background,
        colours_.ink);

    drawStepperRow(
        rowTop + SettingsLayout::DisplayRowStep,
        "Manual brightness",
        percentage(settings.manualBrightnessPercent));
    drawStepperRow(
        rowTop + 2 * SettingsLayout::DisplayRowStep,
        "Automatic minimum",
        percentage(settings.minimumAutomaticBrightnessPercent));
    drawStepperRow(
        rowTop + 3 * SettingsLayout::DisplayRowStep,
        "Automatic maximum",
        percentage(settings.maximumAutomaticBrightnessPercent));
    drawStepperRow(
        rowTop + 4 * SettingsLayout::DisplayRowStep,
        "Idle blackout",
        timeoutLabel(settings.displayInactivityTimeoutMs));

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
    textRenderer_.drawCenteredText("GLOBAL TEXT SCALE", 75, 1, colours_.ink);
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
      const uint8_t sampleSize = static_cast<uint8_t>(index + 1);
      const int sampleWidth =
          textRenderer_.measureTextWidth("Aa", sampleSize);
      textRenderer_.drawText(
          "Aa", x + (96 - sampleWidth) / 2,
          SettingsLayout::TextChoiceTop + 30,
          sampleSize, colours_.ink);
    }
    textRenderer_.drawCenteredText(
        "Preference is saved now.", 171, 1, colours_.muted);
    textRenderer_.drawCenteredText(
        "Global renderer support is the next stage.", 185, 1,
        colours_.muted);
  }

  void drawNetworkPage(const String& networkStatus) const {
    textRenderer_.drawText("WI-FI", 12, 84, 2, colours_.ink);
    textRenderer_.drawWrappedCenteredText(
        networkStatus.length() > 0 ? networkStatus : "Use saved profiles and scan nearby networks",
        displayManager_.width() / 2,
        displayManager_.width() - 32,
        106, 1, colours_.muted);
    drawButton(
        "OPEN WI-FI SETTINGS",
        SettingsLayout::NetworkButtonLeft,
        SettingsLayout::NetworkButtonTop,
        SettingsLayout::NetworkButtonWidth,
        SettingsLayout::NetworkButtonHeight,
        colours_.selected, colours_.ink);
    textRenderer_.drawCenteredText(
        "Uses the existing network manager", 178, 1, colours_.muted);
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
