#include <stdio.h>
#include <stdlib.h>

#include "../../src/hardware/DisplayManager.h"
#include "../../src/ui/TextRenderer.h"
#include "../../src/ui/HeaderRenderer.h"
#include "../../src/ui/SettingsRenderer.h"
#include "../../src/services/DeviceSettingsStore.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

class EmptyStorage {
 public:
  bool read(uint8_t*, size_t, size_t& length) {
    length = 0;
    return true;
  }
  bool write(const uint8_t*, size_t) { return true; }
};

int main() {
  DisplayManager displayManager;
  CHECK(displayManager.begin());
  TextRenderer textRenderer(displayManager);
  HeaderRenderer headerRenderer(displayManager, textRenderer);
  const SettingsRenderer::Colours colours = {
    0xFF9C, 0xFF9C, 0x28C1, 0x28C1, 0xD303, 0xF56A
  };
  SettingsRenderer renderer(
      displayManager, headerRenderer, textRenderer, colours);
  const DeviceSettings settings =
      DeviceSettingsStore<EmptyStorage>::defaultSettings();
  Arduino_GFX* target = displayManager.target();
  CHECK(target != nullptr);

  renderer.draw(
      SettingsLayout::Page::Display, String("12:34"), settings,
      1, "", false, String("Connected to Wi-Fi"), 72);
  CHECK(target->fillScreenCount == 1);
  CHECK(target->fillRoundRectCount >= 9);
  CHECK(target->drawRoundRectCount >= 9);
  CHECK(target->printCount > 0);

  renderer.draw(
      SettingsLayout::Page::Text, String("12:34"), settings,
      0, "", false, String("Connected to Wi-Fi"), 72);
  CHECK(target->fillScreenCount == 2);

  renderer.draw(
      SettingsLayout::Page::Network, String("12:34"), settings,
      0, "", false, String("Not connected"), 72);
  CHECK(target->fillScreenCount == 3);

  // Tab/page updates clear only the body region and preserve the shared header.
  renderer.drawUpdate(
      SettingsLayout::Page::Display, settings, 1, "Saved", false,
      SettingsLayout::Action::ManualUp, false,
      String("Connected to Wi-Fi"), 72);
  CHECK(target->fillScreenCount == 3);
  CHECK(target->fillRectCount > 0);

  renderer.drawUpdate(
      SettingsLayout::Page::Text, settings, 1, "", false,
      SettingsLayout::Action::TextLarge, true,
      String("Connected to Wi-Fi"), 72);
  CHECK(target->fillScreenCount == 3);

  renderer.drawUpdate(
      SettingsLayout::Page::Network, settings, 1, "", false,
      SettingsLayout::Action::None, true,
      String("Not connected"), 72);
  CHECK(target->fillScreenCount == 3);

  // The direct Network tab page has status/help text, not an intermediate
  // "Open Wi-Fi settings" button.
  bool hasOpenButton = false;
  for (int i = 0; i < target->printCount && i < Arduino_GFX::MAX_RECORDED_PRINTS; ++i) {
    if (target->printedText[i] == String("OPEN WI-FI SETTINGS")) {
      hasOpenButton = true;
    }
  }
  CHECK(!hasOpenButton);
  puts("SettingsRenderer tests passed.");
  return EXIT_SUCCESS;
}
