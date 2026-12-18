#pragma once

#include <math.h>
#include <stdint.h>
#include <stddef.h>

#include "MapTileCoordinates.h"

// Tracks the geographic centre of a raster viewport in Web-Mercator world
// pixels. The map follows the live location until the user deliberately pans.
class MapViewport {
public:
  enum {
    DefaultZoom = 16,
    MinimumZoom = 13,
    MaximumZoom = 19,
    MaximumVisibleTiles = 6
  };

  struct State {
    uint8_t zoom;
    double centerX;
    double centerY;
    bool valid;
    bool following;

    State()
        : zoom(DefaultZoom),
          centerX(0.0),
          centerY(0.0),
          valid(false),
          following(true) {}
  };

  struct VisibleTile {
    MapTileCoordinates::Tile tile;
    int16_t screenX;
    int16_t screenY;

    VisibleTile() : tile(), screenX(0), screenY(0) {}
  };

  MapViewport() : state_() {}

  const State& state() const {
    return state_;
  }

  bool followLocation(double latitude, double longitude) {
    if (state_.valid && !state_.following) return false;
    return setCenter(latitude, longitude, true);
  }

  bool recenter(double latitude, double longitude) {
    return setCenter(latitude, longitude, true);
  }

  bool panByPixels(int16_t dragDeltaX, int16_t dragDeltaY) {
    if (!state_.valid || (dragDeltaX == 0 && dragDeltaY == 0)) {
      return false;
    }

    const double worldSize = worldSizeForZoom(state_.zoom);
    state_.centerX = wrapWorldX(
        state_.centerX - static_cast<double>(dragDeltaX), worldSize);
    state_.centerY -= static_cast<double>(dragDeltaY);
    if (state_.centerY < 0.0) state_.centerY = 0.0;
    if (state_.centerY > worldSize - 1.0) {
      state_.centerY = worldSize - 1.0;
    }
    state_.following = false;
    return true;
  }

  bool zoomIn() {
    return changeZoom(1);
  }

  bool zoomOut() {
    return changeZoom(-1);
  }

  static double worldSizeForZoom(uint8_t zoom) {
    return static_cast<double>(1UL << zoom) *
      MapTileCoordinates::TileSize;
  }

  static size_t visibleTiles(
      const State& state,
      uint16_t viewportWidth,
      uint16_t viewportHeight,
      VisibleTile* output,
      size_t capacity) {
    if (!state.valid || output == nullptr || capacity == 0 ||
        state.zoom > MapTileCoordinates::MaxZoom ||
        viewportWidth == 0 || viewportHeight == 0) {
      return 0;
    }

    const double left = state.centerX - viewportWidth / 2.0;
    const double top = state.centerY - viewportHeight / 2.0;
    const double right = left + viewportWidth - 1.0;
    const double bottom = top + viewportHeight - 1.0;
    const int64_t firstTileX = static_cast<int64_t>(
        floor(left / MapTileCoordinates::TileSize));
    const int64_t lastTileX = static_cast<int64_t>(
        floor(right / MapTileCoordinates::TileSize));
    const int64_t firstTileY = static_cast<int64_t>(
        floor(top / MapTileCoordinates::TileSize));
    const int64_t lastTileY = static_cast<int64_t>(
        floor(bottom / MapTileCoordinates::TileSize));
    const int64_t tileCount = static_cast<int64_t>(1UL << state.zoom);

    size_t count = 0;
    for (int64_t tileY = firstTileY;
         tileY <= lastTileY && count < capacity;
         ++tileY) {
      if (tileY < 0 || tileY >= tileCount) continue;
      for (int64_t tileX = firstTileX;
           tileX <= lastTileX && count < capacity;
           ++tileX) {
        int64_t wrappedX = tileX % tileCount;
        if (wrappedX < 0) wrappedX += tileCount;

        VisibleTile visible;
        visible.tile.zoom = state.zoom;
        visible.tile.x = static_cast<uint32_t>(wrappedX);
        visible.tile.y = static_cast<uint32_t>(tileY);
        visible.tile.valid = true;
        visible.screenX = static_cast<int16_t>(
            floor(tileX * MapTileCoordinates::TileSize - left + 0.5));
        visible.screenY = static_cast<int16_t>(
            floor(tileY * MapTileCoordinates::TileSize - top + 0.5));
        output[count++] = visible;
      }
    }

    // Fetch the tile nearest the viewport centre first. The remaining small
    // set is then requested from the centre out, avoiding a long blank wait
    // for the most useful part of the map.
    for (size_t i = 1; i < count; ++i) {
      const VisibleTile current = output[i];
      const double currentX = current.screenX + 128.0;
      const double currentY = current.screenY + 128.0;
      const double currentDistance =
        distanceSquared(currentX - viewportWidth / 2.0,
                        currentY - viewportHeight / 2.0);
      size_t insertAt = i;
      while (insertAt > 0) {
        const double previousX = output[insertAt - 1].screenX + 128.0;
        const double previousY = output[insertAt - 1].screenY + 128.0;
        const double previousDistance =
          distanceSquared(previousX - viewportWidth / 2.0,
                          previousY - viewportHeight / 2.0);
        if (previousDistance <= currentDistance) break;
        output[insertAt] = output[insertAt - 1];
        --insertAt;
      }
      output[insertAt] = current;
    }
    return count;
  }

