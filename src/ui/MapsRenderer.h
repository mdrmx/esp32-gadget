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

// The Maps MVP draws one 256px XYZ PNG tile at half scale. Networking and
// cache ownership live elsewhere; all PNG decoding runs on the display path.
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
    drawBasemap(view, target);
    drawLocation(view);
    drawGnssStatus(view);
    drawTracking(view);
    drawAttribution();
    drawTrackingControl(target, view);
  }

  void drawIncremental(
      const MapsApp::ViewState& view,
      uint8_t dirtyRegions) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr || dirtyRegions == MapsApp::DirtyNone) return;

    if ((dirtyRegions & MapsApp::DirtyMap) != 0) {
      target->fillRect(
          MapLeft, MapTop, MapSize, MapSize, colours_.background);
      drawBasemap(view, target);
    }
    if ((dirtyRegions & MapsApp::DirtyLocation) != 0) {
      target->fillRect(
          LocationRegionLeft, LocationRegionTop,
          LocationRegionWidth, LocationRegionHeight,
          colours_.background);
      drawLocation(view);
    }
    if ((dirtyRegions & MapsApp::DirtyGnssStatus) != 0) {
      target->fillRect(
          GnssRegionLeft, GnssRegionTop,
          GnssRegionWidth, GnssRegionHeight,
          colours_.background);
      drawGnssStatus(view);
    }
    if ((dirtyRegions & MapsApp::DirtyTracking) != 0) {
      target->fillRect(
          TrackingRegionLeft, TrackingRegionTop,
          TrackingRegionWidth, TrackingRegionHeight,
          colours_.background);
      drawTracking(view);
    }
    if ((dirtyRegions & MapsApp::DirtyTrackingControl) != 0) {
      target->fillRect(
          MapsApp::TrackingControlLeft,
          MapsApp::TrackingControlTop,
          MapsApp::TrackingControlRight - MapsApp::TrackingControlLeft,
          MapsApp::TrackingControlBottom - MapsApp::TrackingControlTop,
          colours_.background);
      drawTrackingControl(target, view);
    }
  }

  // Full-width copies preserve the existing 320px staging-canvas stride.
  static bool dirtyBounds(
      uint8_t dirtyRegions,
      int& left,
      int& top,
      int& width,
      int& height) {
    int dirtyTop = 240;
    int dirtyBottom = 0;
    if ((dirtyRegions & MapsApp::DirtyMap) != 0) {
      includeRegion(MapTop - 1, MapSize + 2, dirtyTop, dirtyBottom);
    }
    if ((dirtyRegions & MapsApp::DirtyLocation) != 0) {
      includeRegion(LocationRegionTop, LocationRegionHeight,
                    dirtyTop, dirtyBottom);
    }
    if ((dirtyRegions & MapsApp::DirtyGnssStatus) != 0) {
      includeRegion(GnssRegionTop, GnssRegionHeight,
                    dirtyTop, dirtyBottom);
    }
    if ((dirtyRegions & MapsApp::DirtyTracking) != 0) {
      includeRegion(TrackingRegionTop, TrackingRegionHeight,
                    dirtyTop, dirtyBottom);
    }
    if ((dirtyRegions & MapsApp::DirtyTrackingControl) != 0) {
      includeRegion(
          MapsApp::TrackingControlTop,
          MapsApp::TrackingControlBottom - MapsApp::TrackingControlTop,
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
    MapLeft = 8,
    MapTop = 44,
    MapSize = 128,
    LocationRegionLeft = 144,
    LocationRegionTop = 48,
    LocationRegionWidth = 168,
    LocationRegionHeight = 44,
    GnssRegionLeft = 144,
    GnssRegionTop = 96,
    GnssRegionWidth = 168,
    GnssRegionHeight = 34,
    TrackingRegionLeft = 144,
    TrackingRegionTop = 138,
    TrackingRegionWidth = 168,
    TrackingRegionHeight = 34
  };

  struct PngTileDrawContext {
    PNG* decoder;
    Arduino_GFX* target;
    int x;
    int y;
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

    if ((pDraw->y & 1) != 0) return 1;

    uint16_t sourceLine[MapTileCoordinates::TileSize];
    uint16_t scaledLine[MapSize];
    context->decoder->getLineAsRGB565(
        pDraw, sourceLine, PNG_RGB565_LITTLE_ENDIAN, 0x00FFFFFFUL);
    for (int x = 0; x < MapSize; ++x) {
      scaledLine[x] = sourceLine[x * 2];
    }
    context->target->draw16bitRGBBitmap(
        context->x, context->y + (pDraw->y / 2),
        scaledLine, MapSize, 1);
    return 1;
  }

  bool drawCachedTile(
      Arduino_GFX* target,
      const MapTileCoordinates::Tile& locationTile) const {
    if (target == nullptr || !tileCache_.contains(locationTile)) return false;
    size_t imageLength = 0;
    uint8_t* imageData = tileCache_.data(&imageLength);
    if (imageData == nullptr || imageLength < MapRasterTileCache::MinPngBytes ||
        imageLength > (size_t)0x7fffffff) {
      return false;
    }

    const int opened = pngDecoder_.openRAM(
        imageData, static_cast<int>(imageLength), drawTilePngLine);
    if (opened != PNG_SUCCESS) {
      tileCache_.clear();
      return false;
    }
    if (pngDecoder_.getWidth() != MapTileCoordinates::TileSize ||
        pngDecoder_.getHeight() != MapTileCoordinates::TileSize) {
      pngDecoder_.close();
      tileCache_.clear();
      return false;
    }

    PngTileDrawContext context;
    context.decoder = &pngDecoder_;
    context.target = target;
    context.x = MapLeft;
    context.y = MapTop;
    const int decoded =
      pngDecoder_.decode(&context, PNG_FAST_PALETTE);
    pngDecoder_.close();
    if (decoded != PNG_SUCCESS) {
      tileCache_.clear();
      return false;
    }

    int markerX = MapLeft +
      static_cast<int>(locationTile.pixelX / 2.0 + 0.5);
    int markerY = MapTop +
      static_cast<int>(locationTile.pixelY / 2.0 + 0.5);
    if (markerX < MapLeft + 5) markerX = MapLeft + 5;
    if (markerY < MapTop + 5) markerY = MapTop + 5;
    if (markerX >= MapLeft + MapSize - 5) {
      markerX = MapLeft + MapSize - 6;
    }
    if (markerY >= MapTop + MapSize - 5) {
      markerY = MapTop + MapSize - 6;
    }
    target->fillCircle(markerX, markerY, 5, 0xFFFF);
    target->fillCircle(markerX, markerY, 3, 0xE800);
    return true;
  }

  // Centre status labels within the map viewport rather than the full
  // display. Measuring with the active renderer avoids hard-coded character
  // width assumptions if the display font or text size changes.
  void drawMapCenteredText(
      const String& text,
      int y,
      uint8_t size,
      uint16_t colour) const {
    const int textWidth = textRenderer_.measureTextWidth(text, size);
    const int horizontalInset = 4;
    if (textWidth <= 0 || textWidth > MapSize - 2 * horizontalInset) {
      return;
    }

    const int x = MapLeft + (MapSize - textWidth) / 2;
    textRenderer_.drawText(text, x, y, size, colour);
  }

  void drawBasemap(
      const MapsApp::ViewState& view,
      Arduino_GFX* target) const {
    target->fillRect(
        MapLeft, MapTop, MapSize, MapSize, colours_.panel);

    MapTileCoordinates::Tile tile;
    const bool hasLocationTile = view.location.valid &&
      MapTileCoordinates::fromLocation(
          view.location.latitude, view.location.longitude, 16, tile);
    if (!hasLocationTile) {
      drawMapCenteredText(
          "WAITING FOR LOCATION", MapTop + 58, 1, colours_.ink);
    } else if (!drawCachedTile(target, tile)) {
      drawMapCenteredText(
          !tileProviderConfigured_
            ? "ADD MAPTILER KEY"
            : (tileCache_.hasTile()
                ? "WAITING FOR TILE"
                : "MAP NOT LOADED"),
          MapTop + 52, 1, colours_.ink);
      drawMapCenteredText(
          "MAPTILER / ZOOM 16", MapTop + 68, 1, colours_.muted);
    }
    // Keep the tile imagery inside a visible frame.
    target->drawRect(
        MapLeft, MapTop, MapSize, MapSize, colours_.ink);
  }

  void drawAttribution() const {
    textRenderer_.drawText(
        "© MapTiler | © OpenStreetMap contributors",
        8, 174, 1, colours_.ink);
  }

  void drawLocation(const MapsApp::ViewState& view) const {
    char line[72];
    const char* source = sourceName(view.location.source);
    const char* freshness =
      view.location.source == LocationSnapshotStore::Source::ConfiguredFallback
        ? "DEFAULT"
        : (view.locationFresh ? "FRESH" : "STALE");
    snprintf(line, sizeof(line), "LOCATION %s %s", source, freshness);
    textRenderer_.drawText(line, 144, 48, 1, colours_.ink);
    if (!view.location.valid) {
      textRenderer_.drawText(
          "Waiting for coordinates", 144, 64, 1, colours_.muted);
      return;
    }
    snprintf(
        line, sizeof(line), "%.5f, %.5f",
        static_cast<double>(view.location.latitude),
        static_cast<double>(view.location.longitude));
    textRenderer_.drawText(line, 144, 64, 1, colours_.ink);
    if (view.location.hasAccuracyRadius) {
      snprintf(
          line, sizeof(line), "Radius about %.0f m",
          static_cast<double>(view.location.accuracyRadiusMeters));
      textRenderer_.drawText(line, 144, 80, 1, colours_.muted);
    } else if (view.location.source ==
               LocationSnapshotStore::Source::Gnss) {
      textRenderer_.drawText(
          "GNSS accuracy not supplied", 144, 80, 1, colours_.muted);
    } else {
      textRenderer_.drawText(
          "No accuracy radius supplied", 144, 80, 1, colours_.muted);
    }
  }

  void drawGnssStatus(const MapsApp::ViewState& view) const {
    char line[72];
    const LocationSnapshotStore::GnssMetadata& gnss = view.location.gnss;
    const bool currentGga = gnss.hasGgaStatus &&
      static_cast<uint32_t>(view.nowMs - gnss.ggaObservedAtMs) <=
        LocationSnapshotStore::GnssFreshnessMs;
    const bool currentGsa = gnss.hasGsaStatus &&
      static_cast<uint32_t>(view.nowMs - gnss.gsaObservedAtMs) <=
        LocationSnapshotStore::GnssFreshnessMs;
    if (!currentGga && !currentGsa) {
      textRenderer_.drawText(
          "GNSS STATUS STALE", 144, 98, 1, colours_.muted);
      return;
    }
    const char* gga = currentGga
      ? (gnss.fixQuality > 0 ? "GGA FIX" : "GGA NO FIX")
      : "GGA --";
    const char* gsa = currentGsa
      ? fixTypeName(gnss.fixType)
      : "GSA --";
    snprintf(line, sizeof(line), "%s / %s", gga, gsa);
    textRenderer_.drawText(line, 144, 98, 1, colours_.muted);
    snprintf(
        line, sizeof(line), "SV %u",
        static_cast<unsigned>(
          currentGsa ? gnss.gsaSatelliteCount : gnss.satellitesUsed));
    if (currentGsa && gnss.hasPdop) {
      const size_t used = strlen(line);
      snprintf(
          line + used, sizeof(line) - used, "  DOP %.1f",
          static_cast<double>(gnss.pdop));
    }
    textRenderer_.drawText(line, 144, 114, 1, colours_.muted);
  }

  void drawTracking(const MapsApp::ViewState& view) const {
    const char* status = !view.trackingSessionActive
      ? "TRACKING STOPPED"
      : (view.trackingSampleFresh
          ? "TRACKING ON / FRESH"
          : "TRACKING ON / WAITING");
    textRenderer_.drawText(status, 144, 140, 1, colours_.ink);
    if (!view.trackingSessionActive) {
      const char* failure = trackingFailureName(view.trackingStatus);
      if (failure != nullptr) {
        textRenderer_.drawText(failure, 144, 156, 1, colours_.muted);
      }
    } else if (!view.trackingSampleFresh && view.tracking.hasSample) {
      textRenderer_.drawText(
          "LAST SAMPLE STALE", 144, 156, 1, colours_.muted);
    }
  }

  void drawTrackingControl(
      Arduino_GFX* target,
      const MapsApp::ViewState& view) const {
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
      case LocationSnapshotStore::Source::GoogleWifi: return "GOOGLE WIFI";
      case LocationSnapshotStore::Source::IpGeolocation: return "IP GEO";
      case LocationSnapshotStore::Source::ConfiguredFallback:
      default:
        return "CONFIGURED";
    }
  }

  static const char* fixTypeName(uint8_t fixType) {
    switch (fixType) {
      case 2: return "2D";
      case 3: return "3D";
      default: return "NO FIX";
    }
  }

  static const char* trackingFailureName(
      MapsApp::TrackingStatus status) {
    switch (status) {
      case MapsApp::TrackingStatus::ProviderUnavailable:
        return "PROVIDER UNAVAILABLE";
      case MapsApp::TrackingStatus::UnsupportedAccuracy:
        return "ACCURACY UNSUPPORTED";
      case MapsApp::TrackingStatus::InvalidOptions:
        return "INVALID OPTIONS";
      case MapsApp::TrackingStatus::CapacityReached:
        return "SESSION LIMIT";
      case MapsApp::TrackingStatus::ReleaseFailed:
        return "RELEASE FAILED";
      case MapsApp::TrackingStatus::Active:
      case MapsApp::TrackingStatus::Stopped:
      default:
        return nullptr;
    }
  }
};

#endif  // ESP32_GADGET_MAPS_RENDERER_H
