#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/apps/maps/MapTileCoordinates.h"
#include "../../src/apps/maps/MapRasterTileCache.h"

static void check(bool condition, const char* expression, int line) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s (line %d)\n", expression, line);
    exit(EXIT_FAILURE);
  }
}
#define CHECK(expression) check((expression), #expression, __LINE__)

static bool near(double left, double right, double tolerance = 0.0001) {
  return fabs(left - right) <= tolerance;
}

static bool testEquatorAndPrimeMeridian() {
  MapTileCoordinates::Tile tile;
  CHECK(MapTileCoordinates::fromLocation(0.0, 0.0, 1, tile));
  CHECK(tile.valid);
  CHECK(tile.zoom == 1);
  CHECK(tile.x == 1);
  CHECK(tile.y == 1);
  CHECK(near(tile.pixelX, 0.0));
  CHECK(near(tile.pixelY, 0.0));
  return true;
}

static bool testWorldEdgesAndKnownCoordinates() {
  MapTileCoordinates::Tile west;
  MapTileCoordinates::Tile east;
  MapTileCoordinates::Tile manchester;
  CHECK(MapTileCoordinates::fromLocation(0.0, -180.0, 2, west));
  CHECK(MapTileCoordinates::fromLocation(0.0, 180.0, 2, east));
  CHECK(west.x == 0);
  CHECK(east.x == 3);
  CHECK(east.pixelX >= 0.0 && east.pixelX < 256.0);
  CHECK(MapTileCoordinates::fromLocation(
      53.528735, -2.267590, 16, manchester));
  CHECK(manchester.x < (1UL << 16));
  CHECK(manchester.y < (1UL << 16));
  CHECK(manchester.pixelX >= 0.0 && manchester.pixelX < 256.0);
  CHECK(manchester.pixelY >= 0.0 && manchester.pixelY < 256.0);
  return true;
}

static bool testPolarClampingAndInvalidInput() {
  MapTileCoordinates::Tile north;
  MapTileCoordinates::Tile northClamped;
  MapTileCoordinates::Tile south;
  CHECK(MapTileCoordinates::fromLocation(90.0, 0.0, 3, north));
  CHECK(MapTileCoordinates::fromLocation(
      85.0511287798066, 0.0, 3, northClamped));
  CHECK(north.y == northClamped.y);
  CHECK(near(north.pixelY, northClamped.pixelY));
  CHECK(MapTileCoordinates::fromLocation(-90.0, 0.0, 3, south));
  CHECK(south.y == 7);
  CHECK(!MapTileCoordinates::fromLocation(91.0, 0.0, 3, north));
  CHECK(!MapTileCoordinates::fromLocation(0.0, 181.0, 3, north));
  CHECK(!MapTileCoordinates::fromLocation(0.0, 0.0, 23, north));
  CHECK(!MapTileCoordinates::fromLocation(NAN, 0.0, 3, north));
  return true;
}

static bool testTileIdentityIgnoresPixelOffset() {
  MapTileCoordinates::Tile first;
  MapTileCoordinates::Tile second;
  CHECK(MapTileCoordinates::fromLocation(53.5, -2.2, 16, first));
  CHECK(MapTileCoordinates::fromLocation(53.50001, -2.20001, 16, second));
  CHECK(MapTileCoordinates::sameTile(first, second));
  CHECK(!MapTileCoordinates::sameTile(first, MapTileCoordinates::Tile()));
  return true;
}

