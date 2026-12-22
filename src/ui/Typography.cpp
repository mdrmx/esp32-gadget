#include "Typography.h"

#include <font/glcdfont.h>
#include <string.h>

namespace {
  enum {
    FirstCharacter = 32,
    LastCharacter = 126,
    GlyphCount = LastCharacter - FirstCharacter + 1
  };

  template <uint8_t GlyphWidth, uint8_t GlyphHeight>
  struct FontStorage {
    enum {
      BytesPerGlyph = (GlyphWidth * GlyphHeight + 7) / 8,
      BitmapBytes = GlyphCount * BytesPerGlyph
    };

    uint8_t bitmap[BitmapBytes];
    GFXglyph glyphs[GlyphCount];
    GFXfont font;
    bool initialized;
  };

  template <uint8_t GlyphWidth, uint8_t GlyphHeight>
  void buildFont(
      FontStorage<GlyphWidth, GlyphHeight>& storage,
      uint8_t xAdvance,
      uint8_t yAdvance) {
    if (storage.initialized) return;

    memset(storage.bitmap, 0, sizeof(storage.bitmap));
    for (uint8_t index = 0; index < GlyphCount; ++index) {
      const uint8_t code = static_cast<uint8_t>(FirstCharacter + index);
      GFXglyph& glyph = storage.glyphs[index];
      glyph.bitmapOffset = static_cast<uint16_t>(
          index * FontStorage<GlyphWidth, GlyphHeight>::BytesPerGlyph);
      glyph.width = code == ' ' ? 0 : GlyphWidth;
      glyph.height = code == ' ' ? 0 : GlyphHeight;
      glyph.xAdvance = xAdvance;
      glyph.xOffset = 0;
      // Match the classic renderer's top-left cursor coordinates.
      glyph.yOffset = 0;

      if (code == ' ') continue;

      for (uint8_t y = 0; y < GlyphHeight; ++y) {
        const uint8_t sourceY = static_cast<uint8_t>(
            ((2U * static_cast<unsigned int>(y) + 1U) * 8U) /
            (2U * GlyphHeight));
        for (uint8_t x = 0; x < GlyphWidth; ++x) {
          const uint8_t sourceX = static_cast<uint8_t>(
              ((2U * static_cast<unsigned int>(x) + 1U) * 5U) /
              (2U * GlyphWidth));
          const uint8_t sourceColumn = font[code * 5U + sourceX];
          if ((sourceColumn >> sourceY) & 0x01U) {
            const unsigned int pixel = y * GlyphWidth + x;
            const unsigned int byteIndex =
                glyph.bitmapOffset + pixel / 8U;
            const uint8_t bitMask =
                static_cast<uint8_t>(0x80U >> (pixel % 8U));
            storage.bitmap[byteIndex] |= bitMask;
          }
        }
      }
    }

    storage.font.bitmap = storage.bitmap;
    storage.font.glyph = storage.glyphs;
    storage.font.first = FirstCharacter;
    storage.font.last = LastCharacter;
    storage.font.yAdvance = yAdvance;
    storage.initialized = true;
  }

  const GFXfont* smallFont() {
    static FontStorage<4, 6> storage = {};
    buildFont(storage, 5, 7);
    return &storage.font;
  }

  const GFXfont* largeFont() {
    static FontStorage<6, 9> storage = {};
    buildFont(storage, 7, 10);
    return &storage.font;
  }
}

void Typography::apply(Arduino_GFX* target, uint8_t baseSize) {
  if (target == nullptr) return;

  switch (scale()) {
    case Scale::Small:
      target->setFont(smallFont());
      break;
    case Scale::Large:
      target->setFont(largeFont());
      break;
    case Scale::Standard:
    default:
      target->setFont(nullptr);
      break;
  }

  // Preserve each renderer's semantic/base size. Scale comes from the glyph
  // design, not from a coarse integer magnification jump.
  target->setTextSize(baseSize == 0 ? 1 : baseSize);
}

int Typography::lineHeight(uint8_t baseSize) {
  const uint8_t size = baseSize == 0 ? 1 : baseSize;
  switch (scale()) {
    case Scale::Small:
      return 7 * size;
    case Scale::Large:
      return 10 * size;
    case Scale::Standard:
    default:
      return 8 * size;
  }
}
