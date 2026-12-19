#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../src/apps/maps/MapViewport.h"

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

static bool testInvalidViewportHasNoTiles() {
  MapViewport viewport;
  MapViewport::VisibleTile tiles[MapViewport::MaximumVisibleTiles];
  CHECK(!viewport.state().valid);
  CHECK(viewport.state().following);
  CHECK(MapViewport::visibleTiles(
      viewport.state(), 304, 128, tiles,
      MapViewport::MaximumVisibleTiles) == 0);
  int x = -1;
  int y = -1;
  CHECK(!MapViewport::locationPosition(
      viewport.state(), 53.5, -2.2, 304, 128, x, y));
  return true;
}

static bool testCentreAndVisibleTileCoverage() {
  MapViewport viewport;
  CHECK(viewport.recenter(53.528735, -2.267590));
  CHECK(viewport.state().valid);
  CHECK(viewport.state().following);

  int x = 0;
  int y = 0;
  CHECK(MapViewport::locationPosition(
      viewport.state(), 53.528735, -2.267590, 304, 128, x, y));
  CHECK(x == 152);
  CHECK(y == 64);

  MapViewport::VisibleTile tiles[MapViewport::MaximumVisibleTiles];
  const size_t count = MapViewport::visibleTiles(
      viewport.state(), 304, 128, tiles,
      MapViewport::MaximumVisibleTiles);
  CHECK(count > 0);
  CHECK(count <= MapViewport::MaximumVisibleTiles);

  MapTileCoordinates::Tile locationTile;
  CHECK(MapTileCoordinates::fromLocation(
      53.528735, -2.267590, viewport.state().zoom, locationTile));
  bool includesLocationTile = false;
  for (size_t i = 0; i < count; ++i) {
    CHECK(tiles[i].tile.valid);
    CHECK(tiles[i].tile.zoom == viewport.state().zoom);
    CHECK(tiles[i].screenX < 304);
    CHECK(tiles[i].screenX + MapTileCoordinates::TileSize > 0);
    CHECK(tiles[i].screenY < 128);
    CHECK(tiles[i].screenY + MapTileCoordinates::TileSize > 0);
    if (MapTileCoordinates::sameTile(tiles[i].tile, locationTile)) {
      includesLocationTile = true;
    }
  }
  CHECK(includesLocationTile);
  return true;
}

static bool testPanStopsFollowingAndRecenterRestoresIt() {
  MapViewport viewport;
  CHECK(viewport.recenter(53.5, -2.2));
  const double originalX = viewport.state().centerX;
  const double originalY = viewport.state().centerY;

  CHECK(viewport.panByPixels(50, -20));
  CHECK(!viewport.state().following);
  CHECK(near(viewport.state().centerX, originalX - 50.0));
  CHECK(near(viewport.state().centerY, originalY + 20.0));

  int x = 0;
  int y = 0;
  CHECK(MapViewport::locationPosition(
      viewport.state(), 53.5, -2.2, 304, 128, x, y));
  CHECK(x == 202);
  CHECK(y == 44);

  const double pannedX = viewport.state().centerX;
  CHECK(!viewport.followLocation(53.51, -2.21));
  CHECK(near(viewport.state().centerX, pannedX));
  CHECK(!viewport.state().following);

  CHECK(viewport.recenter(53.51, -2.21));
  CHECK(viewport.state().following);
  CHECK(MapViewport::locationPosition(
      viewport.state(), 53.51, -2.21, 304, 128, x, y));
  CHECK(x == 152);
  CHECK(y == 64);
  return true;
}

static bool testZoomPreservesCentreAndHonoursLimits() {
  MapViewport viewport;
  CHECK(viewport.recenter(53.5, -2.2));
  int x = 0;
  int y = 0;

  CHECK(viewport.zoomIn());
  CHECK(viewport.state().zoom == MapViewport::DefaultZoom + 1);
  CHECK(MapViewport::locationPosition(
      viewport.state(), 53.5, -2.2, 304, 128, x, y));
  CHECK(x == 152 && y == 64);

  CHECK(viewport.zoomOut());
  CHECK(viewport.state().zoom == MapViewport::DefaultZoom);
  CHECK(MapViewport::locationPosition(
      viewport.state(), 53.5, -2.2, 304, 128, x, y));
  CHECK(x == 152 && y == 64);

  while (viewport.zoomIn()) {}
  CHECK(viewport.state().zoom == MapViewport::MaximumZoom);
  CHECK(!viewport.zoomIn());
  while (viewport.zoomOut()) {}
  CHECK(viewport.state().zoom == MapViewport::MinimumZoom);
  CHECK(!viewport.zoomOut());
  return true;
}

static bool testWorldWrappingAndPolarBounds() {
  MapViewport viewport;
  CHECK(viewport.recenter(0.0, -180.0));
  MapViewport::VisibleTile tiles[MapViewport::MaximumVisibleTiles];
  size_t count = MapViewport::visibleTiles(
      viewport.state(), 304, 128, tiles,
      MapViewport::MaximumVisibleTiles);
  CHECK(count > 0);
  const uint32_t lastWorldTile =
    static_cast<uint32_t>((1UL << viewport.state().zoom) - 1UL);
  bool hasWrappedWestTile = false;
  for (size_t i = 0; i < count; ++i) {
    if (tiles[i].tile.x == lastWorldTile) hasWrappedWestTile = true;
  }
  CHECK(hasWrappedWestTile);

  CHECK(viewport.recenter(90.0, 0.0));
  count = MapViewport::visibleTiles(
      viewport.state(), 304, 128, tiles,
      MapViewport::MaximumVisibleTiles);
  for (size_t i = 0; i < count; ++i) {
    CHECK(tiles[i].tile.y < (1UL << viewport.state().zoom));
  }

  CHECK(viewport.recenter(-90.0, 0.0));
  count = MapViewport::visibleTiles(
      viewport.state(), 304, 128, tiles,
      MapViewport::MaximumVisibleTiles);
  CHECK(count > 0);
  for (size_t i = 0; i < count; ++i) {
    CHECK(tiles[i].tile.y < (1UL << viewport.state().zoom));
  }
  return true;
}

static bool testSixTileMaximumAndCentreOutOrdering() {
  MapViewport::State state;
  state.zoom = 16;
  state.centerX = 10.0 * 256.0 + 150.0;
  state.centerY = 10.0 * 256.0;
  state.valid = true;
  state.following = false;

  MapViewport::VisibleTile tiles[MapViewport::MaximumVisibleTiles];
  const size_t count = MapViewport::visibleTiles(
      state, 304, 128, tiles, MapViewport::MaximumVisibleTiles);
  CHECK(count == MapViewport::MaximumVisibleTiles);

  double previousDistance = -1.0;
  for (size_t i = 0; i < count; ++i) {
    const double centreX = tiles[i].screenX + 128.0;
    const double centreY = tiles[i].screenY + 128.0;
    const double dx = centreX - 152.0;
    const double dy = centreY - 64.0;
    const double distance = dx * dx + dy * dy;
    if (previousDistance >= 0.0) {
      CHECK(distance >= previousDistance);
    }
    previousDistance = distance;
  }
  return true;
}

int main() {
  CHECK(testInvalidViewportHasNoTiles());
  CHECK(testCentreAndVisibleTileCoverage());
  CHECK(testPanStopsFollowingAndRecenterRestoresIt());
  CHECK(testZoomPreservesCentreAndHonoursLimits());
  CHECK(testWorldWrappingAndPolarBounds());
  CHECK(testSixTileMaximumAndCentreOutOrdering());
  puts("Maps viewport tests passed.");
  return EXIT_SUCCESS;
}
