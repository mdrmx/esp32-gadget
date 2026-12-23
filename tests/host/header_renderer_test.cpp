#include <stdio.h>
#include <stdlib.h>

#include "../../src/ui/HeaderRenderer.h"

static void check(bool condition, const char* expression, int line) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s (line %d)\n", expression, line);
    exit(EXIT_FAILURE);
  }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

int main() {
  const uint16_t PAPER = 0xFF9C;
  const uint16_t INK = 0x28C1;

  DisplayManager displayManager;
  CHECK(displayManager.begin());

  TextRenderer textRenderer(displayManager);
  HeaderRenderer renderer(displayManager, textRenderer);
  Arduino_GFX* physicalTarget = displayManager.target();
  CHECK(physicalTarget != nullptr);
  CHECK(displayManager.width() == 320);

  renderer.draw("Weather", "13:58", PAPER, INK, INK);

  CHECK(physicalTarget->fillRectCount == 3);
  CHECK(physicalTarget->printedText[2] == String("--"));
  CHECK(physicalTarget->printedX[2] == 158);
  CHECK(physicalTarget->printedY[2] == 13);
  CHECK(physicalTarget->printedSize[2] == 1);
  CHECK(HeaderRenderer::WiFiHitAreaLeft == 186);
  CHECK(HeaderRenderer::WiFiHitAreaRight == 250);
  CHECK(physicalTarget->lastFillRectX == HeaderRenderer::WiFiIndicatorLeft);
  CHECK(physicalTarget->lastFillRectY == HeaderRenderer::WiFiIndicatorTop);
  CHECK(physicalTarget->lastFillRectWidth ==
        HeaderRenderer::WiFiIndicatorRight - HeaderRenderer::WiFiIndicatorLeft);
  CHECK(physicalTarget->lastFillRectHeight ==
        HeaderRenderer::WiFiIndicatorBottom - HeaderRenderer::WiFiIndicatorTop);
  CHECK(physicalTarget->lastFillRectColour == PAPER);

  CHECK(physicalTarget->printCount == 3);
  CHECK(physicalTarget->printedText[0] == String("Weather"));
  CHECK(physicalTarget->printedX[0] == 8);
  CHECK(physicalTarget->printedY[0] == 10);
  CHECK(physicalTarget->printedSize[0] == 2);
  CHECK(physicalTarget->printedColour[0] == INK);
  CHECK(physicalTarget->printedText[1] == String("13:58"));
  CHECK(physicalTarget->printedX[1] == 250);
  CHECK(physicalTarget->printedY[1] == 10);
  CHECK(physicalTarget->printedSize[1] == 2);
  CHECK(physicalTarget->printedColour[1] == INK);

  CHECK(physicalTarget->horizontalLineCount == 2);
  CHECK(physicalTarget->lastLineX == 0);
  CHECK(physicalTarget->lastLineY == 37);
  CHECK(physicalTarget->lastLineWidth == 320);
  CHECK(physicalTarget->lastLineColour == INK);

  CHECK(renderer.setBatteryStatus(true, 75));
  CHECK(!renderer.setBatteryStatus(true, 75));
  renderer.drawBatteryIndicator(PAPER, INK, INK);
  CHECK(physicalTarget->lastFillRectX == HeaderRenderer::BatteryIndicatorLeft + 4);
  CHECK(physicalTarget->lastFillRectY == HeaderRenderer::BatteryIndicatorTop + 10);
  CHECK(physicalTarget->printedText[2] == String("--"));
  CHECK(physicalTarget->printedText[3] == String("75%"));

  renderer.drawClockOnly("14:00", PAPER, INK, INK);
  // Clock, battery background/fill and Wi-Fi are repainted.
  CHECK(physicalTarget->fillRectCount == 9);
  CHECK(physicalTarget->lastFillRectX == HeaderRenderer::WiFiIndicatorLeft);
  CHECK(physicalTarget->lastFillRectY == HeaderRenderer::WiFiIndicatorTop);
  CHECK(physicalTarget->lastFillRectWidth ==
        HeaderRenderer::WiFiIndicatorRight - HeaderRenderer::WiFiIndicatorLeft);
  CHECK(physicalTarget->lastFillRectHeight ==
        HeaderRenderer::WiFiIndicatorBottom - HeaderRenderer::WiFiIndicatorTop);
  CHECK(physicalTarget->lastFillRectColour == PAPER);
  CHECK(physicalTarget->horizontalLineCount == 2);
  CHECK(physicalTarget->printCount == 6);
  CHECK(physicalTarget->printedText[4] == String("14:00"));
  CHECK(physicalTarget->printedX[4] == 250);
  CHECK(physicalTarget->printedY[4] == 10);
  CHECK(physicalTarget->printedColour[4] == INK);
  CHECK(physicalTarget->printedText[5] == String("75%"));

  // Preserve the existing minimum x position when the clock text is wide.
  renderer.drawClockOnly("123456789012", PAPER, INK, INK);
  CHECK(physicalTarget->printedText[6] == String("123456789012"));
  CHECK(physicalTarget->printedX[6] == 250);
  CHECK(physicalTarget->printedText[7] == String("75%"));

  // A null active target must not cause a dereference or partial drawing.
  const int fillCountBeforeNull = physicalTarget->fillRectCount;
  const int printCountBeforeNull = physicalTarget->printCount;
  const int lineCountBeforeNull = physicalTarget->horizontalLineCount;
  displayManager.beginTabTransitionRender();
  CHECK(displayManager.target() == nullptr);
  renderer.draw("No target", "00:00", PAPER, INK, INK);
  renderer.drawClockOnly("00:00", PAPER, INK, INK);
  CHECK(physicalTarget->fillRectCount == fillCountBeforeNull);
  CHECK(physicalTarget->printCount == printCountBeforeNull);
  CHECK(physicalTarget->horizontalLineCount == lineCountBeforeNull);
  displayManager.endTabTransitionRender();

  // Header rendering must follow DisplayManager to the transition canvas.
  CHECK(displayManager.createTabTransitionCanvas(
    displayManager.width(), displayManager.height()));
  displayManager.beginTabTransitionRender();
  Arduino_GFX* transitionTarget = displayManager.target();
  CHECK(transitionTarget != nullptr);
  CHECK(transitionTarget != physicalTarget);

  renderer.draw("Weather", "15:01", PAPER, INK, INK);
  CHECK(transitionTarget->fillRectCount == 4);
  CHECK(transitionTarget->printCount == 3);
  CHECK(transitionTarget->printedText[0] == String("Weather"));
  CHECK(transitionTarget->printedText[1] == String("15:01"));
  CHECK(transitionTarget->printedText[2] == String("75%"));
  CHECK(transitionTarget->horizontalLineCount == 2);
  CHECK(physicalTarget->lastPrinted == String("75%"));

  displayManager.endTabTransitionRender();
  CHECK(displayManager.target() == physicalTarget);

  printf("HeaderRenderer tests passed.\n");
  return EXIT_SUCCESS;
}
