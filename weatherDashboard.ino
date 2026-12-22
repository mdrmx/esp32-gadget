#include <algorithm>
#include <WiFi.h>
#include <Arduino_GFX_Library.h>
#include <PNGdec.h>
#include <time.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <stdlib.h>
#include "secrets.h"

#ifndef MAPTILER_API_KEY
#define MAPTILER_API_KEY ""
#endif
#include "src/input/TouchSample.h"
#include "src/input/BottomEdgeSwipeGesture.h"
#include "src/input/GestureCode.h"
#include "src/input/GestureRecognizer.h"
#include "src/input/InteractionArbiter.h"
#include "src/ui/ScrollController.h"
#include "src/ui/TextRenderer.h"
#include "src/ui/Typography.h"
#include "src/ui/ForecastModeSelectorRenderer.h"
#include "src/ui/HeaderRenderer.h"
#include "src/ui/ApplicationLauncherRenderer.h"
#include "src/ui/icons/LauncherPngAssets.h"
#include "src/ui/StatusScreenRenderer.h"
#include "src/ui/WiFiSettingsRenderer.h"
#include "src/ui/ForecastListItemRenderer.h"
#include "src/ui/ForecastListViewportRenderer.h"
#include "src/ui/ForecastGraphRenderer.h"
#include "src/ui/WeatherMetricCardRenderer.h"
#include "src/ui/WeatherMetricsViewportRenderer.h"
#include "src/ui/WeatherConditionsRenderer.h"
#include "src/hardware/DisplayManager.h"
#include "src/hardware/Cst816Reader.h"
#include "src/hardware/PhotoresistorReader.h"
#include "src/hardware/BatteryVoltageReader.h"
#include "src/services/DisplayPowerPolicy.h"
#include "src/services/AdaptiveBrightnessPolicy.h"
#include "src/services/BatteryMonitorPolicy.h"
#include "src/services/TimeService.h"
#include "src/services/ConnectivityBackend.h"
#include "src/services/ConnectivityManager.h"
#include "src/services/WiFiBackend.h"
#include "src/services/WiFiProfileStore.h"
#include "src/services/PreferencesWiFiProfileStorage.h"
#include "src/services/WiFiNetworkScanner.h"
#include "src/services/WiFiAvailabilitySnapshot.h"
#include "src/services/WiFiAvailabilityRefreshPolicy.h"
#include "src/services/WiFiSignalMeter.h"
#include "src/services/Esp32WiFiScanBackend.h"
#include "src/services/Esp32WiFiGeolocationScanBackend.h"
#include "src/services/LocationService.h"
#include "src/services/LocationSnapshot.h"
#include "src/services/LocationSourceArbitration.h"
#include "src/services/LocationOptions.h"
#include "src/services/LocationDemandManager.h"
#include "src/services/LocationTrackingPublisher.h"
#include "src/services/LocationAcquisitionPolicy.h"
#include "src/services/Esp32LocationLookupWorker.h"
#include "src/services/Esp32GnssProvider.h"
#include "src/services/IrTransceiverService.h"
#include "src/services/IRNecCaptureService.h"
#include "src/hardware/IRHardwareConfig.h"
#include "src/services/PreferencesRemotePresetStorage.h"
#include "src/services/DeviceSettingsStore.h"
#include "src/services/PreferencesDeviceSettingsStorage.h"
#include "src/apps/ApplicationManager.h"
#include "src/apps/ApplicationLauncherController.h"
#include "src/apps/weather/Esp32WeatherApp.h"
#include "src/apps/weather/WeatherMetricCatalog.h"
#include "src/apps/remote/RemoteControlApp.h"
#include "src/apps/maps/MapsApp.h"
#include "src/apps/settings/SettingsApp.h"
#include "src/apps/settings/SettingsLayout.h"
#include "src/apps/maps/MapTileCoordinates.h"
#include "src/apps/maps/MapRasterTileCache.h"
#include "src/services/Esp32MapTileWorker.h"
#include "src/ui/RemoteControlRenderer.h"
#include "src/ui/MapsRenderer.h"
#include "src/ui/RemotePresetEditorRenderer.h"
#include "src/ui/SettingsRenderer.h"

// Owns registered application lifecycles; the sketch remains the composition root.
ApplicationManager applicationManager;
ApplicationLauncherController applicationLauncherController(applicationManager);

// Application objects borrow platform-owned services and renderers.
Esp32WeatherApp weatherApp;
PreferencesDeviceSettingsStorage deviceSettingsStorage;
DeviceSettingsStore<PreferencesDeviceSettingsStorage> deviceSettingsStore(
    deviceSettingsStorage);
SettingsApp<PreferencesDeviceSettingsStorage> settingsApp(deviceSettingsStore);

// =====================================================
// CONFIGURATION
// =====================================================

// Set to 1 for deterministic offline UI development. Live weather and
// Wi-Fi positioning (with IP geolocation fallback) are enabled by default.
#define USE_DEMO_WEATHER_DATA 0

#if USE_DEMO_WEATHER_DATA
  #define DEBUG_PRINT(...) Serial.print(__VA_ARGS__)
  #define DEBUG_PRINTLN(...) Serial.println(__VA_ARGS__)
  #define DEBUG_PRINTF(...) Serial.printf(__VA_ARGS__)
#else
  #define DEBUG_PRINT(...) do {} while (0)
  #define DEBUG_PRINTLN(...) do {} while (0)
  #define DEBUG_PRINTF(...) do {} while (0)
#endif

const char* wifiSsid = WIFI_SSID;
const char* wifiPassword = WIFI_PASSWORD;
const char* apiKey = OPENWEATHER_API_KEY;
const char* CITY = "Manchester,GB";
float locationLat = 53.4808f;
float locationLon = -2.2426f;
// Prefer a reverse-geocoded display name, with the IP provider's city as a
// fallback. Keep it separate from the weather provider's station name.
String locationDisplayName = "";

// =====================================================
// TIME SERVICE
// =====================================================

TimeService timeService;

// Platform connectivity owns Wi-Fi association lifecycle. WeatherApp starts
// and observes connection state through injected hooks; the platform loop
// advances the manager before each WeatherApp update.
WiFiBackend wifiBackend;
ConnectivityManager connectivityManager(wifiBackend);
PreferencesWiFiProfileStorage wifiProfileStorage;
typedef WiFiProfileStore<PreferencesWiFiProfileStorage> PersistentWiFiProfileStore;
PersistentWiFiProfileStore wifiProfileStore(wifiProfileStorage);
Esp32WiFiScanBackend wifiScanBackend;
WiFiNetworkScanner wifiNetworkScanner(wifiScanBackend);
WiFiAvailabilitySnapshot wifiAvailabilitySnapshot;
WiFiAvailabilityRefreshPolicy wifiAvailabilityRefreshPolicy;
WiFiSignalMeter wifiSignalMeter;
uint32_t wifiSignalLastSampleMs = 0;

// WiFiBackend borrows these RAM strings. Keep this copy alive for the full
// device lifetime, independently from temporary Preferences read buffers.
PersistentWiFiProfileStore::Profile activeWiFiProfile = {};

// LocationService consumes a platform-neutral scan capability. The ESP32
// adapter owns the Arduino Wi-Fi scan calls; the scanner owns Google AP policy.
Esp32WiFiGeolocationScanBackend wifiGeolocationScanBackend;
WiFiGeolocationScanner wifiGeolocationScanner(wifiGeolocationScanBackend);
LocationService locationService(wifiGeolocationScanner);
LocationSnapshotStore locationSnapshotStore;
// The platform owns the WPI430 UART and continuously drains it in bounded
// main-loop slices. Applications consume only LocationSnapshotStore.
Esp32GnssProvider gnssProvider(Serial1);
// Provider capabilities are configured only after the worker successfully
// starts. Demo mode or worker initialisation failure therefore rejects demand.
LocationDemandManager locationDemandManager;
// Tracks a separate session-scoped GNSS sample stream. The shared location
// snapshot continues receiving every valid fix to preserve freshness.
LocationTrackingPublisher locationTrackingPublisher;
// Maps is the first foreground consumer of the session-scoped GNSS stream.
MapsApp mapsApp(locationSnapshotStore, locationDemandManager,
                locationTrackingPublisher);
Esp32LocationLookupWorker locationLookupWorker;
LocationAcquisitionPolicy locationAcquisitionPolicy;
IRTransceiverService irTransceiverService;
IRNecCaptureService irNecCaptureService;
PreferencesRemotePresetStorage remotePresetStorage;
typedef RemoteControlApp<
    PreferencesRemotePresetStorage,
    IRNecCaptureService> Esp32RemoteControlApp;
Esp32RemoteControlApp remoteControlApp(
    remotePresetStorage, irNecCaptureService);
bool locationLookupInProgress = false;
bool mapsTileRequestInProgress = false;
uint32_t appliedLocationSnapshotRevision = 0;
bool gnssFirstFixLogged = false;
bool hasLoggedLocationSource = false;
LocationSnapshotStore::Source lastLoggedLocationSource =
  LocationSnapshotStore::Source::ConfiguredFallback;

// Shared-header redraw cache and cadence are platform presentation state.
String lastHeaderClock = "";
uint32_t lastPlatformClockRefreshMs = 0;

// =====================================================
// DISPLAY
// =====================================================

// Owns the physical display, render target, dimensions and off-screen buffers.
DisplayManager displayManager;
DisplayPowerPolicy displayPowerPolicy;
PhotoresistorReader photoresistorReader;
AdaptiveBrightnessPolicy adaptiveBrightnessPolicy;
BatteryVoltageReader batteryVoltageReader;
BatteryMonitorPolicy batteryMonitorPolicy;
bool batteryMonitoringReady = false;
uint32_t lastBatteryDiagnosticMs = 0;
static const uint16_t PHOTORESISTOR_DARK_ADC = 415;
static const uint16_t PHOTORESISTOR_BRIGHT_ADC = 3500;
uint32_t lastPhotoresistorDiagnosticMs = 0;
TextRenderer textRenderer(displayManager);
WeatherConditionsRenderer weatherConditionsRenderer(textRenderer);
HeaderRenderer headerRenderer(displayManager, textRenderer);
StatusScreenRenderer statusScreenRenderer(
  displayManager, headerRenderer, textRenderer);

// =====================================================
// TOUCH
// =====================================================

// The raw reader owns I2C access and the recognizer interprets controller
// samples. Weather chooses view owners and retains view-specific suppression/actions.
Cst816Reader touchReader;
GestureRecognizer gestureRecognizer;
BottomEdgeSwipeGesture applicationLauncherGesture;
// Weather-specific interaction arbitration and transient touch state are owned by WeatherApp.


// =====================================================
// COLOURS
// =====================================================

// Warm paper, ink and burnt-orange palette inspired by e-ink devices.
// Shared OS palette supplied for the e-ink / retro-terminal visual style.
const uint16_t BG = 0xFF9C;          // #FEF3E2 — warm off-white paper
const uint16_t PANEL = BG;              // Card surfaces stay paper-coloured.
const uint16_t BURNT_ORANGE_LIGHT = 0xF56A; // #F4AE52 — lighter burnt orange.
const uint16_t UI_INK = 0x28C1;      // #2A1A0E — dark brown ink
const uint16_t ACCENT = 0xD303;      // #D4621A — burnt orange
const uint16_t MUTED = UI_INK;        // Secondary text remains ink-coloured.
const uint16_t UI_ORANGE = ACCENT;
const uint16_t ERROR_COLOUR = ACCENT;

const StatusScreenRenderer::Colours STATUS_SCREEN_COLOURS = {
  BG, PANEL, UI_INK, UI_INK, UI_INK, UI_INK, UI_INK
};

const ApplicationLauncherRenderer::Colours APPLICATION_LAUNCHER_COLOURS = {
  BG, BG, UI_INK, UI_INK, ACCENT, UI_INK
};

ApplicationLauncherRenderer applicationLauncherRenderer(
  displayManager, textRenderer, APPLICATION_LAUNCHER_COLOURS);

PNG weatherPngDecoder;
MapRasterTileCache mapsRasterTileCache;
Esp32MapTileWorker mapsTileWorker;

const MapsRenderer::Colours MAPS_RENDERER_COLOURS = {
  BG, PANEL, UI_INK, MUTED, BG, BURNT_ORANGE_LIGHT, UI_INK
};
MapsRenderer mapsRenderer(
  displayManager, headerRenderer, textRenderer,
  mapsRasterTileCache, weatherPngDecoder, MAPS_RENDERER_COLOURS,
  MAPTILER_API_KEY[0] != '\0');

const RemoteControlRenderer::Colours REMOTE_CONTROL_COLOURS = {
  BG, BG, UI_INK, BURNT_ORANGE_LIGHT
};
RemoteControlRenderer remoteControlRenderer(
  displayManager, REMOTE_CONTROL_COLOURS);

const RemotePresetEditorRenderer::Colours REMOTE_PRESET_EDITOR_COLOURS = {
  BG, BG, UI_INK, BURNT_ORANGE_LIGHT, MUTED
};
RemotePresetEditorRenderer remotePresetEditorRenderer(
  displayManager, headerRenderer, REMOTE_PRESET_EDITOR_COLOURS);

const WiFiSettingsRenderer::Colours WIFI_SETTINGS_COLOURS = {
  BG, BG, UI_INK, UI_INK, ACCENT, BURNT_ORANGE_LIGHT, ACCENT
};

const SettingsRenderer::Colours SETTINGS_RENDERER_COLOURS = {
  BG, BG, UI_INK, UI_INK, ACCENT, BURNT_ORANGE_LIGHT
};
SettingsRenderer settingsRenderer(
    displayManager, headerRenderer, textRenderer, SETTINGS_RENDERER_COLOURS);

const ForecastModeSelectorRenderer::Colours FORECAST_MODE_SELECTOR_COLOURS = {
  BG, BURNT_ORANGE_LIGHT, UI_INK, UI_INK
};

enum class WiFiSettingsScreen : uint8_t {
  Closed = 0,
  Profiles,
  Scan,
  ProfileDetail,
  Password,
  Connecting
};

enum class WiFiConnectPhase : uint8_t {
  None = 0,
  Candidate,
  Restore
};

WiFiSettingsScreen wifiSettingsScreen = WiFiSettingsScreen::Closed;
WiFiConnectPhase wifiConnectPhase = WiFiConnectPhase::None;
bool wifiAvailabilityConnectionObserved = false;
bool wifiAvailabilityLastConnected = false;
bool wifiAvailabilityRefreshPending = false;
char wifiSelectedSsid[PersistentWiFiProfileStore::MaxSsidLength + 1] = {};
char wifiPasswordInput[PersistentWiFiProfileStore::MaxPasswordLength + 1] = {};
bool wifiKeyboardShifted = false;
bool wifiKeyboardSymbols = false;
bool wifiPasswordVisible = false;

bool wifiKeyFeedbackActive = false;
bool wifiKeyFeedbackHeld = false;
int8_t wifiHighlightedKeyRow = -1;
int8_t wifiHighlightedKeyColumn = -1;
uint32_t wifiKeyFeedbackUntilMs = 0;

PersistentWiFiProfileStore::Profile wifiSelectedProfile = {};
bool wifiSelectedProfileValid = false;
bool wifiForgetConfirmation = false;
PersistentWiFiProfileStore::Profile wifiPendingProfile = {};
bool wifiPendingProfileWasNew = false;
PersistentWiFiProfileStore::Profile wifiPreviousProfile = {};
bool wifiPreviousProfileValid = false;

WiFiSettingsRenderer::ProfileRow
    wifiProfileRows[PersistentWiFiProfileStore::MaxProfiles] = {};
int wifiListScrollPositionPx = 0;
bool wifiListTouchCandidate = false;
bool wifiListTouchDragActive = false;
int wifiListDragStartScroll = 0;
int wifiListDragCurrentScroll = 0;
String wifiUiMessage = "";

bool wifiUiTouchActive = false;
bool wifiUiTouchMoved = false;
int wifiUiTouchStartX = 0;
int wifiUiTouchStartY = 0;

bool wifiHeaderTouchActive = false;
bool wifiHeaderTouchValid = false;
int wifiHeaderTouchStartX = 0;
int wifiHeaderTouchStartY = 0;

bool applicationLauncherTouchActive = false;
bool applicationLauncherTouchMoved = false;
int applicationLauncherTouchStartX = 0;
int applicationLauncherTouchStartY = 0;
String applicationLauncherMessage = "";

bool wifiPendingWeatherRefresh = false;

WiFiSettingsRenderer wifiSettingsRenderer(
    displayManager, headerRenderer, textRenderer, WIFI_SETTINGS_COLOURS);
ForecastModeSelectorRenderer forecastModeSelectorRenderer(
    displayManager, textRenderer, FORECAST_MODE_SELECTOR_COLOURS);

const ForecastListItemRenderer::Colours FORECAST_LIST_ITEM_COLOURS = {
  BG, UI_INK, UI_INK, UI_INK, UI_INK, UI_INK
};
ForecastListItemRenderer forecastListItemRenderer(
  displayManager, FORECAST_LIST_ITEM_COLOURS);
ForecastListViewportRenderer forecastListViewportRenderer(
  forecastListItemRenderer);

const ForecastGraphRenderer::Colours FORECAST_GRAPH_COLOURS = {
  UI_INK, ACCENT, ACCENT, UI_INK, UI_INK, ACCENT
};
ForecastGraphRenderer forecastGraphRenderer(
  forecastListItemRenderer, FORECAST_GRAPH_COLOURS);

const WeatherMetricCardRenderer::Colours WEATHER_METRIC_CARD_COLOURS = {
  BG, UI_INK, UI_INK, UI_INK
};
WeatherMetricCardRenderer weatherMetricCardRenderer(
  WEATHER_METRIC_CARD_COLOURS);
WeatherMetricsViewportRenderer weatherMetricsViewportRenderer(
  weatherMetricCardRenderer);

const WeatherConditionsRenderer::Colours WEATHER_CONDITIONS_COLOURS = {
  UI_INK, UI_INK, UI_INK, UI_INK
};

// =====================================================
// WEATHER DATA
// =====================================================

bool loadDemoWeatherData();

const int ITEMS_PER_PAGE = 3;

const int WEATHER_METRIC_COUNT = WeatherMetricCatalog::Count;
const int WEATHER_METRICS_VISIBLE = 3;
const int WEATHER_METRIC_PANEL_TOP = 39;
const int WEATHER_METRIC_PANEL_HEIGHT = 177;
const int WEATHER_METRIC_PANEL_BOTTOM =
  WEATHER_METRIC_PANEL_TOP + WEATHER_METRIC_PANEL_HEIGHT;
const int WEATHER_METRIC_CARD_HEIGHT = WeatherMetricCardRenderer::CARD_HEIGHT;
const int WEATHER_METRIC_ROW_STEP = 59;
// Shared elastic-scroll tuning for metric cards and hourly forecast.
// Keep the overscroll cap below half a row step, so release snaps to the boundary.
const int SCROLL_OVERSCROLL_MAX_PX = 20;
const int SCROLL_OVERSCROLL_RESISTANCE_DIVISOR = 3;
const int WEATHER_METRIC_ROW_TOP = 2;

// The 64 px provider icon sits left of the current temperature. PNGdec reads
// the cached 2x source and the line callback downsamples it without allocating.
const int WEATHER_CONDITION_ICON_X = 61;
const int WEATHER_CONDITION_ICON_Y = 66;
const int WEATHER_CONDITION_ICON_SIZE = 70;

// Keep three 44 px list cards with 4 px gaps visible through y=212.
// The List/Graph selector occupies the area above y=70; the scrolling
// viewport starts at y=72 so rows can never overwrite the fixed controls.
const int FORECAST_VIEWPORT_TOP = 72;
const int FORECAST_VIEWPORT_HEIGHT = 144;
const int FORECAST_VIEWPORT_BOTTOM =
  FORECAST_VIEWPORT_TOP + FORECAST_VIEWPORT_HEIGHT;

// Keep the shared header and footer fixed while animating only the main body.
const int TAB_TRANSITION_CONTENT_TOP = 37;
const int TAB_TRANSITION_FOOTER_HEIGHT = 12;

// The first row begins directly below the 2 px gap under the selector.
const int FORECAST_ROW_TOP = FORECAST_VIEWPORT_TOP;

// The forecast canvas now begins 8 px lower. Preserve the chart's established
// physical graph position by applying the inverse offset within that canvas.
const int FORECAST_GRAPH_CANVAS_ORIGIN_Y = -8;
const int FORECAST_GRAPH_DISPLAY_ORIGIN_Y =
  FORECAST_VIEWPORT_TOP + FORECAST_GRAPH_CANVAS_ORIGIN_Y;
const int FORECAST_ROW_STEP = 48;
const int FORECAST_GRAPH_POINTS = 7;
const int FORECAST_GRAPH_POINT_SPACING = 46;
const unsigned long FORECAST_GRAPH_HOLD_MS = 220UL;
const int FORECAST_GRAPH_TOUCH_INTENT_PX = 8;
const int FORECAST_GRAPH_DRAG_START_PX = 4;
const int FORECAST_GRAPH_TAB_SWIPE_PX = 55;
const int FORECAST_CONTROL_TOP = 38;
const int FORECAST_CONTROL_BOTTOM = 70;
const int FORECAST_CONTROL_HIT_TOP = 36;
const int FORECAST_CONTROL_HIT_BOTTOM = 72;
// Generous movement tolerance keeps taps reliable while still allowing a
// deliberate horizontal tab swipe to cancel a control press.
const int FORECAST_CONTROL_TAP_SLOP_PX = 40;
// Limit full-viewport bitmap transfers during fast finger drags.
const unsigned long FORECAST_DRAG_RENDER_INTERVAL_MS = 50UL;

// Report the actual heap region of an Arduino_Canvas framebuffer.
// Arduino_GFX currently allocates its ESP32 canvas buffer with aligned_alloc(),
// which does not explicitly request PSRAM; inspect the returned pointer instead.
void reportCanvasAllocation(
  const char* label,
  Arduino_Canvas* canvas,
  size_t requestedBytes
) {
  if (canvas == nullptr) {
    DEBUG_PRINTF("Memory: %s canvas unavailable\n", label);
    return;
  }

  void* buffer = canvas->getFramebuffer();
  if (buffer == nullptr) {
    DEBUG_PRINTF(
      "Memory: %s canvas has no framebuffer (requested %u bytes)\n",
      label,
      (unsigned)requestedBytes);
    return;
  }

  const char* region = esp_ptr_external_ram(buffer)
    ? "PSRAM"
    : "not PSRAM (internal/other heap)";
  DEBUG_PRINTF(
    "Memory: %s framebuffer=%p, %u bytes, region=%s\n",
    label,
    buffer,
    (unsigned)requestedBytes,
    region);
}

