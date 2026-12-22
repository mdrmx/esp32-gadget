#pragma once

#include <stdint.h>
#include <Arduino_GFX_Library.h>

// Shared device-wide text preference. Standard keeps Arduino_GFX's original
// fixed 5x7 font. Small and Large use carefully resized variants of that same
// bitmap typeface instead of jumping between integer magnification steps.
class Typography {
 public:
  enum class Scale : uint8_t {
    Small = 0,
    Standard = 1,
    Large = 2
  };

  static void setScale(Scale scale) {
    if (scale == Scale::Small || scale == Scale::Standard ||
        scale == Scale::Large) {
      activeScale() = scale;
    }
  }

  static Scale scale() {
    return activeScale();
  }

  // Apply the selected typeface while preserving each renderer's existing
  // semantic/base magnification. This must be used before both drawing and
  // getTextBounds() so positioning is based on the font actually displayed.
  static void apply(Arduino_GFX* target, uint8_t baseSize);

  // Baseline-to-baseline spacing for wrapped text in the active typeface.
  static int lineHeight(uint8_t baseSize);

 private:
  static Scale& activeScale() {
    static Scale current = Scale::Standard;
    return current;
  }
};
