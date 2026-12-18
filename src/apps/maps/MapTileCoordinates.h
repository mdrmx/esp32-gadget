#pragma once

#include <math.h>
#include <stdint.h>

// Converts WGS84 coordinates into an XYZ/Web-Mercator tile and the pixel
// offset within that 256px tile.
class MapTileCoordinates {
public:
  struct Tile {
    uint8_t zoom;
    uint32_t x;
    uint32_t y;
    double pixelX;
    double pixelY;
    bool valid;

    Tile()
        : zoom(0), x(0), y(0), pixelX(0.0), pixelY(0.0), valid(false) {}
  };

  static const uint8_t MaxZoom = 22;
  static const uint16_t TileSize = 256;

  static bool fromLocation(
      double latitude,
      double longitude,
      uint8_t zoom,
      Tile& output) {
    output = Tile();

    if (!isfinite(latitude) || !isfinite(longitude) ||
        latitude < -90.0 || latitude > 90.0 ||
        longitude < -180.0 || longitude > 180.0 ||
        zoom > MaxZoom) {
      return false;
    }

    static const double Pi = 3.14159265358979323846;
    static const double MaxMercatorLatitude = 85.0511287798066;
    const double clampedLatitude =
      latitude < -MaxMercatorLatitude ? -MaxMercatorLatitude :
      latitude > MaxMercatorLatitude ? MaxMercatorLatitude :
      latitude;
    const double scale = static_cast<double>(1UL << zoom);
    const double latitudeRadians = clampedLatitude * Pi / 180.0;
    const double sine = sin(latitudeRadians);

    double worldX = (longitude + 180.0) / 360.0 * scale;
    double worldY =
      (0.5 - log((1.0 + sine) / (1.0 - sine)) / (4.0 * Pi)) * scale;

    // Longitude 180° belongs to the final tile, not a non-existent tile
    // immediately east of the world edge. Clamp polar results too.
    const double maximumWorldCoordinate = scale - 1.0e-9;
    if (worldX > maximumWorldCoordinate) {
      worldX = maximumWorldCoordinate;
    }
    if (worldY < 0.0) worldY = 0.0;
    if (worldY > maximumWorldCoordinate) {
      worldY = maximumWorldCoordinate;
    }

    const double tileX = floor(worldX);
    const double tileY = floor(worldY);
    output.zoom = zoom;
    output.x = static_cast<uint32_t>(tileX);
    output.y = static_cast<uint32_t>(tileY);
    output.pixelX = (worldX - tileX) * TileSize;
    output.pixelY = (worldY - tileY) * TileSize;
    output.valid = true;
    return true;
  }

  static bool sameTile(const Tile& left, const Tile& right) {
    return left.valid && right.valid &&
      left.zoom == right.zoom &&
      left.x == right.x &&
      left.y == right.y;
  }
};
