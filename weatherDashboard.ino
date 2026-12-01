#include <algorithm>
#include <WiFi.h>
#include <Arduino_GFX_Library.h>
#include <PNGdec.h>
#include <time.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <stdlib.h>
#include "secrets.h"
#include "src/input/TouchSample.h"
#include "src/input/BottomEdgeSwipeGesture.h"
#include "src/input/GestureCode.h"
#include "src/input/GestureRecognizer.h"
#include "src/input/InteractionArbiter.h"
#include "src/ui/ScrollController.h"
#include "src/ui/TextRenderer.h"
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
#include "src/services/LocationAcquisitionPolicy.h"
#include "src/services/Esp32LocationLookupWorker.h"
#include "src/services/IrTransceiverService.h"
#include "src/apps/ApplicationManager.h"
#include "src/apps/ApplicationLauncherController.h"
#include "src/apps/weather/Esp32WeatherApp.h"
#include "src/apps/weather/WeatherMetricCatalog.h"
#include "src/apps/remote/RemoteControlApp.h"
#include "src/ui/RemoteControlRenderer.h"

// Owns registered application lifecycles; the sketch remains the composition root.
ApplicationManager applicationManager;
ApplicationLauncherController applicationLauncherController(applicationManager);

// Weather is the first registered application. Its shared services and
// renderers remain owned by the platform composition root below.
Esp32WeatherApp weatherApp;
RemoteControlApp remoteControlApp;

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
Esp32LocationLookupWorker locationLookupWorker;
LocationAcquisitionPolicy locationAcquisitionPolicy;
IRTransceiverService irTransceiverService;
bool locationLookupInProgress = false;
uint32_t appliedLocationSnapshotRevision = 0;

// Shared-header redraw cache and cadence are platform presentation state.
String lastHeaderClock = "";
uint32_t lastPlatformClockRefreshMs = 0;

// =====================================================
// DISPLAY
// =====================================================

// Owns the physical display, render target, dimensions and off-screen buffers.
DisplayManager displayManager;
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

const RemoteControlRenderer::Colours REMOTE_CONTROL_COLOURS = {
  BG, BG, UI_INK, BURNT_ORANGE_LIGHT
};
RemoteControlRenderer remoteControlRenderer(
  displayManager, REMOTE_CONTROL_COLOURS);

const WiFiSettingsRenderer::Colours WIFI_SETTINGS_COLOURS = {
  BG, BG, UI_INK, UI_INK, ACCENT, BURNT_ORANGE_LIGHT, ACCENT
};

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
    headerRenderer.drawWiFiIndicator(BG, UI_INK, UI_INK);
  }
}

void refreshHeaderClock() {
  String clockText = timeService.headerClockText();
  if (clockText != lastHeaderClock) {
    drawHeaderClockOnly(clockText);
  }
}

