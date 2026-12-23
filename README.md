# ESP32 Gadget

A Weather-first ESP32-S3 touch-device project, being incrementally refactored into a small application platform for the Waveshare ESP32-S3 Touch LCD 2.

## Product architecture

The **ESP32 Gadget** is the user's portable personal skeleton key and privileged personal controller. It remains independent in its personal domain. For home-scoped devices registered with the Home Portal, the Gadget is a client: it sends commands to the Pi and reads the Pi's shared home state rather than controlling those devices through a competing direct route.

The **Raspberry Pi Home Portal** is the brain and authoritative coordinator for the home. It owns the home-device registry, command handling, shared home state and future home automations. Its official Raspberry Pi touchscreen is the definitive household interface for the family, including use independent of the Gadget. Changes from the household UI, the Gadget or device-originated observations are reconciled into one Pi-owned home model and distributed to connected clients. The separate [Home Portal project](https://github.com/mdrmx/home-portal) now has its Express/SQLite API, state and command model, authenticated event stream and household kiosk deployed on the Pi. Its API remains loopback-bound; the Gadget's Home/Smart Home client and secure network access path remain to be built.

**Current Gadget hardware/power baseline:** Waveshare ESP32-S3 Touch LCD 2, with the reported 2,000mAh single-cell battery connected directly to the board's 3.7V MX1.25 battery connector. The Adafruit PowerBoost 1000C is no longer used. The board provides its own battery charging/power circuitry; see the [Device UX and Power Management plan](docs/DEVICE_UX_POWER_MANAGEMENT.md) before changing or measuring the power path.

At home, the Gadget reaches the same Home API over the LAN. Away from home, it must reach that same API through a secure authenticated remote-access path; the Home API is not to be exposed directly to the public internet. The intended first home-device integration is the existing boiler/thermostat system via the CC1101 attached to the already-owned Raspberry Pi 3B+, but Phase 6 is currently paused by user direction.

See [Personal Gadget and Home Portal Architecture](docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md) for the agreed authority, security, routing and implementation boundaries.

## Current workstream status

**Phase 6 — Raspberry Pi Home Portal and boiler integration: PAUSED BY USER DIRECTION.** The Home Portal foundation and household kiosk remain deployed on the Raspberry Pi, but the CC1101 boiler investigation, boiler adapter, Gadget Home client and secure LAN/remote access work are on hold. Do not resume Phase 6 until the user explicitly reopens it.

**Active workstream — Device UX and Power Management:** Steps 1–5 are now implemented and merged. PR #86 provides manual brightness, inactivity blackout and tap-to-wake; the user confirmed full physical acceptance and the Arduino-ESP32 3.3.12 upload/hash-verification log is recorded. PR #87 adds photoresistor-based adaptive brightness using a non-blocking 21-sample burst, 1/16 EMA, five-point target deadband and one-point-per-150ms output slew. Automatic brightness defaults are 5–95%, with 415/3500 ADC dark/bright calibration. All 24 strict C++11 host stages passed in [workflow 51033122276](https://github.com/mdrmx/esp32-gadget/actions/runs/51033122276); the user accepted the smoothing. The final 5% dark-floor physical check remains a separate follow-up. Settings and persistent preferences plus global typography are complete as the MVP in [merged PR #88](https://github.com/mdrmx/esp32-gadget/pull/88), merge commit `7aadf56cdef1a75907309ad70d50e2c10a18e14c`. The eight-slot app manager/launcher, CRC-checked device-settings NVS record, incremental Settings redraw, direct Network-tab Wi-Fi entry and persisted Small/Standard/Large typefaces are in main. Standard uses 5×7; Small and Large use 4×6 and 6×8 variants. All strict C++11 host stages passed in [workflow #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445), and the user accepted the Settings MVP. **Step 6 — Battery monitoring/header indicator is in progress in [PR #89](https://github.com/mdrmx/esp32-gadget/pull/89).** The branch adds a non-blocking GPIO5 calibrated-millivolt reader, nominal ×3 cell-voltage conversion, a filtered provisional percentage and an independent shared-header indicator. The strict C++11 host suite passed in [workflow #473](https://github.com/mdrmx/esp32-gadget/actions/runs/51203437596). GPIO18 charging detection remains disabled pending electrical level/polarity verification; Arduino Verify/upload and multimeter/physical acceptance remain outstanding. See [Device UX and Power Management](docs/DEVICE_UX_POWER_MANAGEMENT.md). Phase 6 remains paused, NFC remains deferred, Phase 10 remains user-triggered and parked; Phase 1 structural/memory follow-ups and Phase 2 hardening remain separate.

## Deferred investigation — LoRa companion ecosystem

[Phase 10 — LoRa companion ecosystem investigation](docs/LORA_COMPANION_ECOSYSTEM_INVESTIGATION.md) is a low-priority, user-triggered investigation. Its proposed architecture keeps all text, location, SOS and device data on LoRa, while voice automatically selects among local BLE-discovered Wi-Fi, cellular IP PTT and a separately authorised direct-radio fallback. End-to-end group privacy and festival spectrum coexistence are explicit requirements. The detailed proposal is in [Companion Voice Transport Architecture](docs/COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md). It remains parked: no hardware, protocol, server or implementation has been selected.

**IR validation status:** PR #85 moved the transmitter from GPIO18 to GPIO17 to reserve GPIO18 for the V2 charge-status signal. The user has moved the emitter wire and loaded the firmware; the device appears to run normally. IR transmission has not yet been tested and is deliberately deferred to a dedicated future hardware regression. Keep the camera connector empty while GPIO17 is used for IR TX.

The Maps raster/viewport MVP is complete on main through PRs [#82](https://github.com/mdrmx/esp32-gadget/pull/82), [#83](https://github.com/mdrmx/esp32-gadget/pull/83) and [#84](https://github.com/mdrmx/esp32-gadget/pull/84). Its implementation and physical acceptance record is in [Maps raster-tile MVP](docs/MAPS_RASTER_MVP.md).

## Current refactor progress

> **Progress snapshot (2026-12-22):** Phase 0 is complete, with selected fault-path and memory follow-ups retained. Phase 1 remains in progress for broader logical-module cleanup and comparison against the Phase 0 memory baseline. Phase 2 connectivity and Phase 3 reusable UI/interaction components are complete, with discrete hardening follow-ups retained. Phase 4's lifecycle/launcher foundation and four registered apps—Weather, Remote Control, Maps and Settings—are merged. Phase 5 bounded NEC learning is complete. GNSS provider/tracking services and the Maps MVP are merged and hardware-validated; Maps acceptance is closed. Phase 6 Home Portal work is paused by explicit user direction. Device UX Steps 1–5 are merged, including the Settings MVP in PR #88. Step 6 battery monitoring/header indication is in PR #89; strict C++11 CI passed in workflow #473, with Arduino Verify/upload, meter calibration and physical acceptance still outstanding. The separate final 5% adaptive dark-floor physical check remains outstanding. NFC and integrated IR upgrades remain deferred. Phase 10 remains a low-priority, user-triggered investigation: LoRa is the proposed permanent data/text plane and voice may select local Wi-Fi, cellular IP or a validated direct-radio path. No companion implementation or hardware selection is authorised.

### Completed

- [x] **PR #46 — Weather metric-card renderer:** merged at `f760713ac496fd3db57f55ccd7763f6b98fb92cd`; focused host tests and user-confirmed Waveshare hardware regression passed.
- [x] **[PR #47 — Weather conditions renderer](https://github.com/mdrmx/esp32-gadget/pull/47):** merged at `f983535c52adeaa3cf9e303960bb8c92af5545a6`; strict C++11 host tests, Arduino Verify, upload/boot and physical Waveshare validation passed.

### Completed on main

- [x] **[PR #48 — Weather asset-cache boundary](https://github.com/mdrmx/esp32-gadget/pull/48):** merged into `main` at `e59a8e508670959e99115c33dbff38c200503e9a`. Both strict C++11 host suites passed, Arduino Verify passed, firmware uploaded and booted, and the complete physical Waveshare regression passed (user-confirmed 2026-11-16).
- [x] **[PR #49 — Forecast graph renderer](https://github.com/mdrmx/esp32-gadget/pull/49):** merged into `main` at `90311b142993465c37c6460b2a79ff56ac136c25`. Strict C++11 host tests, Arduino IDE Verify, firmware upload/boot and full physical Waveshare graph/List/Weather regression passed (user-confirmed 2026-11-17). Verified build: 1,166,767 bytes program storage (37% of the 3 MiB app partition), 97,444 bytes dynamic/global memory (29%), leaving 230,236 bytes. `ForecastGraphRenderer` owns graph visual composition; Weather retains data, scrolling, interaction and canvas lifecycle.
- [x] **[PR #50 — Weather metrics viewport renderer](https://github.com/mdrmx/esp32-gadget/pull/50):** merged into `main` at `9bcddc503ab6a0d1eb15b1d32ecba9c255db80ca`. The checked-in strict C++11 runner passed; Arduino Verify passed with 1,167,163 bytes program storage, 97,444 bytes dynamic/global memory and 230,236 bytes remaining. The user confirmed upload/boot and complete physical metric viewport regression, with all existing interactions preserved. `WeatherMetricsViewportRenderer` owns metric viewport row selection, placement, background fill and card delegation; Weather retains formatting, canvas lifecycle, scroll/animation and composition.

### Phase 1 renderer milestone — PR #51 (historical)

- **[PR #51 — Forecast List viewport renderer](https://github.com/mdrmx/esp32-gadget/pull/51):** merged into `main` at `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276` and fully validated after merge. `ForecastListViewportRenderer` owns List-mode visible-row selection, positioning, neighbouring-row clipping and the settled direct fallback, reusing `ForecastListItemRenderer`. Weather retains forecast data/formatting, List/Graph selection, scroll and gesture policy, canvas lifecycle, Graph composition, controls and transitions. The strict C++11 host runner passed; Arduino IDE Verify passed; the user confirmed firmware upload/boot and the complete physical Waveshare regression, with all existing interactions preserved. Latest Verify build: 1,167,139 bytes program storage (37%), 97,444 bytes global dynamic memory (29%), 230,236 bytes remaining. The PR description's unchecked-at-merge boxes are superseded by these post-merge results.

### Phase 1 sequence

- [x] Shared text renderer
- [x] Header renderer
- [x] Loading / error status-screen renderer
- [x] Forecast list-item renderer
- [x] Weather metric-card renderer
- [x] Current Weather conditions composition
- [x] Weather icon asset-cache ownership and pre-render preparation
- [x] Forecast graph renderer — extracted, fully validated and merged into `main` in PR #49
- [x] Weather metrics viewport renderer — extracted and fully validated in merged PR #50
- [x] Forecast List viewport renderer — extracted, host-tested, firmware-verified and physically validated after merge in PR #51

### PR #50 validation record (complete; merged)

- [x] Checked-in strict C++11 repository runner: `sh scripts/test-weather-metrics-viewport-renderer.sh` → `WeatherMetricsViewportRenderer tests passed.`
- [x] Arduino IDE Verify passed using ESP32 core 3.3.12 and the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN.
- [x] Verify build: 1,167,163 bytes program storage (37% of 3 MiB app partition), 97,444 bytes dynamic/global memory (29%), leaving 230,236 bytes.
- [x] User confirmed upload/boot and physical metric viewport regression: metric ordering/formatting, partial-card clipping, drag/overscroll/snap, canvas/direct fallback and tab transitions; all existing interactions remained intact.
- [x] Merged into `main` at `9bcddc503ab6a0d1eb15b1d32ecba9c255db80ca`.

### PR #51 validation record (complete; merged)

- [x] Checked-in strict C++11 repository runner: `sh scripts/test-forecast-list-viewport-renderer.sh` → `ForecastListViewportRenderer tests passed.` (user-confirmed 2026-11-25).
- [x] The companion Weather metrics viewport runner also passes on merged `main`: `sh scripts/test-weather-metrics-viewport-renderer.sh` → `WeatherMetricsViewportRenderer tests passed.`
- [x] Arduino IDE Verify passed using ESP32 core 3.3.12, esptool 5.3.1 and the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN.
- [x] Verify build: 1,167,139 bytes program storage (37% of 3,145,728 bytes); 97,444 bytes global dynamic memory (29%), leaving 230,236 bytes.
- [x] ESP32-S3 firmware image and merged 16 MB flash image generated successfully. The Verify log reused cached object files; it completed the link and image-generation stages.
- [x] User confirmed firmware upload/boot and physical Waveshare regression passed, including Forecast List row order/layout, partial-edge clipping, scroll/overscroll/snap, List/Graph and Weather/Forecast switching, direct fallback, controls, graph, header/footer, touch/gesture behaviour and tab transitions; all existing interactions remained intact (2026-11-25).
- [x] Merged into `main` at `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276`.

**Validation note:** the PR description left several checks unchecked at merge. The post-merge results above supersede those unchecked boxes. Program-storage/global-memory figures are build output, not a new runtime heap/PSRAM snapshot.

### PR #49 validation record (all checks passed)

- [x] Focused strict C++11 host test passes (`sh scripts/test-forecast-graph-renderer.sh`; user-confirmed 2026-11-17).
- [x] Arduino IDE Verify passed on 2026-11-17 using the recorded Waveshare ESP32-S3 configuration (ESP32 core 3.3.12 / esptool 5.3.1); build: 1,166,767 bytes program storage and 97,444 bytes dynamic/global memory, leaving 230,236 bytes.
- [x] Firmware uploaded and successful boot confirmed by the user on 2026-11-17.
- [x] Physical graph/List/Weather, scroll, touch, gesture and tab-transition regression passed, user-confirmed 2026-11-17.
- [x] User confirmed existing Weather/Forecast interactions remain working; build / memory figures are recorded against the verified firmware build.

For the detailed module boundaries, regression procedures and hardware baseline, see the [Platform Refactor Roadmap](PLATFORM_REFACTOR_ROADMAP.md) and [Phase 0 regression checklist](docs/PHASE0_REGRESSION_CHECKLIST.md).


## Phase 2 — Shared connectivity (PRs #52–#58 merged)

The first implementation slice was developed on [`phase2/01-connectivity-manager-wifi-backend`](https://github.com/mdrmx/esp32-gadget/tree/phase2/01-connectivity-manager-wifi-backend) and merged into `main` in [PR #52](https://github.com/mdrmx/esp32-gadget/pull/52) at `bc1948019c31ce466ea97be34f205373d05c7954`.

- Adds a transport-neutral `ConnectivityBackend` contract and `NetworkType`.
- Adds an ESP32 `WiFiBackend` and a `ConnectivityManager` with non-blocking start/update calls, a 20-second connection timeout, link-loss detection and awareness of backend/driver background reconnection. Wi-Fi profiles with null or empty passwords retain `nullptr` for open-network association.
- Adds strict C++11 host runners:
  - `sh scripts/test-connectivity-manager.sh`
  - `sh scripts/test-wifi-backend.sh`

Both focused strict C++11 host suites passed. Arduino IDE Verify passed using ESP32 core 3.3.12 / esptool 5.3.1; the ESP32-S3 application image and merged 16 MB flash image were generated. Build footprint: 1,168,551 bytes program storage (37%), 97,476 bytes global dynamic memory (29%), leaving 230,204 bytes. The upload log confirms bootloader, partition table and firmware were written and hash-verified, followed by hard reset via RTS. The user confirmed the physical tests passed.

The second slice was merged from [`phase2/02-nonblocking-weather-startup`](https://github.com/mdrmx/esp32-gadget/tree/phase2/02-nonblocking-weather-startup) in [PR #53](https://github.com/mdrmx/esp32-gadget/pull/53):

- `WeatherApp` now advances through connection, location, current-weather, forecast, asset-preparation and ready states from its regular `update()` call.
- Periodic refresh uses a separate state sequence and waits for a pending connection without blocking the application loop.
- Removed `connectWiFi()` and its synchronous 20-second polling loop; fetch adapters now consume connectivity state rather than independently starting Wi-Fi.
- The strict C++11 WeatherApp state/asset-preparation host harness passed.

**Firmware/device validation (2026-11-25):** Arduino IDE Verify passed using ESP32 core 3.3.12 / esptool 5.3.1 and the Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN. Build: 1,169,075 bytes program storage, 97,492 bytes global dynamic memory and 230,188 bytes remaining. The 1,171,456-byte application image was written and hash-verified; bootloader, partition and boot-app writes were verified and the board hard-reset via RTS. The user confirmed all physical regression tests passed. Runtime free-heap/largest-block/PSRAM sampling remains outstanding and is not inferred from the build figures.

**Remaining limitation:** the connection wait itself no longer blocks touch/input scheduling. Google Wi-Fi geolocation scanning, due TimeService/TimeAPI sync requests, current/forecast HTTP requests and Weather icon asset preparation remain synchronous when their hooks/stages run. PRs #52–#57 are merged, including the scan/selection/password UI (PR #55), retry/recovery policy (PR #56) and platform-neutral Google Wi-Fi scanner plus ESP32 backend (PR #57). PR #57 deliberately does not make geolocation scanning asynchronous. PR #58 subsequently merged the HTTP transport boundary refinement into `main` at `807c850afb1afb1588a874cb2e0acdc25032c3b3`; its structural test, Arduino Verify and user-confirmed physical regression passed. Network requests remain synchronous.

**Remaining Phase 2 work:** perform a separate TLS certificate-validation review and capture runtime heap/largest-block/PSRAM measurements. Cellular transport support remains undecided until modem and network mode are selected.

**Saved-profile availability freshness (merged PR #56):** The Profiles screen refreshes availability immediately on entry and every 30 seconds while visible. Failed scans retry after 5 seconds, and scans remain asynchronous/non-overlapping. Link loss/recovery while Profiles remains open forces an immediate refresh. `WiFiAvailabilitySnapshot` retains the last successful SSID set while scanning or after scan failure, so badges do not switch to CHECKING/UNKNOWN mid-refresh; they update only after a successful scan completes. The user confirmed all three strict C++11 connectivity/availability suites and the full physical regression passed. The final Verify/upload figures for PR #56 are recorded above.

See [Phase 2 connectivity design](docs/PHASE2_CONNECTIVITY_MANAGER.md) and the [canonical roadmap](PLATFORM_REFACTOR_ROADMAP.md).


## Phase 2 — Google Wi-Fi geolocation scan capability (PR #57)

PR #57 extracts Google's access-point scan from `LocationService`. `WiFiGeolocationScanner` owns platform-neutral BSSID eligibility, deduplication and strongest-15 selection; `Esp32WiFiGeolocationScanBackend` owns the synchronous ESP32 scan/BSSID/RSSI/channel/cleanup calls. The sketch injects the scanner into `LocationService`, which no longer includes `WiFi.h` or calls the Wi-Fi driver directly. Google request construction and Google → IP → configured-coordinate fallback are preserved. The user reran the strict C++11 scanner runner after the final in-place workspace-buffer refinement and confirmed `WiFiGeolocationScanner tests passed.` Arduino IDE Verify/upload and general physical regression passed on 2026-11-26. Google/IP/configured-coordinate provider-failure paths were deliberately not fault-injected by user decision; they remain unverified and are explicitly non-blocking for PR #57.

## Phase 2 — Persistent Wi-Fi profile store (merged PR #54)

The storage slice was merged into `main` in [PR #54](https://github.com/mdrmx/esp32-gadget/pull/54) at `4ebd4a5469f20677ee8759fc1bc3f2dae531be2b`.

- Adds `WiFiProfileStore`: five fixed profile slots, versioned binary schema, CRC32 validation, preferred profile selection, same-SSID credential replacement and forget semantics.
- Adds `PreferencesWiFiProfileStorage`, using one NVS blob key rather than multiple partially updated keys.
- On first boot only, imports the legacy `secrets.h` profile when the NVS key is absent. Corrupt or unsupported stored records are not overwritten; an intentionally empty valid store does not restore the legacy profile.
- Copies the selected profile into device-lifetime RAM before configuring `WiFiBackend`, whose interface borrows credential pointers.

**Validation record:** the user ran `sh scripts/test-wifi-profile-store.sh` before and after the final review fixes; both strict C++11 suites passed on the final PR head. Arduino IDE Verify and upload/hash verification passed on the Waveshare ESP32-S3 16 MB / OPI PSRAM target with ESP32 core 3.3.12. The recorded build used 1,172,523 bytes program storage (37%) and 98,092 bytes global dynamic memory (29%), leaving 229,588 bytes; no new footprint figures were supplied for the final review-fixed firmware. Hardware validation confirmed initial connection, reset/reconnect and preservation of all existing interactions. For the NVS source-isolation test, `secrets.h` was temporarily changed to deliberately invalid Wi-Fi credentials; Google Wi-Fi positioning and OpenWeather reverse geocoding still succeeded after the device reported `[WIFI] Loaded the saved preferred network profile.` The original `secrets.h` was restored and normal firmware uploaded again. Following the final review fixes, the latest firmware startup again reported `[WIFI] Loaded the saved preferred network profile.` All five inline review threads were answered and resolved. PR #54 was merged into `main` at `4ebd4a5469f20677ee8759fc1bc3f2dae531be2b`.

**Security limitation:** this code does not enable NVS or ESP32 flash encryption. Credential confidentiality at rest depends on the board's flash-encryption configuration. The network scan/selection/password-entry UI was subsequently implemented in merged PR #55; it supports open and supported WPA personal networks, while enterprise/WEP/WAPI/hidden SSIDs remain unsupported.

## Phase 2 — On-device Wi-Fi management (merged PR #55)

Merged into `main` in [PR #55](https://github.com/mdrmx/esp32-gadget/pull/55) at `4ba2017a02eb6e614b94c0f3df79e7540ed81e12`. The user confirmed the final revision and hardware validation before merge.

The Wi-Fi manager adds saved-profile selection/connect controls; asynchronous scan results (up to 24 entries, three rows visible) with larger SSID text, lock indicators, four signal bars and touch scrolling; scan-derived Available / Unavailable tags on saved profiles; a masked-by-default password keyboard with Show / Hide and 180 ms key feedback; open-network selection; two-step Forget confirmation; and a header Wi-Fi signal icon with a five-sample averaged RSSI level or crossed-out disconnected state. Saved Profiles and Available Networks share 43 px row slots, 41 px cards and the same finger-following scroll, resisted edge elasticity, clipping and eased settle animation. The preferred/active saved profile is outlined, and its availability badge is inset 8 px from the card edge. The header Wi-Fi target opens settings from Weather/Forecast and closes the modal. A connection change updates the NVS preferred profile only after successful association; failed changes attempt to restore the previous preferred network.

The scan state machine and bounded result container are isolated in `WiFiNetworkScanner.h`; the ESP32 adapter is in `Esp32WiFiScanBackend.h`. The settings renderer is in `WiFiSettingsRenderer.h`. Weather's staged fetch/render workflow pauses while settings are open, while the device loop, clock and connectivity manager continue to update.

The scanner and RSSI-meter host tests passed under strict C++11 warnings. The preceding Wi-Fi UI revision passed Arduino IDE Verify/upload on ESP32 core 3.3.12 / esptool 5.3.1 (1,195,063 bytes program storage; 99,844 bytes global dynamic memory; 227,836 bytes remaining). This UI supports open and WPA personal security only; enterprise/WEP/WAPI/hidden networks remain unsupported. NVS/flash encryption is not enabled by this code.

**Availability snapshot follow-up (merged PR #56):** retained scan results and in-place status refresh are merged. All three strict C++11 connectivity/availability suites, final Arduino Verify/upload and full physical regression are user-confirmed passed. Final build figures: 1,202,271 program bytes, 100,740 global dynamic bytes and 226,940 bytes remaining; application hash verified and board hard-reset via RTS.

**Phase 2 close-out:** PRs #52–#58 are merged. PR #57 extracts Google Wi-Fi geolocation scanning behind a testable platform capability; its scanner suite, Arduino Verify/upload and physical regression passed, with provider-failure fault injection deliberately deferred. PR #58 replaces the `WiFiClientSecure` alias with `NetworkClientSecure`, routes Weather icon-preparation connectivity checks through `ConnectivityManager`, and passed its source-boundary test, Arduino Verify and user-confirmed physical regression. Phase 2 is complete; TLS certificate verification and runtime heap/largest-block/PSRAM profiling remain separate follow-ups.


## Phase 2 — Network HTTP transport boundary (merged PR #58)

Merged at `807c850afb1afb1588a874cb2e0acdc25032c3b3`, the transport refinement uses ESP32 `NetworkClientSecure` in `HttpRequestClient` and removes the final Weather app-level `WiFi.status()` connection check. Wi-Fi-only scanning, RSSI reporting and network-settings UI remain platform-specific by design. This is a source-boundary refinement only: requests remain synchronous, the existing insecure-TLS compatibility policy is unchanged, and neither PPP modem support nor AT-command HTTP is implemented. The structural guard `sh scripts/test-network-transport-boundary.sh` passed on the full branch checkout. Arduino IDE Verify passed on ESP32 core 3.3.12 / esptool 5.3.1 and the user confirmed all physical regression tests passed on 2026-11-26. Compile-time footprint: 1,203,415 program bytes, 100,748 global dynamic bytes and 226,932 bytes remaining. Runtime heap/PSRAM profiling remains outstanding.

## Phase 3 — Weather scroll-state and shared range boundaries
The current follow-up branch `phase3/03-forecast-mode-selector-renderer` extracts the fixed Forecast List/Graph segmented selector from `weatherDashboard.ino` into `ForecastModeSelectorRenderer`. It owns only selector geometry and selected/unselected presentation; Weather retains mode state, hit-testing and gesture policy. The wider UI audit found existing card/list/header/status/text renderers already in place and no second independent consumer that would justify generalising the Wi-Fi manager's local button drawing.


[PR #59](https://github.com/mdrmx/esp32-gadget/pull/59) is merged at `429d4c1662243ffa1019dfe096763331711e3889`. It moved canonical metric, Forecast List and Forecast Graph scroll positions and metric/list pixel-to-viewport mapping into `WeatherScrollState`. Arduino Verify, upload/hash verification and user-confirmed physical regression passed; all existing interactions were preserved. Its scroll-state and view-state host tests passed under strict C++11 with GCC and Clang in the source-layout fixture. Build footprint: 1,203,491 bytes program storage and 100,748 bytes global dynamic memory (226,932 bytes remaining).

PR #60 on `phase3/02-shared-scroll-range-calculation` centralises the common range calculation used by metric cards, Forecast List and Forecast Graph. `WeatherScrollState::maximumScrollPixels(itemCount, visibleCount, pixelsPerItem)` derives maximum pixel range from the common item-offset calculation, and the Weather sketch uses the same `maximumOffset` logic for all three views. Separate per-view offsets, drag lifecycles, gesture arbitration, redraw throttling, snapping, graph hold/quick-swipe/point-selection policy and rendering remain unchanged. The full-repository `sh scripts/test-weather-scroll-state.sh` runner passed. Arduino IDE Verify, upload and flash hash verification passed on the Waveshare ESP32-S3 Touch LCD 2 with ESP32 core 3.3.12 / esptool 5.3.1. Build footprint: 1,203,471 bytes program storage (38% of 3,145,728 bytes), 100,748 bytes global dynamic memory (30% of 327,680 bytes), 226,932 bytes remaining. The user confirmed all hardware and physical regression tests passed. Both inline review threads were resolved before merge. PR #60 was merged into `main` at `4b70e154698f7266e43b0029b238484fcf607b76`. Runtime heap/largest-block/PSRAM profiling remains a separate outstanding measurement.


### PR #61 — Forecast mode selector renderer (validation complete)

phase3/03-forecast-mode-selector-renderer extracts the Forecast List/Graph selector's fixed geometry and selected/unselected presentation into ForecastModeSelectorRenderer. Weather retains mode state, hit-testing, touch ownership and gesture policy. Review feedback was addressed by replacing anonymous-enum geometry with typed static constexpr members and passing Mode::Graph directly in the two graph-only redraw paths; the general mode-dependent helper remains for initial List/Graph composition. Selector redraw remains after the relevant forecast canvas flush.

Validation on 2026-11-26: sh scripts/test-forecast-mode-selector-renderer.sh passed in the full repository checkout; Arduino IDE Verify, upload and flash hash verification passed on the Waveshare ESP32-S3 Touch LCD 2 using ESP32 core 3.3.12 / esptool 5.3.1. Build footprint: 1,203,887 bytes program storage, 100,764 bytes global dynamic memory and 226,916 bytes remaining. The user confirmed the full physical regression passed, including all touch gestures, tab switching, buttons, scrolling and selector redraw behaviour. A transient touch issue cleared after a board reboot/reflash. Temporary runtime diagnostics used during investigation were removed. PR #61 merged into `main` at `451f3d158a892b00513fca462c24fa3ba3e2bc8b`. Runtime heap/largest-block/PSRAM profiling remains outstanding.


## Phase 4 — Application lifecycle manager

Phase 4's lifecycle foundation is merged in [PR #62](https://github.com/mdrmx/esp32-gadget/pull/62) at `bf4e0120d3be330f5b4113aa5e80bb3ff3eb9f14`. It adds the hardware-neutral `Application` contract and fixed-capacity `ApplicationManager`, initially storing four non-owning app references without heap allocation. The manager was expanded to eight bounded slots in PR #88; it now hosts Weather, Remote Control, Maps and Settings, dispatching updates only to the foreground app. Shared display, touch, connectivity, location, time and storage services remain platform-owned. The strict C++11 lifecycle host runner, Arduino IDE compile/upload and user-confirmed physical Weather regression passed for PR #62.

The launcher implementation is merged in [PR #63](https://github.com/mdrmx/esp32-gadget/pull/63) at `0af82bf94d2419f8d59be9aecb1d13f67e5d10c`. It adds `ApplicationLauncherController`, `ApplicationLauncherRenderer`, manager registration enumeration and the platform-level swipe-up gesture. The device boots into the icon-only launcher while platform-owned Wi-Fi association, clock and signal updates continue. Opening the launcher suspends the active app; selecting its icon resumes it. Weather retains workflow/cache state while suspended, including offline resume paths. PR #66 subsequently added the six-tile visual catalogue. At the PR #66 merge baseline, Weather was the only registered app. PR #68 subsequently registered Remote Control as the second managed application under stable ID `remote`; launcher selection, Weather ↔ Remote lifecycle switching and the integrated Wi-Fi-overlay restoration path are now implemented on `main` and validated by the PR #68 host test, firmware upload and user-confirmed physical regression. NFC, Plant and Smart Home remain visual placeholders. Maps was the third registered app; Settings is now the fourth, with an eight-tile 4×2 launcher. See `docs/PHASE4_APPLICATION_MANAGER.md`, `docs/DEVICE_UX_POWER_MANAGEMENT.md` and `docs/MAPS_RASTER_MVP.md`.

### Settings application — MVP merged PR #88

[PR #88 — Add Settings application and persistent device preferences](https://github.com/mdrmx/esp32-gadget/pull/88) merged into `main` on 2026-12-22 at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`. Settings is the fourth registered app, with Display, Text and Network pages. It persists device-wide preferences in a bounded, versioned, CRC32-checked NVS record; reuses the existing brightness and Wi-Fi services; incrementally redraws changed rows/page bodies; and applies shared Small/Standard/Large typefaces across the apps. The strict C++11 workflow passed in [run #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445). The user accepted this as the completed Settings MVP. Battery monitoring and the shared header indicator are in progress in PR #89. Strict C++11 CI passed in workflow #473; electrical calibration and physical validation remain.

### Phase 4 — Remote Control second application (merged PR #68)

PR #68 — [Add Remote Control as second managed application](https://github.com/mdrmx/esp32-gadget/pull/68) — merged into `main` on 2026-12-01 at `5357f2d9dc4a4dcd8d604d7b4b5c11865644920d`. Remote Control is the second registered application, selected through the existing `remote` launcher tile. The platform owns a transmit-only `IRTransceiverService`; applications consume a send-command hook and do not access IRremote or GPIO directly. The original integration used GPIO18; following the V2 Rev2.0 hardware audit, the current feature branch relocates IR TX to GPIO17 to reserve GPIO18 for the board's charge-status signal. The fixed command catalogue contains the user's 15 confirmed NEC commands (32-bit NEC frames, address `0x04`). `RemoteControlApp` implements the existing lifecycle interface, and its renderer places the controls in a 3×5 grid.

The user confirms the merged integrated Remote Control app works on the Waveshare ESP32-S3: touch is responsive, all 15 buttons control the TV, incremental redraw avoids a full-screen flash, the pressed button remains highlighted for 120 ms after release, and the command-status footer/divider are absent. PR #68 review fixes account for both getTextBounds offsets when centring labels, use a bounds-checked O(1) command-to-grid lookup and route unknown active app IDs to the launcher when Wi-Fi settings close. The user reran sh scripts/test-remote-control-app.sh after those fixes and confirmed RemoteControlApp tests passed. Final firmware upload and physical validation are user-confirmed complete. Normal Remote operation remains transmit-only. The current V2 Rev2.0 configuration uses GPIO17 for IR TX (camera PWDN; camera connector must remain empty), while GPIO18 is reserved for charge-status detection. Move the emitter signal wire from the header marked `18` to the header marked `17` before uploading firmware containing this reassignment. Phase 5 / merged PR #75 adds separately user-started, bounded decoded NEC learning using ESP32-S3 RMT RX without re-enabling Arduino-IRremote's periodic receiver sampler, which previously interfered with touch. All nine physical NEC-learning acceptance checks are complete and the PR is merged. Raw timing learning, additional protocols, combined receive/transmit and repeat/hold transmitter behaviour remain outside the NEC MVP. The P1 boot-time location service from PR #67 is retained unchanged. GNSS hardware, P1–P5 location services and the tracking publisher are merged. PR #82 has merged Maps as the third registered application after Weather and Remote Control. See docs/PHASE4_APPLICATION_MANAGER.md and docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md.


### Phase 4 — Active-app input dispatch and lifecycle (merged PR #69)

PR #69 — [Route input through active apps and define suspend/resume](https://github.com/mdrmx/esp32-gadget/pull/69) — is merged into `main`. It adds normalised foreground-only `ApplicationInputEvent` dispatch, explicit first-start/resume/suspend lifecycle semantics, and app ownership of Weather's view state, asset cache, transient input state and ESP32-backed weather data service. Platform launcher gestures and Wi-Fi overlay input retain priority; the platform pauses foreground app updates while the Wi-Fi modal owns the display. All five strict C++11 host suites passed in [GitHub Actions run 46678291919](https://github.com/mdrmx/esp32-gadget/actions/runs/46678291919). Arduino firmware build and upload/hash verification passed, and the user confirmed the complete Waveshare physical regression. PR #70 subsequently completed the Weather input boundary by moving Weather hit-testing, drag intent, gesture arbitration, snapping and redraw throttling into the app-owned `WeatherInputController`.

### Phase 4 — Weather input and lifecycle ownership (merged PRs #70–#71)

- [PR #70 — Extract Weather input and drag ownership into app controller](https://github.com/mdrmx/esp32-gadget/pull/70) moved Weather-specific hit-testing and gesture/action policy into the Arduino-independent `WeatherInputController`. All six strict C++11 Phase 4 host suites passed in [run 46743436876](https://github.com/mdrmx/esp32-gadget/actions/runs/46743436876); the user confirmed the firmware upload and physical regression.
- [PR #71 — Specialise Weather and Remote application lifecycle](https://github.com/mdrmx/esp32-gadget/pull/71) made first activation, resume and suspend explicit for both apps. Weather retains workflow/view/data/cache state while clearing transient input; Remote retains command/send-result history while clearing transient touch/highlight state. All six suites passed in [run 46754956230](https://github.com/mdrmx/esp32-gadget/actions/runs/46754956230). The user confirmed the physical regression; the supplied upload log does not contain a source SHA.

### Phase 4 — Persisted Remote presets and editor (merged PRs #72–#74)

- [PR #72 — Remote preset store foundation](https://github.com/mdrmx/esp32-gadget/pull/72) added a platform-neutral fixed-capacity store for up to four named presets, each with 15 logical NEC command mappings and optional custom labels. Persistence uses one versioned, CRC32-checked NVS blob in namespace `remote_presets`, key `presets`; corrupt/unsupported data is rejected rather than silently reset.
- [PR #73 — Integrate persisted Remote presets into the running app](https://github.com/mdrmx/esp32-gadget/pull/73) added first-boot creation/persistence of the factory `Default` preset, active-preset reload on subsequent boots, stored command/label resolution and fail-closed storage handling. The three inline review comments were addressed and resolved.
- Both final strict C++11 workflows passed all seven host-test runners on PR head `81efe6c699c12e5761ed27c06cc23de42da262c4`: [PR run 46767962793](https://github.com/mdrmx/esp32-gadget/actions/runs/46767962793) and [push run 46767973798](https://github.com/mdrmx/esp32-gadget/actions/runs/46767973798). The preset runner executes the store, Preferences adapter and runtime tests.
- The user confirmed the `Default` preset reappears after reboot with all 15 commands and that all 15 Remote buttons successfully operate the TV. The provided serial log does not carry a firmware source SHA, so it cannot independently prove the exact uploaded commit.
- [PR #74 — Add the on-device Remote preset editor](https://github.com/mdrmx/esp32-gadget/pull/74) completed the SETTINGS-driven preset list/editor, label and NEC mapping edits, SAVE, SAVE AS, DISCARD, confirmed DELETE, final-preset protection, active-preset fallback and incremental redraw. The user's final physical regression passed.


### Phase 5 — Decoded NEC learning (PR #75 merged)

PR #75 — [Add bounded, user-enabled NEC learning to Remote Control](https://github.com/mdrmx/esp32-gadget/pull/75) — merged into main on 2026-12-02 at `07a8730f8b3bbed28a688e3b5ea548e329538d18`. The implementation provides explicitly user-started, bounded NEC learning through the ESP32-S3 native RMT RX path. All ten strict C++11 host runners passed on final PR head `7428601`; both final PR/push workflows passed ([46869098251](https://github.com/mdrmx/esp32-gadget/actions/runs/46869098251), [46869092998](https://github.com/mdrmx/esp32-gadget/actions/runs/46869092998)). Confirmed wiring is Elegoo receiver OUT→GPIO6 (Waveshare P1 pin 5), VCC→3V3 and GND→common ground; the existing transmitter remains on GPIO18. The user confirms all nine physical acceptance checks: Arduino Verify/upload on the PR branch (ESP32 core 3.3.12; 1,264,786 bytes program storage / 40%, 104,916 bytes global memory / 32%; flash hash verified; board reset completed), DISCARD isolation, eight-second timeout, RETRY, CANCEL/RMT release, malformed/unsupported-frame rejection, NEC repeat handling, touch responsiveness during capture and all 15 existing transmitter commands. The Aura A40 U26012 completes the NEC LEARN→decode/preview→USE→SAVE workflow. Phase 5 is closed; raw timing capture and additional protocol families remain outside this MVP.

### PR #76 — Remote Control application-ownership boundary

- [PR #76 — Complete Remote Control application ownership boundary](https://github.com/mdrmx/esp32-gadget/pull/76) merged into `main` at `3fbc30effecdacc2aaf9e8a39741ee1880f199da`. `RemoteControlApp` now owns the preset store, runtime, editor, unsaved editor state, mapping resolution and lifecycle policy. The platform retains the Preferences adapter, IR services, hardware and renderer adapters.
- The strict C++11 workflow passed all ten host-test stages in [run 46912321451](https://github.com/mdrmx/esp32-gadget/actions/runs/46912321451). The final review thread was resolved. The user confirms presets are editable and usable and the complete Remote UI works as intended on the Waveshare device.
- This closes the Remote application-domain boundary. Phase 1 remains open only for broader module-structure and memory-baseline follow-ups. At the time of this 2026-12-02 progress note, the next major implementation workstream was identified as the Raspberry Pi Home Portal / CC1101 boiler integration; Phase 6 was subsequently paused by user direction. The current next Gadget workstream is Device UX and Power Management, as recorded in the canonical roadmap.


## Phase 7 — GNSS, tracking and Maps MVP

The WPI430 / u-blox NEO-7M GNSS provider, source arbitration and demand-filtered tracking stream are merged. Maps is the third registered application after Weather and Remote Control.

- [PR #82 — Maps tracking consumer](https://github.com/mdrmx/esp32-gadget/pull/82) adds the Maps application as the first consumer of the shared location snapshot and P5 tracking publisher.
- [PR #83 — Raster tile basemap](https://github.com/mdrmx/esp32-gadget/pull/83) adds the first MapTiler Streets raster tile, HTTPS worker, bounded PSRAM ownership and PNGdec rendering.
- [PR #84 — Interactive tiled viewport](https://github.com/mdrmx/esp32-gadget/pull/84) adds the six-entry PSRAM LRU cache, panning, zoom levels 13–19, live follow and recenter, and the full-frame Wi-Fi settings restoration fix. PR #84 merged into main at 8b300f4723359ba015fc1e049b9a952642c5f8b9 on 2026-12-19.

The final PR #84 strict C++11 workflow passed ([run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136)). The user confirms the complete on-device Maps validation: Wi-Fi settings close/restore, panning across tile boundaries, zoom changes, tile loading and cache behaviour, outdoor follow/recenter, and extended runtime without observed memory pressure, rendering artefacts or stalled tile requests.

The Maps MVP is closed. No outstanding Maps MVP hardware-validation task remains. The current provider is MapTiler Cloud Free for non-commercial/prototyping use, requiring a user-supplied API key and attribution; review licensing and pricing before any commercial/public deployment. Persistent offline map storage, routing, geocoding, address search and route guidance are not implemented and remain separate future scope.
