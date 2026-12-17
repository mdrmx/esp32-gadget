# Phase 0 — Data ownership and Phase 1 module-boundary plan

**Status:** Active module-boundary reference. Phase 2 PRs #52–#58 are merged into `main`; PR #58 merge commit is `807c850afb1afb1588a874cb2e0acdc25032c3b3`. The network transport source-boundary runner, Arduino Verify and user-confirmed physical regression passed. Google/IP API-failure fault injection remains deliberately deferred/non-blocking.
**Source inspected:** main branch at PR #58 merge `807c850afb1afb1588a874cb2e0acdc25032c3b3`; the current Phase 3 feature branch adds the Weather scroll-state boundary described below.
**Primary source file:** `weatherDashboard.ino`; the Step 1 baseline inventory retains its original 2026-10-31 source checkpoint and 155 file-scope declaration count.
**Intent:** record the implemented ownership boundaries, the remaining proposed boundaries and a behaviour-preserving extraction sequence. Historical audit findings remain tied to their original source snapshots; later PR outcomes are recorded explicitly below.

## 1. Design constraints from the audit

The first refactor must preserve the working Weather app and fit the confirmed Arduino IDE / ESP32 toolchain.

The evidence points to several hard constraints:

1. The sketch currently has one global namespace, one `setup()`, one `loop()` and one sequential execution path.
2. The 155 inventoried file-scope declarations mix device configuration, hardware objects, location/time state, weather data, input ownership, presentation state and assets.
3. Touch/gesture state alone accounts for 50 declarations. Metric, forecast-list and graph interactions have distinct arbitration and suppression behaviour.
4. Weather services and rendering are coupled: fetch functions write global state and invoke UI feedback, while the Weather renderer can initiate an icon download.
5. Wi-Fi lifecycle, request clients, location and time services are interleaved. HTTPS clients are created by individual functions and currently use `setInsecure()`.
6. Three app-specific canvases request 292,652 bytes and were all verified in PSRAM on the recorded board configuration. The settled startup internal heap was 213,608 bytes free with a largest block of 118,772 bytes; the since-boot low-water mark was 110,532 bytes.
7. The repository has no checked-in automated test project or explicit dependency/build manifest. The verified Arduino IDE workflow and root sketch naming rule must be preserved.
8. The current display, graph and touch behaviour is a hardware-tested product baseline, not disposable prototype code.

The implementation should use explicit ownership and small interfaces. Do not introduce a generic framework, parallel request execution or a new display stack as part of the first extraction.

## 2. Current state ownership

The table groups current global state by who should own it after extraction. Names are representative; use the Step 1 inventory for the complete source-level list.

| Current state / data | Current location and mutation | Intended owner | Boundary rule |
|---|---|---|---|
| Wi-Fi SSID/password and API key pointers | Compile-time macros in local `secrets.h`, surfaced as globals | Device configuration / credential adapter | Secrets remain local and excluded from Git; apps never read credential macros directly |
| `locationLat`, `locationLon`, `locationDisplayName`, `locationCoordinatesResolved` | Written by Google Wi-Fi, IP and reverse-geocode paths; read by weather and forecast requests and header | Location service / location-fix value | Expose a fix with coordinates, source, accuracy and timestamp; consumers do not choose providers |
| `TIME_ZONE_INFO`, time validity and sync timestamps | Time helper functions and `maybeSyncTimeFromAPI()` | Time service | Own system-clock sync policy and UK civil-time conversion; do not own header drawing |
| `locationTimezoneOffset` | Updated from forecast response and used for forecast labels | Weather/forecast data context | Keep provider-local forecast offset distinct from the device's Europe/London system timezone |
| Weather current-condition strings, metrics and availability flags | Written by `fetchWeather()`; forecast page may update UV/rain values; read by Weather renderers | Weather model / repository | Data layer returns a result/model; it does not call drawing functions |
| `ForecastItem forecast[48]`, count and error | Filled by paginated forecast parser; read by list and graph renderers | Forecast model owned by Weather app/service | Preserve capacity and record ordering first; review dynamic `String` allocation only against measured memory |
| `currentTab`, list/graph mode, metric/list/graph offsets | Changed by gesture handlers and screen functions | Weather view state | Keep screen/view navigation out of the shared device scheduler |
| 50 touch/gesture/drag/suppression declarations | Read by `pollTouch()` and mutated by `updateTouchDrag()` / `handleGesture()` | Input reader + Weather interaction controllers | Separate raw sampling, gesture recognition, gesture ownership and view actions; do not collapse all state into one generic gesture object initially |
| `gfx`, SPI bus, dimensions and three canvas pointers | Global hardware objects; canvases allocated/freed in `setup()`; tab transition temporarily swaps global `gfx` | Display manager / render-target owner | Own initialisation, dimensions, buffer lifetime and fallback; render target must not be changed through unscoped global mutation |
| PNG decoder, icon buffer pointer/length and cached icon code | Download/cache function and drawing path | Weather asset cache + renderer | Download/cache replacement must not occur inside a renderer; keep decode and display operations on the display-owning execution path |
| Weather refresh / clock cadence | `WeatherApp` lifecycle shell via injected millis callback | Weather application shell | Own periodic update timing; keep synchronous request sequencing and no overlap until explicit concurrency design |
| UI colours and layout constants | Global constants used by multiple Weather renderers | Theme / Weather view configuration | Keep app-specific layout values in Weather; move only genuinely shared visual tokens into a small shared theme |
| Persistent Wi-Fi profiles | `WiFiProfileStore` + `PreferencesWiFiProfileStorage` on the Phase 2 slice 3 branch | Device credential/profile store | Keep the bounded NVS profile schema and credential lifetime separate from future app-level settings and network-management UI |

## 3. Responsibility boundaries: implemented and planned

These are logical boundaries first. Exact C++ classes and filenames should be chosen only when the first extraction is compiled with the verified Arduino toolchain.

### 3.1 Device composition and runtime

**Owns:** board-level startup order, long-lived platform objects, the main update cadence and active application dispatch in the future.

**Does not own:** weather parsing, location-provider policy, gesture state or individual screen rendering.

For Phase 1, keep `setup()` and `loop()` as the composition root. Do not introduce the Application Manager yet; that belongs to Phase 4 once Weather is an independently bounded application.

### 3.2 Display and render-target management

**Owns:**
- SPI bus and ST7789 initialisation.
- Logical display dimensions and rotation assumptions.
- Canvas allocation, actual memory-region checks, fallback and destruction.
- A stable render-target API for full display and off-screen buffers.

**Does not own:** Weather data, network requests, gesture interpretation or app navigation.

The tab-transition routine currently swaps the global `gfx` pointer while composing output. Replace this with an explicit target or scoped render context when extracting the display boundary. Avoid exposing a mutable global graphics pointer to every module.

The existing canvases are all in PSRAM on the measured board, but they remain Weather-specific buffers today. Do not automatically allocate an equivalent set for each future app. Decide whether buffers are shared, reused on app entry, or allocated per active view only after measuring lifecycle and transition requirements.

### 3.3 Touch input and interaction

Split the existing responsibility into four layers:

