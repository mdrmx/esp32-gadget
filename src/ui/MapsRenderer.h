#ifndef ESP32_GADGET_MAPS_RENDERER_H
#define ESP32_GADGET_MAPS_RENDERER_H

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <stdio.h>
#include <string.h>

#include "../apps/maps/MapsApp.h"
#include "../hardware/DisplayManager.h"
#include "HeaderRenderer.h"
#include "TextRenderer.h"

// Provider-neutral first Maps screen. The static frame is drawn only when the
// app enters/resumes; changing location data repaints only its affected rows.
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
      const Colours& colours)
      : displayManager_(displayManager),
        headerRenderer_(headerRenderer),
        textRenderer_(textRenderer),
        colours_(colours) {}

  void draw(
      const MapsApp::ViewState& view,
      const String& clockText) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr) {
      return;
    }

    target->fillScreen(colours_.background);
    headerRenderer_.draw(
        "MAPS", clockText,
        colours_.background, colours_.ink, colours_.ink);

    target->drawRoundRect(10, 46, 300, 44, 5, colours_.ink);
    // Use the high-contrast ink colour for small text; the orange accent is
    // reserved for larger decorative areas, not small labels on paper.
    textRenderer_.drawCenteredText(
        "BASEMAP NOT CONFIGURED", 55, 1, colours_.ink);
    textRenderer_.drawCenteredText(
        "Map data source will be selected separately", 72, 1,
        colours_.muted);

    drawLocation(view);
    drawGnssStatus(view);
    drawTracking(view);
    drawTrackingControl(target, view);
  }

  void drawIncremental(
      const MapsApp::ViewState& view,
      uint8_t dirtyRegions) const {
    Arduino_GFX* target = displayManager_.target();
    if (target == nullptr || dirtyRegions == MapsApp::DirtyNone) {
      return;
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

  // All dynamic Maps areas share the same horizontal span. Return one
  // rectangle covering the dirty rows so the sketch can transfer a single
  // bitmap region from the staging canvas to the physical display.
  static bool dirtyBounds(
      uint8_t dirtyRegions,
      int& left,
      int& top,
      int& width,
      int& height) {
    int dirtyTop = 240;
    int dirtyBottom = 0;
    if ((dirtyRegions & MapsApp::DirtyLocation) != 0) {
      if (LocationRegionTop < dirtyTop) dirtyTop = LocationRegionTop;
      if (LocationRegionTop + LocationRegionHeight > dirtyBottom) {
        dirtyBottom = LocationRegionTop + LocationRegionHeight;
      }
    }
    if ((dirtyRegions & MapsApp::DirtyGnssStatus) != 0) {
      if (GnssRegionTop < dirtyTop) dirtyTop = GnssRegionTop;
      if (GnssRegionTop + GnssRegionHeight > dirtyBottom) {
        dirtyBottom = GnssRegionTop + GnssRegionHeight;
      }
    }
    if ((dirtyRegions & MapsApp::DirtyTracking) != 0) {
      if (TrackingRegionTop < dirtyTop) dirtyTop = TrackingRegionTop;
      if (TrackingRegionTop + TrackingRegionHeight > dirtyBottom) {
        dirtyBottom = TrackingRegionTop + TrackingRegionHeight;
      }
    }
    if ((dirtyRegions & MapsApp::DirtyTrackingControl) != 0) {
      if (MapsApp::TrackingControlTop < dirtyTop) {
        dirtyTop = MapsApp::TrackingControlTop;
      }
      if (MapsApp::TrackingControlBottom > dirtyBottom) {
        dirtyBottom = MapsApp::TrackingControlBottom;
      }
    }
    if (dirtyBottom <= dirtyTop) {
      left = top = width = height = 0;
      return false;
    }

    // The backing framebuffer has a 320-pixel stride. Arduino_GFX's
    // bitmap API expects tightly packed rows, so transfer complete screen
    // rows from x=0 rather than a narrower rectangle with a mismatched stride.
    left = 0;
    top = dirtyTop;
    width = 320;
    height = dirtyBottom - dirtyTop;
    return true;
  }

 private:
  enum {
    LocationRegionLeft = 8,
    LocationRegionTop = 94,
    LocationRegionWidth = 304,
    LocationRegionHeight = 50,
    GnssRegionLeft = 8,
    GnssRegionTop = 144,
    GnssRegionWidth = 304,
    GnssRegionHeight = 16,
    TrackingRegionLeft = 8,
    TrackingRegionTop = 162,
    TrackingRegionWidth = 304,
    TrackingRegionHeight = 14
  };

  DisplayManager& displayManager_;
  HeaderRenderer& headerRenderer_;
  TextRenderer& textRenderer_;
  Colours colours_;

  void drawLocation(const MapsApp::ViewState& view) const {
    char line[72];

    const char* source = sourceName(view.location.source);
    const char* freshness =
      view.location.source == LocationSnapshotStore::Source::ConfiguredFallback
        ? "DEFAULT"
        : (view.locationFresh ? "FRESH" : "STALE");
    snprintf(
        line, sizeof(line), "LOCATION  %s  %s",
        source, freshness);
    textRenderer_.drawText(line, 12, 98, 1, colours_.ink);

    if (view.location.valid) {
      snprintf(
          line, sizeof(line), "%.5f, %.5f",
          static_cast<double>(view.location.latitude),
          static_cast<double>(view.location.longitude));
      textRenderer_.drawText(line, 12, 112, 2, colours_.ink);

      if (view.location.hasAccuracyRadius) {
        snprintf(
            line, sizeof(line), "Provider radius about %.0f m",
            static_cast<double>(view.location.accuracyRadiusMeters));
      } else if (view.location.source ==
                 LocationSnapshotStore::Source::Gnss) {
        snprintf(line, sizeof(line), "GNSS: no metre accuracy radius supplied");
      } else {
        snprintf(line, sizeof(line), "No provider accuracy radius supplied");
      }
      textRenderer_.drawText(line, 12, 132, 1, colours_.muted);
    } else {
      textRenderer_.drawText(
          "Waiting for a valid location", 12, 116, 1, colours_.muted);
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
      snprintf(line, sizeof(line), "GNSS receiver status stale / unavailable");
    } else {
      const char* gga = currentGga
        ? (gnss.fixQuality > 0 ? "FIX" : "NO FIX")
        : "GGA --";
      const char* gsa = currentGsa
        ? fixTypeName(gnss.fixType)
        : "GSA --";
      snprintf(
          line, sizeof(line), "GNSS %s / %s  SV %u",
          gga, gsa,
          static_cast<unsigned>(
            currentGsa ? gnss.gsaSatelliteCount : gnss.satellitesUsed));
      if (currentGsa && gnss.hasPdop) {
        const size_t used = strlen(line);
        if (used < sizeof(line)) {
          snprintf(
              line + used, sizeof(line) - used, "  DOP %.1f",
              static_cast<double>(gnss.pdop));
        }
      }
    }
    textRenderer_.drawText(line, 12, 148, 1, colours_.muted);
  }

  void drawTracking(const MapsApp::ViewState& view) const {
    char line[72];
    if (!view.trackingSessionActive) {
      const char* failure = trackingFailureName(view.trackingStatus);
      if (failure != nullptr) {
        snprintf(line, sizeof(line), "TRACKING NOT STARTED: %s", failure);
      } else {
        snprintf(line, sizeof(line), "TRACKING STOPPED");
      }
      textRenderer_.drawText(line, 12, 166, 1, colours_.ink);
      return;
    }

    if (!view.trackingSampleFresh) {
      textRenderer_.drawText(
          view.tracking.hasSample
            ? "TRACKING ON - LAST SAMPLE STALE"
            : "TRACKING ON - WAITING FOR FRESH GNSS",
          12, 166, 1, colours_.ink);
      return;
    }

    snprintf(
        line, sizeof(line), "LIVE %.5f, %.5f",
        static_cast<double>(view.tracking.latitude),
        static_cast<double>(view.tracking.longitude));
    textRenderer_.drawText(line, 12, 166, 1, colours_.ink);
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
    const char* label = active
      ? "STOP LIVE TRACKING"
      : "START LIVE TRACKING";
    textRenderer_.drawCenteredText(
        label,
        MapsApp::TrackingControlTop + 10,
        1,
        labelColour);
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
