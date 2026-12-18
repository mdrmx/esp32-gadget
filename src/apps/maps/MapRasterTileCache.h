#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "MapTileCoordinates.h"

// Owns one compressed raster tile. The caller selects the allocator (the
// firmware uses PSRAM); this class validates and owns successful transfers.
class MapRasterTileCache {
public:
  static const size_t MinPngBytes = 8;
  static const size_t MaxPngBytes = 128U * 1024U;

  MapRasterTileCache()
      : data_(nullptr), length_(0), key_() {}

  ~MapRasterTileCache() {
    clear();
  }

  MapRasterTileCache(const MapRasterTileCache&) = delete;
  MapRasterTileCache& operator=(const MapRasterTileCache&) = delete;

  bool hasTile() const {
    return data_ != nullptr;
  }

  bool contains(const MapTileCoordinates::Tile& tile) const {
    return tile.valid && data_ != nullptr &&
      key_.zoom == tile.zoom &&
      key_.x == tile.x &&
      key_.y == tile.y;
  }

  uint8_t* data(size_t* length) const {
    if (length != nullptr) {
      *length = data_ != nullptr ? length_ : 0;
    }
    return data_;
  }

  // Takes ownership only on success. On failure the caller retains ownership.
  bool store(
      const MapTileCoordinates::Tile& tile,
      uint8_t* ownedData,
      size_t length) {
    if (!tile.valid || ownedData == nullptr ||
        length < MinPngBytes || length > MaxPngBytes ||
        !hasPngSignature(ownedData, length)) {
      return false;
    }

    uint8_t* previous = data_;
    data_ = ownedData;
    length_ = length;
    key_.zoom = tile.zoom;
    key_.x = tile.x;
    key_.y = tile.y;

    if (previous != nullptr && previous != ownedData) {
      free(previous);
    }
    return true;
  }

  void clear() {
    uint8_t* previous = data_;
    data_ = nullptr;
    length_ = 0;
    key_.zoom = 0;
    key_.x = 0;
    key_.y = 0;
    if (previous != nullptr) {
      free(previous);
    }
  }

private:
  struct Key {
    uint8_t zoom;
    uint32_t x;
    uint32_t y;

    Key() : zoom(0), x(0), y(0) {}
  };

  static bool hasPngSignature(const uint8_t* data, size_t length) {
    static const uint8_t signature[8] = {
      0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a
    };
    if (data == nullptr || length < sizeof(signature)) return false;
    for (size_t i = 0; i < sizeof(signature); ++i) {
      if (data[i] != signature[i]) return false;
    }
    return true;
  }

  uint8_t* data_;
  size_t length_;
  Key key_;
};