1. **CST816 reader:** owns I²C register access and produces a raw `TouchSample`.
2. **Gesture recogniser:** converts samples into typed controller gesture observations and generic contact lifecycle events. PR #31 adds `src/input/GestureRecognizer.h` to track raw-register transitions and touch-present/start/release edges without deciding which view owns the touch or classifying a view-specific drag. Controller-specific numeric codes stay inside this layer.
3. **Interaction ownership/arbitration:** `src/input/InteractionArbiter.h` ([PR #32](https://github.com/mdrmx/esp32-gadget/pull/32)) tracks a single active contact owner and exposes whether a controller gesture must be suppressed to avoid duplicating a coordinate-tracked interaction. Weather still performs the hit-test and selects the owner. Metric/list candidates claim ownership only once vertical drag intent activates; horizontal intent releases a candidate without claiming. Graph and forecast-control contacts retain their existing immediate ownership. Contact release clears ownership. Release grace periods and graph quiet-period timing remain Weather policy.
4. **Scroll calculations:** `src/ui/ScrollController.h` centralises stateless drag-delta application, elastic overscroll resistance, elastic-bound clamping and nearest-step snapping. The caller supplies the maximum position, overscroll cap, resistance divisor and step size. It owns no per-view offset, active drag, release timer, animation or rendering state. Metric cards, forecast list and graph retain separate offsets and lifecycles; graph hold/quick-swipe/point-selection policy remains in Weather.

The Weather app remains responsible for hit regions and the actions associated with its metric/list/graph screens. The graph's hold/drag and selection behaviour is not identical to list scrolling; preserve a graph-specific controller or policy rather than forcing it into the same generic algorithm.

### 3.4 Connectivity and request execution

Keep these as separate responsibilities:

- **Connectivity manager:** network interface availability, Wi-Fi lifecycle, selected transport and reconnect policy. A Wi-Fi backend is sufficient in Phase 1/2; the interface should not encode Wi-Fi-only assumptions.
- **Request executor / HTTP client support:** HTTP/TLS client creation, timeout policy, response status and transport errors. Requests should return data/errors and must not draw loading or error screens.
- **Domain services:** Time, Location and Weather decide which endpoint to call and how to interpret its response; they do not start or stop a network interface.

The initial HTTP request execution remains synchronous and sequential. The current evidence demonstrates blocking but does not justify creating FreeRTOS tasks or concurrent requests yet. A later non-blocking request design must define bounded request ownership, cancellation, response lifetime, memory limits and how results reach the main UI loop.

**Phase 2 connectivity slice 1 — merged in PR #52:** adds `src/services/ConnectivityBackend.h` as a transport-neutral contract, `src/services/ConnectivityManager.h` as the state/timeout owner, and `src/services/WiFiBackend.h` as the ESP32 station adapter. The manager's `connect(nowMs)` starts a connection attempt and returns immediately; `update(nowMs)` polls state, applies the 20-second timeout, detects link loss and mirrors backend/driver background reconnection. Unsigned elapsed-time arithmetic is rollover-safe. The manager does not own or copy credentials; the backend is configured by the composition root and currently borrows the static secrets.h-backed strings. Open-network profiles preserve a null passphrase and pass it directly to `WiFi.begin()`. Both focused strict C++11 host runners pass and include coverage for background reconnect and null-passphrase forwarding.

PR #52 merged into `main` at `bc1948019c31ce466ea97be34f205373d05c7954`. Arduino IDE Verify passed using ESP32 core 3.3.12 / esptool 5.3.1; the application and merged 16 MB flash images were generated. The upload log confirms bootloader, partition table, boot-app image and 1,168,704-byte application image were written and hash-verified, followed by hard reset via RTS. The user confirmed the physical tests passed.

On merged `main` after PR #52, the sketch delegates connection start/status/timeouts to the manager and `loop()` polls it. The PR #52 baseline still uses a temporary synchronous `connectWiFi()` compatibility adapter; that historical limitation is removed by the follow-up branch below.

**Phase 2 connectivity slice 2 — follow-up branch `phase2/02-nonblocking-weather-startup`:** moves connection, location and first-load sequencing into `WeatherApp` states. `WeatherApp::begin()` starts one connection attempt through an injected callback and returns; the platform `loop()` continues to call `ConnectivityManager::update()` followed by `WeatherApp::update()`. While the manager is connecting, Weather continues to run input, time-sync and clock hooks. Once connected or the attempt has failed/timed out, the app advances through location resolution, current weather, forecast, asset preparation and initial rendering. Periodic refresh uses a corresponding connection/current/forecast/render sequence. The sketch no longer defines `connectWiFi()`; current/forecast fetch adapters read the platform's connection state and do not start association attempts. The strict C++11 WeatherApp state/asset harness passed. Arduino IDE Verify/upload passed and the user confirmed all physical regression tests passed on 2026-11-25. PR #53 merged at `7650072bc0ab4e778f97e05519ec475e8f33fba4`.

**Phase 2 connectivity slice 3 — NVS profile foundation (merged PR #54):** adds `src/services/WiFiProfileStore.h` as a portable, fixed-capacity (five profile) store with a versioned little-endian record, CRC32 validation, preferred-profile selection, same-SSID credential replacement and forget semantics. `PreferencesWiFiProfileStorage.h` adapts one NVS blob key. The composition root loads the preferred saved profile before WeatherApp begins, imports compile-time `secrets.h` values only when the NVS record is absent, and copies the chosen credentials into device-lifetime RAM before configuring `WiFiBackend`. Corrupt or unsupported stored records are not overwritten; a valid empty store is respected. Both strict C++11 host suites passed before and after the final review fixes. Arduino IDE Verify, upload/hash verification and hard reset passed on the recorded implementation build. Physical tests confirmed initial connection, reset/reconnect and preserved Weather/Forecast interactions. A decisive source-isolation test temporarily replaced the compiled `secrets.h` Wi-Fi values with invalid credentials; the saved-preferred-profile log appeared and live Google Wi-Fi positioning plus OpenWeather reverse geocoding succeeded, proving live connectivity from the NVS profile. The original local `secrets.h` was restored and normal firmware uploaded. The latest firmware startup after review fixes again reported `[WIFI] Loaded the saved preferred network profile.` All five review comments were answered and resolved. PR #54 merged into `main` at `4ebd4a5469f20677ee8759fc1bc3f2dae531be2b`. This code does not enable NVS/flash encryption.

**Scope limitation:** Wi-Fi association waiting is moved out of the app call stack, but due TimeService / TimeAPI requests, LocationService geolocation, WeatherDataService / HttpRequestClient HTTP/TLS requests and icon asset preparation remain synchronous in their individual hooks/states. PR #57 has merged the Google Wi-Fi scan/BSSID/RSSI/channel policy into `WiFiGeolocationScanner` and ESP32 operations into `Esp32WiFiGeolocationScanBackend`; scanning and provider requests remain synchronous. PR #58 merged the request-client change: `HttpRequestClient` now owns ESP32 `NetworkClientSecure` rather than the `WiFiClientSecure` alias, and Weather icon preparation checks `ConnectivityManager`. This removes the Wi-Fi-specific client alias from the shared request owner but remains ESP32 IP-stack-specific; it does not implement modem AT transport or prove PPP compatibility. Requests and icon preparation remain synchronous.

**PR #36 — shared HTTP request transport (merged):** `src/services/HttpRequestClient.h` owns one synchronous HTTP request session, including `WiFiClientSecure` / `HTTPClient` lifetime, per-request connect and response timeouts, GET/POST operations, headers and response access. TimeService and LocationService use it for their requests; endpoint construction, status/error interpretation, JSON parsing and domain policy remain with those services. Each caller explicitly selects the existing insecure-TLS compatibility flag. PR #36 merged at `2cf68e08ddf7b569ea57777ca12147069f506b26`. The final parser-follow-up Arduino IDE Verify passed on the recorded Waveshare ESP32-S3 FQBN and ESP32 core 3.3.12: 1,151,215 bytes program storage, 97,228 bytes global dynamic memory and 230,452 bytes remaining. The user confirmed Google Wi-Fi positioning, correct clock display, all tested interactions and successful current-weather/hourly-forecast data loading. Weather icon/current/forecast calls remained direct and are the focus of PR #37.

Certificate validation is a separate security decision. Do not carry `setInsecure()` forward as an unexamined platform default.

### 3.5 Location service

**Owns:** Wi-Fi positioning, IP fallback, reverse-geocoding coordination and the resulting location value.

A future location-fix value should contain at least:

- Latitude and longitude.
- Provider/source (GNSS, Google Wi-Fi, IP geolocation, configured fallback).
- Accuracy radius when the provider supplies one.
- Observation/update timestamp.
- A validity indicator.

IP geolocation must remain marked as coarse; it must not be represented as equivalent to Google Wi-Fi or GNSS. Weather and Maps consume the same location value and do not call provider endpoints directly.

**PR #35 — LocationService first slice (merged after physical regression):** `src/services/LocationService.h` owns the existing Google Wi-Fi request, public-IP fallback and OpenWeather reverse-geocoding coordination. It returns a `LocationFix` containing latitude, longitude, source (`GoogleWifi`, `IpGeolocation`, `ConfiguredFallback`; `Gnss` is reserved), optional accuracy radius, monotonic observation time in milliseconds since boot and a coordinate-validity flag. Only Google's supplied radius is reported as accuracy; IP geolocation remains coarse and has no claimed radius. The existing provider order remains Google Wi-Fi → IP → configured coordinates.

Weather supplies the current Wi-Fi-connected state, API keys and configured fallback coordinates. The service reuses the existing Wi-Fi connection and does not manage association. Weather copies the returned fix into the existing coordinate/display state so weather requests, header naming, the OpenWeather reporting-station fallback and forecast timezone handling retain their existing behaviour.
**PR #57 — Google Wi-Fi scan capability (merged):**


### 3.6 Time service

**Owns:** system clock validity, TimeAPI request/sync policy, retry/backoff scheduling and UK timezone configuration.

Keep two concepts distinct:
- Device civil time in `Europe/London`, used by the header clock.
- Forecast/provider timezone offset, used to format provider-local hourly timestamps.

The current implementation stores both concepts in related global state. The extraction must not merge them into one offset or change the displayed forecast times.

**PR #34 — TimeService (merged):** `src/services/TimeService.h` owns the Europe/London timezone/DST configuration, minimum valid system epoch, device-clock validity check, header clock value, TimeAPI request/JSON validation/epoch conversion/system-clock update, and the existing five-minute retry / six-hour resynchronisation policy. Weather supplies the current network-connected state and scheduler time; TimeService does not start or stop Wi-Fi. Header redraw cadence/cache remain Weather presentation state. `locationTimezoneOffset` remains separate in Weather forecast data. PR #36 now routes the TimeAPI request through the shared synchronous `HttpRequestClient`; TimeService retains endpoint construction, response parsing, clock-update policy and retry scheduling. On non-200 HTTP status the service ends the request directly without buffering the discarded error body. PR #34 merged at `b11416b62ff91b7f917f16c8a484d0d2e6b7f02d`; the user confirmed the physical test passed on 2026-11-02, while Arduino IDE Verify remains unconfirmed.

### 3.7 Weather data service and model

**Owns:** current-weather and One Call page requests via `HttpRequestClient`, JSON parsing, sequential forecast pagination, bounded 48-record forecast storage, data validity/error state and the offline demo-data fixture.

**Does not own:** Wi-Fi association/connection lifecycle, LocationService/provider selection, device location coordinates, icon PNG fetching/cache ownership, display calls, Weather screen state or loading/error drawing. The caller supplies API key and selected coordinates; the service does not obtain location or connect Wi-Fi.

**PR #38 — WeatherDataService (merged):** `src/services/WeatherDataService.h` owns current-weather and One Call request/parsing, current/forecast models, forecast pagination, validity/error state and offline demo data. The sketch retains Wi-Fi lifecycle, LocationService/provider selection, location coordinates, icon fetching/cache, loading/error UI, Weather presentation, rendering and input. Temporary sketch-facing references into service-owned models preserve the existing renderers. Merged at `716670c118cec37488cd895117d533a69c31d407` (2026-11-12); the user confirms hardware regression passed. Under the project convention, Verify and upload/boot are treated as passed for merged PRs. PR #40 later moves the persistent view-state fields to a separate app-owned value object.

Initially preserve:
- The existing current-weather fields, update semantics and availability flags.
- The fixed 48-record forecast capacity and duplicate timestamp filtering.
- Partial forecast behaviour if a later page fails after earlier data has been received.
- One Call's provider timezone offset as separate state from the Europe/London device clock.
- The existing current-weather-before-forecast request order and refresh cadence.
- Offline demo-data behaviour, including 24 forecast entries without network access.

On merged `main` after PR #52, the sketch still owns the temporary `connectWiFi()` adapter. On the Phase 2 slice 2 branch, the Weather sketch no longer exposes that helper: `WeatherApp` starts and observes the platform-owned connection manager through injected callbacks. Weather still owns location-provider orchestration and selected coordinates, icon preparation/cache, loading/error decisions, status-message selection and rendering. `StatusScreenRenderer` owns the visual composition of those status screens. Current and forecast jobs remain sequential because they share mutable location/time/UV/rain context; the state machine schedules them as separate stages but does not yet make their HTTP operations asynchronous.

### 3.8 Weather application and views

**Owns:** Weather screen state, active Weather view, presentation layout, metric/list/graph rendering, and the mapping from semantic input to Weather actions. `WeatherViewState` is the persistent state boundary; renderer and interaction policies remain separate owners.

**PR #39 — WeatherApp shell (merged and hardware-validated):** `src/apps/weather/WeatherApp.h` owns begin/update/end lifecycle, startup current-weather-then-forecast coordination, initial render selection, input/time/clock callback orchestration and the existing ten-minute refresh cadence. The sketch supplies fixed function-pointer adapters to its current services and renderers; the shell is independent of Arduino_GFX, Wi-Fi, HTTP and concrete Weather data models. It preserves the existing rendering and platform boundaries while moving application runtime out of the device `loop()`. C++11 host lifecycle checks and user-confirmed Waveshare physical validation passed. PR #39 merged at `3c613363f3b57bebe4245350cc57a3d6aa7a52d6`.

**PR #40 — WeatherViewState (merged and hardware-validated):** `src/apps/weather/WeatherViewState.h` owns the persistent active-tab index, metric offset, forecast-list offset, forecast-graph hour/pixel offsets and List/Graph mode. The sketch retains temporary references under the former global names. `resetScrollablePositions()` preserves the selected tab and forecast mode while returning canonical offsets to zero; `selectForecastMode()` resets both forecast scroll representations before changing mode. The module is plain C++11 with no Arduino, display, input or network dependencies. Host tests pass and the user confirmed physical Waveshare regression before merge; by project convention Verify and upload/boot are recorded as passed. Merged at `266ef646022353dd57bb552fc17a7ba523ad8708`.

**PR #41 — TextRenderer (merged):** `src/ui/TextRenderer.h` owns shared direct/centred text drawing, width/height measurement, bounded two-line wrapping and the centred Weather-line helper. It retains a reference to `DisplayManager` and resolves the active target for each operation, preserving tab-transition composition. The final merged revision includes null-target guards for all public methods and the corrected left clamp for over-wide centred text. Strict C++11 host tests passed. PR #41 merged at `108805abfeb290e0b87b497960acff8e85bc7a3d`; by project convention the merged revision is treated as having passed Arduino Verify, upload/boot and Waveshare regression. The published build figures (1,164,219 bytes program storage; 97,380 bytes global dynamic memory; 230,300 bytes remaining) apply only to the pre-review revision and are not carried forward to the final merge.

**PR #42 — HeaderRenderer (merged at `ba92b8b53da8457caa18bb454f53c0d51ca6687a`):** `src/ui/HeaderRenderer.h` owns the fixed header background, app-title/clock placement, horizontal divider and clock-only redraw region. The active application supplies its title; Weather supplies `Weather`, reads `TimeService`, manages the last-clock cache and supplies theme colours. The renderer uses `TextRenderer` and `DisplayManager::target()`; it owns no Weather/time state, display resources, canvas lifecycle or networking. Focused C++11 host coverage passed for full-header geometry, clock-only repaint, wide clock clamping, null-target handling and transition-canvas routing. Arduino IDE compilation and upload/flash passed on the tested branch revision using ESP32 core 3.3.12 and the recorded 16 MB / OPI PSRAM configuration: 1,164,667 bytes program storage, 97,396 bytes global dynamic memory and 230,284 bytes remaining. The 16 MB image was generated, flash hashes verified and the board hard-reset. The user confirmed successful application boot and full Waveshare physical regression on 2026-11-13; header, clock refresh, transition composition, Weather/Forecast, loading/error and existing interaction behaviour remain preserved. Both repository host scripts passed. These figures belong only to tested firmware revision `af09b7cf8388f60db81bcdce19fc5563d70b7d0c`.

**PR #44 — StatusScreenRenderer (merged at `4a567bef43a07a8f50ecd9deb434c67051104b70`): `src/ui/StatusScreenRenderer.h` owns loading/error screen composition: full-screen background clear, existing header composition through `HeaderRenderer`, and loading/error titles, messages and retry guidance through `TextRenderer`. Weather retains Wi-Fi lifecycle, status/message selection, location resolution, `TimeService` access, clock-cache policy and theme definitions; it supplies these inputs to the renderer. The renderer owns no application/data/service state or display resources and resolves the current `DisplayManager::target()`. All three strict C++11 repository host runners passed: `test-status-screen-renderer.sh`, `test-header-renderer.sh` and `test-text-renderer.sh`. The user confirmed firmware compilation and upload succeeded and all physical Waveshare tests passed with existing interactions preserved. No firmware build/memory figures were supplied.

**PR #45 — ForecastListItemRenderer (merged at `eebbfde0c1ac8fa45f95bc9de50762895656103d`):** `src/ui/ForecastListItemRenderer.h` owns hourly forecast list-card drawing, compact vector condition icons, precipitation percentage formatting/clamping and clipped edge-card rendering. Weather supplies compact time and forecast fields and retains forecast model access, viewport placement/geometry, list/graph mode, scroll state, canvas lifecycle and screen composition. The focused strict C++11 host test passed on macOS (`sh scripts/test-forecast-list-item-renderer.sh` → `ForecastListItemRenderer tests passed.`). The Arduino host stub was extended to cover integer `String` construction and substring `indexOf`; all seven inline review threads were addressed and resolved. Arduino IDE Verify, upload/flash and boot passed on the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM configuration using ESP32 core 3.3.12 and esptool 5.3.1. The user confirmed the complete physical Waveshare regression passed with all existing interactions preserved. For tested firmware code revision `5a916276049bc5e84a0e1ac759b0e5bee2fd3c0e`, build output reports 1,165,831 bytes program storage (37% of the 3 MiB application partition) and 97,420 bytes global dynamic memory (29%), leaving 230,260 bytes. Flash hashes were verified and the board hard-reset.

**PR #46 — WeatherMetricCardRenderer (merged at `f760713ac496fd3db57f55ccd7763f6b98fb92cd`):** `src/ui/WeatherMetricCardRenderer.h` owns the visual composition of one Weather metric card: background, label, consistent value typography/centering and clipped edge drawing. Weather supplies the already-formatted label/value strings plus panel x/y/width and viewport bounds. Weather retains metric selection/formatting (`weatherMetricLabel` / `weatherMetricValue`), visible-row selection, panel layout, scroll/animation policy, canvas lifecycle, transition composition and direct-render fallback. The focused strict C++11 tests passed, including function-like Arduino `min`/`max` macro-collision coverage. The user confirmed Arduino IDE Verify, upload/boot and full physical Waveshare regression passed with all existing interactions preserved. No build-size or memory figures are claimed for this revision.

**PR #47 — WeatherConditionsRenderer (merged at `f983535c52adeaa3cf9e303960bb8c92af5545a6`):** `src/ui/WeatherConditionsRenderer.h` owns only the current-conditions text-stack layout: wrapped description, temperature and feels-like lines. Weather supplies already-formatted strings, measured provider-icon height and a three-colour palette. The renderer uses `TextRenderer` for drawing and measurement and preserves the existing content origin (y=37), centre (x=96), description width (176 px), font sizes and vertical gaps. Weather continues to own icon download/cache/decode, data selection/formatting, header, metric-panel rendering, scroll/animation state, canvas lifecycle, tab indicator and full screen composition. The user confirmed strict C++11 host tests, Arduino Verify, upload/boot and physical Waveshare validation all passed.

Keep metric cards, forecast list cards and graph rendering as distinct responsibilities. Do not combine renderer movement with scroll/touch policy, gesture changes, asset-cache or network changes.

The Weather app consumes platform Display, Input, Location and Time capabilities plus Weather data results. It must not configure Wi-Fi, call HTTP clients or fetch assets from inside drawing functions.

Use small rendering helpers and data-driven components where they reduce actual duplication. Keep graph-specific drawing and interaction separate where the behaviour is materially different.

### 3.9 Asset cache

**Owns:** weather icon identity, PNG-byte validation, download lifecycle, byte-buffer ownership, replacement/freeing and cache status.

The renderer may request an already-available asset or draw a safe fallback. It must not synchronously perform an HTTPS request as a side effect of rendering. Decode/display operations must execute on the display-owning path unless the PNG library is explicitly shown to be safe elsewhere.

**PR #48 — WeatherAssetCache (merged at `e59a8e508670959e99115c33dbff38c200503e9a`):** `src/apps/weather/WeatherAssetCache.h` owns the single cached current-weather PNG, three-character icon-code identity, byte-size/signature validation, buffer ownership and replacement/freeing. The sketch retains the OpenWeather-specific HTTP transport adapter, returning a newly allocated buffer rather than mutating cache state. The optional `WeatherApp::Hooks::prepareWeatherAssets` callback runs after current-weather and forecast retrieval and before drawing only when the selected view is Weather and Weather data is available; Forecast refreshes skip icon preparation. `drawWeather()` only reads a matching cached asset; PNGdec decode and pixel drawing remain on the active display-owning path. The safe no-icon fallback remains when preparation fails. Both strict C++11 host suites passed, both Gemini review threads were resolved, Arduino Verify passed (1,166,523 bytes program storage; 97,428 bytes global dynamic memory; 230,252 bytes remaining), and the user confirmed upload/boot and complete physical Waveshare regression on 2026-11-16.

**PR #49 — ForecastGraphRenderer (merged into `main` at `90311b142993465c37c6460b2a79ff56ac136c25`):** `src/ui/ForecastGraphRenderer.h` owns graph-only visual composition: grid lines, temperature curve and point markers, condition icons (reusing `ForecastListItemRenderer`), compact temperature/time labels and precipitation bars/labels. The sketch supplies a callback-backed item reader referencing the existing forecast model, plus target, display width, origin and already-clamped scroll position. The renderer neither copies the forecast model nor mutates scroll state. Weather retains data ownership, graph offsets/clamping, point/hold/quick-swipe/touch policy, animation, canvas redraw/flush/fallback, controls and full screen composition. The focused strict C++11 host test passed on 2026-11-17 (`ForecastGraphRenderer tests passed.`). Arduino IDE Verify also passed on 2026-11-17 with ESP32 core 3.3.12 / esptool 5.3.1 and the recorded 16 MB / OPI PSRAM FQBN: 1,166,767 bytes program storage (37% of the 3 MiB app partition), 97,444 bytes dynamic/global memory (29%), leaving 230,236 bytes. The user confirmed firmware upload/boot and the complete physical Waveshare graph/List/Weather regression passed on 2026-11-17; existing interactions were reported working. PR #49 has no known outstanding implementation or validation items and is merged into `main`.

**PR #50 — WeatherMetricsViewportRenderer (merged into `main` at `9bcddc503ab6a0d1eb15b1d32ecba9c255db80ca`):** adds `src/ui/WeatherMetricsViewportRenderer.h` to compose visible Weather metric rows. It bounds the base row offset, selects visible rows plus neighbouring partial rows, positions each card, fills the viewport background and delegates card drawing/clipping to `WeatherMetricCardRenderer`. Weather supplies formatted items one at a time through a callback; metric labels/values and selection remain in the sketch. Weather retains render-target selection, canvas clear/flush/fallback lifecycle, panel geometry, scroll positions, drag/snap animation, tab-transition composition and full Weather screen. The renderer adds no metric-data copy or persistent row buffer and reuses one `Item` (and its Arduino `String` buffers) across the row loop. The strict C++11 repository runner passed; Arduino Verify passed on ESP32 core 3.3.12 and the recorded Waveshare FQBN (1,167,163 bytes program storage; 97,444 bytes dynamic/global memory; 230,236 bytes remaining). The user confirmed upload/boot and complete physical Waveshare metric viewport regression with all existing interactions preserved. PR #50 is merged with no known outstanding implementation or validation items.

**PR #51 — ForecastListViewportRenderer (merged and validated in `main` at `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276`):** adds `src/ui/ForecastListViewportRenderer.h` to own Forecast List-mode viewport composition only. Its buffered path bounds the base offset, selects visible rows plus the preceding/following partial-row candidates, positions each item and delegates clipping/drawing to `ForecastListItemRenderer`. Its settled direct-display fallback preserves the existing no-canvas / tab-transition behaviour by drawing only the settled rows. The sketch supplies one existing `ForecastItem` at a time through a callback and retains forecast model ownership, compact-time formatting, List/Graph selection, scroll positions/clamping, touch/gesture/animation policy, canvas selection/clear/flush, graph rendering, controls/footer and full screen/transition composition. The implementation reuses one `ForecastListItemRenderer::Item` and its `String` buffers across each visible-row pass. The strict C++11 runner (`sh scripts/test-forecast-list-viewport-renderer.sh`) passed on merged `main`; the companion metrics viewport runner also passed. Arduino IDE Verify, firmware upload/boot and physical Waveshare regression were subsequently confirmed by the user on 2026-11-25. Latest Verify footprint: 1,167,139 bytes program storage (37%), 97,444 bytes global dynamic memory (29%), 230,236 bytes remaining. The log reused cached objects and completed linking/image generation. These figures are compile-time footprint, not a new runtime heap/PSRAM snapshot. Keep this extraction separate from Graph drawing and all list scrolling/touch policy.

## 4. Genuine reuse versus lookalike code

| Area | Audit conclusion | Phase 1–3 treatment |
|---|---|---|
| Metric and forecast-list scrolling | Both use coordinate drags, bounds, overscroll and release snapping, but have distinct hit regions and state | Extract common scroll mathematics only after preserving separate view interaction state |
| Forecast graph interaction | Has hold timing, point selection, horizontal graph translation, quick-swipe handling and suppression | Keep graph-specific policy; share only lower-level helpers where proven |
| Text and layout helpers | Shared drawing utilities are genuinely reused | Move only after renderer/display target ownership is stable |
| Current and forecast API calls | Both build URL, use HTTPS, parse JSON and report errors, but return different domain data and pagination semantics | Share transport/request execution, not domain parsing |
| Wi-Fi positioning and IP geolocation | Both resolve a location, but use different data and confidence | Share a LocationFix result model and provider orchestration, not provider request logic |
| Header clock and forecast time labels | Both format time, but one uses device UK time and the other provider-local forecast offset | Share low-level formatting utilities only; keep timezone semantics separate |
| Header, tabs and transition rendering | Related visuals, but tab transition uses a separate off-screen composition path | Extract common theme/layout tokens first; do not force one generic screen renderer |

## 5. Proposed source organisation

Keep `weatherDashboard.ino` at the sketch root and retain the `weatherDashboard` local sketch-folder name required by the recorded Arduino workflow. A possible initial organisation is:

```text
weatherDashboard/
├── weatherDashboard.ino          # composition root: setup() / loop()
├── secrets.h                      # local only, ignored
├── secrets.example.h
├── src/
│   ├── core/
│   │   ├── DeviceConfig.h
│   │   └── AppRuntime.h            # only if a real composition need exists
│   ├── hardware/
│   │   ├── DisplayManager.h
│   │   └── Cst816Reader.h
│   ├── input/
│   │   ├── TouchSample.h
│   │   ├── GestureRecognizer.h
│   │   └── ScrollController.h
│   ├── services/
│   │   ├── ConnectivityManager.h
│   │   ├── HttpRequestClient.h
│   │   ├── LocationService.h
│   │   └── TimeService.h
│   └── apps/
│       └── weather/
│           ├── WeatherModels.h
│           ├── WeatherService.h
│           ├── WeatherAssetCache.h
│           ├── WeatherApp.h
│           ├── WeatherViewState.h
│           └── WeatherViews.h
└── docs/
```

This is a candidate, not a mandate to create all files at once. Validate Arduino IDE handling of the proposed `src/` layout with a tiny compile-only spike before moving production functions. Do not add empty modules or reorganise the whole sketch in one PR.

## 6. Recommended extraction sequence

Each item should be its own reviewable PR and keep runtime behaviour unchanged unless a specific change is separately agreed.

1. **Build/layout spike and value types.** The Arduino `src/` compile/link spike has passed. The first real value-type extraction, [PR #27](https://github.com/mdrmx/esp32-gadget/pull/27), moved the data-only `TouchSample` into `src/input/TouchSample.h`. It passed compilation, upload and physical input regression on the Waveshare board and is merged into `main`.
2. **Display ownership.** Encapsulate ST7789 initialisation, logical dimensions, canvas allocation/lifetime/fallback and render-target selection. [PR #28](https://github.com/mdrmx/esp32-gadget/pull/28) implements this boundary in `src/hardware/DisplayManager.h`; Weather drawing and interaction remain in the sketch. The initial extraction and subsequent resource-lifecycle review fixes have both passed compilation, upload and physical display/input regression on the Waveshare board. Exact post-change heap figures were not supplied, so the numeric comparison with the Phase 0 memory profile remains unrecorded.
3. **Raw touch reader.** [PR #29](https://github.com/mdrmx/esp32-gadget/pull/29) moves CST816 I2C setup, presence probing and six-byte raw sample decoding into `src/hardware/Cst816Reader.h`. The Weather polling loop delegates to the reader; coordinate conversion, gesture codes, interaction state and suppression remain in the sketch. PR #29 is merged at `5ee7ce7d1a42e31d275cc7fa2e2899544d6d9a42`. After the review fixes, the user confirmed successful compilation, upload and physical input regression on the Waveshare board. Review follow-ups add an optional `begin(bool initBus = true)` bus-initialisation switch and use `size_t` for the `requestFrom()` result.
4. **Gesture/interaction separation.** Extract gesture recognition and ownership incrementally. Retain the distinct metric, forecast-list and graph interaction states; test after each movement. **PR #30 — typed gesture codes (merged):** adds `src/input/GestureCode.h` with a pure raw-byte decoder and replaces the sketch's integer gesture constants and handled-gesture state with `GestureCode`. The raw CST816 byte is retained for transition logs; values `0x00`–`0x04` retain their existing meaning and other values map to `Unknown`. The user reports that the latest code was run and tested and all gestures remain intact.

   **PR #31 — controller-level gesture recognition (merged):** adds `src/input/GestureRecognizer.h`. It converts a `TouchSample` into a `GestureObservation` containing the raw value, typed gesture, raw-register transition information and touch-present/start/release edges. It replaces the sketch's `previousRawGesture` and `touchSampleWasDown` tracking and supplies the observation to `updateTouchDrag()`. Arduino IDE Verify passed with 1,149,427 bytes program storage and 97,212 bytes global dynamic memory; the user confirmed upload and physical regression. The review cleanup was committed, replied to and resolved.

   **PR #32 — interaction ownership/arbitration (merged):** adds `src/input/InteractionArbiter.h` with one enum-backed active owner: metric panel, forecast list, graph or forecast control. The sketch chooses the owner using its existing hit regions and intent thresholds. Metric/list candidates remain unclaimed until vertical drag intent activates; horizontal candidates remain available to tab navigation. Graph/control contacts claim immediately, matching the previous suppression conditions. The arbiter replaces the active-interaction OR list in `pollTouch()`; Weather retains release grace timing and the graph quiet-period suppression latch. No dynamic allocation is introduced. Arduino Verify passed with 1,149,179 bytes program storage and 97,212 bytes global dynamic memory; the user confirmed upload/boot and physical regression. Merged at `343eb7ed0120d947990cab48cec0c688177f4ec5`.
5. **Scroll mechanics (PR #33 merged):** `src/ui/ScrollController.h` extracts only stateless drag-delta, elastic-resistance, elastic-bound and nearest-step snap calculations. Weather supplies its existing 20 px overscroll cap, resistance divisor 3, maximum positions and per-view step sizes. Per-view offsets, drag lifecycles, release timers, animation and rendering remain separate. Graph hold timing, quick-swipe classification, point selection and horizontal paging remain graph-specific Weather policy. Compile-time assertions, a standalone C++14 header compile, Arduino IDE Verify, upload/boot and physical metric-card, forecast-list and graph scroll regression passed; the user confirmed the firmware and interactions on 2026-11-02. Merged at `4f3aeae4713b8c6252266112e476a9e50cb86c52`. Do not turn this into a generic UI scrolling framework.
6. **Time and location boundaries:** PR #34 extracts `TimeService` and is merged. PR #35 extracts `LocationService` and is merged, preserving Google Wi-Fi → IP → configured-coordinate priority and returning a source/accuracy/observation-time/validity-bearing fix. The user confirmed the physical regression passed on 2026-11-02.
7. **Network request support and Weather data.** **PR #36 — shared HTTP transport (merged)** routes TimeService and LocationService through `HttpRequestClient`. **PR #37 — remaining Weather HTTP calls (merged at `65b3019ef6ae5a89ba25591430532bf646e3e51e`)** routes icon/current/One Call requests through the shared transport; Verify, upload and full physical regression passed. **PR #38 — WeatherDataService (merged at `716670c118cec37488cd895117d533a69c31d407`)** moves current-weather/forecast request parsing, pagination, error/validity state and bounded models into `src/services/WeatherDataService.h`. The sketch retains Wi-Fi lifecycle, location selection, coordinates, icons/cache, rendering and interaction. A compatibility facade keeps renderers stable. Review fixes include a bounded 240-byte error preview, unused alias removal, first-valid-hour UV/rain semantics and service ownership of forecast-unavailable state. The user confirms PR #38 hardware regression passed; Verify and upload/boot are treated as passed under the project convention. Keep requests synchronous and sequential; preserve current-before-forecast order, provider-local timezone, partial-data behaviour and 48-record cap.
8. **Weather application/views and asset cache.** PR #39 starts the WeatherApp lifecycle shell; PR #40 extracts persistent view state. PR #41 establishes the first shared text-rendering primitive, with target routing delegated to DisplayManager. The incremental renderer sequence through PR #51 is now complete and validated: individual Weather components, graph composition, Weather metrics viewport composition and Forecast List viewport composition each have focused ownership boundaries. Graph rendering/interaction and List/metric scrolling/touch policy remain separate; do not combine them into a generic renderer.
9. **Application Manager.** Defer until Phase 4. Phase 1 should leave Weather as the only application.

The exact ordering of steps 2–8 may be refined when the first compile spike reveals the least disruptive Arduino source layout. Do not begin Phase 2 cellular or Phase 4 app lifecycle work early.

## 7. Decisions and non-goals

The audit does not establish enough evidence to decide the following yet:

- FreeRTOS task versus cooperative state machine for future asynchronous requests.
- Cellular modem SKU, AT versus PPP mode, power arrangement or GNSS integration.
- Final persistent Wi-Fi profile schema or settings UI.
- Shared versus per-app canvas reuse policy after multiple applications exist.
- TLS certificate trust store and certificate-validation approach.
- Whether every scroll path can use one implementation.

Non-goals for the first refactor:
- No UI redesign or feature additions.
- No simultaneous weather and forecast fetching.
- No broad gesture rewrite.
- No new general-purpose UI framework.
- No unconditional large buffer allocation for future apps.
- No commitment to a cellular transport implementation before hardware is selected.

## 8. Phase 1 acceptance and ongoing checks

Phase 1 has started. The agreed ownership plan and regression checklist are the working baseline for each extraction PR.

- [x] The Arduino `src/` layout compile/link spike passed under the recorded IDE and FQBN; see [the compile spike record](PHASE0_ARDUINO_SRC_LAYOUT_SPIKE.md).
- [x] The Step 4 diagnostic touch-gap reporting caveat is retained in the permanent audit and memory profile. The 31 ms full-refresh result is not treated as an acceptance measurement.
- [x] PR #27 — `TouchSample` value-type extraction compiled, uploaded and passed physical input regression before merge.
- [x] PR #28 display ownership extraction and resource-lifecycle review fixes compiled, uploaded and passed the reported physical display/input regression.
- [ ] Record the post-change canvas memory-region and internal-heap figures for PR #28 against the Phase 0 memory profile when those diagnostic readings are available.
- [x] PR #29 — CST816 reader extraction compiled, uploaded and passed the user's full physical input regression after the review fixes. Gesture mapping, raw-to-screen conversion, drag behaviour and suppression remain unchanged.
- [x] PR #30 — typed `GestureCode` decoder merged; the user reports the latest code was run and tested and all gestures remain intact.
- [x] PR #31 — Arduino IDE Verify passed on 2026-11-02 with the recorded ESP32-S3 FQBN and ESP32 core 3.3.12. Build uses 1,149,427 bytes program storage (36% of 3 MiB) and 97,212 bytes global dynamic memory (29% of 327,680 bytes).
- [x] PR #31 — upload and physical regression passed, as confirmed by the user. Raw register transitions, touch-start/release edges, gesture values and existing metric/list/graph interactions and suppression were included in the reported regression.
- [x] PR #31 review follow-up — removed the unused `rawGesture` local in the production configuration; debug logging uses `observation.rawGesture` directly. Review comment replied to and resolved.
- [x] PR #32 — Arduino Verify using the exact recorded FQBN and ESP32 core 3.3.12. Build uses 1,149,179 bytes program storage (36% of 3 MiB) and 97,212 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,468 bytes; ESP32-S3 image generation completed successfully.
- [x] PR #32 — upload to the Waveshare ESP32-S3 Touch LCD 2 and confirm normal boot, as reported by the user.
- [x] PR #32 — physical metric/list candidate, vertical ownership, horizontal release, graph/quick-swipe, selector tap/cancel, controller-gesture suppression and fresh-contact regression passed, as confirmed by the user.
- [x] PR #33 — the stateless scroll-math helper compiles independently under C++14 and its compile-time checks cover drag direction/zero movement, overscroll resistance and caps, elastic bounds, nearest-step rounding, final bounds and graph spacing.
- [x] PR #33 — host-side parity comparison against the previous arithmetic passed 294,063 cases across metric/list/graph step sizes, scroll bounds, overscroll ranges and drag-coordinate deltas.
- [x] PR #33 — Arduino IDE Verify using Arduino IDE 2.3.10, the recorded ESP32-S3 FQBN and ESP32 core 3.3.12; passed as confirmed by the user on 2026-11-02.
- [x] PR #33 — upload/boot and physical metric-card, forecast-list and graph scroll regression on the Waveshare ESP32-S3 Touch LCD 2; passed as confirmed by the user on 2026-11-02.
- [ ] PR #34 — Arduino IDE Verify was not separately confirmed in the PR record; retain this as an evidence gap. The user-confirmed physical TimeService test on 2026-11-02 passed.
- [x] PR #36 — Arduino IDE Verify passed on 2026-11-02 with the exact recorded Waveshare ESP32-S3 FQBN and ESP32 core 3.3.12: 1,151,199 bytes program storage (36% of 3 MiB app partition), 97,228 bytes global dynamic memory (29% of 327,680 bytes), 230,452 bytes remaining; ESP32-S3 image generation succeeded.
- [x] PR #36 — firmware upload/boot and physical time/location regression passed as recorded in the roadmap: Google Wi-Fi positioning, IP fallback/reverse-geocoded place, correct local clock, current-weather/hourly-forecast loading and tested interactions were confirmed by the user. The final Verify figures are 1,151,215 bytes program storage, 97,228 bytes global dynamic memory and 230,452 bytes remaining.
- [x] PR #50 — `WeatherMetricsViewportRenderer` strict C++11 host runner, Arduino Verify, upload/boot and physical Waveshare regression passed.
- [x] PR #51 — `ForecastListViewportRenderer` strict C++11 host runner, Arduino Verify, upload/boot and physical Waveshare regression passed.
- [ ] Each subsequent extraction PR documents its scope, behaviour-preservation checks, expected memory impact and rollback point.

Phase 1 acceptance remains broader than the completed renderer PRs: firmware compiles and runs on the existing board, Weather behaviour is unchanged, regression checks pass, credentials stay untracked and memory use is compared against the Phase 0 profile. PR #50 and PR #51 are now validated. The 2026-11-25 program/global-memory figures are compile-time footprint only; no post-extraction runtime heap/largest-block/PSRAM snapshot is recorded.

 
## Current Phase 2 network request boundary (2026-11-26)

PR #58 is merged into `main` at `807c850afb1afb1588a874cb2e0acdc25032c3b3`. Its implementation makes two targeted changes:

- `HttpRequestClient` owns `NetworkClientSecure` rather than the `WiFiClientSecure` alias. The ESP32 HTTPClient API accepts the `NetworkClient&` interface. This is a more accurate boundary for the ESP32 IP network stack, not an arbitrary modem abstraction.
- Weather icon preparation gates on `ConnectivityManager.isConnected()`, matching TimeService and LocationService's caller-supplied connection-state model. Wi-Fi RSSI, scan, profile and configuration APIs remain legitimate platform-specific responsibilities in the sketch/adapters.

The source guard `sh scripts/test-network-transport-boundary.sh` passed, Arduino IDE Verify passed on ESP32-S3 / core 3.3.12, and the user confirmed all physical regression tests passed. The change remains synchronous and retains the existing insecure-TLS compatibility policy. A future cellular decision must distinguish a modem with an ESP32-routed IP interface (validate PPP/socket integration) from a modem providing AT-command HTTP/TLS (add a separate transport adapter). No cellular compatibility is claimed here.

## Current Phase 3 shared scroll-range boundary (2026-11-26)

**Branch:** `phase3/02-shared-scroll-range-calculation`  
**Base:** merged PR #59 at `429d4c1662243ffa1019dfe096763331711e3889`  
**Intent:** reconcile the shared scroll range against metric, list and graph content bounds without moving independent view state or interaction policy.

- `WeatherScrollState` owns canonical metric, Forecast List and Forecast Graph offsets and resolves renderer-facing viewport positions for metric/list scrolling.
- `WeatherViewState` keeps tab selection and forecast presentation mode; it composes the scroll state without taking ownership of gesture handling.
- `ScrollController` remains stateless and owns drag-delta, elastic-resistance/bounds and snap calculations.
- `WeatherScrollState::maximumScrollPixels(itemCount, visibleCount, pixelsPerItem)` centralises the maximum pixel extent from the item range and per-item spacing.
- The Weather sketch uses the same `WeatherScrollState::maximumOffset` and `maximumScrollPixels` calculations for metric cards, Forecast List and Forecast Graph. Content counts, visible counts, spacing and canonical offsets remain view-specific.
- Weather retains hit-testing, touch ownership, intent thresholds, per-view drag state, redraw throttling, release suppression, snap-animation timing, graph hold/quick-swipe/point-selection and canvas/display lifecycle.
- Host coverage in `sh scripts/test-weather-scroll-state.sh` now includes maximum pixel-range behaviour for exact-fit/short content, one extra item, invalid spacing and a configuration sweep against `maximumOffset * pixelsPerItem`.

PR #60's full-repository `sh scripts/test-weather-scroll-state.sh` runner passed on 2026-11-26. Arduino IDE Verify, upload and flash hash verification passed on the Waveshare ESP32-S3 Touch LCD 2 using ESP32 core 3.3.12 / esptool 5.3.1. Build footprint: 1,203,471 bytes program storage (38% of the 3,145,728-byte app partition), 100,748 bytes global dynamic memory (30% of 327,680 bytes), and 226,932 bytes remaining. The user confirmed all hardware and physical regression tests passed. The change is arithmetic-only and does not move touch, gesture, snap, animation or rendering policy. PR #60 was merged into `main` at `4b70e154698f7266e43b0029b238484fcf607b76`; its two inline review threads were resolved before merge. Runtime heap/largest-block/PSRAM measurement remains a separate outstanding item.

## Current Phase 3 UI selector boundary (2026-11-26)

**Branch:** `phase3/03-forecast-mode-selector-renderer`  
**Base:** PR #60 merge `4b70e154698f7266e43b0029b238484fcf607b76`  
**Intent:** move the remaining Forecast List/Graph selector drawing out of the sketch without moving mode state or touch policy.

- `ForecastModeSelectorRenderer` owns the selector track, active segment, fixed geometry and selected/unselected label colours.
- Weather supplies the `List` / `Graph` mode and retains the view state, screen composition, touch hit-testing and gesture handling.
- The selector continues to redraw after the viewport composition, preserving the existing layering where the viewport canvas can overlap the control strip.
- The UI audit found card/list/header/text/status/loading/error composition already has focused renderer boundaries. Wi-Fi manager button drawing remains local; it has no independent second consumer and does not currently warrant a generic button framework.
- The checked-in `sh scripts/test-forecast-mode-selector-renderer.sh` runner passed in the full repository checkout under strict C++11. It covers both selected modes, geometry, text positions/colours, no-target safety and DisplayManager transition-canvas routing.
- Arduino IDE Verify, firmware upload and flash hash verification passed on the Waveshare ESP32-S3 Touch LCD 2 with the recorded ESP32-S3 FQBN, ESP32 core 3.3.12 and esptool 5.3.1. Build footprint: 1,203,887 bytes program storage, 100,764 bytes global dynamic memory, 226,916 bytes remaining.
- The user confirmed the full physical regression passed: Forecast List/Graph switching, selector redraw after viewport/canvas frames, tab transitions, buttons and existing touch/gesture/scroll interactions. A transient touch interruption cleared after a board reboot and reflash; no persistent firmware regression remained. Temporary diagnostic instrumentation was removed after diagnosis.



## Phase 4 — Application lifecycle manager (first slice)

The first Phase 4 slice on `phase4/01-application-manager-lifecycle` adds `src/apps/Application.h` and `src/apps/ApplicationManager.h`. The manager stores up to four non-owning application references in a fixed-size array and introduces no dynamic allocation. It owns only registration and active-app lifecycle dispatch; display, touch, connectivity, location, time, storage, and renderers remain owned by the platform composition root.

`WeatherApp` implements the shared `Application` contract. The sketch configures its existing platform hooks, registers it, starts it by the stable `weather` id, and calls `ApplicationManager::update()` from the normal loop. The manager updates only the active app. Switching first validates the target, ends the old app, then starts the target; if startup fails it attempts to restore the previous app. `WeatherApp::end()` stops app-owned update work while retaining its injected callbacks for a subsequent `begin()`; shared Weather data, view state and cache objects are not destroyed by the manager. Re-entry starts the Weather startup path again.

The strict C++11 runner is `sh scripts/test-application-manager.sh`. It covers bounded registration, duplicate/invalid ids, start/idempotency, active-only update, switch/stop, failed-start restoration, and Weather manager integration. Launcher UI, a second application, remaining sketch-state migration and physical app-switch validation are intentionally deferred to later Phase 4 slices.

## 2026-12-17 update — current platform location implementation

The provider/source descriptions above originated in the Phase 0 boundary plan and describe the earlier Google/IP implementation. The current implementation has since advanced:

- PR #77 merged the platform-neutral NMEA parser; PR #78 merged bounded one-shot/tracking demand contracts; PR #79 merged the WPI430 Serial1 adapter/provider.
- PR #80 implements typed GGA/GSA metadata and time-aware arbitration. Current overall priority is fresh GNSS, then Google Wi-Fi, then IP geolocation, then configured fallback. The network worker's internal Google Wi-Fi → IP → configured-fallback sequence remains unchanged.
- GGA and GSA metadata have separate monotonic observation timestamps. DOP is geometry information, not a metre-based accuracy radius.
- Reverse-geocoded place names are tied to the exact originating fix; a place name is ignored when its source/timestamp no longer matches the selected snapshot.
- The integrated outdoor runtime test on 2026-12-17 produced 53.528735, -2.267590, user-verified to approximately 2–3 m of ground truth. PR #80's host CI passed all 16 strict C++11 stages. Arduino Verify and further fix-loss/fallback/reacquisition device validation remain outstanding.

See [GNSS Hardware Validation](GNSS_HARDWARE_VALIDATION.md) and [Phase 4 Location Coordination](PHASE4_LOCATION_COORDINATION.md) for the current acceptance evidence and implementation contract.
