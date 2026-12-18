#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "MapTileCoordinates.h"

// Owns one compressed raster tile. The caller selects the allocator (the
// firmware uses PSRAM); this class validates and owns successful transfers.
class MapRasterTileCache {
public:
  static const size_t MinPngBytes = 24;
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
        !isValidTilePng(ownedData, length)) {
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

  static bool isValidTilePng(const uint8_t* data, size_t length) {
    static const uint8_t signature[8] = {
      0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a
    };
    if (data == nullptr || length < MinPngBytes) return false;
    for (size_t i = 0; i < sizeof(signature); ++i) {
      if (data[i] != signature[i]) return false;
    }

    // PNG IHDR must be the first chunk. Validate the expected 256x256 tile
    // dimensions before retaining the compressed data in the one-slot cache.
    return data[12] == 'I' && data[13] == 'H' &&
      data[14] == 'D' && data[15] == 'R' &&
      data[16] == 0 && data[17] == 0 &&
      data[18] == 1 && data[19] == 0 &&
      data[20] == 0 && data[21] == 0 &&
      data[22] == 1 && data[23] == 0;
  }

  uint8_t* data_;
  size_t length_;
  Key key_;
};
