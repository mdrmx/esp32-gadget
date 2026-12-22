#include <stdio.h>
#include <stdlib.h>

#include "../../src/hardware/DisplayManager.h"
#include "../../src/ui/Typography.h"
#include "../../src/ui/TextRenderer.h"
#include "../../src/ui/WeatherMetricCardRenderer.h"
#include "../../src/ui/ForecastListItemRenderer.h"
#include "../../src/ui/RemoteControlRenderer.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

int main() {
  DisplayManager displayManager;
  CHECK(displayManager.begin());
  TextRenderer textRenderer(displayManager);
  Arduino_GFX* target = displayManager.target();
  CHECK(target != nullptr);

  Typography::setScale(Typography::Scale::Standard);
  Typography::apply(target, 2);
  CHECK(target->textFont == nullptr);
  CHECK(target->textSize == 2);
  CHECK(textRenderer.measureTextWidth("abc", 2) == 36);
  CHECK(textRenderer.measureTextHeight("abc", 2) == 16);
  CHECK(textRenderer.drawCenteredWeatherLine(
      "abc", 160, 20, 2, 0xFFFF) == 16);
  textRenderer.drawText("standard", 0, 0, 1, 0xFFFF);
  CHECK(target->printedSize[target->printCount - 1] == 1);
  CHECK(target->printedFont[target->printCount - 1] == nullptr);

  Typography::setScale(Typography::Scale::Small);
  Typography::apply(target, 2);
  CHECK(target->textFont != nullptr);
  const GFXfont* smallFont = target->textFont;
  CHECK(smallFont->first == 32);
  CHECK(smallFont->last == 255);
  CHECK(smallFont->yAdvance == 7);
  CHECK(smallFont->glyph['A' - 32].width == 4);
  CHECK(smallFont->glyph['A' - 32].height == 6);
  CHECK(smallFont->glyph['A' - 32].xAdvance == 5);
  CHECK(Typography::lineHeight(2) == 14);
  textRenderer.drawText("small body", 0, 10, 2, 0xFFFF);
  CHECK(target->printedSize[target->printCount - 1] == 2);
  CHECK(target->printedFont[target->printCount - 1] == smallFont);
  CHECK(textRenderer.measureTextWidth("abc", 2) == 28);
  CHECK(textRenderer.measureTextHeight("abc", 2) == 12);
  CHECK(textRenderer.drawCenteredWeatherLine(
      "abc", 160, 20, 2, 0xFFFF) == 14);

  Typography::setScale(Typography::Scale::Large);
  Typography::apply(target, 2);
  CHECK(target->textFont != nullptr);
  const GFXfont* largeFont = target->textFont;
  CHECK(largeFont->first == 32);
  CHECK(largeFont->last == 255);
  CHECK(largeFont->yAdvance == 9);
  CHECK(largeFont->glyph['A' - 32].width == 6);
  CHECK(largeFont->glyph['A' - 32].height == 8);
  CHECK(largeFont->glyph['A' - 32].xAdvance == 7);
  CHECK(Typography::lineHeight(2) == 18);
  textRenderer.drawText("large body", 0, 20, 1, 0xFFFF);
  CHECK(target->printedSize[target->printCount - 1] == 1);
  CHECK(target->printedFont[target->printCount - 1] == largeFont);
  CHECK(textRenderer.measureTextWidth("abc", 2) == 40);
  CHECK(textRenderer.measureTextHeight("abc", 2) == 16);
  CHECK(textRenderer.drawCenteredWeatherLine(
      "abc", 160, 20, 2, 0xFFFF) == 18);

  // Weather metric cards use direct Arduino_GFX calls rather than TextRenderer.
  const WeatherMetricCardRenderer::Colours metricColours = {
    0x0000, 0xFFFF, 0xFFFF, 0x07E0
  };
  WeatherMetricCardRenderer metricRenderer(metricColours);
  const int metricStart = target->printCount;
  metricRenderer.draw(
      target, "HUMIDITY", "65%", 0, 0, 160, 0, 100);
  CHECK(target->printedSize[metricStart] == 1);
  CHECK(target->printedFont[metricStart] == largeFont);
  CHECK(target->printedSize[metricStart + 1] == 2);
  CHECK(target->printedFont[metricStart + 1] == largeFont);

  // Forecast cards and Remote buttons also use direct drawing operations.
  const ForecastListItemRenderer::Colours forecastColours = {
    0x0000, 0xFFFF, 0xFFFF, 0x07E0, 0x7BEF, 0xF800
  };
  ForecastListItemRenderer forecastRenderer(displayManager, forecastColours);
  ForecastListItemRenderer::Item item;
  item.time = "12:00";
  item.description = "Clouds";
  item.temperature = 18.0f;
  item.feelsLike = 17.0f;
  item.rainProbability = 0.2f;
  const int forecastStart = target->printCount;
  forecastRenderer.draw(target, item, 40);
  CHECK(target->printedSize[forecastStart] == 1);
  CHECK(target->printedFont[forecastStart] == largeFont);
  CHECK(target->printedSize[forecastStart + 1] == 2);
  CHECK(target->printedFont[forecastStart + 1] == largeFont);

  const RemoteControlRenderer::Colours remoteColours = {
    0x0000, 0xFFFF, 0xFFFF, 0x07E0
  };
  RemoteControlRenderer remoteRenderer(displayManager, remoteColours);
  const int remoteStart = target->printCount;
  remoteRenderer.draw(0, false);
  CHECK(target->printCount > remoteStart);
  CHECK(target->printedSize[remoteStart] == 1);
  CHECK(target->printedFont[remoteStart] == largeFont);

  Typography::setScale(Typography::Scale::Standard);
  Typography::apply(target, 1);
  CHECK(Typography::scale() == Typography::Scale::Standard);
  CHECK(target->textFont == nullptr);
  puts("Typography tests passed.");
  return EXIT_SUCCESS;
}