  static bool locationPosition(
      const State& state,
      double latitude,
      double longitude,
      uint16_t viewportWidth,
      uint16_t viewportHeight,
      int& x,
      int& y) {
    if (!state.valid) return false;
    MapTileCoordinates::Tile tile;
    if (!MapTileCoordinates::fromLocation(
          latitude, longitude, state.zoom, tile)) {
      return false;
    }

    const double worldSize = worldSizeForZoom(state.zoom);
    const double locationX =
      tile.x * static_cast<double>(MapTileCoordinates::TileSize) +
      tile.pixelX;
    const double locationY =
      tile.y * static_cast<double>(MapTileCoordinates::TileSize) +
      tile.pixelY;
    double deltaX = locationX - state.centerX;
    if (deltaX > worldSize / 2.0) deltaX -= worldSize;
    if (deltaX < -worldSize / 2.0) deltaX += worldSize;

    x = static_cast<int>(floor(viewportWidth / 2.0 + deltaX + 0.5));
    y = static_cast<int>(floor(viewportHeight / 2.0 +
                               locationY - state.centerY + 0.5));
    return x >= 0 && x < viewportWidth && y >= 0 && y < viewportHeight;
  }

  static bool sameState(const State& left, const State& right) {
    return left.zoom == right.zoom &&
      left.centerX == right.centerX &&
      left.centerY == right.centerY &&
      left.valid == right.valid &&
      left.following == right.following;
  }

private:
  State state_;

  static double distanceSquared(double x, double y) {
    return x * x + y * y;
  }

  static double wrapWorldX(double value, double worldSize) {
    value = fmod(value, worldSize);
    if (value < 0.0) value += worldSize;
    return value;
  }

  bool setCenter(double latitude, double longitude, bool following) {
    MapTileCoordinates::Tile tile;
    if (!MapTileCoordinates::fromLocation(
          latitude, longitude, state_.zoom, tile)) {
      return false;
    }

    state_.centerX =
      tile.x * static_cast<double>(MapTileCoordinates::TileSize) +
      tile.pixelX;
    state_.centerY =
      tile.y * static_cast<double>(MapTileCoordinates::TileSize) +
      tile.pixelY;
    state_.following = following;
    state_.valid = true;
    return true;
  }

  bool changeZoom(int direction) {
    const int nextZoom = static_cast<int>(state_.zoom) + direction;
    if (nextZoom < MinimumZoom || nextZoom > MaximumZoom) return false;
    if (state_.valid) {
      if (direction > 0) {
        state_.centerX *= 2.0;
        state_.centerY *= 2.0;
      } else {
        state_.centerX /= 2.0;
        state_.centerY /= 2.0;
      }
      const double worldSize =
        worldSizeForZoom(static_cast<uint8_t>(nextZoom));
      state_.centerX = wrapWorldX(state_.centerX, worldSize);
      if (state_.centerY < 0.0) state_.centerY = 0.0;
      if (state_.centerY > worldSize - 1.0) {
        state_.centerY = worldSize - 1.0;
      }
    }
    state_.zoom = static_cast<uint8_t>(nextZoom);
    return true;
  }
};
