#ifndef ESP32_GADGET_MAPS_RENDERER_H
#define ESP32_GADGET_MAPS_RENDERER_H

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <PNGdec.h>
#include <stdio.h>
#include <string.h>

#include "../apps/maps/MapsApp.h"
#include "../apps/maps/MapRasterTileCache.h"
#include "../apps/maps/MapTileCoordinates.h"
#include "../hardware/DisplayManager.h"
#include "HeaderRenderer.h"
#include "TextRenderer.h"

// Draws a full-resolution, 304 x 128 XYZ viewport. PNG decoding and display
// writes happen only on the main loop; the tile worker never touches the LCD.
class MapsRenderer {
 public:
  struct Colours {
    uint16_t background;
    uint16_t panel;
    uint16_t ink;
    uint16_t muted;
    uint16_t buttonText;
    uint16_t activeButtonBackground;
    uint16_t activeButtonText;
  };

  MapsRenderer(
      DisplayManager& displayManager,
      HeaderRenderer& headerRenderer,
      TextRenderer& textRenderer,
      MapRasterTileCache& tileCache,
      PNG& pngDecoder,
      const Colours& colours,
      bool tileProviderConfigured)
      : displayManager_(displayManager),
        headerRenderer_(headerRenderer),
        textRenderer_(textRenderer),
        tileCache_(tileCache),
        pngDecoder_(pngDecoder),
        colours_(colours),
        tileProviderConfigured_(tileProviderConfigured) {}

