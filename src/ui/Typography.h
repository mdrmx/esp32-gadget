#pragma once

#include <stdint.h>

// Device-wide text scale shared by all presentation renderers. Sizes refer to
// the existing Arduino_GFX base sizes used by each layout.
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

  static uint8_t resolveSize(uint8_t baseSize) {
    if (baseSize == 0) return 1;

    switch (activeScale()) {
      case Scale::Small:
        return baseSize > 1 ? static_cast<uint8_t>(baseSize - 1U) : 1U;
      case Scale::Large:
        return baseSize < 4 ? static_cast<uint8_t>(baseSize + 1U) : 4U;
      case Scale::Standard:
      default:
        return baseSize;
    }
  }

 private:
  static Scale& activeScale() {
    static Scale current = Scale::Standard;
    return current;
  }
};
