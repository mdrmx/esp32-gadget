#pragma once

#include <Arduino.h>
#include <string.h>

#ifndef GFX_SKIP_OUTPUT_BEGIN
#define GFX_SKIP_OUTPUT_BEGIN 1
#endif

struct GFXglyph {
  uint16_t bitmapOffset;
  uint8_t width;
  uint8_t height;
  uint8_t xAdvance;
  int8_t xOffset;
  int8_t yOffset;
};

struct GFXfont {
  uint8_t* bitmap;
  GFXglyph* glyph;
  uint16_t first;
  uint16_t last;
  uint8_t yAdvance;
};

class Arduino_GFX {
public:
  virtual ~Arduino_GFX() = default;

  virtual int width() const { return width_; }
  virtual int height() const { return height_; }
  virtual bool begin() { return true; }
  virtual bool begin(uint8_t) { return true; }

  void setTextSize(uint8_t size) { textSize = size; }
  void setFont(const GFXfont* font) { textFont = font; }
  void setTextColor(uint16_t colour) { textColour = colour; }
  void setCursor(int x, int y) {
    cursorX = x;
    cursorY = y;
  }

  void print(const char* text) {
    print(String(text != nullptr ? text : ""));
  }

  void print(const String& text) {
    lastPrinted = text;
    if (printCount < MAX_RECORDED_PRINTS) {
      printedText[printCount] = text;
      printedX[printCount] = cursorX;
      printedY[printCount] = cursorY;
      printedSize[printCount] = textSize;
      printedColour[printCount] = textColour;
      printedFont[printCount] = textFont;
    }
    ++printCount;
  }

  void fillScreen(uint16_t colour) {
    ++fillScreenCount;
    lastFillScreenColour = colour;
  }

  void drawBitmap(
    int16_t x,
    int16_t y,
    const uint8_t* bitmap,
    int16_t width,
    int16_t height,
    uint16_t colour
  ) {
    ++drawBitmapCount;
    lastBitmapX = x;
    lastBitmapY = y;
    lastBitmapWidth = width;
    lastBitmapHeight = height;
    lastBitmapColour = colour;
    lastBitmap = bitmap;
  }

  void fillRect(
    int16_t x,
    int16_t y,
    int16_t width,
    int16_t height,
    uint16_t colour
  ) {
    ++fillRectCount;
    lastFillRectX = x;
    lastFillRectY = y;
    lastFillRectWidth = width;
    lastFillRectHeight = height;
    lastFillRectColour = colour;
  }

  void drawFastHLine(
    int16_t x,
    int16_t y,
    int16_t width,
    uint16_t colour
  ) {
    ++horizontalLineCount;
    lastLineX = x;
    lastLineY = y;
    lastLineWidth = width;
    lastLineColour = colour;
  }

  void fillRoundRect(
    int16_t x,
    int16_t y,
    int16_t width,
    int16_t height,
    int16_t radius,
    uint16_t colour
  ) {
    const int recordIndex = fillRoundRectCount;
    if (recordIndex < MAX_RECORDED_ROUND_RECTS) {
      fillRoundRectX[recordIndex] = x;
      fillRoundRectY[recordIndex] = y;
      fillRoundRectWidth[recordIndex] = width;
      fillRoundRectHeight[recordIndex] = height;
      fillRoundRectRadius[recordIndex] = radius;
      fillRoundRectColour[recordIndex] = colour;
    }
    ++fillRoundRectCount;
    lastFillRoundRectX = x;
    lastFillRoundRectY = y;
    lastFillRoundRectWidth = width;
    lastFillRoundRectHeight = height;
    lastFillRoundRectRadius = radius;
    lastFillRoundRectColour = colour;
  }

