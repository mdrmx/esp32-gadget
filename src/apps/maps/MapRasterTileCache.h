#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "MapTileCoordinates.h"

// A six-entry LRU cache is enough to cover the 304x128 viewport at all
// supported zoom levels. Compressed PNGs are owned by PSRAM in firmware;
// replacement/eviction frees the previous allocation.
class MapRasterTileCache {
public:
  static const size_t MinPngBytes = 24;
  static const size_t MaxPngBytes = 128U * 1024U;
  static const size_t TileCapacity = 6;

  MapRasterTileCache() : useCounter_(0) {
    clearEntries();
  }

  ~MapRasterTileCache() {
    clear();
  }

  MapRasterTileCache(const MapRasterTileCache&) = delete;
  MapRasterTileCache& operator=(const MapRasterTileCache&) = delete;

  bool hasTile() const {
    for (size_t i = 0; i < TileCapacity; ++i) {
      if (entries_[i].data != nullptr) return true;
    }
    return false;
  }

  size_t count() const {
    size_t result = 0;
    for (size_t i = 0; i < TileCapacity; ++i) {
      if (entries_[i].data != nullptr) ++result;
    }
    return result;
  }

  bool contains(const MapTileCoordinates::Tile& tile) const {
    return findEntry(tile) != nullptr;
  }

  uint8_t* data(
      const MapTileCoordinates::Tile& tile,
      size_t* length) {
    Entry* entry = findEntry(tile);
    if (entry == nullptr) {
      if (length != nullptr) *length = 0;
      return nullptr;
    }
    entry->lastUsed = ++useCounter_;
    if (length != nullptr) *length = entry->length;
    return entry->data;
  }

  // Compatibility accessor: returns the most recently used tile.
  uint8_t* data(size_t* length) {
    Entry* newest = nullptr;
    for (size_t i = 0; i < TileCapacity; ++i) {
      if (entries_[i].data != nullptr &&
          (newest == nullptr ||
           entries_[i].lastUsed > newest->lastUsed)) {
        newest = &entries_[i];
      }
    }
    if (length != nullptr) {
      *length = newest != nullptr ? newest->length : 0;
    }
    return newest != nullptr ? newest->data : nullptr;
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

    Entry* destination = findEntry(tile);
    if (destination == nullptr) {
      for (size_t i = 0; i < TileCapacity; ++i) {
        if (entries_[i].data == nullptr) {
          destination = &entries_[i];
          break;
        }
      }
    }
    if (destination == nullptr) {
      destination = &entries_[0];
      for (size_t i = 1; i < TileCapacity; ++i) {
        if (entries_[i].lastUsed < destination->lastUsed) {
          destination = &entries_[i];
        }
      }
    }

    if (destination->data != nullptr && destination->data != ownedData) {
      free(destination->data);
    }
    destination->zoom = tile.zoom;
    destination->x = tile.x;
    destination->y = tile.y;
    destination->data = ownedData;
    destination->length = length;
    destination->lastUsed = ++useCounter_;
    return true;
  }

  bool remove(const MapTileCoordinates::Tile& tile) {
    Entry* entry = findEntry(tile);
    if (entry == nullptr) return false;
    free(entry->data);
    *entry = Entry();
    return true;
  }

  void clear() {
    for (size_t i = 0; i < TileCapacity; ++i) {
      if (entries_[i].data != nullptr) free(entries_[i].data);
    }
    clearEntries();
  }

private:
  struct Entry {
    uint8_t zoom;
    uint32_t x;
    uint32_t y;
    uint8_t* data;
    size_t length;
    uint32_t lastUsed;

    Entry()
        : zoom(0), x(0), y(0), data(nullptr), length(0), lastUsed(0) {}
  };

  Entry entries_[TileCapacity];
  uint32_t useCounter_;

  Entry* findEntry(const MapTileCoordinates::Tile& tile) {
    if (!tile.valid) return nullptr;
    for (size_t i = 0; i < TileCapacity; ++i) {
      Entry& entry = entries_[i];
      if (entry.data != nullptr &&
          entry.zoom == tile.zoom &&
          entry.x == tile.x &&
          entry.y == tile.y) {
        return &entry;
      }
    }
    return nullptr;
  }

  const Entry* findEntry(const MapTileCoordinates::Tile& tile) const {
    if (!tile.valid) return nullptr;
    for (size_t i = 0; i < TileCapacity; ++i) {
      const Entry& entry = entries_[i];
      if (entry.data != nullptr &&
          entry.zoom == tile.zoom &&
          entry.x == tile.x &&
          entry.y == tile.y) {
        return &entry;
      }
    }
    return nullptr;
  }

  void clearEntries() {
    for (size_t i = 0; i < TileCapacity; ++i) {
      entries_[i] = Entry();
    }
  }

  static bool isValidTilePng(const uint8_t* data, size_t length) {
    static const uint8_t signature[8] = {
      0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a
    };
    if (data == nullptr || length < MinPngBytes) return false;
    for (size_t i = 0; i < sizeof(signature); ++i) {
      if (data[i] != signature[i]) return false;
    }

    return data[12] == 'I' && data[13] == 'H' &&
      data[14] == 'D' && data[15] == 'R' &&
      data[16] == 0 && data[17] == 0 &&
      data[18] == 1 && data[19] == 0 &&
      data[20] == 0 && data[21] == 0 &&
      data[22] == 1 && data[23] == 0;
  }
};