void reportHeapSummary(const char* stage) {
  // This is deliberately unconditional: DEBUG_PRINTF is compiled out in the
  // normal live-data build, but these sparse memory checkpoints are needed to
  // validate the location worker's runtime heap and PSRAM cost.
  const uint32_t internalCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  Serial.printf(
    "[MEMORY] %s | internal free=%u, largest=%u, minimum-ever-free=%u | PSRAM total=%u, free=%u, minimum-ever-free=%u\n",
    stage,
    (unsigned)heap_caps_get_free_size(internalCaps),
    (unsigned)heap_caps_get_largest_free_block(internalCaps),
    (unsigned)heap_caps_get_minimum_free_size(internalCaps),
    (unsigned)heap_caps_get_total_size(MALLOC_CAP_SPIRAM),
    (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
    (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
}

String getHeaderTitleText() {
  // Platform overlays retain the identity of the foreground app. The launcher
  // is also a platform screen and has no active application behind it.
  if (applicationLauncherController.isOpen()) {
    return "APPLICATIONS";
  }
  const char* activeId = applicationManager.activeId();
  if (activeId != nullptr && strcmp(activeId, "remote") == 0) {
    return "Remote";
  }
  if (activeId != nullptr && strcmp(activeId, "map") == 0) {
    return "Maps";
  }
  if (activeId != nullptr && strcmp(activeId, "settings") == 0) {
    return "Settings";
  }
  return "Weather";
}

String getWeatherLocationText() {
  // Prefer the resolved IP location in the content area. The weather provider's
  // name may identify a nearby reporting station or a larger city.
  String label =
    locationDisplayName.length() > 0 ? locationDisplayName : weatherApp.currentWeather().city;

  // Before either response arrives, use the configured city.
  if (label.length() == 0) {
    label = String(CITY);
    const int comma = label.indexOf(',');
    if (comma > 0) {
      label = label.substring(0, comma);
    }
  }

  label.trim();
  return label;
}

void drawHeaderClockOnly(const String& clockText) {
  headerRenderer.drawClockOnly(clockText, BG, UI_INK, UI_INK);
  lastHeaderClock = clockText;
}

// Declared here because the platform header refresh callbacks precede the
// Maps-specific staged-render implementation below.
bool drawMapsHeaderRegion(
    bool clockChanged, bool wifiChanged, bool batteryChanged = false);

void updateWiFiSignalIndicator() {
  const uint32_t nowMs = millis();
  const bool connected = connectivityManager.isConnected();

  if (!connected) {
    wifiSignalMeter.reset();
    wifiSignalLastSampleMs = 0;
  } else if (wifiSignalLastSampleMs == 0 ||
             nowMs - wifiSignalLastSampleMs >= 1000UL) {
    wifiSignalMeter.addSample(WiFi.RSSI());
    wifiSignalLastSampleMs = nowMs;
  }

  const uint8_t strengthLevel =
      connected ? wifiSignalMeter.level() : 0;
  if (headerRenderer.setWiFiStatus(connected, strengthLevel)) {
    if (!drawMapsHeaderRegion(false, true)) {
      headerRenderer.drawWiFiIndicator(BG, UI_INK, UI_INK);
    }
  }
}

void refreshHeaderClock() {
  String clockText = timeService.headerClockText();
  if (clockText != lastHeaderClock) {
    if (!drawMapsHeaderRegion(true, false)) {
      drawHeaderClockOnly(clockText);
    }
  }
}

void updateBatteryMonitor(uint32_t nowMs) {
  if (!batteryMonitoringReady) return;
  uint16_t adcMilliVolts = 0;
  const bool hasNewSample = batteryVoltageReader.readIfDue(
      nowMs, micros(), adcMilliVolts);
  const bool changed = batteryMonitorPolicy.update(
      nowMs, hasNewSample, adcMilliVolts);

  if (changed) {
    const bool valid = batteryMonitorPolicy.isValid();
    headerRenderer.setBatteryStatus(
        valid, batteryMonitorPolicy.stateOfChargePercent());
    if (!drawMapsHeaderRegion(false, false, true) &&
        wifiSettingsScreen == WiFiSettingsScreen::Closed) {
      // Cache the new state during the Wi-Fi modal; its restore path redraws
      // the foreground header after the modal has released the display.
      headerRenderer.drawBatteryIndicator(BG, UI_INK, ACCENT);
    }
  }

  if (hasNewSample &&
      (lastBatteryDiagnosticMs == 0 ||
       static_cast<uint32_t>(nowMs - lastBatteryDiagnosticMs) >= 10000UL)) {
    lastBatteryDiagnosticMs = nowMs;
    Serial.printf(
      "[BATTERY] adc=%umV cell~=%umV estimate=%u%% (provisional)\n",
      static_cast<unsigned>(adcMilliVolts),
      static_cast<unsigned>(batteryMonitorPolicy.cellVoltageMilliVolts()),
      static_cast<unsigned>(batteryMonitorPolicy.stateOfChargePercent()));
  }
}

void maybeSyncTimeFromAPI() {
#if USE_DEMO_WEATHER_DATA
  return;
#else
  // HttpRequestClient is synchronous and the current location worker owns the
  // network stack until its Finished message arrives. Defer TimeAPI rather than
  // running a second HTTPS client concurrently across FreeRTOS tasks.
  if (locationLookupInProgress || mapsTileRequestInProgress) {
    return;
  }
  const TimeService::SyncResult result =
    timeService.syncIfDue(connectivityManager.isConnected(), millis());

  // The header redraw cache is presentation state. Invalidate it only after
  // the service has successfully changed the device clock.
  if (result == TimeService::SyncResult::Synced) {
    lastHeaderClock = "";
  }
#endif
}

// =====================================================

// =====================================================
// HEADER
// =====================================================

void drawHeader() {
  const String clockText = timeService.headerClockText();
  headerRenderer.draw(
    getHeaderTitleText(), clockText, BG, UI_INK, UI_INK);
  lastHeaderClock = clockText;
}

void drawTabIndicator() {
  int y = displayManager.height() - 8;
  displayManager.target()->fillRoundRect(displayManager.width() / 2 - 24, y, 48, 4, 2, BG);
  displayManager.target()->fillRoundRect(displayManager.width() / 2 - 24 + (weatherApp.viewState().currentTab * 24), y, 24, 4, 2, UI_ORANGE);
}

// =====================================================
// LOADING AND ERROR SCREENS
// =====================================================

void drawLoading(const String& message) {
  const String clockText = timeService.headerClockText();
  statusScreenRenderer.drawLoading(
    getHeaderTitleText(), clockText, message, STATUS_SCREEN_COLOURS);
  lastHeaderClock = clockText;
}

void drawError(const String& message) {
  const String clockText = timeService.headerClockText();
  statusScreenRenderer.drawError(
    getHeaderTitleText(), clockText, message, STATUS_SCREEN_COLOURS);
  lastHeaderClock = clockText;
}

// =====================================================
// OPENWEATHER ICON PNG DOWNLOAD + DECODING
// Uses official 2x OpenWeather PNG assets, downsampled for the compact view:
// Install the "PNGdec" library by Larry Bank from Arduino Library Manager.
// =====================================================


// Reuse the existing global PNG decoder for launcher artwork so the launcher
// does not add another large PNGIMAGE/DEFLATE workspace to static RAM.
enum {
  LauncherPngSourceSize = 64,
  LauncherPngOutputSize = ApplicationLauncherRenderer::IconArtworkSize,
  LauncherPngScaleDenominator = LauncherPngOutputSize - 1
};

struct LauncherPngDrawContext {
  Arduino_GFX* target;
  int x;
  int y;
  uint16_t previousSourceRow[LauncherPngSourceSize];
  int previousSourceY;
};

// Bilinear interpolation in RGB565 channel space. A 64x64 source is reduced
// to the launcher artwork size while retaining smooth edges and alpha blending.
uint8_t interpolateLauncherChannel(
  uint8_t topLeft,
  uint8_t topRight,
  uint8_t bottomLeft,
  uint8_t bottomRight,
  int fractionX,
  int fractionY) {
  const uint32_t inverseX = LauncherPngScaleDenominator - fractionX;
  const uint32_t inverseY = LauncherPngScaleDenominator - fractionY;
  const uint32_t weighted =
    (uint32_t)topLeft * inverseX * inverseY +
    (uint32_t)topRight * fractionX * inverseY +
    (uint32_t)bottomLeft * inverseX * fractionY +
    (uint32_t)bottomRight * fractionX * fractionY;
  const uint32_t denominator =
    LauncherPngScaleDenominator * LauncherPngScaleDenominator;
  return (uint8_t)((weighted + denominator / 2) / denominator);
}

uint16_t interpolateLauncherPixel(
  uint16_t topLeft,
  uint16_t topRight,
  uint16_t bottomLeft,
  uint16_t bottomRight,
  int fractionX,
  int fractionY) {
  const uint8_t red = interpolateLauncherChannel(
    (uint8_t)((topLeft >> 11) & 0x1f),
    (uint8_t)((topRight >> 11) & 0x1f),
    (uint8_t)((bottomLeft >> 11) & 0x1f),
    (uint8_t)((bottomRight >> 11) & 0x1f),
    fractionX, fractionY);
  const uint8_t green = interpolateLauncherChannel(
    (uint8_t)((topLeft >> 5) & 0x3f),
    (uint8_t)((topRight >> 5) & 0x3f),
    (uint8_t)((bottomLeft >> 5) & 0x3f),
    (uint8_t)((bottomRight >> 5) & 0x3f),
    fractionX, fractionY);
  const uint8_t blue = interpolateLauncherChannel(
    (uint8_t)(topLeft & 0x1f),
    (uint8_t)(topRight & 0x1f),
    (uint8_t)(bottomLeft & 0x1f),
    (uint8_t)(bottomRight & 0x1f),
    fractionX, fractionY);
  return (uint16_t)(
    ((uint16_t)red << 11) |
    ((uint16_t)green << 5) |
    (uint16_t)blue);
}

int drawLauncherPngLine(PNGDRAW* pDraw) {
  if (pDraw == nullptr || pDraw->pUser == nullptr ||
      pDraw->iWidth != LauncherPngSourceSize ||
      pDraw->y < 0 || pDraw->y >= LauncherPngSourceSize) {
    return 0;
  }

  LauncherPngDrawContext* context =
    (LauncherPngDrawContext*)pDraw->pUser;
  if (context->target == nullptr) return 0;

  uint16_t sourceLine[LauncherPngSourceSize];
  // PNGdec expects 00BBGGRR for its blend colour. The launcher paper is
  // #FEF3E2, represented as 0x00E2F3FE here.
  weatherPngDecoder.getLineAsRGB565(
    pDraw,
    sourceLine,
    PNG_RGB565_LITTLE_ENDIAN,
    0x00E2F3FEUL);

  // Output coordinates span source positions 0..63 using integer numerators
  // over the output's final coordinate, keeping both endpoints aligned.
  for (int outputY = 0; outputY < LauncherPngOutputSize; ++outputY) {
    const int sourceYNumerator = outputY * (LauncherPngSourceSize - 1);
    const int sourceY0 = sourceYNumerator / LauncherPngScaleDenominator;
    const int fractionY = sourceYNumerator % LauncherPngScaleDenominator;
    const int sourceY1 = fractionY == 0 ? sourceY0 : sourceY0 + 1;
    if (sourceY1 != pDraw->y) continue;

    const uint16_t* topRow = nullptr;
    if (sourceY0 == pDraw->y) {
      topRow = sourceLine;
    } else if (sourceY0 == pDraw->y - 1 &&
               context->previousSourceY == sourceY0) {
      topRow = context->previousSourceRow;
    }
    if (topRow == nullptr) continue;

    const uint16_t* bottomRow =
      fractionY == 0 ? topRow : sourceLine;
    uint16_t scaledLine[LauncherPngOutputSize];

    for (int outputX = 0; outputX < LauncherPngOutputSize; ++outputX) {
      const int sourceXNumerator = outputX * (LauncherPngSourceSize - 1);
      const int sourceX0 = sourceXNumerator / LauncherPngScaleDenominator;
      const int fractionX = sourceXNumerator % LauncherPngScaleDenominator;
      const int sourceX1 =
        fractionX == 0 ? sourceX0 : sourceX0 + 1;

      scaledLine[outputX] = interpolateLauncherPixel(
        topRow[sourceX0],
        topRow[sourceX1],
        bottomRow[sourceX0],
        bottomRow[sourceX1],
        fractionX,
        fractionY);
    }

    context->target->draw16bitRGBBitmap(
      context->x,
      context->y + outputY,
      scaledLine,
      LauncherPngOutputSize,
      1);
  }

  for (int x = 0; x < LauncherPngSourceSize; ++x) {
    context->previousSourceRow[x] = sourceLine[x];
  }
  context->previousSourceY = pDraw->y;
  return 1;
}

void drawLauncherPngIcon(
  void* /*callbackContext*/, uint8_t icon, int x, int y) {
  const uint8_t* imageData = nullptr;
  size_t imageLength = 0;
  if (!LauncherPngAssets::get(icon, &imageData, &imageLength) ||
      imageData == nullptr || imageLength == 0 ||
      imageLength > (size_t)0x7fffffff) {
    return;
  }

  const int openResult = weatherPngDecoder.openFLASH(
    (uint8_t*)imageData,
    (int)imageLength,
    drawLauncherPngLine);
  if (openResult != PNG_SUCCESS) return;

  if (weatherPngDecoder.getWidth() != LauncherPngSourceSize ||
      weatherPngDecoder.getHeight() != LauncherPngSourceSize) {
    weatherPngDecoder.close();
    return;
  }

  LauncherPngDrawContext context = {};
  context.target = displayManager.target();
  context.x = x;
  context.y = y;
  context.previousSourceY = -1;
  const int drawResult =
    weatherPngDecoder.decode(&context, PNG_FAST_PALETTE);
  if (drawResult != PNG_SUCCESS) {
    DEBUG_PRINTF("Launcher PNG decode failed (icon %u): %d\n",
                 (unsigned)icon, drawResult);
  }
  weatherPngDecoder.close();
}

enum class WeatherPngDrawMode : uint8_t {
  FindVisibleBounds,
  DrawCropped
};

struct WeatherPngDrawContext {
  WeatherPngDrawMode mode;
  int x;
  int y;
  int cropLeft;
  int cropTop;
  int cropWidth;
  int cropHeight;
  int outputWidth;
  int outputHeight;
  int visibleLeft;
  int visibleTop;
  int visibleRight;
  int visibleBottom;
  bool hasVisiblePixels;
  uint32_t backgroundBGR;
};

uint8_t weatherPngGrayscaleSample(const PNGDRAW* pDraw, int x) {
  switch (pDraw->iBpp) {
    case 8:
      return pDraw->pPixels[x];
    case 4: {
      const uint8_t packed = pDraw->pPixels[x >> 1];
      return (x & 1) == 0 ? (uint8_t)(packed >> 4)
                          : (uint8_t)(packed & 0x0f);
    }
    case 2: {
      const uint8_t packed = pDraw->pPixels[x >> 2];
      const int shift = 6 - ((x & 3) * 2);
      return (uint8_t)((packed >> shift) & 0x03);
    }
    case 1: {
      const uint8_t packed = pDraw->pPixels[x >> 3];
      const int shift = 7 - (x & 7);
      return (uint8_t)((packed >> shift) & 0x01);
    }
    default:
      return 0;
  }
}

bool weatherPngPixelIsVisible(
  const PNGDRAW* pDraw,
  int x,
  const uint8_t* alphaMask
) {
  // PNGdec's alpha-mask helper handles per-pixel alpha and indexed palette
  // transparency. Its colour-key transparency is stored separately, so test
  // those two pixel formats against that key explicitly.
  if (weatherPngDecoder.hasAlpha() &&
      pDraw->iPixelType == PNG_PIXEL_TRUECOLOR) {
    const uint8_t* pixel = pDraw->pPixels + x * 3;
    const uint32_t colour =
      ((uint32_t)pixel[0] << 16) |
      ((uint32_t)pixel[1] << 8) |
      (uint32_t)pixel[2];
    return colour != (weatherPngDecoder.getTransparentColor() & 0xFFFFFFUL);
  }

  if (weatherPngDecoder.hasAlpha() &&
      pDraw->iPixelType == PNG_PIXEL_GRAYSCALE) {
    return weatherPngGrayscaleSample(pDraw, x) !=
      (uint8_t)weatherPngDecoder.getTransparentColor();
  }

  return (alphaMask[x >> 3] &
          (uint8_t)(0x80U >> (x & 7))) != 0;
}

int drawWeatherPngLine(PNGDRAW* pDraw) {
  if (pDraw == nullptr) return 0;
  WeatherPngDrawContext* context =
    (WeatherPngDrawContext*)pDraw->pUser;
  if (context == nullptr ||
      pDraw->iWidth <= 0 || pDraw->iWidth > 100) {
    return 0;
  }

  if (context->mode == WeatherPngDrawMode::FindVisibleBounds) {
    // PNGdec returns one bit per pixel: set bits are opaque enough to retain.
    // A low threshold keeps anti-aliased icon edges while dropping transparent
    // canvas padding. The fixed mask covers the maximum supported 100 px row.
    uint8_t alphaMask[13] = {};
    weatherPngDecoder.getAlphaMask(pDraw, alphaMask, 24);

    for (int x = 0; x < pDraw->iWidth; ++x) {
      const bool visible =
        weatherPngPixelIsVisible(pDraw, x, alphaMask);
      if (!visible) continue;

      if (!context->hasVisiblePixels) {
        context->visibleLeft = x;
        context->visibleRight = x;
        context->visibleTop = pDraw->y;
        context->visibleBottom = pDraw->y;
        context->hasVisiblePixels = true;
      } else {
        if (x < context->visibleLeft) context->visibleLeft = x;
        if (x > context->visibleRight) context->visibleRight = x;
        if (pDraw->y < context->visibleTop) {
          context->visibleTop = pDraw->y;
        }
        if (pDraw->y > context->visibleBottom) {
          context->visibleBottom = pDraw->y;
        }
      }
    }
    return 1;
  }

  Arduino_GFX* target = displayManager.target();
  if (target == nullptr ||
      context->cropWidth <= 0 || context->cropHeight <= 0 ||
      context->outputWidth <= 0 || context->outputWidth > 70 ||
      context->outputHeight <= 0 || context->outputHeight > 70) {
    return 0;
  }

  uint16_t sourceLine[100];
  uint16_t scaledLine[70];
  weatherPngDecoder.getLineAsRGB565(
    pDraw,
    sourceLine,
    PNG_RGB565_LITTLE_ENDIAN,
    context->backgroundBGR);

  // PNGdec's RGB565 conversion blends per-pixel alpha and indexed palette
  // transparency. Its truecolour/grayscale colour-key variants need this
  // explicit replacement so transparent pixels inside the crop stay paper.
  if (weatherPngDecoder.hasAlpha() &&
      (pDraw->iPixelType == PNG_PIXEL_TRUECOLOR ||
       pDraw->iPixelType == PNG_PIXEL_GRAYSCALE)) {
    const uint8_t backgroundRed =
      (uint8_t)(context->backgroundBGR & 0xff);
    const uint8_t backgroundGreen =
      (uint8_t)((context->backgroundBGR >> 8) & 0xff);
    const uint8_t backgroundBlue =
      (uint8_t)((context->backgroundBGR >> 16) & 0xff);
    const uint16_t background565 =
      ((uint16_t)(backgroundRed & 0xf8) << 8) |
      ((uint16_t)(backgroundGreen & 0xfc) << 3) |
      ((uint16_t)backgroundBlue >> 3);
    const uint32_t transparentColour =
      weatherPngDecoder.getTransparentColor() & 0xFFFFFFUL;

    for (int sourceX = 0; sourceX < pDraw->iWidth; ++sourceX) {
      bool isTransparent = false;
      if (pDraw->iPixelType == PNG_PIXEL_TRUECOLOR) {
        const uint8_t* pixel = pDraw->pPixels + sourceX * 3;
        const uint32_t colour =
          ((uint32_t)pixel[0] << 16) |
          ((uint32_t)pixel[1] << 8) |
          (uint32_t)pixel[2];
        isTransparent = colour == transparentColour;
      } else {
        isTransparent =
          weatherPngGrayscaleSample(pDraw, sourceX) ==
          (uint8_t)transparentColour;
      }
      if (isTransparent) sourceLine[sourceX] = background565;
    }
  }

  // Sample only within the alpha-derived bounding box. The cropped bounds are
  // scaled proportionally, so the original icon aspect ratio is preserved.
  for (int outputY = 0; outputY < context->outputHeight; ++outputY) {
    const int sourceY = context->cropTop +
      outputY * context->cropHeight / context->outputHeight;
    if (sourceY != pDraw->y) continue;

    for (int outputX = 0; outputX < context->outputWidth; ++outputX) {
      const int sourceX = context->cropLeft +
        outputX * context->cropWidth / context->outputWidth;
      scaledLine[outputX] = sourceLine[sourceX];
    }

    target->draw16bitRGBBitmap(
      context->x,
      context->y + outputY,
      scaledLine,
      context->outputWidth,
      1);
  }

  return 1;
}

// This transport adapter downloads bytes only. WeatherApp calls the asset
// preparation step after data retrieval and before selecting a screen to draw.
bool downloadOpenWeatherIconPNG(
  const String& iconCode,
  uint8_t** downloadedData,
  size_t* downloadedLength
) {
  if (downloadedData == nullptr || downloadedLength == nullptr) {
    return false;
  }

  *downloadedData = nullptr;
  *downloadedLength = 0;

#if USE_DEMO_WEATHER_DATA
  (void)iconCode;
  return false;  // Keep demo mode completely offline.
#endif

  if (iconCode.length() != WeatherAssetCache::IconCodeLength) {
    DEBUG_PRINTF("Invalid OpenWeather icon code: %s\n", iconCode.c_str());
    return false;
  }

  String url =
    "https://openweathermap.org/img/wn/" + iconCode + "@2x.png";
  DEBUG_PRINTF("Downloading OpenWeather icon %s\n", iconCode.c_str());

  HttpRequestClient http;
  if (!http.begin(
        url, 10000, 10000,
        HttpRequestClient::TlsPolicy::InsecureCompatibility)) {
    DEBUG_PRINTLN("Could not initialise OpenWeather icon request");
    return false;
  }

  int status = http.get();
  if (status != HTTP_CODE_OK) {
    DEBUG_PRINTF("OpenWeather icon HTTP status: %d\n", status);
    http.end();
    return false;
  }

  int contentLength = http.getSize();
  if (contentLength < WeatherAssetCache::MinPngBytes ||
      contentLength > WeatherAssetCache::MaxPngBytes) {
    DEBUG_PRINTF("Unexpected OpenWeather icon size: %d bytes\n", contentLength);
    http.end();
    return false;
  }

  uint8_t* newData = (uint8_t*)malloc((size_t)contentLength);
  if (newData == nullptr) {
    DEBUG_PRINTLN("Not enough RAM to cache OpenWeather icon");
    http.end();
    return false;
  }

  Stream* stream = http.getStreamPtr();
  if (stream == nullptr) {
    DEBUG_PRINTLN("OpenWeather icon response stream unavailable");
    http.end();
    free(newData);
    return false;
  }

  size_t bytesRead = 0;
  unsigned long startedAt = millis();

  while (bytesRead < (size_t)contentLength &&
         millis() - startedAt < 8000UL) {
    int available = stream->available();

    if (available > 0) {
      size_t remaining = (size_t)contentLength - bytesRead;
      size_t toRead =
        (size_t)available < remaining ? (size_t)available : remaining;
      int count = stream->readBytes(newData + bytesRead, toRead);
      if (count > 0) {
        bytesRead += (size_t)count;
      }
    } else if (!http.connected()) {
      break;
    } else {
      delay(1);
    }
  }

  http.end();

  if (bytesRead != (size_t)contentLength) {
    DEBUG_PRINTF(
      "OpenWeather icon download incomplete: %u of %d bytes\n",
      (unsigned)bytesRead,
      contentLength);
    free(newData);
    return false;
  }

  *downloadedData = newData;
  *downloadedLength = bytesRead;
  return true;
}

bool prepareWeatherIconAsset() {
#if USE_DEMO_WEATHER_DATA
  return false;
#endif

  if (weatherApp.currentWeather().icon.length() != WeatherAssetCache::IconCodeLength) {
    DEBUG_PRINTF("Invalid OpenWeather icon code: %s\n", weatherApp.currentWeather().icon.c_str());
    return false;
  }

  if (weatherApp.assetCache().contains(weatherApp.currentWeather().icon.c_str())) {
    return true;
  }

  // Do not attempt a request from the display path or without platform connectivity.
  if (!connectivityManager.isConnected()) {
    DEBUG_PRINTLN("Skipping OpenWeather icon preparation: network unavailable");
    return false;
  }

  uint8_t* downloadedData = nullptr;
  size_t downloadedLength = 0;
  if (!downloadOpenWeatherIconPNG(
        weatherApp.currentWeather().icon, &downloadedData, &downloadedLength)) {
    return false;
  }

  if (!weatherApp.assetCache().store(
        weatherApp.currentWeather().icon.c_str(), downloadedData, downloadedLength)) {
    DEBUG_PRINTLN("OpenWeather icon response was not a valid PNG asset");
    free(downloadedData);
    return false;
  }

  DEBUG_PRINTF(
    "Cached OpenWeather icon %s (%u bytes)\n",
    weatherApp.currentWeather().icon.c_str(),
    (unsigned)downloadedLength);
  return true;
}

// Drawing reads only an already-prepared cache entry. It never starts HTTP,
// allocates a download buffer or changes cache ownership.
int drawOpenWeatherIcon(int x, int y, int displaySize) {
  size_t iconLength = 0;
  uint8_t* iconData = weatherApp.assetCache().get(
    weatherApp.currentWeather().icon.c_str(), &iconLength);
  if (iconData == nullptr || iconLength == 0) {
    return 0;
  }

  int openResult = weatherPngDecoder.openRAM(
    iconData,
    (int)iconLength,
    drawWeatherPngLine);

  if (openResult != PNG_SUCCESS) {
    DEBUG_PRINTF("OpenWeather PNG open failed: %d\n", openResult);
    return 0;
  }

  int iconWidth = weatherPngDecoder.getWidth();
  int iconHeight = weatherPngDecoder.getHeight();

  if (iconWidth <= 0 || iconHeight <= 0 ||
      iconWidth > 100 || iconHeight > 100) {
    DEBUG_PRINTF("OpenWeather PNG dimensions unexpected: %d x %d\n", iconWidth, iconHeight);
    weatherPngDecoder.close();
    return 0;
  }

  if (displaySize <= 0) {
    weatherPngDecoder.close();
    return 0;
  }

  WeatherPngDrawContext context = {};
  context.mode = WeatherPngDrawMode::FindVisibleBounds;
  context.visibleLeft = iconWidth;
  context.visibleTop = iconHeight;
  context.visibleRight = -1;
  context.visibleBottom = -1;
  // Blend transparent PNG pixels against the supplied paper colour.
  // PNGdec expects 00BBGGRR, so #FEF3E2 becomes 0x00E2F3FE.
  context.backgroundBGR = 0x00E2F3FEUL;

  // First pass finds the content bounds from PNG alpha, not colour. This
  // preserves white/light icon details while removing transparent canvas
  // padding. PNGdec can decode the same open image again for the render pass.
  int scanResult = weatherPngDecoder.decode(&context, PNG_FAST_PALETTE);
  if (scanResult != PNG_SUCCESS) {
    DEBUG_PRINTF("OpenWeather PNG bounds scan failed: %d\n", scanResult);
    weatherPngDecoder.close();
    return 0;
  }

  // If the image has no opaque pixels, retain the full source canvas as a safe
  // fallback rather than drawing an invalid zero-sized crop.
  if (context.hasVisiblePixels) {
    context.cropLeft = context.visibleLeft;
    context.cropTop = context.visibleTop;
    context.cropWidth =
      context.visibleRight - context.visibleLeft + 1;
    context.cropHeight =
      context.visibleBottom - context.visibleTop + 1;
  } else {
    context.cropLeft = 0;
    context.cropTop = 0;
    context.cropWidth = iconWidth;
    context.cropHeight = iconHeight;
  }

  const int longestCropSide =
    context.cropWidth > context.cropHeight
      ? context.cropWidth
      : context.cropHeight;
  context.outputWidth =
    (context.cropWidth * displaySize + longestCropSide / 2) /
    longestCropSide;
  context.outputHeight =
    (context.cropHeight * displaySize + longestCropSide / 2) /
    longestCropSide;
  if (context.outputWidth <= 0 || context.outputHeight <= 0 ||
      context.outputWidth > 70 || context.outputHeight > 70) {
    weatherPngDecoder.close();
    return 0;
  }

  // Centre the cropped artwork inside the existing square icon area.
  context.x = x + (displaySize - context.outputWidth) / 2;
  context.y = y + (displaySize - context.outputHeight) / 2;
  context.mode = WeatherPngDrawMode::DrawCropped;

  const int drawResult =
    weatherPngDecoder.decode(&context, PNG_FAST_PALETTE);
  if (drawResult != PNG_SUCCESS) {
    DEBUG_PRINTF("OpenWeather PNG cropped draw failed: %d\n", drawResult);
  }

  weatherPngDecoder.close();
  return drawResult == PNG_SUCCESS ? context.outputHeight : 0;
}

// =====================================================
// CURRENT WEATHER SCREEN
// =====================================================

int weatherMetricsPanelX() {
  return (displayManager.width() * 60) / 100;
}

int weatherMetricsPanelWidth() {
  return displayManager.width() - weatherMetricsPanelX() - 10;
}

String weatherMetricValue(WeatherMetricCatalog::MetricId metric) {
  switch (metric) {
    case WeatherMetricCatalog::RainChance:
      return weatherApp.forecastData().rainProbabilityAvailable
        ? String((int)(weatherApp.forecastData().currentRainProbability * 100.0f + 0.5f)) + "%"
        : "--";
    case WeatherMetricCatalog::Wind:
      // Keep the shared size-2 card value within its 114 px inner width.
      // Decimal precision is retained for normal speeds and dropped above
      // 99.9 km/h so a three-digit value still fits without shrinking type.
      return weatherApp.currentWeather().windSpeedKmh >= 100.0f
        ? String(weatherApp.currentWeather().windSpeedKmh, 0) + " km/h"
        : String(weatherApp.currentWeather().windSpeedKmh, 1) + " km/h";
    case WeatherMetricCatalog::UvIndex:
      return weatherApp.forecastData().uvIndexAvailable ? String(weatherApp.forecastData().currentUvIndex, 1) : "--";
    case WeatherMetricCatalog::Humidity:
      return String(weatherApp.currentWeather().humidity) + "%";
    case WeatherMetricCatalog::Pressure:
      return String(weatherApp.currentWeather().pressure) + " hPa";
    case WeatherMetricCatalog::CloudCover:
      return String(weatherApp.currentWeather().cloudCover) + "%";
    case WeatherMetricCatalog::Visibility:
      return weatherApp.currentWeather().visibilityAvailable
        ? String(weatherApp.currentWeather().visibilityMeters / 1000.0f, 1) + " km"
        : "--";
    case WeatherMetricCatalog::RainLastHour:
      return String(weatherApp.currentWeather().rainLastHourMm, 1) + " mm";
    case WeatherMetricCatalog::Invalid:
    default:
      return "--";
  }
}

// Weather owns metric identity and formatting. The viewport renderer only
// asks for visible records and composes their cards within the supplied target.
bool readWeatherMetricItem(
  const void* context,
  int index,
  WeatherMetricsViewportRenderer::Item& item
) {
  (void)context;
  const WeatherMetricCatalog::MetricId metric =
    WeatherMetricCatalog::metricForCard(index);
  if (metric == WeatherMetricCatalog::Invalid) return false;

  item.label = WeatherMetricCatalog::label(metric);
  item.value = weatherMetricValue(metric);
  return true;
}

// The sketch keeps ownership of the selected buffer and its flush/fallback
// lifecycle. Both the PSRAM canvas and direct-display path use the same
// renderer with coordinates relative to their respective viewport origins.
void drawWeatherMetricsViewport(int baseOffset, int scrollPixels) {
  const int panelWidth = weatherMetricsPanelWidth();

  if (displayManager.weatherMetricsCanvas() != nullptr &&
      !displayManager.renderingTabTransition()) {
    const WeatherMetricsViewportRenderer::Layout layout = {
      WEATHER_METRIC_COUNT,
      WEATHER_METRICS_VISIBLE,
      WEATHER_METRIC_ROW_TOP,
      WEATHER_METRIC_ROW_STEP,
      0,
      panelWidth,
      0,
      WEATHER_METRIC_PANEL_HEIGHT,
      BG
    };

    weatherMetricsViewportRenderer.draw(
      displayManager.weatherMetricsCanvas(),
      layout,
      baseOffset,
      scrollPixels,
      nullptr,
      readWeatherMetricItem);
    displayManager.weatherMetricsCanvas()->flush();
    return;
  }

  // Direct-render fallback when the PSRAM canvas is unavailable or the
  // screen is being composed on the tab-transition target.
  const WeatherMetricsViewportRenderer::Layout layout = {
    WEATHER_METRIC_COUNT,
    WEATHER_METRICS_VISIBLE,
    WEATHER_METRIC_ROW_TOP,
    WEATHER_METRIC_ROW_STEP,
    weatherMetricsPanelX(),
    panelWidth,
    WEATHER_METRIC_PANEL_TOP,
    WEATHER_METRIC_PANEL_HEIGHT,
    BG
  };

  weatherMetricsViewportRenderer.draw(
    displayManager.target(),
    layout,
    baseOffset,
    scrollPixels,
    nullptr,
    readWeatherMetricItem);
}

void drawWeatherMetricsPanel(int baseOffset, int scrollPixels) {
  int maxOffset = WeatherScrollState::maximumOffset(WEATHER_METRIC_COUNT, WEATHER_METRICS_VISIBLE);
  if (baseOffset < 0) baseOffset = 0;
  if (baseOffset > maxOffset) baseOffset = maxOffset;

  drawWeatherMetricsViewport(baseOffset, scrollPixels);
}

int maxWeatherMetricScrollPixels() {
  return WeatherScrollState::maximumScrollPixels(
    WEATHER_METRIC_COUNT,
    WEATHER_METRICS_VISIBLE,
    WEATHER_METRIC_ROW_STEP);
}

void drawWeatherMetricsAtScrollPosition(int pixels) {
  // Keep the metric viewport mapping in the scroll-state model; the renderer
  // receives only the resolved row and within-row displacement.
  const WeatherScrollState::ViewportPosition position =
    WeatherScrollState::metricsViewportPosition(
      pixels,
      WEATHER_METRIC_COUNT,
      WEATHER_METRICS_VISIBLE,
      WEATHER_METRIC_ROW_STEP,
      SCROLL_OVERSCROLL_MAX_PX);
  drawWeatherMetricsViewport(position.baseOffset, position.scrollPixels);
}

void animateWeatherMetricsSnap(int startPixels, int targetOffset) {
  const int maxOffset = WeatherScrollState::maximumOffset(WEATHER_METRIC_COUNT, WEATHER_METRICS_VISIBLE);
  targetOffset = constrain(targetOffset, 0, maxOffset);
  int targetPixels = targetOffset * WEATHER_METRIC_ROW_STEP;

  if (startPixels != targetPixels && displayManager.weatherMetricsCanvas() != nullptr) {
    const int animationFrames = 6;
    const int animationDelayMs = 8;
    for (int frame = 1; frame <= animationFrames; frame++) {
      float progress = (float)frame / animationFrames;
      float easedProgress = progress * progress * (3.0f - 2.0f * progress);
      int pixels = startPixels +
        (int)((targetPixels - startPixels) * easedProgress);
      drawWeatherMetricsAtScrollPosition(pixels);
      delay(animationDelayMs);
    }
  } else if (startPixels != targetPixels) {
    drawWeatherMetricsAtScrollPosition(targetPixels);
  }

  weatherApp.viewState().scroll.weatherMetricOffset = targetOffset;
}

void animateWeatherMetricsScroll(int direction) {
  int targetOffset = weatherApp.viewState().scroll.weatherMetricOffset + direction;
  int maxOffset = WeatherScrollState::maximumOffset(WEATHER_METRIC_COUNT, WEATHER_METRICS_VISIBLE);

  if (targetOffset < 0 || targetOffset > maxOffset) return;

  // If memory is too constrained for the buffer, update the page in one
  // redraw rather than using a multi-frame direct-render animation.
  if (displayManager.weatherMetricsCanvas() == nullptr) {
    weatherApp.viewState().scroll.weatherMetricOffset = targetOffset;
    drawWeatherMetricsPanel(weatherApp.viewState().scroll.weatherMetricOffset, 0);
    return;
  }

  const int animationFrames = 7;
  const int animationDelayMs = 8;
  int startOffset = weatherApp.viewState().scroll.weatherMetricOffset;

  for (int frame = 1; frame <= animationFrames; frame++) {
    float progress = (float)frame / animationFrames;
    float easedProgress = progress * progress * (3.0f - 2.0f * progress);
    int scrollPixels = (int)(
      direction * WEATHER_METRIC_ROW_STEP * easedProgress);
    drawWeatherMetricsViewport(startOffset, scrollPixels);
    delay(animationDelayMs);
  }

  weatherApp.viewState().scroll.weatherMetricOffset = targetOffset;
}

void drawWeather() {
  weatherApp.viewState().currentTab = 0;
  displayManager.target()->fillScreen(BG);
  drawHeader();

  // The resolved location moves into the Current Conditions body. The shared
  // header now identifies the Weather app, and the 2x provider icon is drawn
  // at a compact 64 px size above the vertically stacked condition summary.
  drawOpenWeatherIcon(
    WEATHER_CONDITION_ICON_X,
    WEATHER_CONDITION_ICON_Y,
    WEATHER_CONDITION_ICON_SIZE);
  weatherConditionsRenderer.draw(
    getWeatherLocationText(),
    weatherApp.currentWeather().description,
    String(weatherApp.currentWeather().temperature, 1) + " C",
    "Feels: " + String(weatherApp.currentWeather().feelsLike, 1) + " C",
    WEATHER_CONDITIONS_COLOURS);

  drawWeatherMetricsPanel(weatherApp.viewState().scroll.weatherMetricOffset, 0);
  drawTabIndicator();
}

// =====================================================
// FORECAST SCREEN
// =====================================================

// Weather supplies one forecast item at a time. The viewport renderer
// reuses its Item instance across visible rows, retaining String capacity.
bool readForecastListItem(
  const void* context,
  int index,
  ForecastListItemRenderer::Item& item
) {
  if (context == nullptr || index < 0 ||
      index >= WeatherForecastData::MaxRecords) {
    return false;
  }

  const WeatherForecastData* data =
    static_cast<const WeatherForecastData*>(context);
  if (index >= data->count) return false;

  const ForecastItem& source = data->items[index];
  const int separator = source.timeText.lastIndexOf(' ');
  item.time = separator >= 0
    ? source.timeText.substring(separator + 1)
    : source.timeText;
  item.description = source.description;
  item.temperature = source.temp;
  item.feelsLike = source.feelsLike;
  item.rainProbability = source.rainProbability;
  return true;
}

void drawForecastModeSelector() {
  forecastModeSelectorRenderer.draw(
    weatherApp.viewState().forecastGraphView
      ? ForecastModeSelectorRenderer::Mode::Graph
      : ForecastModeSelectorRenderer::Mode::List);
}

void drawForecastControls() {
  // Graph paging is gesture-based; the List/Graph selector stays in the same
  // position, with the same geometry in both modes.
  displayManager.target()->fillRect(
    0,
    FORECAST_CONTROL_TOP - 1,
    displayManager.width(),
    FORECAST_CONTROL_BOTTOM - (FORECAST_CONTROL_TOP - 1),
    BG);

  if (!weatherApp.viewState().forecastGraphView) {
    textRenderer.drawText("HOURLY", 8, 50, 1, UI_INK);
  }

  drawForecastModeSelector();
}

int maxForecastGraphScrollPixels() {
  return WeatherScrollState::maximumScrollPixels(
    weatherApp.forecastData().count,
    FORECAST_GRAPH_POINTS,
    FORECAST_GRAPH_POINT_SPACING);
}

void syncForecastGraphOffsetFromScroll() {
  weatherApp.viewState().scroll.forecastGraphOffset =
    WeatherScrollState::forecastGraphOffsetForPixels(
      weatherApp.viewState().scroll.forecastGraphScrollPixels,
      weatherApp.forecastData().count,
      FORECAST_GRAPH_POINTS,
      FORECAST_GRAPH_POINT_SPACING);
}

bool readForecastGraphItem(
  const void* context,
  int index,
  ForecastGraphRenderer::Item& item
) {
  if (context == nullptr || index < 0 ||
      index >= WeatherForecastData::MaxRecords) {
    return false;
  }
  const WeatherForecastData* data =
    static_cast<const WeatherForecastData*>(context);
  if (index >= data->count) return false;

  const ForecastItem& source = data->items[index];
  item.timeText = &source.timeText;
  item.description = &source.description;
  item.temperature = source.temp;
  item.rainProbability = source.rainProbability;
  return true;
}

void drawForecastGraph(Arduino_GFX* target, int originY) {
  if (target == nullptr || weatherApp.forecastData().count <= 0) return;

  // Weather owns the current pixel offset and elastic-scroll policy. The
  // renderer receives the resulting position and owns only chart composition.
  const int maxScroll = maxForecastGraphScrollPixels();
  const int scroll = ScrollController::clampElasticPosition(
    weatherApp.viewState().scroll.forecastGraphScrollPixels,
    maxScroll,
    SCROLL_OVERSCROLL_MAX_PX);

  forecastGraphRenderer.draw(
    target,
    displayManager.width(),
    originY,
    weatherApp.forecastData().count,
    scroll,
    &weatherApp.forecastData(),
    readForecastGraphItem);
}

// Copy only the graph body from the existing canvas. The canvas begins at
// screen y=72, below the selector, so the full viewport crop is safe.
bool flushForecastGraphCanvasBody() {
  if (displayManager.forecastCanvas() == nullptr) return false;
  uint16_t* framebuffer = displayManager.forecastCanvas()->getFramebuffer();
  if (framebuffer == nullptr) return false;

  const int graphRedrawTop = FORECAST_CONTROL_BOTTOM + 2;
  const int sourceTop = graphRedrawTop - FORECAST_VIEWPORT_TOP;
  const int bodyHeight = FORECAST_VIEWPORT_BOTTOM - graphRedrawTop;
  if (sourceTop < 0 || bodyHeight <= 0) return false;

  displayManager.target()->draw16bitRGBBitmap(
    0,
    graphRedrawTop,
    framebuffer + sourceTop * displayManager.width(),
    displayManager.width(),
    bodyHeight);
  return true;
}

// Render graph motion off-screen and copy one cropped bitmap to the LCD. This
// avoids flicker from dozens of direct draw calls and avoids repainting controls.
void redrawForecastGraphAtCurrentScroll() {
  if (!weatherApp.viewState().forecastGraphView) return;

  if (displayManager.forecastCanvas() != nullptr && !displayManager.renderingTabTransition()) {
    displayManager.forecastCanvas()->fillScreen(BG);
    if (weatherApp.forecastData().available && weatherApp.forecastData().count > 0) {
      drawForecastGraph(
        displayManager.forecastCanvas(),
        FORECAST_GRAPH_CANVAS_ORIGIN_Y);
    }
    if (flushForecastGraphCanvasBody()) return;
    displayManager.forecastCanvas()->flush();
    forecastModeSelectorRenderer.draw(ForecastModeSelectorRenderer::Mode::Graph);
    return;
  }

  // Safe no-canvas fallback. The normal hardware path uses the buffered branch.
  const int graphRedrawTop = FORECAST_CONTROL_BOTTOM + 2;
  if (graphRedrawTop >= FORECAST_VIEWPORT_BOTTOM) return;
  displayManager.target()->fillRect(
    0, graphRedrawTop, displayManager.width(),
    FORECAST_VIEWPORT_BOTTOM - graphRedrawTop, BG);
  if (weatherApp.forecastData().available && weatherApp.forecastData().count > 0) {
    drawForecastGraph(
      displayManager.target(),
      FORECAST_GRAPH_DISPLAY_ORIGIN_Y);
  }
}

void drawForecastGraphAtScrollPosition(int pixels) {
  const int maxScroll = maxForecastGraphScrollPixels();
  weatherApp.viewState().scroll.forecastGraphScrollPixels = ScrollController::clampElasticPosition(
    pixels, maxScroll, SCROLL_OVERSCROLL_MAX_PX);
  syncForecastGraphOffsetFromScroll();
  redrawForecastGraphAtCurrentScroll();
}

void animateForecastGraphSnap(int startPixels, int targetPixels) {
  const int maxScroll = maxForecastGraphScrollPixels();
  targetPixels = constrain(targetPixels, 0, maxScroll);

  if (startPixels != targetPixels) {
    const int animationFrames = 6;
    const int animationDelayMs = 8;
    for (int frame = 1; frame <= animationFrames; frame++) {
      const float progress = (float)frame / animationFrames;
      const float easedProgress =
        progress * progress * (3.0f - 2.0f * progress);
      const int pixels = startPixels +
        (int)((targetPixels - startPixels) * easedProgress);
      drawForecastGraphAtScrollPosition(pixels);
      delay(animationDelayMs);
    }
  }

  weatherApp.viewState().scroll.forecastGraphScrollPixels = targetPixels;
  syncForecastGraphOffsetFromScroll();
  redrawForecastGraphAtCurrentScroll();
}

void drawForecastFooter() {
  // Keep the footer minimal: only the current tab indicator is shown.
  drawTabIndicator();
}

// Render the moving region off-screen, then flush it to the LCD as one RGB565
// bitmap. This avoids the many separate SPI drawing operations that caused
// visible tearing/flicker during the earlier direct-to-display animation.
void drawForecastViewport(int baseOffset, int scrollPixels) {
  // Keep every renderer entry point safe, including touch-drag frames and
  // redraws immediately after a forecast refresh changes the record count.
  const int maxOffset = WeatherScrollState::maximumOffset(weatherApp.forecastData().count, ITEMS_PER_PAGE);
  baseOffset = constrain(baseOffset, 0, maxOffset);
  // Negative scrollPixels is allowed only for a small resisted pull-down at
  // the first row; the item renderer clips the partially visible edge card.
  scrollPixels = constrain(
    scrollPixels,
    -SCROLL_OVERSCROLL_MAX_PX,
    FORECAST_ROW_STEP - 1);

  if (displayManager.forecastCanvas() != nullptr && !displayManager.renderingTabTransition()) {
    displayManager.forecastCanvas()->fillScreen(BG);
    if (weatherApp.viewState().forecastGraphView) {
      drawForecastGraph(
        displayManager.forecastCanvas(),
        FORECAST_GRAPH_CANVAS_ORIGIN_Y);
      if (flushForecastGraphCanvasBody()) return;
      displayManager.forecastCanvas()->flush();
      forecastModeSelectorRenderer.draw(ForecastModeSelectorRenderer::Mode::Graph);
      return;
    }

    const ForecastListViewportRenderer::Layout layout = {
      weatherApp.forecastData().count,
      ITEMS_PER_PAGE,
      FORECAST_ROW_TOP,
      FORECAST_ROW_STEP,
      FORECAST_VIEWPORT_TOP,
      FORECAST_VIEWPORT_HEIGHT
    };
    forecastListViewportRenderer.drawClippedViewport(
      displayManager.forecastCanvas(),
      layout,
      baseOffset,
      scrollPixels,
      &weatherApp.forecastData(),
      readForecastListItem);

    displayManager.forecastCanvas()->flush();
    return;
  }

  // Safe fallback if the canvas buffer could not be allocated: render the
  // three settled rows directly if the canvas buffer is unavailable.
  displayManager.target()->fillRect(
    0,
    FORECAST_VIEWPORT_TOP,
    displayManager.width(),
    FORECAST_VIEWPORT_HEIGHT,
    BG);

  if (weatherApp.viewState().forecastGraphView) {
    drawForecastGraph(
      displayManager.target(),
      FORECAST_GRAPH_DISPLAY_ORIGIN_Y);
    return;
  }

  const ForecastListViewportRenderer::Layout layout = {
    weatherApp.forecastData().count,
    ITEMS_PER_PAGE,
    FORECAST_ROW_TOP,
    FORECAST_ROW_STEP,
    FORECAST_VIEWPORT_TOP,
    FORECAST_VIEWPORT_HEIGHT
  };
  forecastListViewportRenderer.drawSettledFallback(
    displayManager.target(),
    layout,
    baseOffset,
    &weatherApp.forecastData(),
    readForecastListItem);
}

void drawForecast() {
  weatherApp.viewState().currentTab = 1;
  displayManager.target()->fillScreen(BG);
  drawHeader();

  if (!weatherApp.forecastData().available || weatherApp.forecastData().count == 0) {
    textRenderer.drawCenteredText(weatherApp.forecastData().error.length() ? weatherApp.forecastData().error : "No hourly data", 100, 1, MUTED);
    drawForecastControls();
    drawForecastFooter();
    return;
  }

  // Draw the viewport first so the graph controls can safely overlay its blank
  // top strip without being overwritten by the canvas flush.
  displayManager.target()->fillRect(
    0,
    FORECAST_VIEWPORT_TOP,
    displayManager.width(),
    FORECAST_VIEWPORT_HEIGHT,
    BG);
  drawForecastViewport(weatherApp.viewState().scroll.forecastOffset, 0);
  drawForecastControls();
  drawForecastFooter();
}

// Reset every scroll position whenever the user changes the main tab.
// This keeps each screen predictable when revisiting it, rather than restoring
// the previous scroll position from the last visit.
void resetScrollableViewPositions() {
  weatherApp.viewState().resetScrollablePositions();

  // Keep the transient pixel positions in sync with their canonical offsets.
  weatherApp.inputState().metricsDragCurrentScroll = 0;
  weatherApp.inputState().forecastDragCurrentScroll = 0;
  weatherApp.inputState().forecastGraphDragCurrentScroll = 0;
}

// Render the destination tab off-screen, then slide it over the current tab.
// The viewport renderers bypass their own canvases during composition so they
// cannot flush partial content to the physical display mid-transition.
void animateTabTransition(int targetTab, int direction) {
  if (targetTab == weatherApp.viewState().currentTab) return;

  // Reset outgoing and incoming content before composing the destination frame.
  resetScrollableViewPositions();

  if (displayManager.tabTransitionCanvas() == nullptr) {
    if (targetTab == 0) drawWeather();
    else drawForecast();
    return;
  }

  Arduino_GFX* liveDisplay = displayManager.physicalDisplay();
  displayManager.beginTabTransitionRender();

  if (targetTab == 0) drawWeather();
  else drawForecast();

  displayManager.endTabTransitionRender();

  uint16_t* frameBuffer = displayManager.tabTransitionCanvas()->getFramebuffer();
  if (frameBuffer == nullptr) {
    // The composed frame is unavailable: redraw directly rather than leave
    // the previous tab visible.
    if (targetTab == 0) drawWeather();
    else drawForecast();
    return;
  }

  const int contentHeight = displayManager.height() -
    TAB_TRANSITION_CONTENT_TOP -
    TAB_TRANSITION_FOOTER_HEIGHT;
  const uint16_t* contentFrame = frameBuffer +
    ((size_t)TAB_TRANSITION_CONTENT_TOP * (size_t)displayManager.width());

  const int animationFrames = 8;
  const int animationDelayMs = 9;

  for (int frame = 1; frame < animationFrames; frame++) {
    float progress = (float)frame / animationFrames;
    float easedProgress = progress * progress * (3.0f - 2.0f * progress);
    int travel = (int)(displayManager.width() * easedProgress);
    int xOffset = direction > 0 ? displayManager.width() - travel : -displayManager.width() + travel;

    // Slide only the central content. Header, divider and footer remain fixed
    // while the incoming page covers the outgoing page from one side.
    liveDisplay->draw16bitRGBBitmap(
      xOffset,
      TAB_TRANSITION_CONTENT_TOP,
      (uint16_t*)contentFrame,
      displayManager.width(),
      contentHeight);
    delay(animationDelayMs);
  }

  // Finish at an exact alignment. The compact footer contains only the tab
  // indicator, so there is no changing range label to repaint.
  liveDisplay->draw16bitRGBBitmap(
    0,
    TAB_TRANSITION_CONTENT_TOP,
    (uint16_t*)contentFrame,
    displayManager.width(),
    contentHeight);
  drawTabIndicator();
}

// Scroll by one hourly record and redraw the complete forecast viewport
// through its off-screen canvas. The single bitmap flush prevents the tearing
// caused by clearing the LCD and painting each card in separate operations.
void animateForecastScroll(int direction) {
  const int maxOffset = WeatherScrollState::maximumOffset(weatherApp.forecastData().count, ITEMS_PER_PAGE);
  const int targetOffset = weatherApp.viewState().scroll.forecastOffset + direction;
  if (targetOffset < 0 || targetOffset > maxOffset) return;

  weatherApp.viewState().scroll.forecastOffset = targetOffset;
  drawForecastViewport(weatherApp.viewState().scroll.forecastOffset, 0);
  drawForecastFooter();
}

// Convert a continuous pixel scroll position into the forecast's row offset
// plus the within-row displacement. Rendering still uses the same buffered
// viewport and a single bitmap flush.
int maxForecastScrollPixels() {
  return WeatherScrollState::maximumScrollPixels(
    weatherApp.forecastData().count,
    ITEMS_PER_PAGE,
    FORECAST_ROW_STEP);
}

void drawForecastAtScrollPosition(int pixels) {
  // The scroll model resolves edge displacement and row bounds before the
  // viewport renderer receives its two-dimensional position.
  const WeatherScrollState::ViewportPosition position =
    WeatherScrollState::forecastListViewportPosition(
      pixels,
      weatherApp.forecastData().count,
      ITEMS_PER_PAGE,
      FORECAST_ROW_STEP,
      SCROLL_OVERSCROLL_MAX_PX);

  weatherApp.viewState().scroll.forecastOffset = position.baseOffset;
  drawForecastViewport(position.baseOffset, position.scrollPixels);
}

void animateForecastSnap(int startPixels, int targetOffset) {
  const int maxOffset = WeatherScrollState::maximumOffset(weatherApp.forecastData().count, ITEMS_PER_PAGE);
  targetOffset = constrain(targetOffset, 0, maxOffset);
  const int targetPixels = targetOffset * FORECAST_ROW_STEP;

  if (startPixels != targetPixels && displayManager.forecastCanvas() != nullptr) {
    const int animationFrames = 6;
    const int animationDelayMs = 8;
    for (int frame = 1; frame <= animationFrames; frame++) {
      const float progress = (float)frame / animationFrames;
      const float easedProgress =
        progress * progress * (3.0f - 2.0f * progress);
      const int pixels = startPixels +
        (int)((targetPixels - startPixels) * easedProgress);
      drawForecastAtScrollPosition(pixels);
      delay(animationDelayMs);
    }
  } else if (startPixels != targetPixels) {
    drawForecastAtScrollPosition(targetPixels);
  }

  weatherApp.viewState().scroll.forecastOffset = targetOffset;
  drawForecastViewport(weatherApp.viewState().scroll.forecastOffset, 0);
  drawForecastFooter();
}

// Raw I2C register access and six-byte packet decoding live in
// src/hardware/Cst816Reader.h. Keep all interpretation below in Weather.

// The CST816 coordinates are reported in the panel's portrait-native frame.
// This board is mounted in landscape. The observed gesture mapping corresponds
// to screenX = rawY, screenY = reversed rawX for the 320x240 logical display.
void touchCoordinatesToScreen(
  const TouchSample& sample,
  int& screenX,
  int& screenY
) {
  screenX = (int)sample.rawY;
  screenY = displayManager.height() - 1 - (int)sample.rawX;

  screenX = constrain(screenX, 0, displayManager.width() - 1);
  screenY = constrain(screenY, 0, displayManager.height() - 1);
}

// =====================================================
// WI-FI NETWORK MANAGEMENT UI
// =====================================================

String wifiConnectionStatusText() {
  if (connectivityManager.isConnected()) {
    return String("Connected: ") + WiFi.SSID();
  }
  if (connectivityManager.isConnecting()) {
    return "Connecting to Wi-Fi...";
  }
  if (wifiSsid != nullptr && wifiSsid[0] != '\0') {
    return String("Saved: ") + wifiSsid + " (offline)";
  }
  return "No network connected";
}

WiFiSettingsRenderer::Availability getWiFiProfileAvailability(
    const char* ssid,
    bool activeProfile) {
  if (activeProfile && connectivityManager.isConnected()) {
    return WiFiSettingsRenderer::Availability::Available;
  }

  // The badges use the last successfully completed scan, not the live
  // scanner state. A background refresh must not temporarily blank or change
  // values that are already displayed.
  if (!wifiAvailabilitySnapshot.hasSnapshot()) {
    return WiFiSettingsRenderer::Availability::Unknown;
  }

  return wifiAvailabilitySnapshot.contains(ssid)
      ? WiFiSettingsRenderer::Availability::Available
      : WiFiSettingsRenderer::Availability::Unavailable;
}

uint8_t wifiSettingsListItemCount() {
  if (wifiSettingsScreen == WiFiSettingsScreen::Profiles) {
    return wifiProfileStore.count();
  }
  if (wifiSettingsScreen == WiFiSettingsScreen::Scan) {
    return wifiNetworkScanner.count();
  }
  return 0;
}

int maxWiFiListScrollPixels() {
  const int maximumFirstIndex =
      static_cast<int>(wifiSettingsListItemCount()) -
      static_cast<int>(WiFiSettingsRenderer::ListRowsVisible);
  return (maximumFirstIndex > 0 ? maximumFirstIndex : 0) *
      WiFiSettingsRenderer::ListRowHeight;
}

void drawWiFiProfilesScreen() {
  PersistentWiFiProfileStore::Profile preferred = {};
  const bool hasPreferred = wifiProfileStore.getPreferred(preferred);
  const uint8_t count = wifiProfileStore.count();

  memset(wifiProfileRows, 0, sizeof(wifiProfileRows));
  for (uint8_t i = 0; i < count; ++i) {
    PersistentWiFiProfileStore::Profile profile = {};
    if (!wifiProfileStore.getAt(i, profile)) continue;
    strncpy(wifiProfileRows[i].ssid, profile.ssid,
            sizeof(wifiProfileRows[i].ssid) - 1);
    wifiProfileRows[i].preferred =
        hasPreferred && strcmp(preferred.ssid, profile.ssid) == 0;
    wifiProfileRows[i].active =
        wifiSsid != nullptr && strcmp(wifiSsid, profile.ssid) == 0;
    wifiProfileRows[i].availability =
        getWiFiProfileAvailability(profile.ssid, wifiProfileRows[i].active);
  }

  String message = wifiUiMessage;
  if (!wifiProfileStore.isLoaded()) {
    message = "Saved profiles unavailable";
  } else if (message.length() == 0 && count == 0) {
    message = "Scan to add a network";
  }

  wifiListScrollPositionPx = ScrollController::clampElasticPosition(
      wifiListScrollPositionPx,
      maxWiFiListScrollPixels(),
      SCROLL_OVERSCROLL_MAX_PX);

  wifiSettingsRenderer.drawProfiles(
      getHeaderTitleText(), timeService.headerClockText(),
      wifiProfileRows, count, wifiListScrollPositionPx,
      wifiConnectionStatusText(), message);
}

void drawWiFiScanScreen() {
  WiFiScanResult results[WiFiNetworkScanner::MaxResults] = {};
  const uint8_t count = wifiNetworkScanner.count();
  for (uint8_t i = 0; i < count; ++i) {
    wifiNetworkScanner.getAt(i, results[i]);
  }

  wifiListScrollPositionPx = ScrollController::clampElasticPosition(
      wifiListScrollPositionPx,
      maxWiFiListScrollPixels(),
      SCROLL_OVERSCROLL_MAX_PX);

  wifiSettingsRenderer.drawScan(
      getHeaderTitleText(), timeService.headerClockText(),
      results, count, wifiListScrollPositionPx,
      wifiNetworkScanner.state() == WiFiNetworkScanner::State::Scanning,
      wifiNetworkScanner.state() == WiFiNetworkScanner::State::Failed,
      wifiConnectionStatusText(), wifiUiMessage);
}

void drawWiFiProfileDetailScreen() {
  PersistentWiFiProfileStore::Profile preferred = {};
  const bool isPreferred =
      wifiProfileStore.getPreferred(preferred) &&
      strcmp(preferred.ssid, wifiSelectedProfile.ssid) == 0;
  const bool isActive =
      wifiSsid != nullptr &&
      strcmp(wifiSsid, wifiSelectedProfile.ssid) == 0;
  const bool connected =
      connectivityManager.isConnected() &&
      isActive;

  wifiSettingsRenderer.drawProfileDetail(
      getHeaderTitleText(), timeService.headerClockText(),
      wifiSelectedProfile.ssid, isPreferred, isActive, connected,
      wifiForgetConfirmation, wifiUiMessage);
}

void drawWiFiPasswordScreen() {
  wifiSettingsRenderer.drawPassword(
      getHeaderTitleText(), timeService.headerClockText(),
      wifiSelectedSsid, wifiPasswordInput,
      wifiKeyboardShifted, wifiKeyboardSymbols,
      wifiPasswordVisible,
      wifiKeyFeedbackActive ? wifiHighlightedKeyRow : -1,
      wifiKeyFeedbackActive ? wifiHighlightedKeyColumn : -1,
      wifiUiMessage);
}

void drawWiFiConnectingScreen() {
  wifiSettingsRenderer.drawConnecting(
      getHeaderTitleText(), timeService.headerClockText(),
      wifiPendingProfile.ssid,
      wifiConnectPhase == WiFiConnectPhase::Restore);
}

// Compose the Wi-Fi modal into the existing full-screen staging canvas.
// Rendering all controls into RAM first and flushing once avoids visible tearing
// from the many small SPI drawing operations in each settings screen.
void drawWiFiSettingsScreenContents() {
  switch (wifiSettingsScreen) {
    case WiFiSettingsScreen::Profiles:
      drawWiFiProfilesScreen();
      break;
    case WiFiSettingsScreen::Scan:
      drawWiFiScanScreen();
      break;
    case WiFiSettingsScreen::ProfileDetail:
      drawWiFiProfileDetailScreen();
      break;
    case WiFiSettingsScreen::Password:
      drawWiFiPasswordScreen();
      break;
    case WiFiSettingsScreen::Connecting:
      drawWiFiConnectingScreen();
      break;
    case WiFiSettingsScreen::Closed:
    default:
      break;
  }
}

void drawWiFiSettingsScreen() {
  if (wifiSettingsScreen == WiFiSettingsScreen::Closed) return;

  Arduino_Canvas* frameCanvas = displayManager.tabTransitionCanvas();
  if (frameCanvas == nullptr || frameCanvas->getFramebuffer() == nullptr) {
    // Preserve a functional direct-render fallback on boards where the
    // full-screen PSRAM canvas could not be allocated.
    drawWiFiSettingsScreenContents();
    return;
  }

  displayManager.beginTabTransitionRender();
  drawWiFiSettingsScreenContents();
  displayManager.endTabTransitionRender();

  // Arduino_Canvas is a full-screen 320x240 staging buffer (origin 0,0).
  // Its flush writes one RGB565 bitmap rather than issuing per-widget writes.
  frameCanvas->flush();
}

// Draw either Wi-Fi list at a finger-following or animation position. Saved
// profiles and scan results share the same row geometry and scroll policy.
void drawWiFiListAtScrollPosition(int pixels) {
  wifiListScrollPositionPx = ScrollController::clampElasticPosition(
      pixels,
      maxWiFiListScrollPixels(),
      SCROLL_OVERSCROLL_MAX_PX);
  if (wifiSettingsScreen == WiFiSettingsScreen::Profiles ||
      wifiSettingsScreen == WiFiSettingsScreen::Scan) {
    drawWiFiSettingsScreen();
  }
}

// Match the metric-card settle animation for either Wi-Fi list: six eased
// frames at 8 ms intervals. Without the staging canvas, settle in one frame.
void animateWiFiListSnap(int startPixels, int targetPixels) {
  targetPixels = constrain(targetPixels, 0, maxWiFiListScrollPixels());

  if (startPixels != targetPixels &&
      displayManager.tabTransitionCanvas() != nullptr &&
      displayManager.tabTransitionCanvas()->getFramebuffer() != nullptr) {
    const int animationFrames = 6;
    const int animationDelayMs = 8;
    for (int frame = 1; frame <= animationFrames; ++frame) {
      const float progress =
          static_cast<float>(frame) / animationFrames;
      const float easedProgress =
          progress * progress * (3.0f - 2.0f * progress);
      const int pixels = startPixels +
          static_cast<int>((targetPixels - startPixels) * easedProgress);
      drawWiFiListAtScrollPosition(pixels);
      delay(animationDelayMs);
    }
  } else if (startPixels != targetPixels) {
    drawWiFiListAtScrollPosition(targetPixels);
  }

  wifiListScrollPositionPx = targetPixels;
  if (wifiSettingsScreen == WiFiSettingsScreen::Profiles ||
      wifiSettingsScreen == WiFiSettingsScreen::Scan) {
    drawWiFiSettingsScreen();
  }
}

bool startWiFiSettingsScan() {
  if (locationLookupInProgress ||
      wifiNetworkScanner.state() == WiFiNetworkScanner::State::Scanning) {
    return false;
  }

  const bool started = wifiNetworkScanner.start();
  // Record failed starts as attempts too, so a driver error is retried on a
  // bounded cadence rather than on every pass through loop().
  wifiAvailabilityRefreshPolicy.noteAttempt(millis());
  // This attempt is now after the pending link-state edge, even when the
  // driver rejects it; the normal five-second failed-scan retry takes over.
  wifiAvailabilityRefreshPending = false;
  return started;
}

void openWiFiSettings() {
  wifiUiMessage = "";
  wifiForgetConfirmation = false;
  wifiPasswordVisible = false;
  wifiKeyFeedbackActive = false;
  wifiKeyFeedbackHeld = false;
  wifiHighlightedKeyRow = -1;
  wifiHighlightedKeyColumn = -1;

  // Populate saved-profile availability immediately; later scans refresh
  // the badges periodically while the Profiles screen remains visible.
  startWiFiSettingsScan();

  wifiListScrollPositionPx = 0;
  wifiSettingsScreen = WiFiSettingsScreen::Profiles;
  drawWiFiSettingsScreen();
}

bool openSettingsNetworkSettings() {
  if (wifiSettingsScreen != WiFiSettingsScreen::Closed) return false;
  openWiFiSettings();
  return wifiSettingsScreen != WiFiSettingsScreen::Closed;
}

void drawSettingsScreen(
    SettingsLayout::Page page,
    const DeviceSettings& settings,
    DeviceSettingsStore<PreferencesDeviceSettingsStorage>::Status status,
    const char* message,
    bool resetConfirmation) {
  const String networkStatus = connectivityManager.isConnected()
      ? String("Connected to Wi-Fi")
      : String("Not connected");
  settingsRenderer.draw(
      page, timeService.headerClockText(), settings,
      static_cast<uint8_t>(status), message, resetConfirmation,
      networkStatus, adaptiveBrightnessPolicy.brightnessPercent());
}

void updateSettingsScreen(
    SettingsLayout::Page page,
    const DeviceSettings& settings,
    DeviceSettingsStore<PreferencesDeviceSettingsStorage>::Status status,
    const char* message,
    bool resetConfirmation,
    SettingsLayout::Action action,
    bool pageChanged) {
  const String networkStatus = connectivityManager.isConnected()
      ? String("Connected to Wi-Fi")
      : String("Not connected");
  settingsRenderer.drawUpdate(
      page, settings, static_cast<uint8_t>(status), message,
      resetConfirmation, action, pageChanged, networkStatus,
      adaptiveBrightnessPolicy.brightnessPercent());
}

void drawApplicationLauncherScreen();

void restoreActiveApplicationScreenAfterWiFiSettings() {
  if (applicationLauncherController.isOpen()) {
    // Keep the launcher in the foreground. If Wi-Fi changed, leave the pending
    // Weather refresh queued until Weather is selected again.
    drawApplicationLauncherScreen();
    return;
  }

  const char* activeId = applicationManager.activeId();
  if (activeId != nullptr && strcmp(activeId, "settings") == 0) {
    // Wi-Fi is a platform modal; Settings remains active underneath it.
    settingsApp.refreshDisplay();
    return;
  }
  if (activeId != nullptr && strcmp(activeId, "remote") == 0) {
    // Wi-Fi settings are a platform overlay. Restore the active Remote view,
    // including its last-command feedback, rather than drawing Weather.
    remoteControlApp.refreshDisplay();
    return;
  }
  if (activeId != nullptr && strcmp(activeId, "map") == 0) {
    // Wi-Fi settings draw into the shared full-screen staging canvas. Restore
    // every Maps region, including the footer tracking control, rather than
    // copying only the map viewport back over the modal.
    mapsApp.refreshDisplay();
    return;
  }

  // The restoration path below is Weather-specific. Unknown app IDs
  // must not inherit Weather drawing if another application is added later.
  if (activeId == nullptr || strcmp(activeId, "weather") != 0) {
    drawApplicationLauncherScreen();
    return;
  }

  if (wifiPendingWeatherRefresh && weatherApp.isReady()) {
    wifiPendingWeatherRefresh = false;
    weatherApp.requestRefresh();
    drawLoading("Refreshing weather...");
    return;
  }
  wifiPendingWeatherRefresh = false;

  switch (weatherApp.state()) {
    case WeatherApp::State::Ready:
      if (weatherApp.viewState().currentTab == 1) drawForecast();
      else drawWeather();
      break;
    case WeatherApp::State::Connecting:
    case WeatherApp::State::RefreshConnecting:
      drawLoading("Connecting Wi-Fi...");
      break;
    case WeatherApp::State::WaitingForLocation:
      drawLoading("Waiting for location...");
      break;
    case WeatherApp::State::FetchingCurrentWeather:
    case WeatherApp::State::RefreshingCurrentWeather:
      drawLoading("Fetching current weather...");
      break;
    case WeatherApp::State::FetchingForecast:
    case WeatherApp::State::RefreshingForecast:
      drawLoading("Fetching hourly forecast...");
      break;
    case WeatherApp::State::PreparingStartupAssets:
    case WeatherApp::State::PreparingRefreshAssets:
      drawLoading("Preparing weather display...");
      break;
    case WeatherApp::State::Inactive:
    default:
      drawLoading("Loading weather...");
      break;
  }
}

// A platform Wi-Fi change can happen while Remote or the launcher is visible.
// Consume its pending Weather refresh when the same Weather instance resumes.
void consumePendingWeatherRefreshOnWeatherResume() {
  const char* activeId = applicationManager.activeId();
  if (activeId == nullptr || strcmp(activeId, "weather") != 0 ||
      !wifiPendingWeatherRefresh) {
    return;
  }

  wifiPendingWeatherRefresh = false;
  if (weatherApp.isReady()) {
    weatherApp.requestRefresh();
    drawLoading("Refreshing weather...");
  }
}

void closeWiFiSettings() {
  // ESP32 scan cancellation is not exposed by the Arduino API. Let an in-flight
  // scan finish in the background; updateWiFiSettings() will copy/release its
  // bounded results before another scan can be started.
  wifiSettingsScreen = WiFiSettingsScreen::Closed;
  wifiUiTouchActive = false;
  wifiHeaderTouchActive = false;
  wifiListTouchCandidate = false;
  wifiListTouchDragActive = false;
  wifiPasswordVisible = false;
  wifiKeyFeedbackActive = false;
  wifiKeyFeedbackHeld = false;
  wifiHighlightedKeyRow = -1;
  wifiHighlightedKeyColumn = -1;
  restoreActiveApplicationScreenAfterWiFiSettings();
}

void drawApplicationLauncherScreen() {
  applicationLauncherRenderer.draw(
      applicationManager,
      applicationLauncherController.returnApplicationId(),
      applicationLauncherMessage,
      drawLauncherPngIcon);

  // The launcher is a platform screen, but it uses the same persistent clock
  // and Wi-Fi indicator as Weather. drawClockOnly() also redraws the signal.
  drawHeaderClockOnly(timeService.headerClockText());
}

bool openApplicationLauncher() {
  if (!applicationLauncherController.open()) {
    return false;
  }
  applicationLauncherMessage = "";
  applicationLauncherTouchActive = false;
  applicationLauncherTouchMoved = false;
  drawApplicationLauncherScreen();
  return true;
}

bool beginWiFiProfileConnection(
    const PersistentWiFiProfileStore::Profile& profile,
    bool profileWasNew) {
  if (connectivityManager.isConnected()) {
    const String connectedSsid = WiFi.SSID();
    if (connectedSsid == profile.ssid) {
      const PersistentWiFiProfileStore::Status preferenceStatus =
          wifiProfileStore.setPreferred(profile.ssid);
      wifiUiMessage =
          preferenceStatus == PersistentWiFiProfileStore::Status::Success
              ? "Already connected; preferred network saved"
              : "Connected; could not save preference";
      wifiSettingsScreen = WiFiSettingsScreen::Profiles;
      wifiPendingWeatherRefresh = true;
      drawWiFiSettingsScreen();
      return true;
    }
  }

  wifiPendingProfile = profile;
  wifiPendingProfileWasNew = profileWasNew;
  wifiPreviousProfileValid =
      wifiProfileStore.getPreferred(wifiPreviousProfile);
  if (wifiPreviousProfileValid &&
      strcmp(wifiPreviousProfile.ssid, profile.ssid) == 0) {
    // The attempted network is already preferred; retry it only once.
    wifiPreviousProfileValid = false;
  }

  activeWiFiProfile = profile;
  wifiSsid = activeWiFiProfile.ssid;
  wifiPassword = activeWiFiProfile.password;

  connectivityManager.disconnect();
  if (!wifiBackend.configure(wifiSsid, wifiPassword)) {
    wifiUiMessage = "Could not configure this network";
    wifiSettingsScreen = WiFiSettingsScreen::Profiles;
    drawWiFiSettingsScreen();
    return false;
  }

  wifiConnectPhase = WiFiConnectPhase::Candidate;
  connectivityManager.connect(millis());
  wifiSettingsScreen = WiFiSettingsScreen::Connecting;
  drawWiFiSettingsScreen();
  return true;
}

void selectSavedWiFiProfile(uint8_t index) {
  if (!wifiProfileStore.getAt(index, wifiSelectedProfile)) {
    wifiUiMessage = "Saved profile is unavailable";
    drawWiFiSettingsScreen();
    return;
  }
  wifiSelectedProfileValid = true;
  wifiForgetConfirmation = false;
  wifiUiMessage = "";
  wifiSettingsScreen = WiFiSettingsScreen::ProfileDetail;
  drawWiFiSettingsScreen();
}

void startWiFiNetworkScan() {
  wifiListScrollPositionPx = 0;
  wifiListTouchCandidate = false;
  wifiListTouchDragActive = false;
  wifiUiMessage = "";
  wifiSettingsScreen = WiFiSettingsScreen::Scan;
  startWiFiSettingsScan();
  drawWiFiSettingsScreen();
}

void selectScannedWiFiNetwork(uint8_t index) {
  WiFiScanResult network = {};
  if (!wifiNetworkScanner.getAt(index, network)) return;

  PersistentWiFiProfileStore::Profile saved = {};
  if (wifiProfileStore.getBySsid(network.ssid, saved)) {
    wifiUiMessage = "";
    beginWiFiProfileConnection(saved, false);
    return;
  }

  if (!wifiProfileStore.isLoaded()) {
    wifiUiMessage = "Saved profile storage unavailable";
    drawWiFiSettingsScreen();
    return;
  }

  if (!network.supported) {
    wifiUiMessage = "This security type is not supported";
    drawWiFiSettingsScreen();
    return;
  }

  strncpy(wifiSelectedSsid, network.ssid, sizeof(wifiSelectedSsid) - 1);
  wifiSelectedSsid[sizeof(wifiSelectedSsid) - 1] = '\0';
  memset(wifiPasswordInput, 0, sizeof(wifiPasswordInput));
  wifiKeyboardShifted = false;
  wifiKeyboardSymbols = false;
  wifiPasswordVisible = false;
  wifiUiMessage = "";

  if (network.open) {
    const PersistentWiFiProfileStore::Status saveStatus =
        wifiProfileStore.save(network.ssid, nullptr, false);
    if (saveStatus != PersistentWiFiProfileStore::Status::Success) {
      wifiUiMessage =
          saveStatus == PersistentWiFiProfileStore::Status::Full
              ? "Saved profile limit reached"
              : "Could not save this network";
      drawWiFiSettingsScreen();
      return;
    }

    PersistentWiFiProfileStore::Profile profile = {};
    if (wifiProfileStore.getBySsid(network.ssid, profile)) {
      beginWiFiProfileConnection(profile, true);
    }
    return;
  }

  wifiSettingsScreen = WiFiSettingsScreen::Password;
  drawWiFiSettingsScreen();
}

void submitWiFiPassword() {
  const size_t passwordLength = strlen(wifiPasswordInput);
  if (passwordLength < 8 || passwordLength > 63) {
    wifiUiMessage = "Password must be 8-63 characters";
    drawWiFiSettingsScreen();
    return;
  }

  if (!wifiProfileStore.isLoaded()) {
    wifiUiMessage = "Saved profile storage unavailable";
    drawWiFiSettingsScreen();
    return;
  }

  const PersistentWiFiProfileStore::Status saveStatus =
      wifiProfileStore.save(wifiSelectedSsid, wifiPasswordInput, false);
  if (saveStatus != PersistentWiFiProfileStore::Status::Success) {
    wifiUiMessage =
        saveStatus == PersistentWiFiProfileStore::Status::Full
            ? "Saved profile limit reached"
            : "Could not save this network";
    drawWiFiSettingsScreen();
    return;
  }

  PersistentWiFiProfileStore::Profile profile = {};
  if (!wifiProfileStore.getBySsid(wifiSelectedSsid, profile)) {
    wifiUiMessage = "Could not read the saved profile";
    drawWiFiSettingsScreen();
    return;
  }

  beginWiFiProfileConnection(profile, true);
}

void forgetSelectedWiFiProfile() {
  if (!wifiSelectedProfileValid) return;

  PersistentWiFiProfileStore::Profile preferred = {};
  const bool wasPreferred =
      wifiProfileStore.getPreferred(preferred) &&
      strcmp(preferred.ssid, wifiSelectedProfile.ssid) == 0;

  const PersistentWiFiProfileStore::Status removeStatus =
      wifiProfileStore.remove(wifiSelectedProfile.ssid);
  if (removeStatus != PersistentWiFiProfileStore::Status::Success) {
    wifiUiMessage = "Could not forget this network";
    wifiForgetConfirmation = false;
    drawWiFiSettingsScreen();
    return;
  }

  wifiSelectedProfileValid = false;
  wifiForgetConfirmation = false;
  wifiUiMessage = "Network forgotten";

  if (wasPreferred) {
    PersistentWiFiProfileStore::Profile nextPreferred = {};
    if (wifiProfileStore.getPreferred(nextPreferred)) {
      beginWiFiProfileConnection(nextPreferred, false);
      return;
    }

    connectivityManager.disconnect();
    wifiSsid = nullptr;
    wifiPassword = nullptr;
    memset(&activeWiFiProfile, 0, sizeof(activeWiFiProfile));
    wifiConnectPhase = WiFiConnectPhase::None;
    wifiPendingWeatherRefresh = true;
  }

  wifiSettingsScreen = WiFiSettingsScreen::Profiles;
  drawWiFiSettingsScreen();
}

void restorePreviousWiFiProfile() {
  if (!wifiPreviousProfileValid) return;

  activeWiFiProfile = wifiPreviousProfile;
  wifiSsid = activeWiFiProfile.ssid;
  wifiPassword = activeWiFiProfile.password;
  connectivityManager.disconnect();

  wifiConnectPhase = WiFiConnectPhase::Restore;
  wifiBackend.configure(wifiSsid, wifiPassword);
  connectivityManager.connect(millis());
  wifiSettingsScreen = WiFiSettingsScreen::Connecting;
  drawWiFiSettingsScreen();
}

void finishWiFiConnection(bool restored) {
  if (!restored) {
    const PersistentWiFiProfileStore::Status preferredStatus =
        wifiProfileStore.setPreferred(wifiPendingProfile.ssid);
    wifiUiMessage =
        preferredStatus == PersistentWiFiProfileStore::Status::Success
            ? String("Connected: ") + wifiPendingProfile.ssid
            : "Connected, but preference could not be saved";
  } else {
    wifiUiMessage =
        String("Connection failed; restored ") + wifiPreviousProfile.ssid;
  }

  wifiConnectPhase = WiFiConnectPhase::None;
  wifiSettingsScreen = WiFiSettingsScreen::Profiles;
  wifiPendingWeatherRefresh = true;
  drawWiFiSettingsScreen();
}

void failWiFiConnection(bool restoring) {
  if (!restoring && wifiPreviousProfileValid) {
    restorePreviousWiFiProfile();
    return;
  }

  if (!restoring && wifiPendingProfileWasNew &&
      !wifiPreviousProfileValid) {
    // The store automatically makes its first profile preferred. If that
    // first connection fails, remove the unusable candidate rather than
    // leaving it as the boot-time preferred network.
    wifiProfileStore.remove(wifiPendingProfile.ssid);
    wifiSsid = nullptr;
    wifiPassword = nullptr;
    memset(&activeWiFiProfile, 0, sizeof(activeWiFiProfile));
    wifiUiMessage = "Connection failed; check the password";
  } else if (restoring) {
    wifiUiMessage = "Connection failed; previous network is offline";
    wifiPendingWeatherRefresh = true;
  } else {
    // Preserve an existing saved profile so the user can retry it later.
    activeWiFiProfile = wifiPendingProfile;
    wifiSsid = activeWiFiProfile.ssid;
    wifiPassword = activeWiFiProfile.password;
    wifiUiMessage = "Connection failed; check network availability";
  }

  wifiConnectPhase = WiFiConnectPhase::None;
  wifiSettingsScreen = WiFiSettingsScreen::Profiles;
  drawWiFiSettingsScreen();
}

void updateWiFiSettings() {
  const bool connected = connectivityManager.isConnected();
  const bool connectionAvailabilityChanged =
      wifiAvailabilityConnectionObserved &&
      connected != wifiAvailabilityLastConnected;
  wifiAvailabilityLastConnected = connected;
  wifiAvailabilityConnectionObserved = true;
  if (connectionAvailabilityChanged) {
    wifiAvailabilityRefreshPending = true;
  }

  const WiFiNetworkScanner::State previousScanState =
      wifiNetworkScanner.state();
  const uint8_t previousScanCount = wifiNetworkScanner.count();
  wifiNetworkScanner.update();

  const bool scanCompleted =
      previousScanState == WiFiNetworkScanner::State::Scanning &&
      wifiNetworkScanner.state() == WiFiNetworkScanner::State::Ready;
  if (scanCompleted) {
    // Commit only completed results. The snapshot remains intact through
    // active and failed scans, so periodic checks never flash CHECKING/UNKNOWN.
    wifiAvailabilitySnapshot.capture(wifiNetworkScanner);
  }

  // Refresh every 30 seconds while Saved Profiles is visible. A real
  // connected/disconnected edge bypasses that cadence and starts a scan now,
  // so an access point disappearing or returning is reflected promptly.
  // Failed scans retry after 5 seconds without discarding the last good set.
  if (wifiAvailabilityRefreshPolicy.shouldStart(
          millis(),
          wifiSettingsScreen == WiFiSettingsScreen::Profiles,
          wifiNetworkScanner.state() == WiFiNetworkScanner::State::Scanning,
          wifiNetworkScanner.state() == WiFiNetworkScanner::State::Failed,
          wifiAvailabilityRefreshPending)) {
    startWiFiSettingsScan();
  }

  bool redrawProfiles = false;
  bool redrawScanPage = false;
  if (wifiSettingsScreen == WiFiSettingsScreen::Profiles) {
    // No redraw when a background scan merely starts or remains in progress.
    // Redraw on connectivity edges (connection-status text) and when a
    // completed scan replaces the availability snapshot.
    redrawProfiles = connectionAvailabilityChanged || scanCompleted;
  } else if (wifiSettingsScreen == WiFiSettingsScreen::Scan) {
    // The explicit Available Networks page retains its visible scan status.
    redrawScanPage =
        wifiNetworkScanner.state() != previousScanState ||
        wifiNetworkScanner.count() != previousScanCount;
  }

  if (redrawProfiles || redrawScanPage) {
    if (wifiNetworkScanner.state() != WiFiNetworkScanner::State::Scanning &&
        wifiUiMessage == "Please wait for the availability scan") {
      wifiUiMessage = "";
    }
    drawWiFiSettingsScreen();
  }

  if (wifiKeyFeedbackActive && !wifiKeyFeedbackHeld &&
      static_cast<int32_t>(millis() - wifiKeyFeedbackUntilMs) >= 0) {
    wifiKeyFeedbackActive = false;
    wifiHighlightedKeyRow = -1;
    wifiHighlightedKeyColumn = -1;
    if (wifiSettingsScreen == WiFiSettingsScreen::Password) {
      drawWiFiSettingsScreen();
    }
  }

  if (wifiConnectPhase == WiFiConnectPhase::None) {
    return;
  }

  if (connectivityManager.isConnected()) {
    finishWiFiConnection(wifiConnectPhase == WiFiConnectPhase::Restore);
    return;
  }

  const ConnectivityManager::State state = connectivityManager.state();
  if (state == ConnectivityManager::State::Failed ||
      state == ConnectivityManager::State::TimedOut) {
    failWiFiConnection(wifiConnectPhase == WiFiConnectPhase::Restore);
  }
}

void handleWiFiPasswordKey(char key) {
  const size_t length = strlen(wifiPasswordInput);
  if (length >= PersistentWiFiProfileStore::MaxPasswordLength) return;
  wifiPasswordInput[length] = key;
  wifiPasswordInput[length + 1] = '\0';
  wifiUiMessage = "";
  drawWiFiSettingsScreen();
}

bool findWiFiPasswordKeyAt(int x, int y, int& row, int& column) {
  if (y >= WiFiSettingsRenderer::KeyboardFunctionTop &&
      y < WiFiSettingsRenderer::KeyboardFunctionTop + 22 &&
      x >= 8 && x < 312) {
    row = 4;
    if (x < 72) column = 0;
    else if (x < 138) column = 1;
    else if (x < 202) column = 2;
    else column = 3;
    return true;
  }

  if (y < WiFiSettingsRenderer::KeyboardY ||
      y >= WiFiSettingsRenderer::KeyboardY +
               4 * (WiFiSettingsRenderer::KeyboardKeyHeight +
                    WiFiSettingsRenderer::KeyboardGapY)) {
    return false;
  }

  const int relativeY = y - WiFiSettingsRenderer::KeyboardY;
  const int rowStep = WiFiSettingsRenderer::KeyboardKeyHeight +
                      WiFiSettingsRenderer::KeyboardGapY;
  const int withinRowY = relativeY % rowStep;
  if (withinRowY >= WiFiSettingsRenderer::KeyboardKeyHeight) return false;

  const int relativeX = x - WiFiSettingsRenderer::KeyboardX;
  if (relativeX < 0) return false;
  const int columnStep = WiFiSettingsRenderer::KeyboardKeyWidth +
                         WiFiSettingsRenderer::KeyboardGapX;
  if (relativeX % columnStep >= WiFiSettingsRenderer::KeyboardKeyWidth) {
    return false;
  }

  row = relativeY / rowStep;
  column = relativeX / columnStep;
  if (column >= 10) return false;
  if (row == 2 && column == 9) return true;

  static const char* alphaRows[] = {
    "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm.,-"
  };
  static const char* symbolRows[] = {
    "!@#$%^&*()", "-_=+[]{};:", "'\"<>?/\\|", "~`^%&+=*"
  };
  return (wifiKeyboardSymbols
      ? symbolRows[row] : alphaRows[row])[column] != '\0';
}

void handleWiFiSettingsTap(int x, int y) {
  if (wifiSettingsScreen == WiFiSettingsScreen::Profiles) {
    if (y >= WiFiSettingsRenderer::ListRowsTop &&
        y < WiFiSettingsRenderer::ListRowsTop +
                WiFiSettingsRenderer::ListRowsVisible *
                    WiFiSettingsRenderer::ListRowHeight) {
      const int contentY =
          y - WiFiSettingsRenderer::ListRowsTop +
          wifiListScrollPositionPx;
      if (contentY < 0) return;
      const uint8_t index = static_cast<uint8_t>(
          contentY / WiFiSettingsRenderer::ListRowHeight);
      if (index < wifiProfileStore.count()) {
        if (wifiNetworkScanner.state() ==
            WiFiNetworkScanner::State::Scanning) {
          wifiUiMessage = "Please wait for the availability scan";
          drawWiFiSettingsScreen();
        } else {
          selectSavedWiFiProfile(index);
        }
      }
      return;
    }

    if (y >= WiFiSettingsRenderer::FooterTop &&
        y < WiFiSettingsRenderer::FooterTop +
                WiFiSettingsRenderer::FooterHeight) {
      if (x < 160) startWiFiNetworkScan();
      else closeWiFiSettings();
    }
    return;
  }

  if (wifiSettingsScreen == WiFiSettingsScreen::Scan) {
    if (y >= WiFiSettingsRenderer::ListRowsTop &&
        y < WiFiSettingsRenderer::ListRowsTop +
                WiFiSettingsRenderer::ListRowsVisible *
                    WiFiSettingsRenderer::ListRowHeight) {
      const int contentY =
          y - WiFiSettingsRenderer::ListRowsTop +
          wifiListScrollPositionPx;
      if (contentY >= 0) {
        const int index =
            contentY / WiFiSettingsRenderer::ListRowHeight;
        if (index < wifiNetworkScanner.count()) {
          selectScannedWiFiNetwork(static_cast<uint8_t>(index));
        }
      }
      return;
    }

    if (y >= WiFiSettingsRenderer::FooterTop &&
        y < WiFiSettingsRenderer::FooterTop +
                WiFiSettingsRenderer::FooterHeight) {
      if (x >= 8 && x < 153) {
        wifiListScrollPositionPx = 0;
        wifiListTouchCandidate = false;
        wifiListTouchDragActive = false;
        wifiSettingsScreen = WiFiSettingsScreen::Profiles;
        wifiUiMessage = "";
        drawWiFiSettingsScreen();
      } else if (x >= 167 && x < 312) {
        startWiFiNetworkScan();
      }
    }
    return;
  }

  if (wifiSettingsScreen == WiFiSettingsScreen::ProfileDetail) {
    if (y >= WiFiSettingsRenderer::DetailActionTop &&
        y < WiFiSettingsRenderer::DetailActionTop +
                WiFiSettingsRenderer::DetailActionHeight) {
      if (x < 160) {
        if (wifiForgetConfirmation) {
          wifiForgetConfirmation = false;
          wifiUiMessage = "";
        } else {
          wifiUiMessage = "";
          beginWiFiProfileConnection(wifiSelectedProfile, false);
        }
      } else if (wifiForgetConfirmation) {
        forgetSelectedWiFiProfile();
      } else {
        wifiForgetConfirmation = true;
        wifiUiMessage = "Confirm forgetting this network";
      }
      drawWiFiSettingsScreen();
      return;
    }

    if (y >= WiFiSettingsRenderer::DetailBackTop) {
      wifiSettingsScreen = WiFiSettingsScreen::Profiles;
      wifiForgetConfirmation = false;
      wifiUiMessage = "";
      drawWiFiSettingsScreen();
    }
    return;
  }

  if (wifiSettingsScreen == WiFiSettingsScreen::Password) {
    if (y >= WiFiSettingsRenderer::PasswordFieldTop &&
        y < WiFiSettingsRenderer::PasswordFieldTop + 21 &&
        x >= 220 && x < 312) {
      wifiPasswordVisible = !wifiPasswordVisible;
      drawWiFiSettingsScreen();
      return;
    }

    if (y >= WiFiSettingsRenderer::KeyboardY &&
        y < WiFiSettingsRenderer::KeyboardY +
                4 * (WiFiSettingsRenderer::KeyboardKeyHeight +
                     WiFiSettingsRenderer::KeyboardGapY)) {
      const uint8_t row = static_cast<uint8_t>(
          (y - WiFiSettingsRenderer::KeyboardY) /
          (WiFiSettingsRenderer::KeyboardKeyHeight +
           WiFiSettingsRenderer::KeyboardGapY));
      const int withinRowY =
          (y - WiFiSettingsRenderer::KeyboardY) %
          (WiFiSettingsRenderer::KeyboardKeyHeight +
           WiFiSettingsRenderer::KeyboardGapY);
      const int relativeX = x - WiFiSettingsRenderer::KeyboardX;
      if (withinRowY < WiFiSettingsRenderer::KeyboardKeyHeight &&
          relativeX >= 0) {
        const uint8_t column = static_cast<uint8_t>(
            relativeX /
            (WiFiSettingsRenderer::KeyboardKeyWidth +
             WiFiSettingsRenderer::KeyboardGapX));
        const int withinKeyX =
            relativeX %
            (WiFiSettingsRenderer::KeyboardKeyWidth +
             WiFiSettingsRenderer::KeyboardGapX);
        if (column < 10 &&
            withinKeyX < WiFiSettingsRenderer::KeyboardKeyWidth) {
          if (row == 2 && column == 9) {
            const size_t length = strlen(wifiPasswordInput);
            if (length > 0) wifiPasswordInput[length - 1] = '\0';
            wifiUiMessage = "";
            drawWiFiSettingsScreen();
            return;
          }

          static const char* alphaRows[] = {
            "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm.,-"
          };
          static const char* symbolRows[] = {
            "!@#$%^&*()", "-_=+[]{};:", "'\"<>?/\\|", "~`^%&+=*"
          };
          const char key = (wifiKeyboardSymbols
              ? symbolRows[row] : alphaRows[row])[column];
          if (key != '\0') {
            char selected = key;
            if (!wifiKeyboardSymbols && wifiKeyboardShifted &&
                row > 0 && key >= 'a' && key <= 'z') {
              selected = static_cast<char>(key - ('a' - 'A'));
            }
            handleWiFiPasswordKey(selected);
          }
        }
      }
      return;
    }

    if (y >= WiFiSettingsRenderer::KeyboardFunctionTop &&
        y < WiFiSettingsRenderer::KeyboardFunctionTop + 22) {
      if (x < 72) {
        wifiKeyboardShifted = !wifiKeyboardShifted;
      } else if (x < 138) {
        handleWiFiPasswordKey(' ');
        return;
      } else if (x < 202) {
        const size_t length = strlen(wifiPasswordInput);
        if (length > 0) wifiPasswordInput[length - 1] = '\0';
      } else {
        wifiKeyboardSymbols = !wifiKeyboardSymbols;
      }
      wifiUiMessage = "";
      drawWiFiSettingsScreen();
      return;
    }

    if (y >= WiFiSettingsRenderer::PasswordFooterTop &&
        y < WiFiSettingsRenderer::PasswordFooterTop + 23) {
      if (x < 160) {
        wifiPasswordVisible = false;
        wifiSettingsScreen = WiFiSettingsScreen::Scan;
        wifiUiMessage = "";
        drawWiFiSettingsScreen();
      } else {
        submitWiFiPassword();
      }
    }
  }
}

bool processWiFiSettingsTouch(
    const TouchSample& sample,
    const GestureObservation& observation) {
  int x = 0;
  int y = 0;
  if (observation.touchPresent) {
    touchCoordinatesToScreen(sample, x, y);
  }

  if (wifiSettingsScreen != WiFiSettingsScreen::Closed) {
    if (observation.touchStarted) {
      wifiUiTouchActive = true;
      wifiUiTouchMoved = false;
      wifiUiTouchStartX = x;
      wifiUiTouchStartY = y;
      const bool onScrollableWiFiList =
          wifiSettingsScreen == WiFiSettingsScreen::Profiles ||
          wifiSettingsScreen == WiFiSettingsScreen::Scan;
      wifiListTouchCandidate =
          onScrollableWiFiList &&
          wifiSettingsListItemCount() >
              WiFiSettingsRenderer::ListRowsVisible &&
          x >= 8 && x < displayManager.width() - 8 &&
          y >= WiFiSettingsRenderer::ListRowsTop &&
          y < WiFiSettingsRenderer::ListRowsTop +
                  WiFiSettingsRenderer::ListRowsVisible *
                      WiFiSettingsRenderer::ListRowHeight;
      wifiListTouchDragActive = false;
      wifiListDragStartScroll = wifiListScrollPositionPx;
      wifiListDragCurrentScroll = wifiListScrollPositionPx;

      const bool hadKeyFeedback = wifiKeyFeedbackActive;
      wifiKeyFeedbackActive = false;
      wifiKeyFeedbackHeld = false;
      wifiHighlightedKeyRow = -1;
      wifiHighlightedKeyColumn = -1;
      bool hasNewKeyFeedback = false;
      if (wifiSettingsScreen == WiFiSettingsScreen::Password) {
        int row = 0;
        int column = 0;
        if (findWiFiPasswordKeyAt(x, y, row, column)) {
          wifiKeyFeedbackActive = true;
          wifiKeyFeedbackHeld = true;
          wifiHighlightedKeyRow = static_cast<int8_t>(row);
          wifiHighlightedKeyColumn = static_cast<int8_t>(column);
          hasNewKeyFeedback = true;
        }
      }
      if (hasNewKeyFeedback ||
          (hadKeyFeedback &&
           wifiSettingsScreen == WiFiSettingsScreen::Password)) {
        drawWiFiSettingsScreen();
      }
    }

    if (wifiUiTouchActive && observation.touchPresent &&
        wifiListTouchCandidate) {
      const int deltaX = x - wifiUiTouchStartX;
      const int deltaY = y - wifiUiTouchStartY;
      const int absX = abs(deltaX);
      const int absY = abs(deltaY);
      const int intentThresholdPx = 8;

      if (absY >= intentThresholdPx && absY >= absX) {
        wifiListTouchCandidate = false;
        wifiListTouchDragActive = true;
        wifiUiTouchMoved = true;
      } else if (absX >= intentThresholdPx && absX > absY) {
        // Horizontal movement is not a list selection; keep it from becoming
        // an accidental tap while leaving the modal's vertical list policy clear.
        wifiListTouchCandidate = false;
        wifiUiTouchMoved = true;
      }
    }

    if (wifiUiTouchActive && observation.touchPresent &&
        wifiListTouchDragActive) {
      const int nextScroll = ScrollController::elasticPosition(
          ScrollController::applyDragDelta(
              wifiListDragStartScroll, wifiUiTouchStartY, y),
          maxWiFiListScrollPixels(),
          SCROLL_OVERSCROLL_MAX_PX,
          SCROLL_OVERSCROLL_RESISTANCE_DIVISOR);
      if (nextScroll != wifiListDragCurrentScroll) {
        wifiListDragCurrentScroll = nextScroll;
        wifiListScrollPositionPx = nextScroll;
        // Redraw fractional row movement as well as whole-row transitions so
        // the contents track the finger instead of stepping between rows.
        drawWiFiSettingsScreen();
      }
    }

    if (wifiUiTouchActive && observation.touchPresent &&
        (abs(x - wifiUiTouchStartX) > 14 ||
         abs(y - wifiUiTouchStartY) > 14)) {
      wifiUiTouchMoved = true;
    }

    if (wifiUiTouchActive && observation.touchReleased) {
      if (wifiKeyFeedbackHeld) {
        wifiKeyFeedbackHeld = false;
        wifiKeyFeedbackUntilMs = millis() + 180UL;
      }

      if (wifiListTouchDragActive) {
        const int targetScroll = ScrollController::snapToStep(
            wifiListDragCurrentScroll,
            WiFiSettingsRenderer::ListRowHeight,
            maxWiFiListScrollPixels());
        animateWiFiListSnap(
            wifiListDragCurrentScroll, targetScroll);
      }

      wifiListTouchCandidate = false;
      wifiListTouchDragActive = false;

      if (!wifiUiTouchMoved) {
        const bool headerWiFiTapped =
            wifiUiTouchStartX >= HeaderRenderer::WiFiHitAreaLeft &&
            wifiUiTouchStartX < HeaderRenderer::WiFiHitAreaRight &&
            wifiUiTouchStartY >= HeaderRenderer::WiFiHitAreaTop &&
            wifiUiTouchStartY < HeaderRenderer::WiFiHitAreaBottom;
        if (headerWiFiTapped) {
          closeWiFiSettings();
        } else {
          handleWiFiSettingsTap(wifiUiTouchStartX, wifiUiTouchStartY);
        }
      }
      wifiUiTouchActive = false;
      wifiUiTouchMoved = false;
    }
    return true;
  }

  if (observation.touchStarted &&
      x >= HeaderRenderer::WiFiHitAreaLeft &&
      x < HeaderRenderer::WiFiHitAreaRight &&
      y >= HeaderRenderer::WiFiHitAreaTop &&
      y < HeaderRenderer::WiFiHitAreaBottom) {
    wifiHeaderTouchActive = true;
    wifiHeaderTouchValid = true;
    wifiHeaderTouchStartX = x;
    wifiHeaderTouchStartY = y;
  }

  if (wifiHeaderTouchActive && observation.touchPresent &&
      (abs(x - wifiHeaderTouchStartX) > 14 ||
       abs(y - wifiHeaderTouchStartY) > 14)) {
    wifiHeaderTouchValid = false;
  }

  if (wifiHeaderTouchActive && observation.touchReleased) {
    if (wifiHeaderTouchValid) openWiFiSettings();
    wifiHeaderTouchActive = false;
    wifiHeaderTouchValid = false;
    return true;
  }

  return wifiHeaderTouchActive;
}

// Advance scan and connection work from loop(), never from a drawing or touch
// callback. Weather's staged fetch/render workflow is paused while this modal
// settings surface is visible; the device loop and clock continue to run.
bool weatherAppPauseWorkflow() {
  return wifiSettingsScreen != WiFiSettingsScreen::Closed;
}

// =====================================================
// NAVIGATION
// =====================================================

bool processApplicationLauncherTouch(
    const TouchSample& sample,
    const GestureObservation& observation) {
  if (!applicationLauncherController.isOpen()) {
    return false;
  }

  int x = 0;
  int y = 0;
  if (observation.touchPresent) {
    touchCoordinatesToScreen(sample, x, y);
  }

  if (observation.touchStarted) {
    applicationLauncherTouchActive = true;
    applicationLauncherTouchMoved = false;
    applicationLauncherTouchStartX = x;
    applicationLauncherTouchStartY = y;
  }

  if (applicationLauncherTouchActive &&
      observation.touchPresent &&
      (abs(x - applicationLauncherTouchStartX) > 14 ||
       abs(y - applicationLauncherTouchStartY) > 14)) {
    applicationLauncherTouchMoved = true;
  }

  if (applicationLauncherTouchActive && observation.touchReleased) {
    bool redrawLauncher = false;
    if (!applicationLauncherTouchMoved) {
      uint8_t applicationIndex = 0;
      if (applicationLauncherRenderer.applicationAt(
              applicationLauncherTouchStartX,
              applicationLauncherTouchStartY,
              applicationIndex,
              applicationManager)) {
        if (!applicationLauncherController.select(applicationIndex)) {
          applicationLauncherMessage = "APP FAILED TO START";
          redrawLauncher = true;
        } else {
          applicationLauncherMessage = "";
          consumePendingWeatherRefreshOnWeatherResume();
        }
      }
    }

    applicationLauncherTouchActive = false;
    applicationLauncherTouchMoved = false;
    // Ignore touches outside app tiles. There is no BACK or prompt region.
    // Re-enter the previous app by selecting its icon again.
    if (applicationLauncherController.isOpen() && redrawLauncher) {
      drawApplicationLauncherScreen();
    }
  }

  return true;
}


void applyDisplayBacklight() {
  const uint8_t brightnessPercent = displayPowerPolicy.isAwake()
      ? displayPowerPolicy.brightnessPercent()
      : 0;
  if (!displayManager.setBacklightBrightnessPercent(brightnessPercent)) {
    Serial.println("[DISPLAY] Could not apply requested backlight level.");
  }
}

// Apply one complete device-wide settings snapshot. The photoresistor and PWM
// path are detected from their existing owners; Settings does not initialise
// hardware or keep a duplicate runtime state.
bool applyDeviceSettings(const DeviceSettings& settings) {
  Typography::setScale(
      static_cast<Typography::Scale>(settings.textScale));
  if (!adaptiveBrightnessPolicy.setManualBrightnessPercent(
          settings.manualBrightnessPercent) ||
      !adaptiveBrightnessPolicy.setAutomaticLimits(
          settings.minimumAutomaticBrightnessPercent,
          settings.maximumAutomaticBrightnessPercent) ||
      !displayPowerPolicy.setInactivityTimeoutMs(
          settings.displayInactivityTimeoutMs)) {
    return false;
  }

  const bool automaticAvailable =
      photoresistorReader.isStarted() &&
      displayManager.backlightPwmAvailable();
  const AdaptiveBrightnessPolicy::Mode runtimeMode =
      settings.brightnessMode == DeviceSettings::BrightnessMode::Automatic &&
      automaticAvailable
          ? AdaptiveBrightnessPolicy::Mode::Automatic
          : AdaptiveBrightnessPolicy::Mode::Manual;
  if (!adaptiveBrightnessPolicy.setMode(runtimeMode)) return false;

  const uint8_t brightnessPercent =
      adaptiveBrightnessPolicy.brightnessPercent();
  if (!displayPowerPolicy.setBrightnessPercent(brightnessPercent)) {
    return false;
  }
  if (!displayPowerPolicy.isAwake()) return true;
  if (!displayManager.backlightPwmAvailable() &&
      brightnessPercent > 0 && brightnessPercent < 100) {
    // Retain the user's preference even on boards where only full-on/off
    // backlight control is available. Do not block the Settings app lifecycle.
    return true;
  }
  return displayManager.setBacklightBrightnessPercent(brightnessPercent);
}

// A manual brightness change selects Manual mode and retains that value for
// the next switch back from Automatic mode.
bool setDisplayBrightnessPercent(uint8_t brightnessPercent) {
  if (!adaptiveBrightnessPolicy.setManualBrightnessPercent(brightnessPercent) ||
      !adaptiveBrightnessPolicy.setMode(AdaptiveBrightnessPolicy::Mode::Manual) ||
      !displayPowerPolicy.setBrightnessPercent(brightnessPercent)) {
    return false;
  }
  if (!displayPowerPolicy.isAwake()) return true;
  return displayManager.setBacklightBrightnessPercent(brightnessPercent);
}

// Shared entry point for the future Settings mode selector.
bool setDisplayBrightnessMode(AdaptiveBrightnessPolicy::Mode mode) {
  if (!adaptiveBrightnessPolicy.setMode(mode)) return false;
  const uint8_t brightnessPercent =
      adaptiveBrightnessPolicy.brightnessPercent();
  if (!displayPowerPolicy.setBrightnessPercent(brightnessPercent)) {
    return false;
  }
  if (!displayPowerPolicy.isAwake()) return true;
  return displayManager.setBacklightBrightnessPercent(brightnessPercent);
}

bool setDisplayAutomaticBrightnessLimits(
    uint8_t minimumPercent,
    uint8_t maximumPercent) {
  return adaptiveBrightnessPolicy.setAutomaticLimits(
      minimumPercent, maximumPercent);
}

bool setPhotoresistorCalibration(
    uint16_t darkAdc,
    uint16_t brightAdc) {
  return adaptiveBrightnessPolicy.setCalibration(darkAdc, brightAdc);
}

void updateAdaptiveBrightness(uint32_t nowMs) {
  uint16_t rawAdc = 0;
  const bool hasNewSample = photoresistorReader.readIfDue(nowMs, micros(), rawAdc);
  const bool brightnessChanged =
      adaptiveBrightnessPolicy.update(nowMs, hasNewSample, rawAdc);

  if (brightnessChanged) {
    const uint8_t brightnessPercent =
        adaptiveBrightnessPolicy.brightnessPercent();
    displayPowerPolicy.setBrightnessPercent(brightnessPercent);
    // If blacked out, update the retained level only. Wake restores this value.
    if (displayPowerPolicy.isAwake()) applyDisplayBacklight();
    if (settingsApp.isActive() &&
        settingsApp.page() == SettingsLayout::Page::Display) {
      settingsRenderer.drawBrightnessStatus(brightnessPercent);
    }
  }

  if (hasNewSample &&
      (lastPhotoresistorDiagnosticMs == 0 ||
       static_cast<uint32_t>(nowMs - lastPhotoresistorDiagnosticMs) >= 2000UL)) {
    lastPhotoresistorDiagnosticMs = nowMs;
    Serial.printf(
      "[LIGHT] raw=%u filtered=%u target=%u output=%u mode=%s\n",
      static_cast<unsigned>(adaptiveBrightnessPolicy.lastRawAdc()),
      static_cast<unsigned>(adaptiveBrightnessPolicy.filteredAdc()),
      static_cast<unsigned>(adaptiveBrightnessPolicy.targetBrightnessPercent()),
      static_cast<unsigned>(adaptiveBrightnessPolicy.brightnessPercent()),
      adaptiveBrightnessPolicy.mode() == AdaptiveBrightnessPolicy::Mode::Automatic
          ? "automatic" : "manual");
  }
}

void pollTouch() {
  if (!touchReader.available()) return;

  TouchSample sample;
  if (!touchReader.readSample(sample)) return;
  const GestureObservation observation = gestureRecognizer.update(sample);

  // The first contact after blackout wakes the panel. Consume that entire
  // contact through release so it cannot activate a control underneath it.
  const bool wasDisplayAwake = displayPowerPolicy.isAwake();
  const bool consumeWakeTouch = displayPowerPolicy.handleTouch(
      observation.touchStarted,
      observation.touchPresent,
      observation.touchReleased,
      millis());
  if (!wasDisplayAwake && displayPowerPolicy.isAwake()) {
    applyDisplayBacklight();
  }
  if (consumeWakeTouch) return;
  // The bottom-edge swipe is a platform gesture, so it takes precedence over
  // app gestures and modal touches. Use the release sample's final coordinates
  // even though the recognizer marks that sample as no longer touching.
  int launcherGestureX = 0;
  int launcherGestureY = 0;
  if (observation.touchStarted || observation.touchPresent ||
      observation.touchReleased) {
    touchCoordinatesToScreen(sample, launcherGestureX, launcherGestureY);
  }

  bool launcherGestureRecognised = false;
  const bool wifiSettingsOverlayOpen =
      wifiSettingsScreen != WiFiSettingsScreen::Closed;
  if (!applicationLauncherController.isOpen() || wifiSettingsOverlayOpen) {
    launcherGestureRecognised = applicationLauncherGesture.update(
        observation.touchStarted,
        observation.touchPresent,
        observation.touchReleased,
        launcherGestureX,
        launcherGestureY,
        millis(),
        displayManager.width(),
        displayManager.height());
  } else {
    applicationLauncherGesture.reset();
  }

  const bool consumeBottomEdgeTouch =
      applicationLauncherGesture.consumeTouchSample();
  if (launcherGestureRecognised) {
    if (wifiSettingsOverlayOpen) {
      closeWiFiSettings();
    }
    if (!applicationLauncherController.isOpen()) {
      openApplicationLauncher();
    }
    return;
  }
  if (consumeBottomEdgeTouch) {
    return;
  }

  // Wi-Fi settings owns its header hit target even when the modal is
  // closed. Dispatch it before the launcher captures all remaining contacts;
  // otherwise a launcher-screen tap on the signal icon is swallowed as a
  // harmless background touch.
  if (processWiFiSettingsTouch(sample, observation)) {
    return;
  }

  // The launcher is platform-level input: it remains usable while the active
  // application is stopped and the manager has no app receiving updates.
  if (processApplicationLauncherTouch(sample, observation)) {
    return;
  }

  // Platform-owned launcher gestures and Wi-Fi overlays have already had
  // first refusal. The remaining sample belongs to the foreground app only.
  ApplicationInputEvent input;
  input.timestampMs = millis();
  input.rawX = sample.rawX;
  input.rawY = sample.rawY;
  input.displayWidth = static_cast<uint16_t>(displayManager.width());
  input.displayHeight = static_cast<uint16_t>(displayManager.height());
  input.touchEvent = sample.event;
  input.rawGesture = observation.rawGesture;
  input.previousRawGesture = observation.previousRawGesture;
  input.gestureCode = static_cast<uint8_t>(observation.gesture);
  input.rawGestureChanged = observation.rawGestureChanged;
  input.touchPresent = observation.touchPresent;
  input.touchStarted = observation.touchStarted;
  input.touchReleased = observation.touchReleased;
  if (observation.touchStarted || observation.touchPresent ||
      observation.touchReleased) {
    int logicalX = 0;
    int logicalY = 0;
    touchCoordinatesToScreen(sample, logicalX, logicalY);
    input.x = static_cast<int16_t>(logicalX);
    input.y = static_cast<int16_t>(logicalY);
    input.hasPosition = true;
  }
  applicationManager.handleInput(input);
}


// =====================================================
// WI-FI
// =====================================================

// Load the preferred saved profile before the platform launcher starts its
// background connection attempt. On a genuinely empty NVS store, migrate the legacy
// secrets.h values once. Corrupt/unknown data is left untouched and falls back
// to the compile-time values rather than silently overwriting saved records.
void initialiseWiFiProfiles() {
#if !USE_DEMO_WEATHER_DATA
  const PersistentWiFiProfileStore::Status loadStatus =
    wifiProfileStore.begin();

  if (loadStatus == PersistentWiFiProfileStore::Status::NotFound) {
    const PersistentWiFiProfileStore::Status migrationStatus =
      wifiProfileStore.save(WIFI_SSID, WIFI_PASSWORD, true);
    if (migrationStatus != PersistentWiFiProfileStore::Status::Success) {
      Serial.println(
        "[WIFI] Could not migrate compile-time profile; using secrets.h fallback.");
      return;
    }
    Serial.println("[WIFI] Imported the compile-time profile into device storage.");
  } else if (loadStatus != PersistentWiFiProfileStore::Status::Success) {
    Serial.println(
      "[WIFI] Saved profiles unavailable; using secrets.h fallback.");
    return;
  }

  PersistentWiFiProfileStore::Profile preferred = {};
  if (wifiProfileStore.getPreferred(preferred)) {
    activeWiFiProfile = preferred;
    wifiSsid = activeWiFiProfile.ssid;
    wifiPassword = activeWiFiProfile.password;
    Serial.println("[WIFI] Loaded the saved preferred network profile.");
  } else {
    // An intentionally empty but valid store must not resurrect the legacy
    // profile after its final saved network has been forgotten.
    wifiSsid = nullptr;
    wifiPassword = nullptr;
    Serial.println("[WIFI] No saved preferred network profile is configured.");
  }
#endif
}

// Start Wi-Fi association without waiting. ConnectivityManager is polled by
// loop(), and WeatherApp observes its state through the callbacks below.
bool startWiFiConnection(uint32_t nowMs) {
#if USE_DEMO_WEATHER_DATA
  (void)nowMs;
  return true;
#else
  if (connectivityManager.isConnected()) {
    return true;
  }

  if (!wifiBackend.configure(wifiSsid, wifiPassword)) {
    DEBUG_PRINTLN("Wi-Fi profile is not configured");
    return false;
  }

  const bool started = connectivityManager.connect(nowMs);
  if (!started && !connectivityManager.isConnecting() &&
      !connectivityManager.isConnected()) {
    DEBUG_PRINTLN("Wi-Fi connection could not be started");
  }
  return started || connectivityManager.isConnecting() ||
         connectivityManager.isConnected();
#endif
}

bool weatherAppConnectionPending() {
#if USE_DEMO_WEATHER_DATA
  return false;
#else
  return connectivityManager.isConnecting();
#endif
}

bool weatherAppHasConnection() {
#if USE_DEMO_WEATHER_DATA
  return true;
#else
  return connectivityManager.isConnected();
#endif
}

// =====================================================
// WEATHER DATA SERVICE ADAPTERS
// =====================================================

// ConnectivityManager and WiFiBackend own association lifecycle; these
// adapters only check connection state and retain Weather status-message
// selection in the sketch. StatusScreenRenderer owns presentation composition;
// WeatherDataService receives only the selected location and API key.
bool fetchWeather() {
#if USE_DEMO_WEATHER_DATA
  return loadDemoWeatherData();
#endif
  if (!weatherAppHasConnection()) {
    if (weatherApp.currentWeather().available) drawWeather();
    else drawError("Wi-Fi unavailable");
    return false;
  }

  drawLoading("Fetching weather...");
  const LocationSnapshotStore::Snapshot location =
    locationSnapshotStore.snapshot();
  const bool hasMeasuredLocation =
    location.valid &&
    location.source != LocationSnapshotStore::Source::ConfiguredFallback;
  const float queryLatitude =
    hasMeasuredLocation ? location.latitude : locationLat;
  const float queryLongitude =
    hasMeasuredLocation ? location.longitude : locationLon;
  const WeatherDataService::FetchResult result =
    weatherApp.dataService().fetchCurrentWeather(
      queryLatitude, queryLongitude, apiKey, hasMeasuredLocation);

  if (!result.success) {
    DEBUG_PRINTF(
      "Weather request failed (HTTP %d): %s\n",
      result.httpStatus, result.detail.c_str());

    if (weatherApp.currentWeather().available) {
      drawWeather();
    } else if (result.errorCode ==
               WeatherDataService::ErrorCode::RequestInitializationFailed) {
      drawError("HTTP init failed");
    } else if (result.errorCode ==
               WeatherDataService::ErrorCode::Unauthorized) {
      drawError("Check API key");
    } else if (result.errorCode ==
               WeatherDataService::ErrorCode::NotFound) {
      drawError("City not found");
    } else if (result.errorCode ==
               WeatherDataService::ErrorCode::JsonParseFailed) {
      drawError("JSON parse failed");
    } else {
      drawError("Request failed");
    }
    return false;
  }

  // OpenWeather's reporting-station coordinates are only a fallback when the
  // platform LocationService did not obtain a provider fix.
  if (!hasMeasuredLocation && result.hasLocationCoordinates) {
    locationLat = result.suggestedLatitude;
    locationLon = result.suggestedLongitude;
  }

  DEBUG_PRINTF(
    "%s: %.1f C, %s, humidity %d%%, pressure %d hPa\n",
    weatherApp.currentWeather().city.c_str(), weatherApp.currentWeather().temperature, weatherApp.currentWeather().description.c_str(),
    weatherApp.currentWeather().humidity, weatherApp.currentWeather().pressure);
  return true;
}

// Deterministic UI fixture for feature development. The service owns the data;
// the sketch applies the fixture's location and clamps view-specific offsets.
bool loadDemoWeatherData() {
  const bool loaded = weatherApp.dataService().loadDemoData(time(nullptr));
  if (!loaded) return false;

  locationLat = 53.4808f;
  locationLon = -2.2426f;
  weatherApp.viewState().scroll.forecastOffset = (std::min)(
    weatherApp.viewState().scroll.forecastOffset,
    WeatherScrollState::maximumOffset(weatherApp.forecastData().count, ITEMS_PER_PAGE));
  weatherApp.viewState().scroll.forecastGraphOffset = (std::min)(
    (std::max)(weatherApp.viewState().scroll.forecastGraphOffset, 0),
    WeatherScrollState::maximumOffset(weatherApp.forecastData().count, FORECAST_GRAPH_POINTS));
  weatherApp.viewState().scroll.forecastGraphScrollPixels =
    weatherApp.viewState().scroll.forecastGraphOffset * FORECAST_GRAPH_POINT_SPACING;
  return true;
}

bool fetchForecast() {
#if USE_DEMO_WEATHER_DATA
  return loadDemoWeatherData();
#endif
  if (!weatherAppHasConnection()) {
    weatherApp.dataService().setForecastUnavailable("Wi-Fi unavailable");
    return false;
  }

  const LocationSnapshotStore::Snapshot location =
    locationSnapshotStore.snapshot();
  const bool hasMeasuredLocation =
    location.valid &&
    location.source != LocationSnapshotStore::Source::ConfiguredFallback;
  const float queryLatitude =
    hasMeasuredLocation ? location.latitude : locationLat;
  const float queryLongitude =
    hasMeasuredLocation ? location.longitude : locationLon;
  const WeatherDataService::FetchResult result =
    weatherApp.dataService().fetchHourlyForecast(
      queryLatitude, queryLongitude, apiKey);

  // View offsets and graph pixels are Weather presentation state, not data
  // service state. Clamp them only after a response has produced usable data,
  // matching the original early-failure behaviour.
  if (result.success || result.pagesFetched > 0) {
    weatherApp.viewState().scroll.forecastGraphOffset = (std::min)(
      (std::max)(weatherApp.viewState().scroll.forecastGraphOffset, 0),
      WeatherScrollState::maximumOffset(weatherApp.forecastData().count, FORECAST_GRAPH_POINTS));
    weatherApp.viewState().scroll.forecastGraphScrollPixels =
      weatherApp.viewState().scroll.forecastGraphOffset * FORECAST_GRAPH_POINT_SPACING;
    weatherApp.viewState().scroll.forecastOffset = (std::min)(
      (std::max)(weatherApp.viewState().scroll.forecastOffset, 0),
      WeatherScrollState::maximumOffset(weatherApp.forecastData().count, ITEMS_PER_PAGE));
  }

  if (!result.success) {
    DEBUG_PRINTF(
      "Hourly forecast unavailable (%d pages): %s\n",
      result.pagesFetched, result.detail.c_str());
    return false;
  }

  if (result.partial) {
    DEBUG_PRINTF(
      "Hourly forecast retained %d record(s) after a later page failed: %s\n",
      weatherApp.forecastData().count, result.detail.c_str());
  } else {
    DEBUG_PRINTF(
      "Hourly forecast records received: %d across %d page(s)\n",
      weatherApp.forecastData().count, result.pagesFetched);
  }

  return weatherApp.forecastData().available;
}

// =====================================================
// WEATHER APPLICATION ADAPTERS
// =====================================================

// WeatherApp's hooks keep its lifecycle independent from Arduino APIs while
// these adapters connect it to connectivity, location, data and rendering.
// Shared touch sampling and TimeService remain platform-loop responsibilities.
void weatherAppProcessInput() {
  // Weather input is delivered by ApplicationManager::handleInput().
}

// WeatherInputController owns all hit-testing and drag policy. These
// composition-root callbacks deliberately do only display work or invoke the
// existing Weather page-transition animations.
uint32_t weatherInputControllerMillisNow(void*) {
  return static_cast<uint32_t>(millis());
}

bool weatherInputForecastAvailable(void*) {
  return weatherApp.forecastData().available;
}

int weatherInputForecastItemCount(void*) {
  return static_cast<int>(weatherApp.forecastData().count);
}

void weatherInputTransitionTab(void*, int targetTab, int direction) {
  animateTabTransition(targetTab, direction);
}

void weatherInputAnimateMetricScroll(void*, int direction) {
  animateWeatherMetricsScroll(direction);
}

void weatherInputAnimateForecastScroll(void*, int direction) {
  animateForecastScroll(direction);
}

void weatherInputDrawMetricsAtScrollPosition(void*, int pixels) {
  drawWeatherMetricsAtScrollPosition(pixels);
}

void weatherInputAnimateMetricsSnap(void*, int startPixels, int targetOffset) {
  animateWeatherMetricsSnap(startPixels, targetOffset);
}

void weatherInputDrawForecastAtScrollPosition(void*, int pixels) {
  drawForecastAtScrollPosition(pixels);
}

void weatherInputAnimateForecastSnap(void*, int startPixels, int targetOffset) {
  animateForecastSnap(startPixels, targetOffset);
}

void weatherInputDrawForecastGraphAtScrollPosition(void*, int pixels) {
  drawForecastGraphAtScrollPosition(pixels);
}

void weatherInputAnimateForecastGraphSnap(
    void*, int startPixels, int targetPixels) {
  animateForecastGraphSnap(startPixels, targetPixels);
}

void weatherInputDrawForecast(void*) {
  drawForecast();
}

uint32_t weatherAppMillisNow() {
  return (uint32_t)millis();
}

bool weatherAppConnectionPendingForApp() {
  return weatherAppConnectionPending();
}

bool weatherAppIsConnected() {
  return weatherAppHasConnection();
}

const char* platformGoogleGeolocationApiKey() {
#if defined(GOOGLE_GEOLOCATION_API_KEY)
  return GOOGLE_GEOLOCATION_API_KEY;
#else
  return nullptr;
#endif
}

// Apply platform-published values to the existing Weather-facing compatibility
// variables. This is performed only on the main loop when the snapshot revision
// changes; the worker never touches Weather state or Arduino String objects.
void applyPlatformLocationSnapshot(bool logUpdate = true) {
  const LocationSnapshotStore::Snapshot snapshot =
    locationSnapshotStore.snapshot();
  if (snapshot.revision == appliedLocationSnapshotRevision) {
    return;
  }
  appliedLocationSnapshotRevision = snapshot.revision;

  if (snapshot.valid) {
    locationLat = snapshot.latitude;
    locationLon = snapshot.longitude;
  }
  locationDisplayName = snapshot.hasDisplayName
    ? String(snapshot.displayName)
    : String("");

  // Keep serial output useful during continuous GNSS operation: report only
  // source transitions, not every one-second coordinate update.
  const bool sourceChanged =
    !hasLoggedLocationSource ||
    snapshot.source != lastLoggedLocationSource;
  if (logUpdate && sourceChanged) {
    hasLoggedLocationSource = true;
    lastLoggedLocationSource = snapshot.source;
    Serial.printf(
      "[LOCATION] Source transition: %s (revision %lu, valid=%d, %.5f, %.5f)\n",
      LocationService::sourceName(snapshot.source),
      (unsigned long)snapshot.revision,
      snapshot.valid,
      (double)snapshot.latitude,
      (double)snapshot.longitude);
    if (snapshot.hasAccuracyRadius) {
      Serial.printf(
        "[LOCATION] Accuracy radius: about %.0f m\n",
        (double)snapshot.accuracyRadiusMeters);
    }
  }
}


// Platform-loop GNSS coordinator. UART reads are bounded and non-blocking;
// only this loop publishes fixes and receiver metadata into the shared store.
void updatePlatformGnss(uint32_t nowMs) {
#if !USE_DEMO_WEATHER_DATA
  gnssProvider.update(nowMs);

  // GGA and GSA do not share a UTC epoch. Publish their latest receiver-status
  // records with separate monotonic observation times.
  Esp32GnssProvider::ReceiverStatus receiverStatus = {};
  if (gnssProvider.takeReceiverStatus(receiverStatus)) {
    LocationSnapshotStore::GnssMetadata metadata = {};
    if (receiverStatus.hasGga) {
      metadata.hasGgaStatus = true;
      metadata.fixQuality = receiverStatus.gga.fixQuality;
      metadata.satellitesUsed = receiverStatus.gga.satellitesUsed;
      metadata.hasGgaHdop = receiverStatus.gga.hasHdop;
      metadata.ggaHdop = static_cast<float>(receiverStatus.gga.hdop);
      metadata.ggaObservedAtMs = receiverStatus.ggaObservedAtMs;
    }
    if (receiverStatus.hasGsa) {
      metadata.hasGsaStatus = true;
      metadata.fixType = receiverStatus.gsa.fixType;
      metadata.gsaSatelliteCount = receiverStatus.gsa.satelliteCount;
      metadata.hasPdop = receiverStatus.gsa.hasPdop;
      metadata.pdop = static_cast<float>(receiverStatus.gsa.pdop);
      metadata.hasGsaHdop = receiverStatus.gsa.hasHdop;
      metadata.gsaHdop = static_cast<float>(receiverStatus.gsa.hdop);
      metadata.hasVdop = receiverStatus.gsa.hasVdop;
      metadata.vdop = static_cast<float>(receiverStatus.gsa.vdop);
      metadata.gsaObservedAtMs = receiverStatus.gsaObservedAtMs;
    }

    const LocationSnapshotStore::Snapshot previous =
      locationSnapshotStore.snapshot();
    if (locationSnapshotStore.publishGnssMetadata(metadata)) {
      const LocationSnapshotStore::Snapshot current =
        locationSnapshotStore.snapshot();
      const bool fixQualityChanged =
        current.gnss.hasGgaStatus &&
        (!previous.gnss.hasGgaStatus ||
         current.gnss.fixQuality != previous.gnss.fixQuality);
      const bool fixTypeChanged =
        current.gnss.hasGsaStatus &&
        (!previous.gnss.hasGsaStatus ||
         current.gnss.fixType != previous.gnss.fixType);

      if (fixQualityChanged || fixTypeChanged) {
        Serial.printf(
          "[GNSS] Receiver status: GGA quality=%u, satellites=%u; GSA fix type=%u, satellites=%u.\n",
          (unsigned)current.gnss.fixQuality,
          (unsigned)current.gnss.satellitesUsed,
          (unsigned)current.gnss.fixType,
          (unsigned)current.gnss.gsaSatelliteCount);
        if (current.gnss.hasPdop &&
            current.gnss.hasGsaHdop &&
            current.gnss.hasVdop) {
          Serial.printf(
            "[GNSS] DOP: PDOP %.2f, HDOP %.2f, VDOP %.2f (not metre accuracy).\n",
            (double)current.gnss.pdop,
            (double)current.gnss.gsaHdop,
            (double)current.gnss.vdop);
        }
      }

      // Metadata is useful even when the receiver currently has no coordinate
      // fix. It increments the shared revision but does not alter coordinates.
      applyPlatformLocationSnapshot(false);
    }
  }

  gnss::Fix fix = {};
  uint32_t observedAtMs = 0;
  if (!gnssProvider.takeFix(fix, observedAtMs)) {
    return;
  }

  const LocationSnapshotStore::Snapshot current =
    locationSnapshotStore.snapshot();
  if (!LocationSourceArbitration::shouldAccept(
        current,
        LocationSnapshotStore::Source::Gnss,
        observedAtMs,
        nowMs)) {
    return;
  }

  if (!locationSnapshotStore.publishFix(
        static_cast<float>(fix.latitude),
        static_cast<float>(fix.longitude),
        LocationSnapshotStore::Source::Gnss,
        0.0f,
        false,
        observedAtMs)) {
    return;
  }

  // A place name belongs to a particular coordinate source/fix. Do not retain
  // a reverse-geocoded city from a previous Wi-Fi/IP snapshot after GNSS wins.
  locationSnapshotStore.publishDisplayName("");
  applyPlatformLocationSnapshot();

  if (!gnssFirstFixLogged) {
    gnssFirstFixLogged = true;
    Serial.printf(
      "[GNSS] First coherent fix: %.6f, %.6f (quality %u; %u satellites).\n",
      fix.latitude,
      fix.longitude,
      (unsigned)fix.fixQuality,
      (unsigned)fix.satellitesUsed);
    Serial.println(
      "[GNSS] No metre-based accuracy radius is supplied by the NEO-7M NMEA fix.");
  }
#else
  (void)nowMs;
#endif
}

// The shared snapshot remains an always-fresh latest-known position. This
// separate stream is filtered by the merged active-session options for Maps
// or another live consumer.
void updatePlatformTracking(uint32_t nowMs) {
  LocationOptions effectiveOptions;
  const bool hasTrackingDemand =
    locationDemandManager.effectiveTrackingOptions(effectiveOptions);
  locationTrackingPublisher.update(
    hasTrackingDemand,
    effectiveOptions,
    locationSnapshotStore.snapshot(),
    nowMs,
    locationDemandManager.trackingGeneration());
}

const LocationTrackingPublisher& platformLocationTrackingPublisher() {
  return locationTrackingPublisher;
}

// Platform-loop coordinator: accept worker messages, publish them to the
// shared snapshot, then start acquisition only when Wi-Fi and the scan resource
// are available. This runs whether the launcher or an app is visible.
void updatePlatformLocation(uint32_t nowMs) {
  if (locationLookupWorker.isReady()) {
    Esp32LocationLookupWorker::Message message = {};
    while (locationLookupWorker.receive(message)) {
      switch (message.type) {
        case Esp32LocationLookupWorker::MessageType::CoordinatesReady: {
          const LocationSnapshotStore::Snapshot currentSnapshot =
            locationSnapshotStore.snapshot();
          if (LocationSourceArbitration::shouldAccept(
                currentSnapshot,
                message.fix.source,
                message.fix.observedAtMs,
                nowMs)) {
            locationSnapshotStore.publishFix(
              message.fix.latitude,
              message.fix.longitude,
              message.fix.source,
              message.fix.accuracyRadiusMeters,
              message.fix.hasAccuracyRadius,
              message.fix.observedAtMs);
            // An IP-provider city is immediately useful. An empty value clears
            // a name belonging to the replaced coordinate fix.
            locationSnapshotStore.publishDisplayName(message.displayName);
          } else {
            Serial.printf(
              "[LOCATION] Rejected %s candidate; %s snapshot remains preferred (priority/freshness).\n",
              LocationService::sourceName(message.fix.source),
              LocationService::sourceName(currentSnapshot.source));
          }
          // Publish the copyable snapshot before releasing the worker to do
          // optional reverse geocoding. Other apps can read the fix this loop.
          applyPlatformLocationSnapshot();
          locationLookupWorker.acknowledgeCoordinates();
          break;
        }

        case Esp32LocationLookupWorker::MessageType::PlaceNameReady: {
          const LocationSnapshotStore::Snapshot currentSnapshot =
            locationSnapshotStore.snapshot();
          // A reverse-geocoded name is valid only for the exact fix accepted
          // from this worker. Reject names for discarded IP candidates and
          // names that arrive after a newer source/fix has taken over.
          const bool nameMatchesSelectedFix =
            message.fix.valid &&
            LocationSourceArbitration::matchesSelectedFix(
              currentSnapshot,
              message.fix.source,
              message.fix.observedAtMs);
          if (nameMatchesSelectedFix) {
            locationSnapshotStore.publishDisplayName(message.displayName);
            applyPlatformLocationSnapshot();
          } else {
            Serial.printf(
              "[LOCATION] Ignored place name for no-longer-selected %s fix.\n",
              LocationService::sourceName(message.fix.source));
          }
          break;
        }

        case Esp32LocationLookupWorker::MessageType::Finished:
          locationSnapshotStore.finishAttempt(message.succeeded);
          locationLookupInProgress = false;
          locationDemandManager.completeOneShotBatch();
          locationAcquisitionPolicy.noteAttempt(nowMs);
          Serial.printf(
            "[LOCATION] Background lookup finished (success=%d).\n",
            message.succeeded);
          Serial.printf(
            "[LOCATION] Worker stack minimum free: %lu bytes of %lu bytes.\n",
            (unsigned long)message.stackHighWaterMarkBytes,
            (unsigned long)Esp32LocationLookupWorker::TaskStackSizeBytes);
          reportHeapSummary("after location lookup");
          break;
      }
    }
  }

  applyPlatformLocationSnapshot();

#if !USE_DEMO_WEATHER_DATA
  LocationAcquisitionPolicy::Inputs policyInput;
  policyInput.nowMs = nowMs;
  policyInput.workerReady = locationLookupWorker.isReady();
  policyInput.connected = connectivityManager.isConnected();
  policyInput.lookupInProgress =
    locationLookupInProgress || mapsTileRequestInProgress;
  policyInput.wifiScanInProgress =
    wifiNetworkScanner.state() == WiFiNetworkScanner::State::Scanning;
  policyInput.applicationActive =
    applicationManager.activeApplication() != nullptr;
  policyInput.lastAttemptFailed = locationSnapshotStore.lastAttemptFailed();
  policyInput.hasMeasuredFix = locationSnapshotStore.hasMeasuredFix();
  const LocationSnapshotStore::Snapshot currentSnapshot =
    locationSnapshotStore.snapshot();
  policyInput.measuredFixStale =
    policyInput.hasMeasuredFix &&
    LocationSourceArbitration::isStale(currentSnapshot, nowMs);

  const LocationAcquisitionPolicy::Decision decision =
    locationAcquisitionPolicy.evaluate(policyInput);
  const bool automaticRequest =
    LocationAcquisitionPolicy::isStartDecision(decision);
  const uint32_t elapsedSinceAttempt = static_cast<uint32_t>(
    nowMs - locationAcquisitionPolicy.lastAttemptAtMs());
  const bool consumerRequestBackoffReady =
    !policyInput.lastAttemptFailed ||
    elapsedSinceAttempt >= LocationAcquisitionPolicy::RetryIntervalMs;
  const bool consumerRequestCanStart =
    locationDemandManager.hasPendingOneShot() &&
    policyInput.workerReady &&
    policyInput.connected &&
    !policyInput.lookupInProgress &&
    !policyInput.wifiScanInProgress &&
    !policyInput.applicationActive &&
    consumerRequestBackoffReady;

  // A consumer request is durable while an app is active or the network is
  // unavailable. Run it from the launcher when the shared Wi-Fi resources are
  // free; an eligible automatic startup/refresh can satisfy it in the same
  // provider operation and coalesce the pending request batch.
  if (!automaticRequest && !consumerRequestCanStart) {
    return;
  }

  LocationOptions requestOptions;
  const bool hasOneShotBatch =
    locationDemandManager.beginOneShotBatch(requestOptions);

  // Record accepted and rejected submissions. The Finished message moves the
  // backoff origin to completion time for provider failures/timeouts.
  locationAcquisitionPolicy.noteAttempt(nowMs);
  if (locationLookupWorker.request(
        locationLat,
        locationLon,
        platformGoogleGeolocationApiKey(),
        apiKey,
        requestOptions)) {
    locationLookupInProgress = true;
    locationSnapshotStore.markResolving();
    applyPlatformLocationSnapshot();
    Serial.println("[LOCATION] Background lookup started.");
  } else {
    // Keep accepted consumer demand pending, but apply the same bounded retry
    // cadence as automatic lookups if the worker rejects a submission.
    if (hasOneShotBatch) {
      locationDemandManager.requeueOneShotBatch();
    }
    locationSnapshotStore.finishAttempt(false);
    applyPlatformLocationSnapshot();
    Serial.println("[LOCATION] Background lookup request was not accepted.");
  }
#endif
}

bool weatherAppLocationAcquisitionComplete() {
  // This only reads platform state; it never starts or waits synchronously for
  // provider I/O. Weather waits until the worker has released its network work,
  // avoiding concurrent TLS requests while still leaving the main loop active.
  return locationSnapshotStore.hasFix() &&
         !locationSnapshotStore.isResolving() &&
         !locationLookupInProgress;
}

void weatherAppDrawLoading(const char* message) {
#if USE_DEMO_WEATHER_DATA
  (void)message;
  drawLoading("Loading demo weather...");
#else
  drawLoading(message != nullptr ? String(message) : String("Loading..."));
#endif
}

bool weatherAppFetchCurrentWeather() {
  return fetchWeather();
}

void weatherAppFetchForecast() {
  (void)fetchForecast();
}

void weatherAppPrepareWeatherAssets() {
  if (weatherApp.currentWeather().available) {
    (void)prepareWeatherIconAsset();
  }
}

bool weatherAppWeatherAvailable() {
  return weatherApp.currentWeather().available;
}

WeatherApp::View weatherAppActiveView() {
  return weatherApp.viewState().currentTab == 1
    ? WeatherApp::View::Forecast
    : WeatherApp::View::Weather;
}

void weatherAppDrawWeather() {
  drawWeather();
}

void weatherAppDrawForecast() {
  drawForecast();
}

void weatherAppDrawError(const char* message) {
  drawError(message != nullptr ? String(message) : String("Unknown error"));
}


bool remoteControlTransmitterReady() {
  return irTransceiverService.isReady();
}

bool remoteControlSendNEC(uint16_t address, uint16_t command) {
  return irTransceiverService.sendNEC(address, command, 0);
}

const char* remoteControlCommandLabel(uint8_t commandIndex) {
  return remoteControlApp.commandLabel(commandIndex);
}

uint32_t remoteControlMillisNow() {
  return static_cast<uint32_t>(millis());
}

void drawRemotePresetEditor(Esp32RemoteControlApp::PresetEditor& editor) {
  remotePresetEditorRenderer.draw(editor, timeService.headerClockText());
  lastHeaderClock = timeService.headerClockText();
}

void updateRemotePresetEditor(Esp32RemoteControlApp::PresetEditor& editor) {
  remotePresetEditorRenderer.updateAfterTap(
      editor, timeService.headerClockText());
}

void remoteControlPresetStatusChanged(
    uint8_t status, const char* activeName) {
  if (status == static_cast<uint8_t>(
          Esp32RemoteControlApp::PresetStatus::Success)) {
    Serial.printf(
        "[IR] Active preset '%s' ready (%u commands).\n",
        activeName != nullptr ? activeName : "Unknown",
        (unsigned)RemoteCommandCatalog::Count);
  } else {
    Serial.printf(
        "[IR] Preset storage unavailable (status %u); transmission disabled.\n",
        (unsigned)status);
  }
}

void drawRemoteControlScreen(
    uint8_t highlightedCommandIndex,
    bool highlightActive,
    bool fullRedraw,
    uint8_t previousCommandIndex,
    bool hadPreviousHighlight) {
  Arduino_GFX* target = displayManager.target();
  if (target == nullptr) {
    return;
  }

  if (fullRedraw) {
    target->fillScreen(BG);
    const String clockText = timeService.headerClockText();
    headerRenderer.draw("Remote", clockText, BG, UI_INK, UI_INK);
    lastHeaderClock = clockText;
    remoteControlRenderer.draw(
        highlightedCommandIndex,
        highlightActive,
        remoteControlCommandLabel);
    remoteControlRenderer.drawPresetFooter(remoteControlApp.activePresetName());
    return;
  }

  remoteControlRenderer.updateSelection(
      previousCommandIndex,
      hadPreviousHighlight,
      highlightedCommandIndex,
      highlightActive,
      remoteControlCommandLabel);
}

void drawMapsScreenContents(const MapsApp::ViewState& view) {
  const String clockText = timeService.headerClockText();
  mapsRenderer.draw(view, clockText);
  lastHeaderClock = clockText;
}

// Keep platform-owned clock and Wi-Fi header changes buffered while Maps is
// foregrounded. This avoids individual SPI operations over the static screen.
bool drawMapsHeaderRegion(
    bool clockChanged, bool wifiChanged, bool batteryChanged) {
  const char* activeId = applicationManager.activeId();
  if (activeId == nullptr || strcmp(activeId, "map") != 0 ||
      wifiSettingsScreen != WiFiSettingsScreen::Closed) {
    return false;
  }

  Arduino_Canvas* canvas = displayManager.tabTransitionCanvas();
  Arduino_GFX* physical = displayManager.physicalDisplay();
  if (canvas == nullptr || canvas->getFramebuffer() == nullptr ||
      physical == nullptr) {
    return false;
  }

  displayManager.beginTabTransitionRender();
  if (clockChanged) {
    const String clockText = timeService.headerClockText();
    headerRenderer.drawClockOnly(clockText, BG, UI_INK, UI_INK);
    lastHeaderClock = clockText;
  }
  if (batteryChanged && !clockChanged) {
    headerRenderer.drawBatteryIndicator(BG, UI_INK, ACCENT);
  }
  if (wifiChanged) {
    headerRenderer.drawWiFiIndicator(BG, UI_INK, UI_INK);
  }
  displayManager.endTabTransitionRender();

  // Arduino_GFX's bulk RAM-bitmap overload takes a mutable framebuffer
  // pointer and expects tightly packed rows. The staging canvas is 320 pixels
  // wide, so copy its complete 320x36 header band rather than a narrow crop
  // whose source rows would retain the wider canvas stride.
  uint16_t* pixels = static_cast<uint16_t*>(canvas->getFramebuffer());
  if (pixels == nullptr) return false;

  physical->draw16bitRGBBitmap(
      0, 0, pixels, displayManager.width(), 36);
  return true;
}

// Use the same full-screen staging canvas as the Wi-Fi settings modal. The
// frame is composed in RAM and flushed once, avoiding a visible blank frame
// while the display is being repainted. If the canvas could not be allocated,
// keep Maps functional with its direct full/region rendering fallback.
void drawMapsFrame(
    const MapsApp::ViewState& view,
    uint8_t dirtyRegions,
    bool fullFrame) {
  Arduino_Canvas* frameCanvas = displayManager.tabTransitionCanvas();
  if (frameCanvas == nullptr || frameCanvas->getFramebuffer() == nullptr) {
    // A single fallback direct render is retained when staging allocation
    // fails. Keep the platform header out of this path during body-only updates.
    if (fullFrame) {
      drawMapsScreenContents(view);
    } else {
      mapsRenderer.drawIncremental(view, dirtyRegions);
    }
    return;
  }

  displayManager.beginTabTransitionRender();
  if (fullFrame) {
    drawMapsScreenContents(view);
  } else {
    // The header is independently maintained by the platform. Compose only
    // the changed Maps body rows; never repaint the header during data refresh.
    mapsRenderer.drawIncremental(view, dirtyRegions);
  }
  displayManager.endTabTransitionRender();

  if (fullFrame) {
    // Initial entry, resume and explicit restoration flush the composed frame
    // as one bitmap rather than a sequence of widget-level SPI operations.
    frameCanvas->flush();
    return;
  }

  // Transfer one bounding rectangle from the staged framebuffer, not
  // the whole screen: a GNSS metadata poll therefore updates only its row.
  int dirtyLeft = 0;
  int dirtyTop = 0;
  int dirtyWidth = 0;
  int dirtyHeight = 0;
  if (!MapsRenderer::dirtyBounds(
          dirtyRegions, dirtyLeft, dirtyTop, dirtyWidth, dirtyHeight)) {
    return;
  }

  Arduino_GFX* physicalDisplay = displayManager.physicalDisplay();
  // Keep the framebuffer mutable to select Arduino_GFX's bulk RAM-bitmap
  // overload rather than its slower per-pixel const-pointer implementation.
  uint16_t* framebuffer = static_cast<uint16_t*>(
      frameCanvas->getFramebuffer());
  if (physicalDisplay == nullptr || framebuffer == nullptr) {
    return;
  }

  uint16_t* dirtyPixels = framebuffer +
      (static_cast<size_t>(dirtyTop) * displayManager.width()) + dirtyLeft;
  physicalDisplay->draw16bitRGBBitmap(
      dirtyLeft, dirtyTop, dirtyPixels, dirtyWidth, dirtyHeight);
}

void drawMapsScreen(const MapsApp::ViewState& view) {
  drawMapsFrame(view, MapsApp::DirtyNone, true);
}

void drawMapsIncremental(
    const MapsApp::ViewState& view,
    uint8_t dirtyRegions) {
  drawMapsFrame(view, dirtyRegions, false);
}

// Prioritise the nearest missing viewport tile. The worker remains strictly
// single-flight; each loop pass submits at most one tile after shared Wi-Fi
// resources are idle. Failed keys are throttled independently to prevent a
// rapid retry loop while still allowing the remaining viewport to fill.
void updateMapsTileWorker() {
  Esp32MapTileWorker::Message message = {};
  while (mapsTileWorker.receive(message)) {
    mapsTileRequestInProgress = false;
    if (message.result == Esp32MapTileWorker::Result::Success &&
        message.pngData != nullptr) {
      MapTileCoordinates::Tile responseTile;
      responseTile.zoom = message.tile.zoom;
      responseTile.x = message.tile.x;
      responseTile.y = message.tile.y;
      responseTile.valid = true;

      if (mapsRasterTileCache.store(
            responseTile, message.pngData, message.length)) {
        Serial.printf(
          "[MAPS] Cached MapTiler tile z%u/%lu/%lu (%u bytes).\n",
          static_cast<unsigned>(message.tile.zoom),
          static_cast<unsigned long>(message.tile.x),
          static_cast<unsigned long>(message.tile.y),
          static_cast<unsigned>(message.length));
        // The map tile arrived after the screen was restored; only the
        // viewport needs repainting, not the status/footer controls.
        mapsApp.refreshMap();
      } else {
        free(message.pngData);
        Serial.println("[MAPS] MapTiler tile response failed validation.");
      }
    } else {
      if (message.pngData != nullptr) free(message.pngData);
      Serial.printf(
        "[MAPS] Tile request failed (status=%d, result=%u, bytes=%lu/%lu).\n",
        message.httpStatus,
        static_cast<unsigned>(message.result),
        static_cast<unsigned long>(message.length),
        static_cast<unsigned long>(message.expectedLength));
    }
  }

  if (MAPTILER_API_KEY[0] == '\0' ||
      !mapsTileWorker.isReady() ||
      mapsTileRequestInProgress ||
      !mapsApp.isActive() ||
      !connectivityManager.isConnected() ||
      locationLookupInProgress ||
      wifiNetworkScanner.state() == WiFiNetworkScanner::State::Scanning ||
      wifiSettingsScreen != WiFiSettingsScreen::Closed) {
    return;
  }

  const MapViewport::State& viewport =
    mapsApp.viewState().mapViewport;
  if (!viewport.valid) return;

  MapViewport::VisibleTile visible[MapViewport::MaximumVisibleTiles];
  const size_t visibleCount = MapViewport::visibleTiles(
      viewport,
      MapsApp::MapViewportWidth,
      MapsApp::MapViewportHeight,
      visible,
      MapViewport::MaximumVisibleTiles);
  if (visibleCount == 0) return;

  struct TileAttempt {
    MapTileCoordinates::Tile tile;
    uint32_t attemptedAtMs;
    bool used;
  };
  static TileAttempt attempts[12] = {};
  const uint32_t nowMs = millis();

  for (size_t i = 0; i < visibleCount; ++i) {
    const MapTileCoordinates::Tile& tile = visible[i].tile;
    if (mapsRasterTileCache.contains(tile)) continue;

    TileAttempt* matchingAttempt = nullptr;
    TileAttempt* replacement = nullptr;
    uint32_t oldestAttemptAge = 0;
    for (size_t attempt = 0; attempt < 12; ++attempt) {
      TileAttempt& candidate = attempts[attempt];
      if (candidate.used &&
          MapTileCoordinates::sameTile(candidate.tile, tile)) {
        matchingAttempt = &candidate;
        break;
      }
      if (!candidate.used) {
        replacement = &candidate;
        break;
      }
      const uint32_t age = nowMs - candidate.attemptedAtMs;
      if (replacement == nullptr || age > oldestAttemptAge) {
        replacement = &candidate;
        oldestAttemptAge = age;
      }
    }
    if (matchingAttempt != nullptr &&
        static_cast<uint32_t>(
          nowMs - matchingAttempt->attemptedAtMs) < 30000UL) {
      continue;
    }

    if (!mapsTileWorker.request(tile, MAPTILER_API_KEY)) return;

    TileAttempt* record =
      matchingAttempt != nullptr ? matchingAttempt : replacement;
    record->tile = tile;
    record->attemptedAtMs = nowMs;
    record->used = true;
    mapsTileRequestInProgress = true;
    Serial.printf(
      "[MAPS] Requested MapTiler tile z%u/%lu/%lu.\n",
      static_cast<unsigned>(tile.zoom),
      static_cast<unsigned long>(tile.x),
      static_cast<unsigned long>(tile.y));
    return;
  }
}

uint32_t mapsAppMillisNow() {
  return static_cast<uint32_t>(millis());
}

void weatherAppRefreshStarted() {
  DEBUG_PRINTLN("Refreshing weather and forecast...");
}

// =====================================================
// SETUP
// =====================================================

void setup() {
  Serial.begin(115200);
  delay(500);
  initialiseWiFiProfiles();
  DEBUG_PRINTLN();
  Serial.println("Waveshare Weather Dashboard");

  if (!displayManager.begin()) {
    Serial.println("Display initialisation failed!");
    while (true) delay(1000);
  }
  Serial.printf(
    "[DISPLAY] Backlight PWM %s.\n",
    displayManager.backlightPwmAvailable() ? "available" : "unavailable; on/off fallback only");

  // Buffer only the scrolling forecast viewport, not the entire 320x240 UI.
  // This keeps memory use modest while letting each animation frame flush
  // as one rectangular bitmap to the ST7789.
  if (!displayManager.createForecastCanvas(
        displayManager.width(),
        FORECAST_VIEWPORT_HEIGHT,
        0,
        FORECAST_VIEWPORT_TOP)) {
    DEBUG_PRINTLN("Forecast canvas unavailable; animated scrolling disabled.");
  } else {
    DEBUG_PRINTF(
      "Forecast canvas ready: %d x %d\n",
      displayManager.width(),
      FORECAST_VIEWPORT_HEIGHT);
  }

  // Buffer just the narrow metrics column (about 42 KB at 118x177 RGB565).
  if (!displayManager.createWeatherMetricsCanvas(
        weatherMetricsPanelWidth(),
        WEATHER_METRIC_PANEL_HEIGHT,
        weatherMetricsPanelX(),
        WEATHER_METRIC_PANEL_TOP)) {
    DEBUG_PRINTLN("Weather-metrics canvas unavailable; scrolling animation disabled.");
  } else {
    DEBUG_PRINTF(
      "Weather-metrics canvas ready: %d x %d\n",
      weatherMetricsPanelWidth(),
      WEATHER_METRIC_PANEL_HEIGHT);
  }

  // Full-screen RGB565 buffer used for atomic Maps and Wi-Fi screen
  // composition. Report its availability in live builds because Maps falls
  // back to direct widget drawing when this allocation is unavailable.
  if (!displayManager.createTabTransitionCanvas(
        displayManager.width(),
        displayManager.height())) {
    Serial.println(
        "[DISPLAY] Tab-transition canvas unavailable; Maps uses direct-render fallback.");
  } else {
    Serial.printf(
      "[DISPLAY] Tab-transition canvas ready: %d x %d.\n",
      displayManager.width(),
      displayManager.height());
  }

  // Determine the actual heap region for every canvas, rather than assuming
  // aligned_alloc() placed them in PSRAM. These checks inspect live pointers.
  reportCanvasAllocation(
    "forecast",
    displayManager.forecastCanvas(),
    (size_t)displayManager.width() * FORECAST_VIEWPORT_HEIGHT * sizeof(uint16_t));
  reportCanvasAllocation(
    "weather metrics",
    displayManager.weatherMetricsCanvas(),
    (size_t)weatherMetricsPanelWidth() *
      WEATHER_METRIC_PANEL_HEIGHT * sizeof(uint16_t));
  reportCanvasAllocation(
    "tab transition",
    displayManager.tabTransitionCanvas(),
    (size_t)displayManager.width() * displayManager.height() * sizeof(uint16_t));
  reportHeapSummary("after display buffers; before location worker");

  DEBUG_PRINTF("Logical display size: %d x %d\n", displayManager.width(), displayManager.height());
  touchReader.begin();
  DEBUG_PRINTLN(
    touchReader.available()
      ? "CST816 detected at 0x15"
      : "Touch controller not detected");

  // The first Remote Control slice only sends the captured command set.
  // Keep receive sampling disabled so the app does not start IRremote's
  // continuously running timer interrupt in the shared touch/application loop.
  if (irTransceiverService.begin()) {
    Serial.printf(
        "[IR] Transmitter ready (TX GPIO %u; %u commands).\n",
        (unsigned)IRTransceiverService::TransmitterPin,
        (unsigned)RemoteCommandCatalog::Count);
  } else {
    Serial.println("[IR] Transmitter initialisation failed.");
  }

  if (irNecCaptureService.configure(
          IRHardwareConfig::IR_RECEIVER_INPUT_PIN)) {
    Serial.printf(
        "[IR] User-started NEC capture configured on GPIO %d.\n",
        IRHardwareConfig::IR_RECEIVER_INPUT_PIN);
  } else {
    Serial.println(
        "[IR] NEC learning disabled: configure IR_RECEIVER_INPUT_PIN after wiring the receiver OUT pin.");
  }

  timeService.begin();
  locationSnapshotStore.initialiseFallback(
    locationLat, locationLon, millis());
#if !USE_DEMO_WEATHER_DATA
  gnssProvider.begin();
  Serial.printf(
    "[GNSS] UART configured: Serial1, %u baud, RX GPIO %u, TX GPIO %u.\n",
    (unsigned)Esp32GnssProvider::BaudRate,
    (unsigned)Esp32GnssProvider::RxPin,
    (unsigned)Esp32GnssProvider::TxPin);
#else
  Serial.println("[GNSS] Disabled while deterministic demo mode is active.");
#endif
  applyPlatformLocationSnapshot();

#if USE_DEMO_WEATHER_DATA
  // Set a repeatable local clock so the header and forecast time labels render
  // during offline UI development. The clock advances normally after setup.
  timeService.setDemoTime(2026, 10, 28, 18, 0, 0);
  DEBUG_PRINTLN("DEMO MODE ENABLED: network and API calls are disabled.");
#endif
  WeatherInputController::Hooks weatherInputHooks;
  weatherInputHooks.millisNow = weatherInputControllerMillisNow;
  weatherInputHooks.forecastAvailable = weatherInputForecastAvailable;
  weatherInputHooks.forecastItemCount = weatherInputForecastItemCount;
  weatherInputHooks.transitionTab = weatherInputTransitionTab;
  weatherInputHooks.animateMetricScroll = weatherInputAnimateMetricScroll;
  weatherInputHooks.animateForecastScroll = weatherInputAnimateForecastScroll;
  weatherInputHooks.drawMetricsAtScrollPosition =
    weatherInputDrawMetricsAtScrollPosition;
  weatherInputHooks.animateMetricsSnap = weatherInputAnimateMetricsSnap;
  weatherInputHooks.drawForecastAtScrollPosition =
    weatherInputDrawForecastAtScrollPosition;
  weatherInputHooks.animateForecastSnap = weatherInputAnimateForecastSnap;
  weatherInputHooks.drawForecastGraphAtScrollPosition =
    weatherInputDrawForecastGraphAtScrollPosition;
  weatherInputHooks.animateForecastGraphSnap =
    weatherInputAnimateForecastGraphSnap;
  weatherInputHooks.drawForecast = weatherInputDrawForecast;

  weatherInputHooks.displayWidth = displayManager.width();
  weatherInputHooks.metricsPanelX = weatherMetricsPanelX();
  weatherInputHooks.metricsPanelTop = WEATHER_METRIC_PANEL_TOP;
  weatherInputHooks.metricsPanelBottom = WEATHER_METRIC_PANEL_BOTTOM;
  weatherInputHooks.metricsRowStep = WEATHER_METRIC_ROW_STEP;
  weatherInputHooks.metricsItemCount = WEATHER_METRIC_COUNT;
  weatherInputHooks.metricsVisibleCount = WEATHER_METRICS_VISIBLE;
  weatherInputHooks.metricsCanvasAvailable =
    displayManager.weatherMetricsCanvas() != nullptr;

  weatherInputHooks.forecastViewportLeftInset = 8;
  weatherInputHooks.forecastViewportRightInset = 8;
  weatherInputHooks.forecastViewportTop = FORECAST_VIEWPORT_TOP;
  weatherInputHooks.forecastViewportBottom = FORECAST_VIEWPORT_BOTTOM;
  weatherInputHooks.forecastRowStep = FORECAST_ROW_STEP;
  weatherInputHooks.forecastVisibleCount = ITEMS_PER_PAGE;
  weatherInputHooks.forecastCanvasAvailable =
    displayManager.forecastCanvas() != nullptr;

  weatherInputHooks.graphPointCount = FORECAST_GRAPH_POINTS;
  weatherInputHooks.graphPointSpacing = FORECAST_GRAPH_POINT_SPACING;
  weatherInputHooks.forecastControlTop = FORECAST_CONTROL_TOP;
  weatherInputHooks.forecastControlBottom = FORECAST_CONTROL_BOTTOM;
  weatherInputHooks.forecastControlHitTop = FORECAST_CONTROL_HIT_TOP;
  weatherInputHooks.forecastControlHitBottom = FORECAST_CONTROL_HIT_BOTTOM;
  weatherInputHooks.forecastControlLeft = 176;
  weatherInputHooks.forecastControlGraphLeft = 247;
  weatherInputHooks.forecastControlRight = 320;
  weatherInputHooks.forecastControlTapSlop = FORECAST_CONTROL_TAP_SLOP_PX;

  weatherInputHooks.dragIntentThresholdPx = 8;
  weatherInputHooks.graphVerticalIntentThresholdPx = 20;
  weatherInputHooks.graphDragStartThresholdPx = FORECAST_GRAPH_DRAG_START_PX;
  weatherInputHooks.graphTabSwipeThresholdPx = FORECAST_GRAPH_TAB_SWIPE_PX;
  weatherInputHooks.graphHoldMs = FORECAST_GRAPH_HOLD_MS;
  weatherInputHooks.dragRenderIntervalMs = FORECAST_DRAG_RENDER_INTERVAL_MS;
  weatherInputHooks.scrollOverscrollMaxPx = SCROLL_OVERSCROLL_MAX_PX;
  weatherInputHooks.scrollOverscrollResistanceDivisor =
    SCROLL_OVERSCROLL_RESISTANCE_DIVISOR;
  if (!weatherApp.configureInputController(weatherInputHooks)) {
    Serial.println("Weather input controller failed to configure.");
    while (true) delay(1000);
  }

  WeatherApp::Hooks weatherHooks;
  weatherHooks.processInput = weatherAppProcessInput;
  weatherHooks.millisNow = weatherAppMillisNow;
  weatherHooks.connectionPending = weatherAppConnectionPendingForApp;
  weatherHooks.isConnected = weatherAppIsConnected;
  weatherHooks.locationSnapshot = &locationSnapshotStore;
  weatherHooks.locationDemand = &locationDemandManager;
  weatherHooks.locationAcquisitionComplete = weatherAppLocationAcquisitionComplete;
  weatherHooks.fetchCurrentWeather = weatherAppFetchCurrentWeather;
  weatherHooks.fetchForecast = weatherAppFetchForecast;
  weatherHooks.prepareWeatherAssets = weatherAppPrepareWeatherAssets;
  weatherHooks.weatherAvailable = weatherAppWeatherAvailable;
  weatherHooks.activeView = weatherAppActiveView;
  weatherHooks.drawWeather = weatherAppDrawWeather;
  weatherHooks.drawForecast = weatherAppDrawForecast;
  weatherHooks.drawLoading = weatherAppDrawLoading;
  weatherHooks.drawError = weatherAppDrawError;
  weatherHooks.refreshStarted = weatherAppRefreshStarted;
  weatherHooks.pauseWorkflow = weatherAppPauseWorkflow;

  if (!weatherApp.configure(weatherHooks)) {
    Serial.println("Weather application failed to configure: incomplete hooks or already active.");
    while (true) delay(1000);
  }

  if (!applicationManager.registerApplication(weatherApp)) {
    Serial.println("Weather application registration failed.");
    while (true) delay(1000);
  }

  Esp32RemoteControlApp::Hooks remoteHooks;
  remoteHooks.transmitterReady = remoteControlTransmitterReady;
  remoteHooks.sendNEC = remoteControlSendNEC;
  remoteHooks.millisNow = remoteControlMillisNow;
  remoteHooks.draw = drawRemoteControlScreen;
  remoteHooks.drawPresetEditor = drawRemotePresetEditor;
  remoteHooks.updatePresetEditor = updateRemotePresetEditor;
  remoteHooks.presetStatusChanged = remoteControlPresetStatusChanged;
  if (!remoteControlApp.configure(remoteHooks)) {
    Serial.println("Remote Control application failed to configure.");
    while (true) delay(1000);
  }

  if (!applicationManager.registerApplication(remoteControlApp)) {
    Serial.println("Remote Control application registration failed.");
    while (true) delay(1000);
  }

  MapsApp::Hooks mapsHooks;
  mapsHooks.millisNow = mapsAppMillisNow;
  mapsHooks.draw = drawMapsScreen;
  mapsHooks.drawIncremental = drawMapsIncremental;
  if (!mapsApp.configure(mapsHooks)) {
    Serial.println("Maps application failed to configure.");
    while (true) delay(1000);
  }
  if (!applicationManager.registerApplication(mapsApp)) {
    Serial.println("Maps application registration failed.");
    while (true) delay(1000);
  }

  SettingsApp<PreferencesDeviceSettingsStorage>::Hooks settingsHooks;
  settingsHooks.draw = drawSettingsScreen;
  settingsHooks.drawUpdate = updateSettingsScreen;
  settingsHooks.apply = applyDeviceSettings;
  settingsHooks.openNetworkSettings = openSettingsNetworkSettings;
  if (!settingsApp.configure(settingsHooks)) {
    Serial.println("Settings application failed to configure.");
    while (true) delay(1000);
  }
  if (!applicationManager.registerApplication(settingsApp)) {
    Serial.println("Settings application registration failed.");
    while (true) delay(1000);
  }

  Serial.println("[APP] Registered Weather, Remote Control, Maps and Settings.");

  // Boot into the platform launcher with no application active. Draw the
  // launcher first, then start the preferred Wi-Fi association asynchronously
  // from the platform layer; ConnectivityManager keeps it advancing in loop().
  if (!openApplicationLauncher()) {
    Serial.println("Application launcher failed to open.");
    while (true) delay(1000);
  }
bool locationWorkerReady = false;
#if !USE_DEMO_WEATHER_DATA
  locationWorkerReady = locationLookupWorker.begin(locationService);
  if (!locationWorkerReady) {
    Serial.println("[LOCATION] Background worker initialisation failed; using configured fallback.");
  } else {
    Serial.println("[LOCATION] Background worker ready.");
    reportHeapSummary("after location worker creation");
  }
#endif

  // The network worker services consumer one-shot requests. The already
  // configured GNSS UART provider independently supports live tracking
  // sessions, but it remains powered and continuously read because the
  // validated WPI430 wiring has no power-enable line.
  const LocationDemandManager::ProviderCapabilities capabilities(
    locationWorkerReady,
    LocationAccuracyPreference::Balanced,
    gnssProvider.isReady(),
    LocationAccuracyPreference::Balanced);
  if (!locationDemandManager.configureProviderCapabilities(capabilities)) {
    Serial.println(
      "[LOCATION] Could not configure provider demand capabilities.");
  } else {
    Serial.printf(
      "[LOCATION] Demand providers: one-shot=%d, GNSS tracking=%d.\n",
      capabilities.oneShotAvailable,
      capabilities.trackingAvailable);
  }

  if (MAPTILER_API_KEY[0] == '\0') {
    Serial.println("[MAPS] MapTiler key not configured; basemap disabled.");
  } else if (!mapsTileWorker.begin()) {
    Serial.println("[MAPS] Tile worker unavailable; basemap disabled.");
  } else {
    Serial.println("[MAPS] MapTiler raster tile worker ready.");
  }

  startWiFiConnection(millis());

  const DeviceSettingsStore<PreferencesDeviceSettingsStorage>::Status
      settingsLoadStatus = deviceSettingsStore.begin();
  const DeviceSettings& startupSettings = deviceSettingsStore.settings();
  Typography::setScale(
      static_cast<Typography::Scale>(startupSettings.textScale));
  if (settingsLoadStatus == DeviceSettingsStore<
          PreferencesDeviceSettingsStorage>::Status::CorruptData ||
      settingsLoadStatus == DeviceSettingsStore<
          PreferencesDeviceSettingsStorage>::Status::UnsupportedVersion ||
      settingsLoadStatus == DeviceSettingsStore<
          PreferencesDeviceSettingsStorage>::Status::StorageError) {
    Serial.printf(
      "[SETTINGS] Stored record unavailable (status=%u); using safe defaults.\n",
      static_cast<unsigned>(settingsLoadStatus));
  } else {
    Serial.printf("[SETTINGS] Device preferences loaded (status=%u).\n",
        static_cast<unsigned>(settingsLoadStatus));
  }

  batteryMonitoringReady =
      batteryVoltageReader.begin() && batteryMonitorPolicy.begin();
  Serial.printf(
    "[BATTERY] Voltage monitor %s (GPIO%d, ADC1, nominal x3 divider); charging status disabled pending GPIO18 validation.\n",
    batteryMonitoringReady ? "ready" : "unavailable",
    BatteryVoltageReader::SensorPin);

  const bool photoresistorReady = photoresistorReader.begin();
  const AdaptiveBrightnessPolicy::Mode initialBrightnessMode =
      photoresistorReady && displayManager.backlightPwmAvailable() &&
      startupSettings.brightnessMode == DeviceSettings::BrightnessMode::Automatic
          ? AdaptiveBrightnessPolicy::Mode::Automatic
          : AdaptiveBrightnessPolicy::Mode::Manual;
  if (!adaptiveBrightnessPolicy.begin(
        millis(),
        startupSettings.manualBrightnessPercent,
        initialBrightnessMode) ||
      !adaptiveBrightnessPolicy.setAutomaticLimits(
        startupSettings.minimumAutomaticBrightnessPercent,
        startupSettings.maximumAutomaticBrightnessPercent) ||
      !adaptiveBrightnessPolicy.setCalibration(
        PHOTORESISTOR_DARK_ADC,
        PHOTORESISTOR_BRIGHT_ADC)) {
    Serial.println("[LIGHT] Adaptive brightness policy initialisation failed.");
    while (true) delay(1000);
  }

  if (!displayPowerPolicy.begin(
        millis(),
        startupSettings.displayInactivityTimeoutMs,
        adaptiveBrightnessPolicy.brightnessPercent())) {
    Serial.println("[DISPLAY] Power policy initialisation failed.");
    while (true) delay(1000);
  }

  Serial.printf(
    "[LIGHT] Photoresistor GPIO%d, 12-bit ADC1, sample interval %lu ms; mode %s.\n",
    PhotoresistorReader::SensorPin,
    static_cast<unsigned long>(PhotoresistorReader::SampleIntervalMs),
    adaptiveBrightnessPolicy.mode() == AdaptiveBrightnessPolicy::Mode::Automatic
        ? "automatic" : "manual");
  Serial.printf(
    "[LIGHT] Calibration dark=%u bright=%u; brightness limits %u-%u%%.\n",
    static_cast<unsigned>(adaptiveBrightnessPolicy.darkAdc()),
    static_cast<unsigned>(adaptiveBrightnessPolicy.brightAdc()),
    static_cast<unsigned>(adaptiveBrightnessPolicy.minimumAutomaticBrightnessPercent()),
    static_cast<unsigned>(adaptiveBrightnessPolicy.maximumAutomaticBrightnessPercent()));

  applyDisplayBacklight();
  Serial.printf(
    "[DISPLAY] Idle blackout enabled after %lu ms; brightness %u%%.\n",
    static_cast<unsigned long>(startupSettings.displayInactivityTimeoutMs),
    static_cast<unsigned>(adaptiveBrightnessPolicy.brightnessPercent()));
}

// =====================================================
// LOOP
// =====================================================

void loop() {
  // Do not start a manager-owned association retry while the asynchronous
  // user-facing network scan or platform location worker is using the Wi-Fi
  // interface. The worker finishes (or times out) before reconnection resumes.
  const uint32_t nowMs = millis();
  connectivityManager.update(
      nowMs,
      LocationAcquisitionPolicy::shouldAllowConnectivityRetry(
        wifiNetworkScanner.state() == WiFiNetworkScanner::State::Scanning,
        locationLookupInProgress || mapsTileRequestInProgress));

  updateWiFiSignalIndicator();
  updateWiFiSettings();

  // Apply inactivity blackout before sampling touch. A contact arriving in
  // the same loop pass can then wake the display and is consumed by pollTouch.
  if (displayPowerPolicy.update(nowMs)) {
    applyDisplayBacklight();
  }
  updateAdaptiveBrightness(nowMs);
  updateBatteryMonitor(nowMs);
  pollTouch();
  updatePlatformGnss(nowMs);
  updatePlatformLocation(nowMs);
  updatePlatformTracking(nowMs);

  // One-shot NEC capture is a platform service. Advance its bounded deadline
  // even while a Wi-Fi overlay owns the display or no app is foregrounded.
  irNecCaptureService.update();

  // Time synchronisation and the shared header clock belong to the platform,
  // not the currently selected application. This must run while the boot
  // launcher is open (when no application is active) as well as in every app.
  maybeSyncTimeFromAPI();
  if (nowMs - lastPlatformClockRefreshMs >= 1000UL) {
    lastPlatformClockRefreshMs = nowMs;
    refreshHeaderClock();
  }

  // A platform modal owns the display while Wi-Fi settings are open. Pause
  // foreground app updates so Remote's timed highlight redraw cannot paint
  // over the modal; platform services above continue running normally.
  if (wifiSettingsScreen == WiFiSettingsScreen::Closed) {
    applicationManager.update();
    updateMapsTileWorker();
  }
  delay(30);
}