void maybeSyncTimeFromAPI() {
#if USE_DEMO_WEATHER_DATA
  return;
#else
  // HttpRequestClient is synchronous and the current location worker owns the
  // network stack until its Finished message arrives. Defer TimeAPI rather than
  // running a second HTTPS client concurrently across FreeRTOS tasks.
  if (locationLookupInProgress) {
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

PNG weatherPngDecoder;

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

void handleForecastControlTap(uint8_t control) {
  if (control != 3 && control != 4) return;

  // List and Graph are separate views of the hourly forecast. Switching
  // between them always starts at the first hour rather than carrying across
  // the other view's scroll position.
  weatherApp.viewState().selectForecastMode(control == 4);
  weatherApp.inputState().forecastGraphDragCurrentScroll = 0;

  drawForecast();
  // Prevent a selector tap from being reinterpreted as a controller swipe.
  weatherApp.inputState().forecastGestureSuppressionStartedMs = millis();
  weatherApp.inputState().suppressForecastGesture = true;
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

void updateTouchDrag(const TouchSample& sample, const GestureObservation& observation) {
  const bool touchPresent = observation.touchPresent;
  int touchX = 0;
  int touchY = 0;
  if (touchPresent) {
    touchCoordinatesToScreen(sample, touchX, touchY);
  }

  // One diagnostic per touch lets us validate the landscape coordinate mapping
  // without flooding the Serial Monitor with every movement sample.
  if (observation.touchStarted) {
    DEBUG_PRINTF(
      "Touch coordinates raw=(%u,%u), screen=(%d,%d), tab=%d\n",
      (unsigned)sample.rawX,
      (unsigned)sample.rawY,
      touchX,
      touchY,
      weatherApp.viewState().currentTab);
  }

  // Don't claim a touch on the metric cards until its intent is clear. This
  // keeps a horizontal tab swipe starting over the cards from being consumed
  // as a vertical drag.
  const bool touchJustStarted = observation.touchStarted;

  // A new contact starts a new gesture sequence. Clear suppression left by a
  // previous drag so a legitimate horizontal swipe can reach tab navigation.
  // The stale completed gesture is not carried forward via lastHandledGesture.
  if (touchJustStarted) {
    weatherApp.inputState().interactionArbiter.beginContact();

    // The CST816 can emit a completed vertical gesture even when coordinate-
    // tracked dragging never activated. Remember where this contact began so
    // the legacy gesture fallback cannot scroll cards from other screen areas.
    weatherApp.inputState().metricsGestureStartedInsidePanel =
      weatherApp.viewState().currentTab == 0 &&
      touchX >= weatherMetricsPanelX() &&
      touchX < displayManager.width() &&
      touchY >= WEATHER_METRIC_PANEL_TOP &&
      touchY < WEATHER_METRIC_PANEL_BOTTOM;
    weatherApp.inputState().forecastGestureStartedInsideViewport =
      weatherApp.viewState().currentTab == 1 &&
      !weatherApp.viewState().forecastGraphView &&
      touchX >= 8 &&
      touchX < displayManager.width() - 8 &&
      touchY >= FORECAST_VIEWPORT_TOP &&
      touchY < FORECAST_VIEWPORT_BOTTOM;

    weatherApp.inputState().suppressMetricGesture = false;
    weatherApp.inputState().suppressForecastGesture = false;

    // A new physical contact begins a new gesture sequence. Do not let the
    // previous graph-release suppression latch consume this entire swipe.
    // Any gesture code already present at touch-down is treated as stale and
    // marked handled; a fresh event can be handled after the register clears.
    if (weatherApp.inputState().suppressGraphControllerGestureAfterTouch) {
      weatherApp.inputState().suppressGraphControllerGestureAfterTouch = false;
      weatherApp.inputState().graphGestureQuietPeriodActive = false;
      weatherApp.inputState().graphGestureSuppressionStartedMs = 0;
      weatherApp.inputState().graphGestureQuietStartedMs = 0;
      weatherApp.inputState().lastHandledGesture = observation.gesture;
      DEBUG_PRINTLN("Graph gesture suppression cleared at new touch-down");
    } else {
      weatherApp.inputState().lastHandledGesture = GestureCode::None;
    }

    // Only the List/Graph selector remains in the control strip.
    weatherApp.inputState().forecastControlTouch = 0;
    if (weatherApp.viewState().currentTab == 1 &&
        touchY >= FORECAST_CONTROL_HIT_TOP &&
        touchY < FORECAST_CONTROL_HIT_BOTTOM) {
      if (touchX >= 176 && touchX < 247) {
        weatherApp.inputState().forecastControlTouch = 3;
      } else if (touchX >= 247 && touchX < 320) {
        weatherApp.inputState().forecastControlTouch = 4;
      }
      if (weatherApp.inputState().forecastControlTouch != 0) {
        weatherApp.inputState().forecastControlStartX = touchX;
        weatherApp.inputState().forecastControlStartY = touchY;
        weatherApp.inputState().interactionArbiter.claim(InteractionOwner::ForecastControl);
      }
    }

    // A touch beginning in the graph body belongs to the graph until release.
    // This blocks the controller's coarse swipe event if coordinate tracking drops.
    weatherApp.inputState().forecastGraphTouchOwned =
      weatherApp.viewState().currentTab == 1 &&
      weatherApp.viewState().forecastGraphView &&
      touchX >= 0 &&
      touchX < displayManager.width() &&
      touchY >= FORECAST_CONTROL_BOTTOM + 2 &&
      touchY < FORECAST_VIEWPORT_BOTTOM;
    if (weatherApp.inputState().forecastGraphTouchOwned) {
      weatherApp.inputState().interactionArbiter.claim(InteractionOwner::ForecastGraph);
    }
    weatherApp.inputState().forecastGraphTouchCandidate = weatherApp.inputState().forecastGraphTouchOwned;
    weatherApp.inputState().forecastGraphQuickSwipeCandidate = false;
    weatherApp.inputState().forecastGraphQuickSwipeReady = false;
    weatherApp.inputState().forecastGraphTouchStartedMs = millis();
    weatherApp.inputState().forecastGraphTouchStartX = touchX;
    weatherApp.inputState().forecastGraphTouchStartY = touchY;
    weatherApp.inputState().forecastGraphTouchLastX = touchX;
    weatherApp.inputState().forecastGraphTouchLastY = touchY;
    weatherApp.inputState().forecastGraphTouchStartScroll = weatherApp.viewState().scroll.forecastGraphScrollPixels;
    weatherApp.inputState().forecastGraphDragActive = false;
    weatherApp.inputState().forecastGraphDragMoved = false;
    weatherApp.inputState().forecastGraphDragHasRendered = false;
    weatherApp.inputState().forecastGraphLastRenderedScroll = -1;
    weatherApp.inputState().forecastGraphDragStartX = touchX;
    weatherApp.inputState().forecastGraphDragStartScroll = weatherApp.viewState().scroll.forecastGraphScrollPixels;
    weatherApp.inputState().forecastGraphDragCurrentScroll = weatherApp.viewState().scroll.forecastGraphScrollPixels;
  }

  if (!weatherApp.inputState().metricsTouchDragActive &&
      !weatherApp.inputState().metricsTouchCandidate &&
      touchJustStarted &&
      weatherApp.viewState().currentTab == 0 &&
      displayManager.weatherMetricsCanvas() != nullptr) {
    bool insideMetricsPanel =
      touchX >= weatherMetricsPanelX() &&
      touchY >= WEATHER_METRIC_PANEL_TOP &&
      touchY < WEATHER_METRIC_PANEL_BOTTOM;

    if (insideMetricsPanel) {
      weatherApp.inputState().metricsTouchCandidate = true;
      weatherApp.inputState().metricsTouchDragMoved = false;
      weatherApp.inputState().metricsDragStartX = touchX;
      weatherApp.inputState().metricsDragStartY = touchY;
      weatherApp.inputState().metricsDragStartScroll =
        weatherApp.viewState().scroll.weatherMetricOffset * WEATHER_METRIC_ROW_STEP;
      weatherApp.inputState().metricsDragCurrentScroll = weatherApp.inputState().metricsDragStartScroll;
      DEBUG_PRINTF(
        "Metric touch candidate at screen (%d,%d), scroll=%d\n",
        touchX,
        touchY,
        weatherApp.inputState().metricsDragStartScroll);
    }
  }

  // A control tap is cancelled as soon as the finger moves significantly.
  // Such a movement remains available to the existing tab-swipe handler.
  if (weatherApp.inputState().forecastControlTouch != 0 && touchPresent &&
      (abs(touchX - weatherApp.inputState().forecastControlStartX) > FORECAST_CONTROL_TAP_SLOP_PX ||
       abs(touchY - weatherApp.inputState().forecastControlStartY) > FORECAST_CONTROL_TAP_SLOP_PX)) {
    weatherApp.inputState().forecastControlTouch = 0;
    weatherApp.inputState().interactionArbiter.release(InteractionOwner::ForecastControl);
  }

  // Forecast list dragging starts only in List mode and inside the list
  // viewport. Graph paging uses explicit buttons, not horizontal drag gestures.
  if (!weatherApp.viewState().forecastGraphView &&
      !weatherApp.inputState().forecastTouchDragActive &&
      !weatherApp.inputState().forecastTouchCandidate &&
      weatherApp.inputState().forecastControlTouch == 0 &&
      touchJustStarted &&
      weatherApp.viewState().currentTab == 1 &&
      displayManager.forecastCanvas() != nullptr &&
      weatherApp.forecastData().available &&
      weatherApp.forecastData().count > ITEMS_PER_PAGE &&
      touchX >= 8 &&
      touchX < displayManager.width() - 8 &&
      touchY >= FORECAST_VIEWPORT_TOP &&
      touchY < FORECAST_VIEWPORT_BOTTOM) {
    weatherApp.inputState().forecastTouchCandidate = true;
    weatherApp.inputState().forecastTouchDragMoved = false;
    weatherApp.inputState().forecastDragHasRendered = false;
    weatherApp.inputState().lastForecastDragRenderMs = 0;
    weatherApp.inputState().forecastDragLastRenderedScroll = -1;
    weatherApp.inputState().forecastDragStartX = touchX;
    weatherApp.inputState().forecastDragStartY = touchY;
    weatherApp.inputState().forecastDragStartScroll = weatherApp.viewState().scroll.forecastOffset * FORECAST_ROW_STEP;
    weatherApp.inputState().forecastDragCurrentScroll = weatherApp.inputState().forecastDragStartScroll;
    DEBUG_PRINTF(
      "Forecast touch candidate at screen (%d,%d), scroll=%d\n",
      touchX,
      touchY,
      weatherApp.inputState().forecastDragStartScroll);
  }

  if (weatherApp.inputState().metricsTouchCandidate && touchPresent) {
    int deltaX = touchX - weatherApp.inputState().metricsDragStartX;
    int deltaY = touchY - weatherApp.inputState().metricsDragStartY;
    int absX = abs(deltaX);
    int absY = abs(deltaY);
    const int intentThresholdPx = 8;

    if (absX >= intentThresholdPx && absX > absY) {
      // Horizontal intent: release the candidate so normal gesture handling
      // can change tabs when the CST816 reports its completed swipe.
      weatherApp.inputState().metricsTouchCandidate = false;
      DEBUG_PRINTF(
        "Metric touch resolved as horizontal swipe (dx=%d, dy=%d)\n",
        deltaX,
        deltaY);
    } else if (absY >= intentThresholdPx && absY >= absX) {
      // Vertical intent: take ownership of the touch and track the finger.
      weatherApp.inputState().metricsTouchCandidate = false;
      weatherApp.inputState().metricsTouchDragActive = true;
      weatherApp.inputState().interactionArbiter.claim(InteractionOwner::MetricPanel);
      DEBUG_PRINTF(
        "Metric vertical drag started (dx=%d, dy=%d)\n",
        deltaX,
        deltaY);
    }
  }

  if (weatherApp.inputState().metricsTouchDragActive && touchPresent) {
    int nextScroll = ScrollController::elasticPosition(
      ScrollController::applyDragDelta(
        weatherApp.inputState().metricsDragStartScroll,
        weatherApp.inputState().metricsDragStartY,
        touchY),
      maxWeatherMetricScrollPixels(),
      SCROLL_OVERSCROLL_MAX_PX,
      SCROLL_OVERSCROLL_RESISTANCE_DIVISOR);

    if (nextScroll != weatherApp.inputState().metricsDragCurrentScroll) {
      if (abs(nextScroll - weatherApp.inputState().metricsDragStartScroll) >= 3) {
        weatherApp.inputState().metricsTouchDragMoved = true;
      }
      weatherApp.inputState().metricsDragCurrentScroll = nextScroll;
      drawWeatherMetricsAtScrollPosition(weatherApp.inputState().metricsDragCurrentScroll);
    }
  }

  if (weatherApp.inputState().metricsTouchDragActive &&
      (!touchPresent || sample.event == 1)) {
    const int targetOffset =
      ScrollController::snapToStep(
        weatherApp.inputState().metricsDragCurrentScroll,
        WEATHER_METRIC_ROW_STEP,
        maxWeatherMetricScrollPixels()) /
      WEATHER_METRIC_ROW_STEP;
    DEBUG_PRINTF(
      "Metric drag released at scroll=%d; snapping to offset=%d; moved=%d\n",
      weatherApp.inputState().metricsDragCurrentScroll,
      targetOffset,
      weatherApp.inputState().metricsTouchDragMoved ? 1 : 0);
    animateWeatherMetricsSnap(weatherApp.inputState().metricsDragCurrentScroll, targetOffset);
    weatherApp.inputState().metricsTouchDragActive = false;
    // The CST816 can publish its completed gesture after touch-up. Ignore that
    // duplicate for a short grace period so it cannot trigger a second scroll.
    weatherApp.inputState().metricsGestureSuppressionStartedMs = millis();
    weatherApp.inputState().suppressMetricGesture = true;
  }

  // Forecast gestures use the same axis-intent arbitration as the metric
  // panel, but scroll the wider hourly list by tracking the finger's Y.
  if (weatherApp.inputState().forecastTouchCandidate && touchPresent) {
    const int deltaX = touchX - weatherApp.inputState().forecastDragStartX;
    const int deltaY = touchY - weatherApp.inputState().forecastDragStartY;
    const int absX = abs(deltaX);
    const int absY = abs(deltaY);
    const int intentThresholdPx = 8;

    if (absX >= intentThresholdPx && absX > absY) {
      // Leave horizontal intent to the existing tab-switch gesture handler.
      weatherApp.inputState().forecastTouchCandidate = false;
      DEBUG_PRINTF(
        "Forecast touch resolved as horizontal swipe (dx=%d, dy=%d)\n",
        deltaX,
        deltaY);
    } else if (absY >= intentThresholdPx && absY >= absX) {
      weatherApp.inputState().forecastTouchCandidate = false;
      weatherApp.inputState().forecastTouchDragActive = true;
      weatherApp.inputState().interactionArbiter.claim(InteractionOwner::ForecastList);
      DEBUG_PRINTF(
        "Forecast vertical drag started (dx=%d, dy=%d)\n",
        deltaX,
        deltaY);
    }
  }

  // Remember the last valid coordinates while a graph-originated contact is down.
  // If CST816 tracking drops on release, use the last confirmed movement rather
  // than trusting its coarse gesture code to decide whether to switch tabs.
  if (weatherApp.inputState().forecastGraphTouchOwned && touchPresent) {
    weatherApp.inputState().forecastGraphTouchLastX = touchX;
    weatherApp.inputState().forecastGraphTouchLastY = touchY;
  }

  if (weatherApp.inputState().forecastGraphTouchCandidate && touchPresent &&
      !weatherApp.inputState().forecastGraphDragActive) {
    const int deltaX = touchX - weatherApp.inputState().forecastGraphTouchStartX;
    const int deltaY = touchY - weatherApp.inputState().forecastGraphTouchStartY;
    const int absX = abs(deltaX);
    const int absY = abs(deltaY);
    const unsigned long heldMs = millis() - weatherApp.inputState().forecastGraphTouchStartedMs;

    // Only a large, clearly tracked horizontal movement before the hold delay
    // can become a tab swipe. Small movement/jitter no longer cancels graph drag.
    if (heldMs < FORECAST_GRAPH_HOLD_MS &&
        absX >= FORECAST_GRAPH_TAB_SWIPE_PX &&
        absX > absY) {
      weatherApp.inputState().forecastGraphTouchCandidate = false;
      weatherApp.inputState().forecastGraphQuickSwipeCandidate = true;
      weatherApp.inputState().forecastGraphQuickSwipeReady = true;
    } else if (heldMs >= FORECAST_GRAPH_HOLD_MS &&
               absX >= FORECAST_GRAPH_DRAG_START_PX &&
               absX > absY) {
      weatherApp.inputState().forecastGraphTouchCandidate = false;
      weatherApp.inputState().forecastGraphQuickSwipeCandidate = false;
      weatherApp.inputState().forecastGraphQuickSwipeReady = false;
      weatherApp.inputState().forecastGraphDragActive = true;
      weatherApp.inputState().forecastGraphDragMoved = false;
      weatherApp.inputState().forecastGraphDragHasRendered = false;
      weatherApp.inputState().forecastGraphLastRenderedScroll = -1;
      weatherApp.inputState().forecastGraphDragStartX = weatherApp.inputState().forecastGraphTouchStartX;
      weatherApp.inputState().forecastGraphDragStartScroll = weatherApp.inputState().forecastGraphTouchStartScroll;
      weatherApp.inputState().forecastGraphDragCurrentScroll = weatherApp.inputState().forecastGraphTouchStartScroll;
      DEBUG_PRINTF(
        "Graph horizontal hold-drag started at x=%d, scroll=%d\n",
        weatherApp.inputState().forecastGraphDragStartX,
        weatherApp.inputState().forecastGraphDragStartScroll);
    } else if (heldMs < FORECAST_GRAPH_HOLD_MS &&
               absY >= 20 && absY > absX) {
      // Strong vertical intent cancels chart panning, but the contact remains
      // owned so a controller dropout cannot turn it into a tab switch.
      weatherApp.inputState().forecastGraphTouchCandidate = false;
      weatherApp.inputState().forecastGraphQuickSwipeCandidate = false;
    }
  }

  if (weatherApp.inputState().forecastGraphQuickSwipeCandidate && touchPresent) {
    const int deltaX = touchX - weatherApp.inputState().forecastGraphTouchStartX;
    const int deltaY = touchY - weatherApp.inputState().forecastGraphTouchStartY;
    const unsigned long heldMs = millis() - weatherApp.inputState().forecastGraphTouchStartedMs;
    weatherApp.inputState().forecastGraphQuickSwipeReady =
      heldMs < FORECAST_GRAPH_HOLD_MS &&
      abs(deltaX) >= FORECAST_GRAPH_TAB_SWIPE_PX &&
      abs(deltaX) > abs(deltaY);
    if (heldMs >= FORECAST_GRAPH_HOLD_MS) {
      weatherApp.inputState().forecastGraphQuickSwipeCandidate = false;
      weatherApp.inputState().forecastGraphQuickSwipeReady = false;
    }
  }

  if (weatherApp.inputState().forecastGraphDragActive && touchPresent) {
    const int nextScroll = ScrollController::elasticPosition(
      ScrollController::applyDragDelta(
        weatherApp.inputState().forecastGraphDragStartScroll,
        weatherApp.inputState().forecastGraphDragStartX,
        touchX),
      maxForecastGraphScrollPixels(),
      SCROLL_OVERSCROLL_MAX_PX,
      SCROLL_OVERSCROLL_RESISTANCE_DIVISOR);

    if (nextScroll != weatherApp.inputState().forecastGraphDragCurrentScroll) {
      weatherApp.inputState().forecastGraphDragMoved =
        weatherApp.inputState().forecastGraphDragMoved ||
        abs(nextScroll - weatherApp.inputState().forecastGraphDragStartScroll) >= 3;
      weatherApp.inputState().forecastGraphDragCurrentScroll = nextScroll;
    }

    const unsigned long nowMs = millis();
    const bool positionNeedsRender =
      weatherApp.inputState().forecastGraphLastRenderedScroll != weatherApp.inputState().forecastGraphDragCurrentScroll;
    const bool renderDue =
      !weatherApp.inputState().forecastGraphDragHasRendered ||
      nowMs - weatherApp.inputState().lastForecastGraphDragRenderMs >= FORECAST_DRAG_RENDER_INTERVAL_MS;
    if (positionNeedsRender && renderDue) {
      drawForecastGraphAtScrollPosition(weatherApp.inputState().forecastGraphDragCurrentScroll);
      weatherApp.inputState().lastForecastGraphDragRenderMs = nowMs;
      weatherApp.inputState().forecastGraphDragHasRendered = true;
      weatherApp.inputState().forecastGraphLastRenderedScroll = weatherApp.inputState().forecastGraphDragCurrentScroll;
    }
  }

  if (weatherApp.inputState().forecastTouchDragActive && touchPresent) {
    const int nextScroll = ScrollController::elasticPosition(
      ScrollController::applyDragDelta(
        weatherApp.inputState().forecastDragStartScroll,
        weatherApp.inputState().forecastDragStartY,
        touchY),
      maxForecastScrollPixels(),
      SCROLL_OVERSCROLL_MAX_PX,
      SCROLL_OVERSCROLL_RESISTANCE_DIVISOR);

    // Track every changed position, but check the redraw deadline on every
    // touch sample—even when the finger has stopped moving. This ensures a
    // throttled position is eventually painted while the finger is stationary.
    if (nextScroll != weatherApp.inputState().forecastDragCurrentScroll) {
      weatherApp.inputState().forecastTouchDragMoved =
        weatherApp.inputState().forecastTouchDragMoved ||
        abs(nextScroll - weatherApp.inputState().forecastDragStartScroll) >= 3;
      weatherApp.inputState().forecastDragCurrentScroll = nextScroll;
    }

    const unsigned long nowMs = millis();
    const bool positionNeedsRender =
      weatherApp.inputState().forecastDragLastRenderedScroll != weatherApp.inputState().forecastDragCurrentScroll;
    const bool renderDue =
      !weatherApp.inputState().forecastDragHasRendered ||
      nowMs - weatherApp.inputState().lastForecastDragRenderMs >= FORECAST_DRAG_RENDER_INTERVAL_MS;
    if (positionNeedsRender && renderDue) {
      drawForecastAtScrollPosition(weatherApp.inputState().forecastDragCurrentScroll);
      weatherApp.inputState().lastForecastDragRenderMs = nowMs;
      weatherApp.inputState().forecastDragHasRendered = true;
      weatherApp.inputState().forecastDragLastRenderedScroll = weatherApp.inputState().forecastDragCurrentScroll;
    }
  }

  if (weatherApp.inputState().forecastTouchDragActive &&
      (!touchPresent || sample.event == 1)) {
    const int targetOffset =
      ScrollController::snapToStep(
        weatherApp.inputState().forecastDragCurrentScroll,
        FORECAST_ROW_STEP,
        maxForecastScrollPixels()) /
      FORECAST_ROW_STEP;
    DEBUG_PRINTF(
      "Forecast drag released at scroll=%d; snapping to offset=%d; moved=%d\n",
      weatherApp.inputState().forecastDragCurrentScroll,
      targetOffset,
      weatherApp.inputState().forecastTouchDragMoved ? 1 : 0);

    // Animate back from elastic overscroll to the nearest valid forecast row.
    animateForecastSnap(weatherApp.inputState().forecastDragCurrentScroll, targetOffset);
    weatherApp.inputState().forecastTouchDragActive = false;
    weatherApp.inputState().forecastGestureSuppressionStartedMs = millis();
    weatherApp.inputState().suppressForecastGesture = true;
  }

  if (weatherApp.inputState().forecastGraphDragActive &&
      (!touchPresent || sample.event == 1)) {
    const int maxScroll = maxForecastGraphScrollPixels();
    const int targetScroll = ScrollController::snapToStep(
      weatherApp.inputState().forecastGraphDragCurrentScroll,
      FORECAST_GRAPH_POINT_SPACING,
      maxScroll);

    DEBUG_PRINTF(
      "Graph drag released at scroll=%d; snapping to %d; moved=%d\n",
      weatherApp.inputState().forecastGraphDragCurrentScroll,
      targetScroll,
      weatherApp.inputState().forecastGraphDragMoved ? 1 : 0);

    animateForecastGraphSnap(weatherApp.inputState().forecastGraphDragCurrentScroll, targetScroll);
    weatherApp.inputState().forecastGraphDragActive = false;
    weatherApp.inputState().forecastGraphTouchCandidate = false;
    weatherApp.inputState().forecastGraphQuickSwipeCandidate = false;
    weatherApp.inputState().forecastGraphQuickSwipeReady = false;
    weatherApp.inputState().forecastGestureSuppressionStartedMs = millis();
    weatherApp.inputState().suppressForecastGesture = true;
  }

  if (weatherApp.inputState().forecastGraphTouchOwned && (!touchPresent || sample.event == 1)) {
    const int deltaX = weatherApp.inputState().forecastGraphTouchLastX - weatherApp.inputState().forecastGraphTouchStartX;
    const int deltaY = weatherApp.inputState().forecastGraphTouchLastY - weatherApp.inputState().forecastGraphTouchStartY;
    const bool confirmedQuickSwipe =
      !weatherApp.inputState().forecastGraphDragMoved &&
      !weatherApp.inputState().forecastGraphDragActive &&
      weatherApp.inputState().forecastGraphQuickSwipeReady &&
      abs(deltaX) >= FORECAST_GRAPH_TAB_SWIPE_PX &&
      abs(deltaX) > abs(deltaY) &&
      millis() - weatherApp.inputState().forecastGraphTouchStartedMs < FORECAST_GRAPH_HOLD_MS;

    weatherApp.inputState().forecastGraphTouchOwned = false;
    weatherApp.inputState().forecastGraphTouchCandidate = false;
    weatherApp.inputState().forecastGraphQuickSwipeCandidate = false;
    weatherApp.inputState().forecastGraphQuickSwipeReady = false;

    if (confirmedQuickSwipe && weatherApp.viewState().currentTab == 1 && deltaX > 0) {
      // Match the existing physical swipe mapping: a quick rightward swipe
      // returns from Forecast to Weather.
      animateTabTransition(0, -1);
    }

    // Keep suppressing the controller gesture until the gesture register has
    // returned to zero for a quiet interval. Tracking loss alone must not switch tabs.
    weatherApp.inputState().suppressGraphControllerGestureAfterTouch = true;
    weatherApp.inputState().graphGestureQuietPeriodActive = false;
    weatherApp.inputState().graphGestureSuppressionStartedMs = millis();
    weatherApp.inputState().graphGestureQuietStartedMs = 0;
    weatherApp.inputState().forecastGestureSuppressionStartedMs = millis();
    weatherApp.inputState().suppressForecastGesture = true;
  }

  if (weatherApp.inputState().forecastGraphTouchCandidate && (!touchPresent || sample.event == 1)) {
    weatherApp.inputState().forecastGraphTouchCandidate = false;
  }

  if (weatherApp.inputState().forecastTouchCandidate && (!touchPresent || sample.event == 1)) {
    weatherApp.inputState().forecastTouchCandidate = false;
  }

  // A tap that never crossed the intent threshold wasn't a drag; discard the
  // candidate but allow any final controller gesture to reach navigation.
  if (weatherApp.inputState().metricsTouchCandidate && (!touchPresent || sample.event == 1)) {
    weatherApp.inputState().metricsTouchCandidate = false;
  }

  if (weatherApp.inputState().forecastControlTouch != 0 &&
      (!touchPresent || sample.event == 1)) {
    const uint8_t control = weatherApp.inputState().forecastControlTouch;
    weatherApp.inputState().forecastControlTouch = 0;
    handleForecastControlTap(control);
  }

  if (!touchPresent) {
    weatherApp.inputState().interactionArbiter.releaseContact();
  }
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

void drawApplicationLauncherScreen();

void restoreActiveApplicationScreenAfterWiFiSettings() {
  if (applicationLauncherController.isOpen()) {
    // Keep the launcher in the foreground. If Wi-Fi changed, leave the pending
    // Weather refresh queued until Weather is selected again.
    drawApplicationLauncherScreen();
    return;
  }

  const char* activeId = applicationManager.activeId();
  if (activeId != nullptr && strcmp(activeId, "remote") == 0) {
    // Wi-Fi settings are a platform overlay. Restore the active Remote view,
    // including its last-command feedback, rather than drawing Weather.
    remoteControlApp.refreshDisplay();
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

void handleGesture(GestureCode gesture) {
  unsigned long now = millis();
  if (now - weatherApp.inputState().lastGestureTime < 250UL) return;
  weatherApp.inputState().lastGestureTime = now;

  DEBUG_PRINTF(
    "Navigation gesture accepted: raw=0x%02X; tab=%d; offset=%d\n",
    static_cast<uint8_t>(gesture), weatherApp.viewState().currentTab, weatherApp.viewState().scroll.forecastOffset);

  // These are provisional mappings. Use the raw transition logs to verify
  // physical directions on this particular panel before changing the codes.
  if (gesture == GestureCode::ScreenRight) {
    if (weatherApp.viewState().currentTab == 0) {
      weatherApp.viewState().scroll.forecastOffset = 0;
      animateTabTransition(1, 1);
      if (weatherApp.forecastData().available && weatherApp.forecastData().count > 0) {
        DEBUG_PRINTLN("Action: mapped horizontal-left gesture opened forecast");
      } else {
        // Show the forecast screen even when retrieval failed, so the API
        // error message is visible instead of only a generic unavailable log.
        DEBUG_PRINTF("Action: forecast unavailable; reason: %s\n", weatherApp.forecastData().error.length() ? weatherApp.forecastData().error.c_str() : "No hourly records");
      }
    } else {
      DEBUG_PRINTLN("Action: mapped horizontal-left gesture; already on forecast");
    }
    return;
  }

  if (gesture == GestureCode::ScreenLeft) {
    if (weatherApp.viewState().currentTab == 1) {
      animateTabTransition(0, -1);
      DEBUG_PRINTLN("Action: mapped horizontal-right gesture returned to weather");
    } else {
      DEBUG_PRINTLN("Action: mapped horizontal-right gesture; already on weather");
    }
    return;
  }

  if (weatherApp.viewState().currentTab == 0) {
    if (gesture == GestureCode::ScreenUp) {
      int maxOffset = WeatherScrollState::maximumOffset(WEATHER_METRIC_COUNT, WEATHER_METRICS_VISIBLE);
      if (weatherApp.viewState().scroll.weatherMetricOffset < maxOffset) {
        animateWeatherMetricsScroll(1);
        DEBUG_PRINTF(
          "Action: scrolled current-weather metrics forward; offset=%d\n",
          weatherApp.viewState().scroll.weatherMetricOffset);
      } else {
        DEBUG_PRINTLN("Action: already at last current-weather metric");
      }
    } else if (gesture == GestureCode::ScreenDown) {
      if (weatherApp.viewState().scroll.weatherMetricOffset > 0) {
        animateWeatherMetricsScroll(-1);
        DEBUG_PRINTF(
          "Action: scrolled current-weather metrics backward; offset=%d\n",
          weatherApp.viewState().scroll.weatherMetricOffset);
      } else {
        DEBUG_PRINTLN("Action: already at first current-weather metric");
      }
    } else {
      DEBUG_PRINTLN("Action: vertical gesture ignored on current-weather screen");
    }
    return;
  }

  if (weatherApp.viewState().currentTab == 1 && weatherApp.viewState().forecastGraphView) {
    // Graph movement is handled by coordinate-tracked hold-and-drag. Vertical
    // controller gestures are ignored here; horizontal gestures above still switch tabs.
    DEBUG_PRINTLN("Ignoring legacy vertical gesture in graph mode");
    return;
  }

  if (gesture == GestureCode::ScreenUp) {
    int maxOffset = WeatherScrollState::maximumOffset(weatherApp.forecastData().count, ITEMS_PER_PAGE);
    if (weatherApp.viewState().scroll.forecastOffset < maxOffset) {
      animateForecastScroll(1);
      DEBUG_PRINTF("Action: mapped vertical-up gesture advanced one entry; offset=%d\n", weatherApp.viewState().scroll.forecastOffset);
    } else {
      DEBUG_PRINTLN("Action: already at end of forecast");
    }
    return;
  }

  if (gesture == GestureCode::ScreenDown) {
    if (weatherApp.viewState().scroll.forecastOffset > 0) {
      animateForecastScroll(-1);
      DEBUG_PRINTF("Action: mapped vertical-down gesture moved back one entry; offset=%d\n", weatherApp.viewState().scroll.forecastOffset);
    } else {
      DEBUG_PRINTLN("Action: already at beginning of forecast");
    }
  }
}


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


void processWeatherTouch(const ApplicationInputEvent& input) {
  TouchSample sample = {};
  sample.gesture = input.rawGesture;
  sample.fingerCount = input.touchPresent ? 1 : 0;
  sample.event = input.touchEvent;
  sample.rawX = input.rawX;
  sample.rawY = input.rawY;

  GestureObservation observation = {};
  observation.rawGesture = input.rawGesture;
  observation.previousRawGesture = input.previousRawGesture;
  observation.gesture = static_cast<GestureCode>(input.gestureCode);
  observation.rawGestureChanged = input.rawGestureChanged;
  observation.touchPresent = input.touchPresent;
  observation.touchStarted = input.touchStarted;
  observation.touchReleased = input.touchReleased;
  const GestureCode gesture = observation.gesture;

  // Always log raw transitions in demo mode, including the return to zero.
  if (observation.rawGestureChanged) {
    DEBUG_PRINTF(
      "Touch register transition: 0x%02X -> 0x%02X\n",
      observation.previousRawGesture,
      observation.rawGesture);
  }

  updateTouchDrag(sample, observation);

  // A drag on the metric cards is driven by coordinates. Suppress the
  // controller's completed swipe code so the same motion is not applied twice.
  const unsigned long nowMs = millis();
  const bool metricReleaseGestureSuppressed =
    weatherApp.inputState().suppressMetricGesture &&
    (nowMs - weatherApp.inputState().metricsGestureSuppressionStartedMs < 300UL);
  const bool forecastReleaseGestureSuppressed =
    weatherApp.inputState().suppressForecastGesture &&
    (nowMs - weatherApp.inputState().forecastGestureSuppressionStartedMs < 300UL);
  const bool releaseGestureSuppressed =
    metricReleaseGestureSuppressed || forecastReleaseGestureSuppressed;

  // A graph-originated contact owns its controller gesture even if finger
  // tracking briefly disappears. Clear this latch only after a sustained zero.
  bool graphControllerGestureSuppressed = false;
  if (weatherApp.inputState().suppressGraphControllerGestureAfterTouch) {
    if (gesture == GestureCode::None) {
      if (!weatherApp.inputState().graphGestureQuietPeriodActive) {
        weatherApp.inputState().graphGestureQuietPeriodActive = true;
        weatherApp.inputState().graphGestureQuietStartedMs = nowMs;
      }
      if (nowMs - weatherApp.inputState().graphGestureSuppressionStartedMs >= 450UL &&
          nowMs - weatherApp.inputState().graphGestureQuietStartedMs >= 250UL) {
        weatherApp.inputState().suppressGraphControllerGestureAfterTouch = false;
        weatherApp.inputState().graphGestureQuietPeriodActive = false;
      } else {
        graphControllerGestureSuppressed = true;
      }
    } else {
      weatherApp.inputState().graphGestureQuietPeriodActive = false;
      weatherApp.inputState().graphGestureQuietStartedMs = 0;
      graphControllerGestureSuppressed = true;
      weatherApp.inputState().lastHandledGesture = gesture;
    }
  }

  if (weatherApp.inputState().suppressMetricGesture && !metricReleaseGestureSuppressed) {
    weatherApp.inputState().suppressMetricGesture = false;
  }
  if (weatherApp.inputState().suppressForecastGesture && !forecastReleaseGestureSuppressed) {
    weatherApp.inputState().suppressForecastGesture = false;
  }

  if (weatherApp.inputState().interactionArbiter.suppressesControllerGesture() ||
      graphControllerGestureSuppressed ||
      releaseGestureSuppressed) {
    if (gesture != GestureCode::None) weatherApp.inputState().lastHandledGesture = gesture;
    else weatherApp.inputState().lastHandledGesture = GestureCode::None;
    return;
  }

  if (gesture == GestureCode::None) {
    weatherApp.inputState().lastHandledGesture = GestureCode::None;
    return;
  }

  if (gesture == GestureCode::Unknown) return;
  if (gesture == weatherApp.inputState().lastHandledGesture) return;

  weatherApp.inputState().lastHandledGesture = gesture;
  DEBUG_PRINTF(
    "Touch raw gesture: 0x%02X\n",
    static_cast<uint8_t>(gesture));

  // On the current-weather screen, vertical scrolling must originate inside
  // the metric-card panel. This also gates the old gesture-only fallback used
  // when the buffered canvas is unavailable. Horizontal tab swipes are intact.
  if (weatherApp.viewState().currentTab == 0 &&
      (gesture == GestureCode::ScreenUp || gesture == GestureCode::ScreenDown) &&
      !weatherApp.inputState().metricsGestureStartedInsidePanel) {
    DEBUG_PRINTLN(
      "Ignoring vertical gesture: touch started outside the metrics panel");
    weatherApp.inputState().metricsGestureStartedInsidePanel = false;
    return;
  }

  if (weatherApp.viewState().currentTab == 1 &&
      (gesture == GestureCode::ScreenUp || gesture == GestureCode::ScreenDown) &&
      weatherApp.viewState().forecastGraphView) {
    DEBUG_PRINTLN(
      "Ignoring vertical gesture in graph mode; use a held horizontal drag");
    weatherApp.inputState().forecastGestureStartedInsideViewport = false;
    weatherApp.inputState().metricsGestureStartedInsidePanel = false;
    return;
  }

  if (weatherApp.viewState().currentTab == 1 &&
      (gesture == GestureCode::ScreenUp || gesture == GestureCode::ScreenDown) &&
      !weatherApp.inputState().forecastGestureStartedInsideViewport) {
    DEBUG_PRINTLN(
      "Ignoring vertical forecast gesture started outside the list viewport");
    weatherApp.inputState().forecastGestureStartedInsideViewport = false;
    weatherApp.inputState().metricsGestureStartedInsidePanel = false;
    return;
  }

  handleGesture(gesture);
  weatherApp.inputState().forecastGestureStartedInsideViewport = false;
  weatherApp.inputState().metricsGestureStartedInsidePanel = false;
}

void pollTouch() {
  if (!touchReader.available()) return;

  TouchSample sample;
  if (!touchReader.readSample(sample)) return;
  const GestureObservation observation = gestureRecognizer.update(sample);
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

void weatherAppHandleInput(const ApplicationInputEvent& event) {
  processWeatherTouch(event);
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
void applyPlatformLocationSnapshot() {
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

  Serial.printf(
    "[LOCATION] Snapshot revision %lu: %s (valid=%d, %.5f, %.5f)\n",
    (unsigned long)snapshot.revision,
    LocationService::sourceName(snapshot.source),
    snapshot.valid,
    (double)snapshot.latitude,
    (double)snapshot.longitude);
  if (snapshot.hasAccuracyRadius) {
    Serial.printf(
      "[LOCATION] Accuracy radius: about %.0f m\n",
      (double)snapshot.accuracyRadiusMeters);
  }
}

// Platform-loop coordinator: accept worker messages, publish them to the
// shared snapshot, then start acquisition only when Wi-Fi and the scan resource
// are available. This runs whether the launcher or an app is visible.
void updatePlatformLocation(uint32_t nowMs) {
  if (locationLookupWorker.isReady()) {
    Esp32LocationLookupWorker::Message message = {};
    while (locationLookupWorker.receive(message)) {
      switch (message.type) {
        case Esp32LocationLookupWorker::MessageType::CoordinatesReady:
          // A failed refresh returns configured fallback coordinates. Do not
          // let that erase a previously measured position or its place name.
          if (message.fix.source !=
                LocationSnapshotStore::Source::ConfiguredFallback ||
              !locationSnapshotStore.hasMeasuredFix()) {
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
          }
          // Publish the copyable snapshot before releasing the worker to do
          // optional reverse geocoding. Other apps can read the fix this loop.
          applyPlatformLocationSnapshot();
          locationLookupWorker.acknowledgeCoordinates();
          break;

        case Esp32LocationLookupWorker::MessageType::PlaceNameReady:
          locationSnapshotStore.publishDisplayName(message.displayName);
          break;

        case Esp32LocationLookupWorker::MessageType::Finished:
          locationSnapshotStore.finishAttempt(message.succeeded);
          locationLookupInProgress = false;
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
  policyInput.lookupInProgress = locationLookupInProgress;
  policyInput.wifiScanInProgress =
    wifiNetworkScanner.state() == WiFiNetworkScanner::State::Scanning;
  policyInput.applicationActive =
    applicationManager.activeApplication() != nullptr;
  policyInput.lastAttemptFailed = locationSnapshotStore.lastAttemptFailed();
  policyInput.hasMeasuredFix = locationSnapshotStore.hasMeasuredFix();
  policyInput.measuredFixStale =
    policyInput.hasMeasuredFix &&
    locationSnapshotStore.isStale(
      nowMs, LocationAcquisitionPolicy::RefreshIntervalMs);

  const LocationAcquisitionPolicy::Decision decision =
    locationAcquisitionPolicy.evaluate(policyInput);
  if (!LocationAcquisitionPolicy::isStartDecision(decision)) {
    return;
  }

  // Record accepted and rejected submissions. The Finished message moves the
  // backoff origin to completion time for provider failures/timeouts.
  locationAcquisitionPolicy.noteAttempt(nowMs);
  if (locationLookupWorker.request(
        locationLat,
        locationLon,
        platformGoogleGeolocationApiKey(),
        apiKey)) {
    locationLookupInProgress = true;
    locationSnapshotStore.markResolving();
    applyPlatformLocationSnapshot();
    Serial.println("[LOCATION] Background lookup started.");
  } else {
    // Do not spin on a queue/task rejection. The next bounded retry cadence
    // will give the platform a chance to submit again.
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


bool remoteControlServiceReady() {
  return irTransceiverService.isReady();
}

bool remoteControlSendCommand(uint8_t commandIndex) {
  return irTransceiverService.sendCommand(commandIndex);
}

uint32_t remoteControlMillisNow() {
  return static_cast<uint32_t>(millis());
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
        highlightActive);
    return;
  }

  remoteControlRenderer.updateSelection(
      previousCommandIndex,
      hadPreviousHighlight,
      highlightedCommandIndex,
      highlightActive);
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

  // Full-screen RGB565 buffer used only when changing tabs. This is the
  // largest canvas, so allocate it last and keep instant-switch fallback.
  if (!displayManager.createTabTransitionCanvas(
        displayManager.width(),
        displayManager.height())) {
    DEBUG_PRINTLN("Tab-transition canvas unavailable; tab changes will be instant.");
  } else {
    DEBUG_PRINTF(
      "Tab-transition canvas ready: %d x %d\n",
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

  timeService.begin();
  locationSnapshotStore.initialiseFallback(
    locationLat, locationLon, millis());
  applyPlatformLocationSnapshot();

#if USE_DEMO_WEATHER_DATA
  // Set a repeatable local clock so the header and forecast time labels render
  // during offline UI development. The clock advances normally after setup.
  timeService.setDemoTime(2026, 10, 28, 18, 0, 0);
  DEBUG_PRINTLN("DEMO MODE ENABLED: network and API calls are disabled.");
#endif
  WeatherApp::Hooks weatherHooks;
  weatherHooks.processInput = weatherAppProcessInput;
  weatherHooks.handleInput = weatherAppHandleInput;
  weatherHooks.millisNow = weatherAppMillisNow;
  weatherHooks.connectionPending = weatherAppConnectionPendingForApp;
  weatherHooks.isConnected = weatherAppIsConnected;
  weatherHooks.locationSnapshot = &locationSnapshotStore;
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

  RemoteControlApp::Hooks remoteHooks;
  remoteHooks.serviceReady = remoteControlServiceReady;
  remoteHooks.sendCommand = remoteControlSendCommand;
  remoteHooks.millisNow = remoteControlMillisNow;
  remoteHooks.draw = drawRemoteControlScreen;
  if (!remoteControlApp.configure(remoteHooks)) {
    Serial.println("Remote Control application failed to configure.");
    while (true) delay(1000);
  }

  if (!applicationManager.registerApplication(remoteControlApp)) {
    Serial.println("Remote Control application registration failed.");
    while (true) delay(1000);
  }

  Serial.println("[APP] Registered Weather and Remote Control.");

  // Boot into the platform launcher with no application active. Draw the
  // launcher first, then start the preferred Wi-Fi association asynchronously
  // from the platform layer; ConnectivityManager keeps it advancing in loop().
  if (!openApplicationLauncher()) {
    Serial.println("Application launcher failed to open.");
    while (true) delay(1000);
  }
#if !USE_DEMO_WEATHER_DATA
  if (!locationLookupWorker.begin(locationService)) {
    Serial.println("[LOCATION] Background worker initialisation failed; using configured fallback.");
  } else {
    Serial.println("[LOCATION] Background worker ready.");
    reportHeapSummary("after location worker creation");
  }
#endif
  startWiFiConnection(millis());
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
        locationLookupInProgress));

  updateWiFiSignalIndicator();
  updateWiFiSettings();
  pollTouch();
  updatePlatformLocation(nowMs);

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
  }
  delay(30);
}