  void draw(
      const MapsApp::ViewState& view,
      const String& clockText) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) return;

    target->fillScreen(colours_.background);
    headerRenderer_.draw(
        "MAPS", clockText,
        colours_.background, colours_.ink, colours_.ink);
    drawMap(view, target);
    drawLocationStatus(view);
    drawTrackingControl(target, view);
  }

  void drawIncremental(
      const MapsApp::ViewState& view,
      uint8_t dirtyRegions) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr || dirtyRegions == MapsApp::DirtyNone) return;

    if ((dirtyRegions & MapsApp::DirtyMap) != 0) {
      target->fillRect(
          MapsApp::MapViewportLeft, MapsApp::MapViewportTop - 1,
          MapsApp::MapViewportWidth, MapsApp::MapViewportHeight + 2,
          colours_.background);
      drawMap(view, target);
    }
    if ((dirtyRegions & (MapsApp::DirtyLocation |
                         MapsApp::DirtyGnssStatus)) != 0) {
      target->fillRect(
          8, StatusTop, 304, StatusHeight, colours_.background);
      drawLocationStatus(view);
    }
    if ((dirtyRegions & (MapsApp::DirtyTracking |
                         MapsApp::DirtyTrackingControl)) != 0) {
      target->fillRect(
          MapsApp::TrackingControlLeft,
          MapsApp::TrackingControlTop,
          MapsApp::TrackingControlRight - MapsApp::TrackingControlLeft,
          MapsApp::TrackingControlBottom - MapsApp::TrackingControlTop,
          colours_.background);
      drawTrackingControl(target, view);
    }
  }

  // Staged copies retain the 320px framebuffer stride. A single bounding
  // rectangle is enough because the map, status and tracking regions are
  // vertically adjacent and static header updates use their own path.
  static bool dirtyBounds(
      uint8_t dirtyRegions,
      int& left,
      int& top,
      int& width,
      int& height) {
    int dirtyTop = 240;
    int dirtyBottom = 0;
    if ((dirtyRegions & MapsApp::DirtyMap) != 0) {
      includeRegion(
          MapsApp::MapViewportTop - 1,
          MapsApp::MapViewportHeight + 2,
          dirtyTop, dirtyBottom);
    }
    if ((dirtyRegions & (MapsApp::DirtyLocation |
                         MapsApp::DirtyGnssStatus)) != 0) {
      includeRegion(StatusTop, StatusHeight, dirtyTop, dirtyBottom);
    }
    if ((dirtyRegions & (MapsApp::DirtyTracking |
                         MapsApp::DirtyTrackingControl)) != 0) {
      includeRegion(
          MapsApp::TrackingControlTop,
          MapsApp::TrackingControlBottom -
            MapsApp::TrackingControlTop,
          dirtyTop, dirtyBottom);
    }
    if (dirtyBottom <= dirtyTop) {
      left = top = width = height = 0;
      return false;
    }
    left = 0;
    top = dirtyTop;
    width = 320;
    height = dirtyBottom - dirtyTop;
    return true;
  }

 private:
  enum {
    MapLeft = MapsApp::MapViewportLeft,
    MapTop = MapsApp::MapViewportTop,
    MapWidth = MapsApp::MapViewportWidth,
    MapHeight = MapsApp::MapViewportHeight,
    StatusTop = 174,
    StatusHeight = 8,
    ControlWidth = 28,
    ControlHeight = 22
  };

  struct PngTileDrawContext {
    PNG* decoder;
    Arduino_GFX* target;
    int screenX;
    int screenY;
  };

  DisplayManager& displayManager_;
  HeaderRenderer& headerRenderer_;
  TextRenderer& textRenderer_;
  MapRasterTileCache& tileCache_;
  PNG& pngDecoder_;
  Colours colours_;
  bool tileProviderConfigured_;

  static void includeRegion(
      int regionTop,
      int regionHeight,
      int& dirtyTop,
      int& dirtyBottom) {
    if (regionTop < dirtyTop) dirtyTop = regionTop;
    if (regionTop + regionHeight > dirtyBottom) {
      dirtyBottom = regionTop + regionHeight;
    }
  }

  static int drawTilePngLine(PNGDRAW* pDraw) {
    if (pDraw == nullptr || pDraw->pUser == nullptr ||
        pDraw->iWidth != MapTileCoordinates::TileSize) {
      return 0;
    }

    PngTileDrawContext* context =
      static_cast<PngTileDrawContext*>(pDraw->pUser);
    if (context->decoder == nullptr || context->target == nullptr) return 0;

    const int screenY = context->screenY + pDraw->y;
    if (screenY < MapTop || screenY >= MapTop + MapHeight) return 1;

    uint16_t sourceLine[MapTileCoordinates::TileSize];
    context->decoder->getLineAsRGB565(
        pDraw, sourceLine, PNG_RGB565_LITTLE_ENDIAN, 0x00FFFFFFUL);

    const int tileLeft = context->screenX;
    const int tileRight = tileLeft + MapTileCoordinates::TileSize;
    const int visibleLeft = tileLeft < MapLeft ? MapLeft : tileLeft;
    const int visibleRight =
      tileRight > MapLeft + MapWidth ? MapLeft + MapWidth : tileRight;
    if (visibleRight <= visibleLeft) return 1;

    const int sourceLeft = visibleLeft - tileLeft;
    const int visibleWidth = visibleRight - visibleLeft;
    context->target->draw16bitRGBBitmap(
        visibleLeft, screenY, sourceLine + sourceLeft, visibleWidth, 1);
    return 1;
  }

  bool drawCachedTile(
      Arduino_GFX* target,
      const MapViewport::VisibleTile& visible) const {
    if (target == nullptr || !tileCache_.contains(visible.tile)) {
      return false;
    }

    size_t imageLength = 0;
    uint8_t* imageData = tileCache_.data(visible.tile, &imageLength);
    if (imageData == nullptr ||
        imageLength < MapRasterTileCache::MinPngBytes ||
        imageLength > static_cast<size_t>(0x7fffffff)) {
      return false;
    }

    const int opened = pngDecoder_.openRAM(
        imageData, static_cast<int>(imageLength), drawTilePngLine);
    if (opened != PNG_SUCCESS) {
      tileCache_.remove(visible.tile);
      return false;
    }
    if (pngDecoder_.getWidth() != MapTileCoordinates::TileSize ||
        pngDecoder_.getHeight() != MapTileCoordinates::TileSize) {
      pngDecoder_.close();
      return false;
    }

    PngTileDrawContext context;
    context.decoder = &pngDecoder_;
    context.target = target;
    context.screenX = MapLeft + visible.screenX;
    context.screenY = MapTop + visible.screenY;
    const int decoded =
      pngDecoder_.decode(&context, PNG_FAST_PALETTE);
    pngDecoder_.close();
    return decoded == PNG_SUCCESS;
  }

  void drawMap(
      const MapsApp::ViewState& view,
      Arduino_GFX* target) const {
    if (target == nullptr) return;

    target->fillRect(MapLeft, MapTop, MapWidth, MapHeight, colours_.panel);

    MapViewport::VisibleTile visible[MapViewport::MaximumVisibleTiles];
    const size_t visibleCount = MapViewport::visibleTiles(
        view.mapViewport, MapWidth, MapHeight,
        visible, MapViewport::MaximumVisibleTiles);

    size_t drawn = 0;
    for (size_t i = 0; i < visibleCount; ++i) {
      if (drawCachedTile(target, visible[i])) ++drawn;
    }

    if (visibleCount == 0) {
      drawMapCenteredText(
          "WAITING FOR LOCATION", MapTop + 58, 1, colours_.ink);
    } else if (drawn == 0) {
      drawMapCenteredText(
          !tileProviderConfigured_
            ? "ADD MAPTILER KEY"
            : (tileCache_.hasTile()
                ? "LOADING MAP TILES"
                : "MAP NOT LOADED"),
          MapTop + 58, 1, colours_.ink);
    } else if (drawn < visibleCount) {
      textRenderer_.drawText(
          "LOADING TILES", MapLeft + 5, MapTop + 26,
          1, colours_.ink);
    }

    drawLocationMarker(view, target);
    drawViewportControls(target, view);
    drawAttribution(target);
    target->drawRect(MapLeft, MapTop, MapWidth, MapHeight, colours_.ink);
  }

  void drawLocationMarker(
      const MapsApp::ViewState& view,
      Arduino_GFX* target) const {
    if (!view.location.valid || target == nullptr) return;

    int x = 0;
    int y = 0;
    if (!MapViewport::locationPosition(
          view.mapViewport,
          view.location.latitude,
          view.location.longitude,
          MapWidth, MapHeight, x, y)) {
      return;
    }

    const int markerX = MapLeft + x;
    const int markerY = MapTop + y;
    target->fillCircle(markerX, markerY, 7, 0xFFFF);
    target->fillCircle(markerX, markerY, 5, 0xE800);
    target->fillCircle(markerX, markerY, 2, 0xFFFF);
  }

  void drawViewportControls(
      Arduino_GFX* target,
      const MapsApp::ViewState& view) const {
    if (target == nullptr) return;

    drawControl(
        target,
        MapsApp::MapZoomControlLeft, MapsApp::MapRecenterTop,
        ControlWidth, ControlHeight,
        "R");
    drawControl(
        target,
        MapsApp::MapZoomControlLeft, MapsApp::MapZoomInTop,
        ControlWidth, ControlHeight,
        "+");
    drawControl(
        target,
        MapsApp::MapZoomControlLeft, MapsApp::MapZoomOutTop,
        ControlWidth, ControlHeight,
        "-");

    char zoom[8];
    snprintf(zoom, sizeof(zoom), "Z%u",
             static_cast<unsigned>(view.mapViewport.zoom));
    drawControl(
        target,
        MapLeft + 4, MapTop + 4, 28, 18,
        zoom);
  }

  void drawControl(
      Arduino_GFX* target,
      int x,
      int y,
      int width,
      int height,
      const char* label) const {
    target->fillRoundRect(
        x, y, width, height, 3, colours_.background);
    target->drawRoundRect(
        x, y, width, height, 3, colours_.ink);
    const String labelText(label);
    const int labelWidth = textRenderer_.measureTextWidth(labelText, 1);
    if (labelWidth > 0 && labelWidth < width) {
      textRenderer_.drawText(
          labelText, x + (width - labelWidth) / 2, y + 7,
          1, colours_.ink);
    }
  }

  void drawAttribution(Arduino_GFX* target) const {
    const int x = MapLeft + 3;
    const int y = MapTop + MapHeight - 12;
    target->fillRect(x - 1, y - 1, 260, 11, colours_.background);
    textRenderer_.drawText(
        "© MapTiler | © OpenStreetMap contributors",
        x, y + 1, 1, colours_.ink);
  }

  void drawLocationStatus(const MapsApp::ViewState& view) const {
    char line[80];
    const char* source = sourceName(view.location.source);
    const char* freshness =
      view.location.source ==
          LocationSnapshotStore::Source::ConfiguredFallback
        ? "DEFAULT"
        : (view.locationFresh ? "FRESH" : "STALE");

    if (!view.location.valid) {
      snprintf(line, sizeof(line), "LOCATION %s", freshness);
    } else {
      snprintf(
          line, sizeof(line), "%s %s  %.5f, %.5f",
          source, freshness,
          static_cast<double>(view.location.latitude),
          static_cast<double>(view.location.longitude));
    }
    textRenderer_.drawText(line, 8, StatusTop, 1, colours_.ink);
  }

  void drawTrackingControl(
      Arduino_GFX* target,
      const MapsApp::ViewState& view) const {
    if (target == nullptr) return;
    const bool active = view.trackingSessionActive;
    const uint16_t fill = active
      ? colours_.activeButtonBackground
      : colours_.ink;
    const uint16_t labelColour = active
      ? colours_.activeButtonText
      : colours_.buttonText;
    target->fillRoundRect(
        MapsApp::TrackingControlLeft,
        MapsApp::TrackingControlTop,
        MapsApp::TrackingControlRight - MapsApp::TrackingControlLeft,
        MapsApp::TrackingControlBottom - MapsApp::TrackingControlTop,
        5, fill);
    textRenderer_.drawCenteredText(
        active ? "STOP LIVE TRACKING" : "START LIVE TRACKING",
        MapsApp::TrackingControlTop + 9, 1, labelColour);
  }

  static const char* sourceName(LocationSnapshotStore::Source source) {
    switch (source) {
      case LocationSnapshotStore::Source::Gnss: return "GNSS";
      case LocationSnapshotStore::Source::GoogleWifi: return "WIFI";
      case LocationSnapshotStore::Source::IpGeolocation: return "IP";
      case LocationSnapshotStore::Source::ConfiguredFallback:
      default:
        return "DEFAULT";
    }
  }

  void drawMapCenteredText(
      const String& text,
      int y,
      uint8_t size,
      uint16_t colour) const {
    const int textWidth = textRenderer_.measureTextWidth(text, size);
    if (textWidth <= 0 || textWidth > MapWidth - 8) return;
    const int x = MapLeft + (MapWidth - textWidth) / 2;
    textRenderer_.drawText(text, x, y, size, colour);
  }
};

#endif  // ESP32_GADGET_MAPS_RENDERER_H