  void drawRoundRect(
    int16_t x,
    int16_t y,
    int16_t width,
    int16_t height,
    int16_t radius,
    uint16_t colour
  ) {
    const int recordIndex = drawRoundRectCount;
    if (recordIndex < MAX_RECORDED_ROUND_RECTS) {
      drawRoundRectX[recordIndex] = x;
      drawRoundRectY[recordIndex] = y;
      drawRoundRectWidth[recordIndex] = width;
      drawRoundRectHeight[recordIndex] = height;
      drawRoundRectRadius[recordIndex] = radius;
      drawRoundRectColour[recordIndex] = colour;
    }
    ++drawRoundRectCount;
  }

  void fillCircle(
    int16_t x,
    int16_t y,
    int16_t radius,
    uint16_t colour
  ) {
    ++fillCircleCount;
    lastFillCircleX = x;
    lastFillCircleY = y;
    lastFillCircleRadius = radius;
    lastFillCircleColour = colour;
  }

  void drawCircle(
    int16_t x,
    int16_t y,
    int16_t radius,
    uint16_t colour
  ) {
    ++drawCircleCount;
    lastDrawCircleX = x;
    lastDrawCircleY = y;
    lastDrawCircleRadius = radius;
    lastDrawCircleColour = colour;
  }

  void drawFastVLine(int16_t, int16_t, int16_t, uint16_t) {
    ++drawFastVLineCount;
  }

  void drawLine(int16_t, int16_t, int16_t, int16_t, uint16_t colour) {
    ++drawLineCount;
    lastLineColour = colour;
  }

  void getTextBounds(
    const char* text,
    int16_t x,
    int16_t y,
    int16_t* x1,
    int16_t* y1,
    uint16_t* width,
    uint16_t* height
  ) {
    if (textFont == nullptr) {
      if (x1 != nullptr) *x1 = x;
      if (y1 != nullptr) *y1 = y;
      const size_t length = text != nullptr ? strlen(text) : 0;
      if (width != nullptr) {
        *width = static_cast<uint16_t>(
          length * static_cast<size_t>(6U * textSize));
      }
      if (height != nullptr) {
        *height = static_cast<uint16_t>(8U * textSize);
      }
      return;
    }

    int cursor = x;
    int minX = 32767;
    int maxX = -32768;
    int minY = 32767;
    int maxY = -32768;
    if (text != nullptr) {
      for (const char* current = text; *current != '\0'; ++current) {
        const uint8_t code = static_cast<uint8_t>(*current);
        if (code < textFont->first || code > textFont->last) continue;
        const GFXglyph& glyph = textFont->glyph[code - textFont->first];
        if (glyph.width > 0 && glyph.height > 0) {
          const int left = cursor + glyph.xOffset * textSize;
          const int top = y + glyph.yOffset * textSize;
          const int right = left + glyph.width * textSize - 1;
          const int bottom = top + glyph.height * textSize - 1;
          if (left < minX) minX = left;
          if (right > maxX) maxX = right;
          if (top < minY) minY = top;
          if (bottom > maxY) maxY = bottom;
        }
        cursor += glyph.xAdvance * textSize;
      }
    }
    if (maxX < minX || maxY < minY) {
      if (x1 != nullptr) *x1 = x;
      if (y1 != nullptr) *y1 = y;
      if (width != nullptr) *width = 0;
      if (height != nullptr) *height = 0;
      return;
    }
    if (x1 != nullptr) *x1 = static_cast<int16_t>(minX);
    if (y1 != nullptr) *y1 = static_cast<int16_t>(minY);
    if (width != nullptr) *width = static_cast<uint16_t>(maxX - minX + 1);
    if (height != nullptr) *height = static_cast<uint16_t>(maxY - minY + 1);
  }

  uint8_t textSize = 1;
  const GFXfont* textFont = nullptr;
  uint16_t textColour = 0;
  int cursorX = 0;
  int cursorY = 0;
  String lastPrinted;
  int printCount = 0;