static bool testCacheOwnershipAndValidation() {
  MapTileCoordinates::Tile tile;
  CHECK(MapTileCoordinates::fromLocation(53.5, -2.2, 16, tile));
  MapRasterTileCache cache;
  CHECK(!cache.hasTile());
  CHECK(!cache.contains(tile));

  uint8_t* invalid = static_cast<uint8_t*>(malloc(24));
  CHECK(invalid != nullptr);
  memset(invalid, 0, 24);
  CHECK(!cache.store(tile, invalid, 24));
  free(invalid);
  CHECK(!cache.hasTile());

  const uint8_t header[24] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a,
    0x00, 0x00, 0x00, 0x0d, 'I', 'H', 'D', 'R',
    0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00
  };
  uint8_t* wrongDimensions = static_cast<uint8_t*>(malloc(24));
  CHECK(wrongDimensions != nullptr);
  memcpy(wrongDimensions, header, sizeof(header));
  wrongDimensions[19] = 1;
  CHECK(!cache.store(tile, wrongDimensions, 24));
  free(wrongDimensions);
  CHECK(!cache.hasTile());

  uint8_t* png = static_cast<uint8_t*>(malloc(32));
  CHECK(png != nullptr);
  memcpy(png, header, sizeof(header));
  memset(png + sizeof(header), 0, 8);
  CHECK(cache.store(tile, png, 32));
  CHECK(cache.hasTile());
  CHECK(cache.contains(tile));
  CHECK(cache.data(nullptr) == png);
  size_t length = 0;
  CHECK(cache.data(&length) == png);
  CHECK(length == 32);

  MapTileCoordinates::Tile other = tile;
  other.x++;
  CHECK(!cache.contains(other));

  uint8_t* replacement = static_cast<uint8_t*>(malloc(32));
  CHECK(replacement != nullptr);
  memcpy(replacement, header, sizeof(header));
  memset(replacement + sizeof(header), 1, 8);
  CHECK(cache.store(other, replacement, 32));
  CHECK(cache.contains(other));
  CHECK(cache.contains(tile));
  CHECK(cache.count() == 2);
  cache.clear();
  CHECK(!cache.hasTile());
  CHECK(cache.data(&length) == nullptr);
  CHECK(length == 0);
  return true;
}

static void makePng(uint8_t* png, uint8_t marker) {
  const uint8_t header[24] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a,
    0x00, 0x00, 0x00, 0x0d, 'I', 'H', 'D', 'R',
    0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00
  };
  memcpy(png, header, sizeof(header));
  memset(png + sizeof(header), marker, 8);
}

static bool testCacheLruEvictsLeastRecentlyUsed() {
  MapRasterTileCache cache;
  MapTileCoordinates::Tile tiles[7];
  for (size_t i = 0; i < 7; ++i) {
    tiles[i].zoom = 16;
    tiles[i].x = static_cast<uint32_t>(100 + i);
    tiles[i].y = 200;
    tiles[i].valid = true;
    uint8_t* png = static_cast<uint8_t*>(malloc(32));
    CHECK(png != nullptr);
    makePng(png, static_cast<uint8_t>(i));
    CHECK(cache.store(tiles[i], png, 32));
  }
  CHECK(cache.count() == MapRasterTileCache::TileCapacity);
  CHECK(!cache.contains(tiles[0]));
  CHECK(cache.contains(tiles[1]));

  // A hit refreshes recency. The next insertion must evict tile 1, not tile 2.
  size_t length = 0;
  CHECK(cache.data(tiles[2], &length) != nullptr);
  CHECK(length == 32);
  uint8_t* newest = static_cast<uint8_t*>(malloc(32));
  CHECK(newest != nullptr);
  makePng(newest, 99);
  CHECK(cache.store(tiles[0], newest, 32));
  CHECK(cache.contains(tiles[2]));
  CHECK(cache.contains(tiles[0]));
  CHECK(!cache.contains(tiles[1]));
  CHECK(cache.count() == MapRasterTileCache::TileCapacity);
  CHECK(cache.remove(tiles[2]));
  CHECK(!cache.remove(tiles[2]));
  CHECK(cache.count() == MapRasterTileCache::TileCapacity - 1);
  cache.clear();
  CHECK(cache.count() == 0);
  return true;
}

int main() {
  CHECK(testEquatorAndPrimeMeridian());
  CHECK(testWorldEdgesAndKnownCoordinates());
  CHECK(testPolarClampingAndInvalidInput());
  CHECK(testTileIdentityIgnoresPixelOffset());
  CHECK(testCacheOwnershipAndValidation());
  CHECK(testCacheLruEvictsLeastRecentlyUsed());
  puts("Maps raster tile tests passed.");
  return EXIT_SUCCESS;
}
