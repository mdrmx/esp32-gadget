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
  CHECK(Typography::resolveSize(1) == 1);
  CHECK(Typography::resolveSize(2) == 2);
  textRenderer.drawText("standard", 0, 0, 1, 0xFFFF);
  CHECK(target->printedSize[target->printCount - 1] == 1);

  Typography::setScale(Typography::Scale::Small);
  CHECK(Typography::resolveSize(1) == 1);
  CHECK(Typography::resolveSize(2) == 1);
  CHECK(Typography::resolveSize(3) == 2);
  textRenderer.drawText("small body", 0, 10, 2, 0xFFFF);
  CHECK(target->printedSize[target->printCount - 1] == 1);
  CHECK(textRenderer.measureTextWidth("abc", 2) == 18);
  CHECK(textRenderer.measureTextHeight("abc", 2) == 8);

  Typography::setScale(Typography::Scale::Large);
  CHECK(Typography::resolveSize(1) == 2);
  CHECK(Typography::resolveSize(2) == 3);
  textRenderer.drawText("large body", 0, 20, 1, 0xFFFF);
  CHECK(target->printedSize[target->printCount - 1] == 2);
  CHECK(textRenderer.measureTextWidth("abc", 2) == 54);
  CHECK(textRenderer.measureTextHeight("abc", 1) == 16);

  // Weather metric cards use direct Arduino_GFX calls rather than TextRenderer.
  const WeatherMetricCardRenderer::Colours metricColours = {
    0x0000, 0xFFFF, 0xFFFF, 0x07E0
  };
  WeatherMetricCardRenderer metricRenderer(metricColours);
  const int metricStart = target->printCount;
  metricRenderer.draw(
      target, "HUMIDITY", "65%", 0, 0, 160, 0, 100);
  CHECK(target->printedSize[metricStart] == 2);
  CHECK(target->printedSize[metricStart + 1] == 3);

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
  CHECK(target->printedSize[forecastStart] == 2);
  CHECK(target->printedSize[forecastStart + 1] == 3);

  const RemoteControlRenderer::Colours remoteColours = {
    0x0000, 0xFFFF, 0xFFFF, 0x07E0
  };
  RemoteControlRenderer remoteRenderer(displayManager, remoteColours);
  const int remoteStart = target->printCount;
  remoteRenderer.draw(0, false);
  CHECK(target->printCount > remoteStart);
  CHECK(target->printedSize[remoteStart] == 2);

  Typography::setScale(Typography::Scale::Standard);
  CHECK(Typography::scale() == Typography::Scale::Standard);
  puts("Typography tests passed.");
  return EXIT_SUCCESS;
}