  static const int MAX_RECORDED_PRINTS = 16;
  String printedText[MAX_RECORDED_PRINTS];
  int printedX[MAX_RECORDED_PRINTS] = {};
  int printedY[MAX_RECORDED_PRINTS] = {};
  uint8_t printedSize[MAX_RECORDED_PRINTS] = {};
  uint16_t printedColour[MAX_RECORDED_PRINTS] = {};
  const GFXfont* printedFont[MAX_RECORDED_PRINTS] = {};

  int fillScreenCount = 0;
  uint16_t lastFillScreenColour = 0;
  int drawBitmapCount = 0;
  int lastBitmapX = 0;
  int lastBitmapY = 0;
  int lastBitmapWidth = 0;
  int lastBitmapHeight = 0;
  uint16_t lastBitmapColour = 0;
  const uint8_t* lastBitmap = nullptr;

  int fillRectCount = 0;
  int lastFillRectX = 0;
  int lastFillRectY = 0;
  int lastFillRectWidth = 0;
  int lastFillRectHeight = 0;
  uint16_t lastFillRectColour = 0;

  int horizontalLineCount = 0;
  int lastLineX = 0;
  int lastLineY = 0;
  int lastLineWidth = 0;
  uint16_t lastLineColour = 0;

  static const int MAX_RECORDED_ROUND_RECTS = 32;
  int fillRoundRectX[MAX_RECORDED_ROUND_RECTS] = {};
  int fillRoundRectY[MAX_RECORDED_ROUND_RECTS] = {};
  int fillRoundRectWidth[MAX_RECORDED_ROUND_RECTS] = {};
  int fillRoundRectHeight[MAX_RECORDED_ROUND_RECTS] = {};
  int fillRoundRectRadius[MAX_RECORDED_ROUND_RECTS] = {};
  uint16_t fillRoundRectColour[MAX_RECORDED_ROUND_RECTS] = {};
  int fillRoundRectCount = 0;
  int lastFillRoundRectX = 0;
  int lastFillRoundRectY = 0;
  int lastFillRoundRectWidth = 0;
  int lastFillRoundRectHeight = 0;
  int lastFillRoundRectRadius = 0;
  uint16_t lastFillRoundRectColour = 0;

  int drawRoundRectCount = 0;
  int drawRoundRectX[MAX_RECORDED_ROUND_RECTS] = {};
  int drawRoundRectY[MAX_RECORDED_ROUND_RECTS] = {};
  int drawRoundRectWidth[MAX_RECORDED_ROUND_RECTS] = {};
  int drawRoundRectHeight[MAX_RECORDED_ROUND_RECTS] = {};
  int drawRoundRectRadius[MAX_RECORDED_ROUND_RECTS] = {};
  uint16_t drawRoundRectColour[MAX_RECORDED_ROUND_RECTS] = {};

  int fillCircleCount = 0;
  int lastFillCircleX = 0;
  int lastFillCircleY = 0;
  int lastFillCircleRadius = 0;
  uint16_t lastFillCircleColour = 0;
  int drawCircleCount = 0;
  int lastDrawCircleX = 0;
  int lastDrawCircleY = 0;
  int lastDrawCircleRadius = 0;
  uint16_t lastDrawCircleColour = 0;
  int drawFastVLineCount = 0;
  int drawLineCount = 0;

protected:
  Arduino_GFX(int width = 320, int height = 240)
    : width_(width), height_(height) {}

private:
  int width_;
  int height_;
};

class Arduino_ESP32SPI {
public:
  Arduino_ESP32SPI(int, int, int, int, int) {}
};

class Arduino_ST7789 : public Arduino_GFX {
public:
  Arduino_ST7789(
    Arduino_ESP32SPI*,
    int,
    int rotation,
    bool,
    int width,
    int height
  )
    : Arduino_GFX(rotation ? height : width, rotation ? width : height) {}
};

class Arduino_Canvas : public Arduino_GFX {
public:
  Arduino_Canvas(int width, int height, Arduino_GFX*, int, int, int)
    : Arduino_GFX(width, height) {}
};
