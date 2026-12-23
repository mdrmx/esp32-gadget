# ESP32 Gadget — Platform Refactor Roadmap & Handover

**Document status:** Working roadmap — agreed  
**Version:** 6.02
**Last reviewed:** 2026-12-22
**Repository:** mdrmx/esp32-gadget  
**Default branch:** main  
**Current roadmap status:** Phase 0 is complete, with selected fault-path and memory follow-ups retained. Phase 1 remains in progress for broader module-boundary cleanup and comparison against the Phase 0 memory baseline. Phase 2 connectivity and Phase 3 reusable UI/interaction components are complete, with discrete hardening follow-ups. Phase 4's lifecycle/launcher foundation and shared services are merged, with four registered apps: Weather, Remote Control, Maps and Settings. Phase 5 decoded NEC learning is complete. GNSS providers/tracking and the Maps raster/viewport MVP are complete through PRs #77–#84 and hardware-validated. **Device UX Steps 1–5 are implemented and merged:** PR #86 manual brightness/blackout/wake; PR #87 adaptive brightness; and [PR #88](https://github.com/mdrmx/esp32-gadget/pull/88) Settings/persistent preferences/global typography, merged at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`. Settings is accepted as the completed MVP; the final strict C++11 host workflow passed in [run #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445). Step 6, battery monitoring and the shared header indicator, is in progress in [PR #89](https://github.com/mdrmx/esp32-gadget/pull/89). The GPIO5 ADC reader, provisional percentage policy and independent header indicator are implemented on the feature branch; strict C++11 CI passed in [workflow #473](https://github.com/mdrmx/esp32-gadget/actions/runs/51203437596). Arduino Verify/upload, multimeter calibration and physical acceptance remain outstanding. The final 5% adaptive dark-floor physical check remains a separate follow-up. Phase 6 Home Portal work remains paused by explicit user direction. NFC and integrated IR upgrades remain deferred. Phase 10 is a low-priority, user-triggered LoRa companion investigation only; no hardware or implementation is selected.

---

## 1. Purpose of this document

This document is the working architectural reference and continuity handover for evolving the ESP32 Gadget from a single weather-dashboard sketch into a small, multi-application device platform.

It records:

- The direction and design principles agreed for the refactor.
- The staged implementation plan and completion criteria.
- The current technical baseline and known constraints.
- Decisions that must remain open until the code or hardware has been investigated.
- Instructions for resuming work in a future development session, including after conversation context has been lost.

Treat this as the canonical roadmap unless the user explicitly agrees to change it. Keep it updated as decisions are confirmed and phases are completed.

**Important:** this document records an agreed direction, not an assertion that the proposed architecture has already been implemented. The exact class interfaces, directory layout, modem integration approach and memory strategy must be validated during Phase 0.

## 2. Project direction

The ESP32 Gadget is the user's portable personal controller — a **skeleton key for their life**. It travels with the user, remains the primary personal interface and can communicate with devices and services directly or through appropriate gateways. At home, it can access authorised home capabilities; outside the home, its personal role is not limited by the Home Portal.

The Raspberry Pi Home Portal is a separate, stationary, household-facing gateway to the user's home systems. It provides the shared family touchscreen interface and home-scoped device integrations. It does not own, supervise or define the limits of the ESP32 Gadget and must not acquire access to the gadget's private domain by default.

The Raspberry Pi 3B+ is running Debian GNU/Linux 13.8 (Trixie, ARM64) with Node.js 26.14.0; the official 800 × 480 DSI touchscreen and touch input are validated. The separate Home Portal service and household kiosk are deployed and run under systemd. The production API is intentionally loopback-bound at 127.0.0.1:8787. The first Home Portal device integration is the existing thermostat/boiler RF system through the CC1101 attached to the Pi; receive-side protocol analysis is underway, but no command protocol is yet verified.

The connected ecosystem supports multiple valid routes: direct gadget-to-device communication where suitable, and gateway-mediated control where a stationary integration is needed. The Home Portal is the household gateway to home things, not a universal intermediary for every device and not a parent system for the personal gadget.

For detailed boundaries, authority, security and sequencing, see [Personal Gadget and Home Portal Architecture](docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md).

### Core principles

1. **Applications must be transport-independent.** Weather, Maps and future apps must not need to know whether internet access is supplied by Wi-Fi or cellular.
2. **Hardware and shared services belong to the platform.** Apps should consume common services rather than configure the display, touch controller, modem or network interfaces themselves.
3. **Reuse behaviour, not just code fragments.** Common interactions such as gestures, scrolling, card/list presentation and navigation should have reusable implementations with app-specific rendering and configuration.
4. **Keep the implementation appropriate for an embedded device.** Prefer small, predictable components, bounded memory use and explicit lifetimes. Avoid building a heavyweight generic UI framework.
5. **Preserve working behaviour during refactoring.** Existing weather, forecast, graph, gestures, scrolling and display behaviour are the regression baseline.
6. **Refactor incrementally.** Each stage should be reviewable, testable and independently recoverable.
7. **Do not make hardware assumptions prematurely.** Cellular hardware, power delivery, memory allocation and networking details must be checked against the actual board and libraries before being committed to code.

## 3. Current baseline

This section captures the state observed when the roadmap was created. It is a snapshot, not a substitute for checking the live repository before future changes.

### Repository and firmware

- Repository: mdrmx/esp32-gadget
- Default branch: main
- Baseline commit inspected for this roadmap: 21ee5e3d44297fe4d4cdd944e623865368d0d14f
- Main firmware sketch: weatherDashboard.ino
- At the time of review, the sketch was approximately 3,594 lines and contained around 76 functions.
- The current implementation is largely contained in the one sketch rather than split into reusable application and platform modules.

### Hardware confirmed in project use

- Waveshare ESP32-S3 Touch LCD 2.
- 320 × 240 landscape UI using an ST7789 display.
- CST816 capacitive touch controller.
- Current user-reported power arrangement: a 2,000mAh single-cell battery is connected directly to the Waveshare board's 3.7V MX1.25 battery connector. The Adafruit PowerBoost 1000C is no longer used.
- The user's rear-side photograph shows the `Rev2.0` marking and matches the Waveshare ESP32-S3 Touch LCD 2 V2 PCB silkscreen and P1/P2 connector layout.
- The V2 schematic maps `LCD_BL` to GPIO1. The circuit is active-high and drives an SS8050 NPN backlight switch through a 1kΩ base resistor; the firmware's existing `LCD_BL = 1` assignment is correct and the net is suitable for LEDC/PWM control. The panel-reset net maps to GPIO0 through an optional R16 (NC/0R); the firmware's `LCD_RST = -1` software-reset configuration is consistent with the Waveshare example.
- The V2 schematic maps onboard `BAT_ADC` to GPIO5 (ADC1 channel 4). R19 = 200kΩ (VBAT side) and R20 = 100kΩ (ground side), nominally `VBAT ≈ VADC × 3`. GPIO5 is internal and not exposed on P1/P2; calibration against a multimeter is still required before a battery percentage is reported.
- The V2 schematic includes `BAT_STATUS` / `CHG_DET` detection circuitry. A secondary V2 pinout cross-reference associates charge status with GPIO18. PR #85 merged the IR transmitter reassignment to GPIO17; the user moved the emitter wire and loaded the new firmware, which appears to run normally. IR commands have deliberately not yet been tested; a dedicated IR regression is deferred. GPIO18 remains reserved for charge-status validation. GPIO17 is exposed on P1 and is the camera PWDN line; this allocation is valid only while the camera connector remains unpopulated. If a camera is fitted later, the IR transmitter must be reassigned. Charge-signal electrical validation remains outstanding.
- GPIO2 (ADC1 channel 1, P1 pin 1) is the preferred photoresistor input while the camera connector remains unpopulated. GPIO2 is also allocated as CAM_D7 at the camera connector, so camera and photoresistor use are mutually exclusive. Use a 3.3V-safe divider.

Do not assume an external 5V boost stage or an external battery divider. The direct-battery arrangement is based on the user's report; circuit details are from the manufacturer V2 schematic. See [Waveshare ESP32-S3-Touch-LCD-2 documentation](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2) and [Device UX and Power Management](docs/DEVICE_UX_POWER_MANAGEMENT.md).

### Existing Weather application features

The current firmware includes:

- Current weather view and hourly forecast view.
- Weather metric cards with vertical scrolling.
- Hourly forecast list and graph modes.
- Touch-based navigation, dragging, scrolling and graph interaction.
- Header location and clock.
- OpenWeather condition icon download and PNG decoding.
- Periodic weather refresh.
- Offline demo data mode for UI development.
- Heap/canvas diagnostic logging.

The current UI and interactions are valuable working functionality. They should be retained unless a specific behaviour change is agreed.

### Existing connectivity and location implementation

The firmware currently uses ESP32 Wi-Fi and makes network requests directly from application functions.

Observed characteristics include:

- Wi-Fi credentials are currently compile-time values supplied through secrets.h.
- secrets.h is excluded from version control by .gitignore. Never add credentials or API keys to tracked files.
- connectWiFi() performs a blocking connection attempt with a timeout of up to 20 seconds.
- Weather, forecast, time and geolocation functions instantiate and use WiFiClientSecure / HTTPClient directly.
- Functions check WiFi.status() themselves.
- Startup location resolution attempts Google's Wi-Fi Geolocation API first, followed by IP geolocation.
- There is no dedicated GNSS receiver confirmed in the current hardware baseline.
- Location, weather and time state is held in global variables.

This is the principal reason to introduce a shared connectivity service and a separate location service.

### Existing input and rendering implementation

- CST816 sampling, coordinate handling, drag tracking, gesture handling and suppression logic are implemented in the weather sketch.
- Current metric scrolling, forecast list scrolling and graph scrolling each have app-specific logic.
- The code uses Arduino_GFX and several Arduino_Canvas buffers.
- Three canvases are allocated during setup for the forecast viewport, weather metrics viewport and tab transitions.
- Heap and canvas allocation diagnostics already exist and should be retained or improved during the refactor.

The graph interaction and touch suppression logic have been refined through hardware testing. Treat this as sensitive, regression-prone functionality.

### Documentation discrepancy to check

At the time of the roadmap review, weatherDashboard.ino defined USE_DEMO_WEATHER_DATA as 0, while DEVELOPMENT_MODE.md described 1 as the current default. Resolve this source/documentation mismatch during Phase 0; do not assume either value is correct without checking the live sketch and intended workflow.

## 4. Target architecture

The following is the intended separation of responsibilities. Exact filenames and interfaces are provisional until Phase 0.

~~~text
Device / Platform
│
├── Application Manager
│   ├── Weather application
│   ├── Maps application
│   └── Future applications
│
├── Shared platform services
│   ├── Connectivity Manager
│   │   ├── Wi-Fi interface
│   │   └── Cellular interface (future)
│   ├── Location Service
│   ├── Time Service
│   ├── Storage / Settings Service
│   └── Network request support
│
├── Shared UI and interaction
│   ├── Touch input and gesture recognition
│   ├── Scroll controller
│   ├── Reusable card / list patterns
│   ├── Header, buttons and status indicators
│   └── Loading, error and dialog components
│
└── Hardware layer
    ├── Display
    ├── Touch controller
    ├── ESP32-S3
    └── Cellular modem (future)
~~~

### 4.1 Connectivity Manager

**Agreed direction:** one shared service manages connectivity. Applications and their data services must not independently connect to Wi-Fi or cellular networks.

Expected responsibilities:

- Initialise and monitor available network interfaces.
- Expose connection state and the active network type.
- Start, stop and reconnect interfaces.
- Apply a configurable network preference and fallback policy.
- Report signal / connection information where available.
- Handle transitions and reconnection without long blocking waits in the application loop.
- Provide a common basis for network requests so Weather and Maps do not duplicate transport-specific code.

Initial policy proposal:

1. Prefer a saved Wi-Fi network.
2. Use cellular when Wi-Fi is unavailable, once cellular hardware is integrated.
3. Retry failed connections with bounded backoff.
4. Optionally switch back to preferred Wi-Fi when it becomes available.
5. Make preference and automatic switching behaviour configurable where useful.

The platform should work with Wi-Fi alone before the modem is purchased. Cellular support must be an additional backend, not a prerequisite for the refactor.

**Open technical decision:** determine how the chosen modem exposes data networking. An AT-command-based modem HTTP approach and a PPP data connection have different implications for the ESP32 networking stack and TLS clients. Investigate the exact modem board, ESP32 Arduino core and supported libraries before choosing. Do not assume every modem can be substituted transparently without an adapter.

Application-level services should remain meaningful: for example, Weather uses a WeatherService and Maps uses map/routing services. They should not contain Wi-Fi or modem setup code.

### 4.2 Wi-Fi network management and persistent settings

**Agreed direction:** known networks must be manageable on the device without recompiling and reflashing.

Use ESP32 Preferences / NVS as the initial persistent store, subject to Phase 0 validation.

Required user-facing capabilities:

- Scan for available networks.
- Show available networks and basic signal information.
- Select a network and enter its password.
- Save multiple network profiles.
- Connect to a saved network.
- Select or change the preferred network.
- Forget a saved network.
- Reconnect to saved networks after reboot.

A small on-screen keyboard will be needed for entering passwords.

Migration and security requirements:

- Provide a safe migration path from existing secrets.h Wi-Fi credentials into persistent settings, if appropriate.
- Never log, display unnecessarily, or commit network passwords.
- Keep secrets.h excluded from version control.
- Do not erase working credentials during migration or a failed connection attempt.
- Consider storage schema versioning, profile limits and a recovery / reset path.

### 4.3 Location Service

Location is a platform capability shared by every application. The platform owns acquisition and publishes a single latest-known snapshot; applications consume it without owning or directly invoking providers.

The location contract distinguishes three operations:

- **Snapshot read:** return the latest fix and metadata without causing acquisition. This is Weather's normal behaviour.
- **One-shot request:** ask the platform for a fresh fix, accepted or rejected immediately and completed independently of the caller's lifecycle.
- **Active tracking session:** request ongoing updates for a bounded session. Maps/navigation uses this while live tracking is enabled and releases it when tracking stops.

A snapshot should contain latitude/longitude, validity/status, source, optional accuracy radius, monotonic observation time, optional place name and a revision. It preserves a last-known good fix while refresh is pending or fails. Freshness is evaluated per consumer; there is no single global expiry that makes offline apps unusable.

The source semantics are explicit:

- Configured fallback coordinates are usable defaults, not a measured device position.
- Google Wi-Fi positioning can provide an accuracy radius when its response includes one.
- IP geolocation is coarse and may identify an ISP/VPN exit point; it must not claim an accuracy radius.
- The WPI430 / NEO-7M provider publishes coherent RMC/GGA coordinates and separately timestamped GGA/GSA receiver metadata. GGA reports fix quality, satellites used and optional HDOP; GSA reports fix type, satellites in the solution and optional PDOP/HDOP/VDOP. DOP is not a metre-based accuracy radius.

On boot, the platform initialises the configured fallback, opens the launcher and starts normal connectivity. The platform also continuously drains the WPI430 Serial1 GNSS provider in bounded main-loop slices; a coherent valid GNSS fix is published independently of network lookup and receives highest source priority. After connectivity is available, a platform-owned background worker performs the network candidate sequence Google Wi-Fi → IP → configured fallback. The first acceptable coordinates are published through the main loop; optional reverse geocoding updates only the place name and is accepted only if the originating source/observation timestamp still matches the selected fix. Network work must not block touch, launcher, clock or app updates. If boot begins offline, network acquisition starts after connectivity recovers, with bounded retries.

The current `LocationService::resolve()` implementation is synchronous. Calling it from the main loop is not an asynchronous design. The worker may execute the existing blocking Wi-Fi/HTTP provider sequence on a low-priority task, but it must communicate through a bounded queue of fixed-size value records. The platform loop alone publishes the shared snapshot; the worker does not draw, touch Weather state or invoke app callbacks. Wi-Fi geolocation scans and the user-facing Wi-Fi scanner must be serialised.

Weather reads the shared snapshot and never resolves location during `WeatherApp::begin()` or `update()`. Maps displays the latest snapshot immediately, then acquires a tracking session only for a mode that needs live movement updates. Applications must not access GNSS UARTs, Wi-Fi scanning APIs or location HTTP endpoints directly.

P1 and P2 are complete; P3 Serial1/provider integration merged through PR #79. P4 metadata and source/freshness arbitration are merged through PR #80. P5 connects P2 tracking-session demand to a separate filtered GNSS sample stream; the shared snapshot and Serial1 ingestion remain continuous. All 17 strict C++11 host workflow stages pass; P5 Arduino Verify and device session tests remain. GNSS freshness is five seconds; network-derived coordinates use a one-hour freshness interval. The WPI430 remains continuously powered/read because no power-enable line is wired. P4 Arduino Verify and fix-loss/stale-fallback/reacquisition device checks also remain. See [Phase 4 Location Coordination](docs/PHASE4_LOCATION_COORDINATION.md).

### 4.4 Other shared services/

- **Time Service:** centralise system time initialisation, timezone behaviour and time synchronisation. Avoid each app implementing its own clock.
- **Storage / Settings Service:** provide a single place for persistent device and application settings, initially using Preferences / NVS where appropriate.
- **Display Manager:** own display initialisation, shared drawing access and any shared buffers or display resources.
- **Touch / Input Manager:** own CST816 sampling and expose semantic input to applications and reusable UI components.

### 4.5 Reusable UI and interaction components

Use small C++ classes, structs, helper functions and factory functions where they genuinely reduce duplication. Reusability should come from clear ownership and configuration, not from adding abstractions for their own sake.

Priority candidates:

- Gesture recogniser: convert raw CST816 samples into semantic tap, swipe and drag events.
- Scroll controller: position, bounds, drag tracking, elastic overscroll and release / snap behaviour.
- Card and list patterns: repeated content layout with app-provided data and rendering.
- Header and status indicators.
- Buttons and hit-testing.
- Loading, error and modal/dialog patterns.
- Navigation helpers.

**Important separation:** input and interaction logic should be independent of drawing. For example, ScrollController should calculate and expose scroll position; a Weather list or metric-card renderer decides what to draw at that position.

Use the current metric cards, forecast list and graph as the first real reuse cases. Keep their visual appearance and touch behaviour working while extracting common mechanisms.

Embedded constraints:

- Prefer predictable, bounded memory use.
- Prefer static or explicitly owned allocations where practical.
- Avoid unnecessary heap churn and repeated String allocations in hot paths.
- Use templates or callbacks only where they improve the actual design.
- Do not create a large generic UI framework.
- Keep rendering compatible with the existing Arduino_GFX approach unless Phase 0 demonstrates a compelling reason to change it.

### 4.6 Application Manager and application lifecycle

Weather should become the first application running on the platform. Maps and future applications should use the same lifecycle and shared services.

The Application Manager should eventually support:

- Launching and switching applications.
- Giving only the active app input and render ownership.
- Updating the active app without duplicating the device main loop.
- Entering and leaving an app cleanly.
- Preserving or restoring app-specific state where appropriate.
- Keeping shared hardware and platform services alive independently of the active app.

A lightweight lifecycle may include enter, update, render, input/event handling and exit (or pause/resume if required). The precise interface should be chosen after inspecting the existing sketch and memory implications.

Applications own their data and app-specific state. The platform owns hardware and shared services. Weather must not become a dependency of Maps.

### 4.7 Personal Gadget and Home Portal

The platform architecture now spans two related but separately scoped systems:

- **ESP32 Gadget:** the user's portable personal skeleton key and primary personal controller. It can access authorised capabilities directly or through gateways and remains independent of the Home Portal.
- **Raspberry Pi Home Portal:** the stationary, household-facing gateway to home systems. It owns home-scoped adapters and the shared family interface; it is not the authority over the gadget or its private domain.

The Home Portal is the authoritative home control plane and shared state service, with the Pi touchscreen as the household's definitive interface. The Pi runs Debian GNU/Linux 13.8 (Trixie, ARM64) with Node.js 26.14.0; its 800 × 480 DSI touchscreen and touch input are validated, and the Home Portal service/kiosk are deployed. The Home API currently remains loopback-bound at 127.0.0.1:8787; secured LAN access, secure remote ingress and the Gadget client remain to be implemented. All registered home-scoped commands will route through the Pi; personal devices outside the home registry may still use direct Gadget routes. Device observations update the Pi-owned home state; desired/requested state remains distinct from reported/confirmed physical state.

The phrase "public-facing" means household-facing, not public-internet-facing. Remote access is a separate future security decision. The detailed architecture and acceptance boundaries are recorded in [docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md](docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md).

## 5. Proposed source organisation

This is a starting proposal only. Confirm Arduino IDE / Arduino CLI build behaviour and existing library constraints during Phase 0 before moving files.

~~~text
esp32-gadget/
├── weatherDashboard.ino
├── secrets.h                  (local only; ignored by Git)
├── src/
│   ├── core/
│   │   ├── App.h
│   │   ├── AppManager.h
│   │   └── DeviceConfig.h
│   ├── services/
│   │   ├── ConnectivityManager.h
│   │   ├── WiFiManager.h
│   │   ├── CellularManager.h  (future)
│   │   ├── LocationService.h
│   │   ├── TimeService.h
│   │   └── StorageService.h
│   ├── hardware/
│   │   ├── DisplayManager.h
│   │   └── TouchManager.h
│   ├── ui/
│   │   ├── components/
│   │   │   ├── ScrollController.h
│   │   │   ├── Card.h
│   │   │   ├── ListView.h
│   │   │   ├── Button.h
│   │   │   └── Header.h
│   │   └── navigation/
│   │       └── NavigationManager.h
│   └── apps/
│       ├── weather/
│       │   ├── WeatherApp.h
│       │   ├── WeatherService.h
│       │   └── WeatherScreens.h
│       └── maps/
│           └── MapsApp.h         (future)
└── documentation/
~~~

The final structure may differ. Do not create empty placeholder modules simply to match this diagram.

## 6. Staged implementation roadmap

### Current agreed implementation priority

Device UX Steps 1–5 are implemented and merged. Steps 4–5, the Settings/persistent-preferences/typography MVP, merged through PR #88 at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`; strict C++11 CI passed all stages in [workflow #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445). Step 6, battery monitoring and the shared header indicator, is in progress in PR #89; strict C++11 CI passed in workflow #473, with physical calibration and acceptance still outstanding. This work remains ahead of NFC or any resumed Home Portal/boiler work.

1. **Complete the hardware/interface audit.** Complete; the installed V2 / Rev2.0 layout, backlight PWM, battery ADC path and safe photoresistor input have been recorded. Keep GPIO2's camera CAM_D7 sharing constraint in mind while the camera connector remains empty.
2. **Implement display power management.** Complete and merged in PR #86: manual backlight brightness, 60-second inactivity blackout and tap-to-wake with wake-contact suppression.
3. **Integrate adaptive brightness.** Complete and merged in PR #87: photoresistor sampling, a non-blocking 21-sample burst, filtering, five-point deadband, gradual output slew, 5–95% automatic limits and 415/3500 ADC calibration defaults. Final 5% dark-floor physical validation remains outstanding.
4. **Build the Settings application and persistent device settings.** Complete MVP, merged in PR #88: Display/Text/Network pages, eight-slot ApplicationManager/launcher, bounded versioned CRC-checked NVS record, incremental body/row redraw on taps and direct Network-tab entry to the existing Wi-Fi modal.
5. **Apply global typography preferences.** Complete in merged PR #88. Standard retains the original 5×7 typeface; Small and Large use 4×6 and 6×8 bitmap variants while preserving each renderer's original magnification. Shared TextRenderer and direct Weather/Remote renderers use the active font for drawing and measurement. Generated-font metrics, line spacing and representative renderer regressions passed in workflow #467.
6. **Add battery monitoring and the header indicator.** In progress in PR #89: read the onboard `BAT_ADC` circuit on GPIO5, show a provisional voltage-derived percentage and keep charging state disabled until GPIO18's electrical level/polarity is verified. Strict C++11 CI passed in workflow #473. Arduino Verify/upload, multimeter calibration and physical load/charging tests remain. Do not display hours/minutes remaining until current consumption and runtime have been measured.
7. **After this stage, agree the next hardware-focused workstream explicitly.** Phase 6 remains paused unless the user reopens it; NFC and integrated IR upgrades remain deferred; Phase 10 remains low-priority and user-triggered. Phase 1 structural/memory work and Phase 2 hardening remain separate follow-ups.

The complete agreed scope and acceptance criteria are in [Device UX and Power Management](docs/DEVICE_UX_POWER_MANAGEMENT.md). The remaining stages use the existing Waveshare ESP32-S3 Touch LCD 2; no board replacement or new fuel-gauge module is assumed.

### Phase 0 — Codebase audit and baseline

**Status: COMPLETE — baseline, hardware evidence, regression procedure and module-boundary review recorded; follow-up fault-path tests remain documented**

Phase 0 established the baseline for behaviour-preserving platform extraction. Some extended failure and animation tests remain useful follow-up work, but they are explicitly recorded and do not block the first low-risk Phase 1 extraction.

**Completed deliverables:**

- [x] **Step 1 — Source inventory:** functions, file-scope state, custom structures, direct dependencies and coupling documented in [docs/PHASE0_STEP1_CODE_INVENTORY.md](docs/PHASE0_STEP1_CODE_INVENTORY.md).
- [x] **Step 2 — Runtime data-flow map:** startup, loop, periodic refresh, touch, rendering, network and location/time paths documented in [docs/PHASE0_STEP2_RUNTIME_DATA_FLOW.md](docs/PHASE0_STEP2_RUNTIME_DATA_FLOW.md).
- [x] **Step 3 — Build/toolchain baseline:** repository layout, dependencies, IDE/core/compiler/library versions, board options, clean-checkout build and physical upload/boot documented in [docs/PHASE0_STEP3_BUILD_TOOLCHAIN.md](docs/PHASE0_STEP3_BUILD_TOOLCHAIN.md).
- [x] **Step 4 — Blocking-operation audit and initial physical baseline:** synchronous network paths, Wi-Fi waits/scanning, animation delays and measured hardware timings documented in [docs/PHASE0_STEP4_BLOCKING_RESPONSIVENESS_AUDIT.md](docs/PHASE0_STEP4_BLOCKING_RESPONSIVENESS_AUDIT.md).
- [x] **Memory/PSRAM profile:** canvas placement, internal heap headroom, refresh stability and icon-cache recovery recorded in [docs/PHASE0_MEMORY_PROFILE.md](docs/PHASE0_MEMORY_PROFILE.md).
- [x] **Regression procedure:** build, display, touch, Weather, forecast, network, responsiveness, memory and credential checks documented in [docs/PHASE0_REGRESSION_CHECKLIST.md](docs/PHASE0_REGRESSION_CHECKLIST.md).
- [x] **Data ownership and module boundaries:** current state ownership, logical module responsibilities, reuse decisions and extraction sequence documented in [docs/PHASE0_MODULE_BOUNDARY_PLAN.md](docs/PHASE0_MODULE_BOUNDARY_PLAN.md).
- [x] **Arduino source-layout compile spike:** header inclusion and recursive `.cpp` compile/link verified with the recorded Arduino IDE 2.3.10 / ESP32 core 3.3.12 / Waveshare FQBN. Result recorded in [docs/PHASE0_ARDUINO_SRC_LAYOUT_SPIKE.md](docs/PHASE0_ARDUINO_SRC_LAYOUT_SPIKE.md).

**Follow-up validation carried into Phase 1:**

- Metric/tab animation touch gaps and physical touch-to-visible-response latency remain unmeasured.
- Controlled HTTP failure, Wi-Fi unavailable-at-startup and Wi-Fi-loss recovery remain untested.
- The temporary diagnostic's full-refresh touch-poll reporting window was found to be misaligned. Its 31 ms result is not used as an acceptance measurement.
- Longer memory soak and repeated varied-icon failure-path tests remain useful later.

These limitations are documented in the relevant audit and checklist. They should be addressed when a Phase 1 change touches the corresponding subsystem, not by delaying the initial data-only extraction.

### Phase 1 — Project structure and shared foundations

**Status: IN PROGRESS (Phase 1 overall) — PRs #27–#51 and the final Remote Control application-ownership boundary in PR #76 are merged into `main`. Weather and Remote now own their application-specific state and interaction policy; broader Phase 1 structural tasks and the exact post-change memory comparison remain open follow-ups.** `WeatherApp` owns application lifecycle and refresh coordination. `WeatherViewState` owns persistent active-tab, metric/list/graph offsets and forecast presentation mode. `TextRenderer` owns shared text drawing, measurement and bounded two-line wrapping. `HeaderRenderer` owns fixed app-title header and clock-region drawing. `StatusScreenRenderer` owns loading/error screen composition. `ForecastListItemRenderer` owns one hourly list card, condition icon and clipped-edge card drawing; merged PR #51 adds `ForecastListViewportRenderer` for List-mode row-window selection, positioning, neighbouring partial-row clipping and the settled fallback. Weather retains forecast model/format adaptation, List/Graph selection, scroll/clamping and gesture policy, canvas lifecycle, flush/fallback selection, controls and full screen composition. `WeatherMetricCardRenderer` owns one metric card; merged PR #50 adds `WeatherMetricsViewportRenderer` for visible metric-row selection, positioning, viewport background and card delegation. Weather retains metric formatting, canvas selection/flush/fallback, scrolling, animation and screen composition. PR #47's `WeatherConditionsRenderer` owns the current-weather description/temperature/feels-like stack. PR #48's `WeatherAssetCache` owns the single-entry icon buffer and identity; WeatherApp prepares missing assets before drawing. PR #49's `ForecastGraphRenderer` owns graph composition while Weather retains graph data access, scroll/clamping, touch/gesture policy, animation, canvas and screen composition. PR #50 is merged at `9bcddc503ab6a0d1eb15b1d32ecba9c255db80ca` with host, Arduino and physical validation confirmed. PR #51 is merged at `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276`; its strict C++11 host runner, Arduino IDE Verify, upload/boot and physical Waveshare regression were subsequently confirmed passed on 2026-11-25.

The Arduino `src/` layout has passed a compile/link spike using the recorded board configuration. The `TouchSample`, display ownership, CST816 reader, typed gesture-code, controller-level gesture-recognition, interaction-ownership, scroll-calculation and TimeService extractions are merged. PR #31 and PR #32 were verified, uploaded and physically regression-tested successfully. PR #32 adds a small `InteractionArbiter` for the active contact owner and the decision to suppress a duplicate controller gesture. Weather continues to choose the owner through its existing hit-tests and retains all view-specific drag, timing, graph and navigation policies. PR #33 adds a stateless `ScrollController` math helper; the user confirmed Arduino IDE Verify, upload/boot and physical metric-card, forecast-list and graph scroll regression on 2026-11-02. PR #34 moves system clock validity, UK timezone setup, TimeAPI synchronisation and retry policy into `src/services/TimeService.h`; the user confirmed its physical test, while IDE Verify remains unconfirmed. Weather retains the header redraw cache and forecast timezone offset. PR #35 moves Google Wi-Fi positioning, IP fallback and reverse-geocoding into `src/services/LocationService.h`, returning an explicit source/accuracy/timestamp-bearing fix while retaining Weather-facing coordinates and display behaviour. The user confirmed the physical provider/fallback and Weather regression passed before merge.

**Phase 1 extraction record and remaining acceptance criteria:**

- [x] **PR #27 — Extract `TouchSample`:** the five-field data-only type now lives in `src/input/TouchSample.h`. The firmware compiled, uploaded and passed physical input regression on the Waveshare board before merge.
- [x] **PR #28 — Extract display ownership:** `src/hardware/DisplayManager.h` owns ST7789 initialisation, logical dimensions, the three existing canvases and tab-transition render-target selection. It is merged at `31029cc4f3b9902bdc038ad1aab721b397ef4bc6` after the extraction and resource-lifecycle review fixes passed compile, upload and physical display/input regression.
- [ ] Record exact post-change canvas memory-region and internal-heap figures against the Phase 0 baseline when those diagnostic readings are available.
- [x] **PR #29 — Extract CST816 raw reader:** `src/hardware/Cst816Reader.h` owns I2C setup, device detection and raw sample decoding. The user confirmed successful compile, upload and physical input regression after review fixes. `Cst816Reader::begin(bool initBus = true)` supports already-initialised shared buses; `requestFrom()` uses `size_t`.
- [x] **PR #30 — Typed gesture codes:** `src/input/GestureCode.h` provides the typed `GestureCode` values and `constexpr` raw-byte decoder. The user reports the latest code was run and tested and all gestures remain intact.
- [x] **PR #31 — Gesture recogniser:** added `src/input/GestureRecognizer.h` to convert each `TouchSample` into a `GestureObservation` containing the typed controller gesture, raw-register transition details and touch-present/start/release edges. Weather hit testing, metric/list/graph ownership, drag policy, suppression, debounce and navigation actions remain in the sketch.
  - [x] Arduino IDE Verify passed on 2026-11-02 using ESP32 core 3.3.12 and the recorded 16 MB / OPI PSRAM FQBN. Build output: 1,149,427 bytes program storage (36% of 3 MiB app partition); 97,212 bytes global dynamic memory (29% of 327,680 bytes).
  - [x] Upload and physical regression passed, as confirmed by the user.
  - [x] Review follow-up removed the production-only unused `rawGesture` local; debug output now reads `observation.rawGesture` directly.
  - [x] PR #31 merged at `3568e34cc397b5ad42827d9bdce2ee2c8908b6b9` after the user's successful Verify, upload and physical regression.
- [x] **PR #32 — Interaction ownership/arbitration:** adds `src/input/InteractionArbiter.h` to track one active touch owner (metric panel, forecast list, graph or forecast control) and expose the controller-gesture suppression decision. Weather retains hit-testing and all view-specific policies. Metric/list candidates claim ownership only after vertical drag intent is established; graph/control ownership follows existing immediate-claim behaviour. Merged at `343eb7ed0120d947990cab48cec0c688177f4ec5`.
  - [x] Arduino Verify passed with the recorded FQBN and ESP32 core 3.3.12. Build output: 1,149,179 bytes program storage (36% of 3 MiB app partition); 97,212 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,468 bytes. ESP32-S3 image generation completed successfully.
  - [x] Uploaded and booted on the Waveshare ESP32-S3 Touch LCD 2; confirmed by the user.
  - [x] User confirmed the physical interaction regression passed, including metric/list candidate and axis-intent handling, drag ownership and duplicate-gesture suppression, graph ownership/quick swipe/hold drag, selector tap/cancellation and release/fresh-contact behaviour.
- [x] **PR #33 — Shared scroll calculations:** adds `src/ui/ScrollController.h` for drag delta, elastic resistance, bounded elastic position and nearest-step snapping. Metric, forecast-list and graph offsets, drag lifecycles, rendering, animations and graph-specific gesture policy remain in Weather. Standalone C++14 compilation, compile-time arithmetic checks, Arduino IDE Verify, upload/boot and physical scroll regression passed; the user confirmed the firmware and metric-card, forecast-list and graph behaviour on 2026-11-02.
- [x] **PR #34 — Time Service boundary (merged at `b11416b62ff91b7f917f16c8a484d0d2e6b7f02d`):** adds `src/services/TimeService.h` for Europe/London timezone configuration, clock validity/formatting, TimeAPI response validation and system-clock application, plus the existing retry/resynchronisation policy. Weather retains header redraw cadence/cache and `locationTimezoneOffset`; Wi-Fi lifecycle and the Google Wi-Fi → IP location chain remain unchanged. The user confirmed the physical test passed on 2026-11-02. Review follow-up removes allocation of discarded non-200 HTTP response bodies. Arduino Verify status was not separately confirmed.


- [x] **PR #35 — LocationService boundary:** `src/services/LocationService.h` owns Google Wi-Fi positioning, IP fallback and reverse-geocoding coordination. Physical provider/fallback and Weather regression passed; Arduino IDE Verify completed successfully at 1,150,279 bytes program storage and 97,228 bytes global dynamic memory.
- [x] **PR #36 — Shared HTTP request client (merged at `2cf68e08ddf7b569ea57777ca12147069f506b26`):** `src/services/HttpRequestClient.h` provides a single-use synchronous session for HTTP/TLS setup, timeout configuration, request methods, headers and response access. TimeService and LocationService use it for their requests. The final parser-follow-up Verify passed using the recorded Waveshare ESP32-S3 FQBN and ESP32 core 3.3.12: 1,151,215 bytes program storage (36%), 97,228 bytes global dynamic memory (29%), 230,452 bytes remaining, with ESP32-S3 and merged 16 MB flash image generation successful. The user confirmed upload/boot, successful Google Wi-Fi positioning (53.528682, -2.267461; reported accuracy about 18 m), reverse-geocoded place `Bury`, correct local clock, all tested interactions and current-weather/hourly-forecast data loading.
- [x] **PR #37 — Weather requests through shared HTTP client (merged at `65b3019ef6ae5a89ba25591430532bf646e3e51e`):** migrated icon download, current-weather GET and One Call forecast-page GET to `HttpRequestClient`. Arduino Verify passed on the exact Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN with ESP32 core 3.3.12: 1,151,707 bytes program storage (36%), 97,228 bytes global dynamic memory (29%), 230,452 bytes remaining; ESP32-S3 and merged 16 MB images generated. The user uploaded the firmware and confirmed all tests passed, including icon fetch/cache, current-weather data, One Call hourly forecast, UV/rain metrics, pagination/partial data and full interaction regression.
- [x] **PR #38 — WeatherDataService and data models (merged at `716670c118cec37488cd895117d533a69c31d407` on 2026-11-12):** `src/services/WeatherDataService.h` owns current-weather and One Call requests/parsing, `WeatherCurrentData`, `WeatherForecastData`, fixed 48-record `ForecastItem` storage, sequential three-page pagination, duplicate filtering, provider-timezone forecast labels, UV/rain metrics, partial-data/error state and offline demo fixture. The sketch retains Wi-Fi association, LocationService/provider selection, location coordinates, icon download/cache, loading/error drawing, view offsets, screen state, rendering and input; compatibility references keep existing renderers stable. Review follow-ups bound One Call non-200 diagnostics to 240 bytes in a fixed buffer, remove unused `locationTimezoneOffset` / `weatherMain` aliases, preserve first-valid-hour UV/rain semantics and delegate Wi-Fi-unavailable forecast state to the service. The user confirms hardware regression passed; per project convention Verify and upload/boot are treated as passed. Exact build/memory figures were not supplied. Preserve current-before-forecast order, timeout/TLS policy, three-page maximum, 48-record cap, duplicate filtering, provider timezone distinct from Europe/London clock and partial-data/error semantics.

- [x] **PR #39 — WeatherApp lifecycle shell (merged at `3c613363f3b57bebe4245350cc57a3d6aa7a52d6`):** `WeatherApp` begin/update/end coordination moves initial current-weather-then-forecast retrieval, initial render selection, touch/time/clock orchestration and ten-minute refresh cadence behind fixed callback hooks. C++11 host lifecycle checks passed and the user confirmed physical validation on Waveshare hardware. Per project convention, Verify/upload/boot are recorded as passed; exact build-size/memory figures were not supplied.
- [x] **PR #40 — WeatherViewState owner (merged at `266ef646022353dd57bb552fc17a7ba523ad8708`):** `src/apps/weather/WeatherViewState.h` owns the active Weather tab, metric/list/graph scroll positions and List/Graph mode. C++11 host tests passed; the user confirmed physical Waveshare regression before merge. By project convention, Arduino Verify and upload/boot are recorded as passed. Exact build-size/memory figures were not supplied.
- [x] **PR #41 — TextRenderer boundary (merged at `108805abfeb290e0b87b497960acff8e85bc7a3d`):** `src/ui/TextRenderer.h` owns shared text drawing, centring, width/height measurement, bounded two-line wrapping and the centred Weather-line helper. `weatherDashboard.ino` routes these calls through one renderer tied to `DisplayManager`; the renderer resolves the current target for every operation, including tab-transition composition. The final merged revision includes null-target guards for all public operations and corrected over-wide text clamping. The C++11 strict-warning host tests pass, including null-target and over-wide text cases. By project convention, the merge records Arduino IDE Verify, upload/boot and Waveshare regression as passed for the merged revision. The previously recorded Verify figures (1,164,219 bytes program storage; 97,380 bytes global dynamic memory; 230,300 bytes remaining) apply only to pre-review revision `36c4d634dc9ee3a66ed6c9ca4286d41b0b216700`; no build-size figures are claimed for the final merged head.
- [x] **PR #42 — HeaderRenderer boundary (merged at `ba92b8b53da8457caa18bb454f53c0d51ca6687a`):** `src/ui/HeaderRenderer.h` owns the fixed 36 px header background, location and clock text placement, divider and clock-only redraw region. Weather continues to resolve the location label, read `TimeService`, cache the last displayed clock and decide when to redraw; theme colours are passed into the renderer. The component uses `TextRenderer` and the current `DisplayManager::target()`, including transition composition. Focused C++11 strict-warning host tests passed. Arduino IDE compilation and upload/flash passed on the tested branch revision: 1,164,667 bytes program storage, 97,396 bytes global dynamic memory and 230,284 bytes remaining. The 16 MB image was generated, flash hashes verified and the board hard-reset. The user confirmed successful boot and full Waveshare physical regression on 2026-11-13, preserving header/clock, transition composition, Weather/Forecast, loading/error and existing interaction behaviour. Both HeaderRenderer and TextRenderer repository host runners passed. These build figures apply only to firmware revision `af09b7cf8388f60db81bcdce19fc5563d70b7d0c`, not to subsequent firmware revisions.
- [x] **PR #44 — StatusScreenRenderer boundary (merged at `4a567bef43a07a8f50ecd9deb434c67051104b70`):** `src/ui/StatusScreenRenderer.h` owns loading/error screen composition only: background clear, existing HeaderRenderer composition, loading title/message, error title/message and retry guidance. Weather supplies resolved location and clock strings and a seven-colour palette; it retains status/message selection, network lifecycle, TimeService access, location resolution, clock-cache policy and colour definitions. The renderer owns no Weather data, services, application state or display resources and follows the active `DisplayManager::target()`. All three strict C++11 repository host tests passed: `sh scripts/test-status-screen-renderer.sh` → `StatusScreenRenderer tests passed.`; `sh scripts/test-header-renderer.sh` → `HeaderRenderer tests passed.`; `sh scripts/test-text-renderer.sh` → `TextRenderer tests passed.`. The user confirmed firmware compilation and upload succeeded, all physical Waveshare tests passed and all existing interactions are preserved. No build-size or memory figures were supplied for this revision.

- [x] **PR #45 — ForecastListItemRenderer boundary (merged at `eebbfde0c1ac8fa45f95bc9de50762895656103d`):** `src/ui/ForecastListItemRenderer.h` owns one hourly forecast card, its compact vector condition icon, precipitation percentage formatting/clamping and clipped-edge card drawing. The sketch supplies a small item value (compact time, condition description, temperature, feels-like temperature and precipitation probability), target and viewport bounds. Weather retains forecast model access, time-label formatting, list/graph selection, viewport layout, scroll offsets, canvas lifecycle and screen composition. The strict C++11 runner passed on macOS (`ForecastListItemRenderer tests passed.`). The host `String` stub compatibility additions were committed in `5a916276049bc5e84a0e1ac759b0e5bee2fd3c0e`. All seven inline review threads were addressed and resolved. Arduino IDE Verify passed on the recorded ESP32-S3 16 MB / OPI PSRAM configuration using ESP32 core 3.3.12 and esptool 5.3.1; upload completed with flash hash verification and hard reset. The user confirmed the board booted and all physical Waveshare regression checks passed, with all existing interactions preserved. Build figures for the tested firmware revision `5a916276049bc5e84a0e1ac759b0e5bee2fd3c0e`: 1,165,831 bytes program storage (37% of 3 MiB application partition), 97,420 bytes global dynamic memory (29%), leaving 230,260 bytes. No behaviour change was reported.

- [x] **PR #46 — WeatherMetricCardRenderer boundary (merged at `f760713ac496fd3db57f55ccd7763f6b98fb92cd`):** `src/ui/WeatherMetricCardRenderer.h` owns the composition of one Weather metric card: panel background, label, responsive value text size/centering and partial-edge clipping. Weather retains metric data selection/formatting, visible-card selection, panel layout, scrolling, animations, canvas lifecycle, transition composition and direct-render fallback. The strict C++11 host tests passed; the user confirmed Arduino IDE Verify, upload/boot and full Waveshare physical regression passed with all existing interactions preserved. No build-size or memory figures are claimed for this revision.
- [x] **PR #47 — WeatherConditionsRenderer boundary (merged at `f983535c52adeaa3cf9e303960bb8c92af5545a6`):** `src/ui/WeatherConditionsRenderer.h` owns the responsive layout of the wrapped description, temperature and feels-like text. It receives formatted display strings, measured icon height and a colour palette, and delegates drawing to `TextRenderer`. Weather retains current-weather data selection/formatting, provider icon fetch/cache/decode, header, metric viewport, scroll state and screen/canvas composition. The strict C++11 host test, Arduino Verify, firmware upload/boot and physical Waveshare validation all passed; all existing interactions were preserved.
- [x] **PR #48 — WeatherAssetCache boundary (merged into `main` at `e59a8e508670959e99115c33dbff38c200503e9a`):** `src/apps/weather/WeatherAssetCache.h` owns icon-code identity, PNG-buffer validation, ownership, replacement and freeing. The sketch's downloader returns an owned buffer; WeatherApp calls the optional preparation hook after current-weather and forecast retrieval and before drawing, only when Weather is the selected view. `drawWeather()` only looks up the matching cached buffer, then PNGdec performs decode/display on the active display target. A miss or failed download keeps the safe no-icon fallback and does not initiate a request from drawing.
  - [x] Both latest strict C++11 host suites passed: `sh scripts/test-weather-asset-cache.sh` and `sh scripts/test-weather-app-asset-preparation.sh`. Coverage includes overlong icon-code rejection and Weather-versus-Forecast preparation ordering.
  - [x] Both Gemini review follow-ups were addressed and their inline threads resolved.
  - [x] Arduino IDE Verify passed on the Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN (`esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`), ESP32 core 3.3.12 and esptool 5.3.1. Build output: 1,166,523 bytes program storage (37% of the 3,145,728-byte application partition); 97,428 bytes global dynamic memory (29%), leaving 230,252 bytes.
  - [x] User confirmed firmware upload/boot and the complete physical Waveshare regression passed, with existing Weather/Forecast and interaction behaviour preserved (2026-11-16).
  - [x] Merged; no known outstanding review or validation items.
- [x] **PR #49 — ForecastGraphRenderer extraction (merged into `main` at `90311b142993465c37c6460b2a79ff56ac136c25`):** adds `src/ui/ForecastGraphRenderer.h` for the graph's visual composition: horizontal grid, temperature curve/points, existing condition icons, compact time/temperature labels and precipitation bars/labels. The sketch supplies forecast items through a small callback adapter and passes the active target, display width, origin and already-clamped scroll position. Weather retains forecast-model ownership, graph scroll state/clamping, point/hold/quick-swipe gesture policy, touch ownership, scroll animation, canvas redraw/flush/fallback and full Forecast screen composition.
  - [x] Added focused strict C++11 host test coverage and `sh scripts/test-forecast-graph-renderer.sh`.
  - [x] Run `sh scripts/test-forecast-graph-renderer.sh` with strict C++11 warnings; user confirmed `ForecastGraphRenderer tests passed.` (2026-11-17).
  - [x] Addressed Gemini Code Assist review feedback by guarding the Weather forecast adapter against indices at or beyond `WeatherForecastData::MaxRecords`; the inline thread is resolved.
  - [x] Arduino IDE Verify passed on 2026-11-17 using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM configuration, ESP32 core 3.3.12 and esptool 5.3.1: 1,166,767 bytes program storage (37% of the 3 MiB app partition); 97,444 bytes dynamic/global memory (29%), leaving 230,236 bytes.
  - [x] Firmware uploaded and successful boot confirmed by the user on 2026-11-17.
  - [x] Full physical graph/List/Weather regression passed, including labels, curve/points, condition icons, rain bars, edge clipping, scrolling/overscroll/snap, List/Graph switching, touch/gesture behaviour, tab transitions and canvas fallback (user-confirmed 2026-11-17).
  - [x] Weather and Forecast List mode and existing interactions remain working, as confirmed by the user.
  - [x] Defensive `WeatherForecastData::MaxRecords` adapter bounds check added in response to Gemini Code Assist review; inline review thread resolved.

  PR #49 is merged and has no known outstanding implementation or validation items. **PR #50 is merged and fully validated** at `9bcddc503ab6a0d1eb15b1d32ecba9c255db80ca`; `WeatherMetricsViewportRenderer` extracts metric viewport row selection, placement, background fill and card delegation. Its checked-in strict C++11 runner, Arduino Verify, upload/boot and full physical regression passed. **PR #51 is also merged and fully validated** at `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276`; `ForecastListViewportRenderer` extracts Forecast List row-window selection, base-offset bounds, row positioning, neighbouring partial-row selection and clipped/settled card composition, reusing `ForecastListItemRenderer`. Weather retains forecast data/compact-time formatting, List/Graph selection, scroll state/clamping, touch/gesture/animation policy, canvas selection/clear/flush, Graph rendering, fallback choice, controls/footer and full-screen/transition composition. The PR body left several checks unchecked at merge, but the user subsequently confirmed both viewport host runners, Arduino Verify, upload/boot and the complete physical Waveshare regression passed on merged `main` on 2026-11-25. No CI status checks were reported for the PR #51 merge commit; the validation evidence is the subsequent host-test output and user confirmation.

**Phase 1 tasks:**

- [ ] Split the monolithic sketch into logical modules using the structure validated in Phase 0.
- [ ] Separate platform / hardware responsibilities from Weather application logic.
- [ ] Establish clear ownership of shared state and resources.
- [ ] Introduce common data structures and service boundaries where justified.
- [x] Keep Weather as the first and only registered application through the Phase 1 extraction sequence; Remote Control was added separately in Phase 4 by merged PR #68.

**Acceptance criteria:**

- Firmware builds and runs on the existing hardware after each extraction.
- No intended functional or visual changes.
- Existing weather, forecast, graph, scrolling and touch behaviour pass the [regression checklist](docs/PHASE0_REGRESSION_CHECKLIST.md).
- No credentials enter tracked source files.
- Memory use is compared against the [Phase 0 memory baseline](docs/PHASE0_MEMORY_PROFILE.md).

### Phase 2 — Wi-Fi management and shared connectivity

**Status: COMPLETE — PRs #52–#58 are merged. PR #58 merged at `807c850afb1afb1588a874cb2e0acdc25032c3b3`; the transport boundary test, Arduino IDE Verify and user-confirmed physical regression passed. Google/IP API-failure fault injection remains deliberately deferred/non-blocking. Runtime heap/largest-block/PSRAM profiling remains outstanding. TLS certificate verification, synchronous request stages, NVS encryption and future cellular transport remain separate follow-ups.

**Completed in the current slice:**

- [x] Introduce the transport-neutral `ConnectivityBackend` contract and `NetworkType` values (`None`, `WiFi`, `Cellular`).
- [x] Add `WiFiBackend` for ESP32 Arduino station startup, connection status, disconnect and RSSI reporting.
- [x] Add `ConnectivityManager` with non-blocking `connect()` / `update()`, explicit state transitions, bounded 20-second timeout, millis-rollover-safe elapsed-time handling and detection of backend/driver background reconnection.
- [x] Preserve null/empty Wi-Fi passwords as `nullptr` for open-network association and pass the pointer directly to `WiFi.begin()`.
- [x] Add strict C++11 host runners for the manager and Wi-Fi backend; both passed in the implementation workspace, including background-reconnection and null-passphrase assertions.
- [x] Arduino IDE Verify passed using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM configuration, ESP32 core 3.3.12 and esptool 5.3.1. Build generated the ESP32-S3 application and merged 16 MB flash images: 1,168,551 bytes program storage (37% of 3,145,728 bytes); 97,476 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,204 bytes.
- [x] PR #52 merged into `main` at `bc1948019c31ce466ea97be34f205373d05c7954`.
- [x] Firmware upload completed on the Waveshare ESP32-S3 Touch LCD 2: bootloader, partition table, boot-app image and application image were written and each reported `Hash of data verified`; the upload ended with a hard reset via RTS.
- [x] User confirmed the physical tests passed after upload. Detailed runtime heap/largest-block/PSRAM figures were not supplied and remain separate from compile-time memory figures.
- [x] Route sketch connection-state checks used by TimeService and initial LocationService orchestration through the manager.
- [x] Poll manager state from the normal device loop.
- [x] **Second slice — state-driven Weather lifecycle:** `WeatherApp` now advances through `Connecting → ResolvingLocation → FetchingCurrentWeather → FetchingForecast → PreparingStartupAssets → Ready`. Periodic refresh uses the equivalent connection/current/forecast/render states.
- [x] Remove the synchronous `connectWiFi()` compatibility loop from the Weather sketch. The connection manager remains polled by the platform `loop()` while Weather continues input and time hooks during association.
- [x] Remove connection-start side effects from `fetchWeather()` and `fetchForecast()`; both consume the current platform connection state rather than starting their own association attempts.
- [x] Extend strict C++11 WeatherApp host coverage for pending connection, success, failure/offline fallback, sequential startup, refresh reconnection, view-specific asset preparation and stale Weather rendering.
- [x] Arduino IDE Verify passed on the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN using ESP32 core 3.3.12 and esptool 5.3.1: 1,169,075 bytes program storage (37%); 97,492 bytes global dynamic memory (29%), leaving 230,188 bytes.
- [x] Firmware upload/boot passed. The 1,171,456-byte application image was written and hash-verified; bootloader, partition table and boot-app writes were verified; the board hard-reset via RTS.
- [x] User confirmed all physical regression checks passed, including live pending-association behaviour, unavailable-AP fallback, location/weather/forecast loading, reconnect behaviour and existing Weather/Forecast/List/Graph/touch/scroll/gesture/transition interactions.
- [ ] Runtime free-heap/largest-block/PSRAM snapshot remains a separate profiling task; compile-time global-memory figures are not runtime measurements.

**Remaining Phase 2 work:**

- [x] Implement and validate the versioned, bounded Preferences/NVS profile store on `phase2/03-persistent-wifi-profiles`: five saved networks, preferred-profile selection, same-SSID credential replacement, forget semantics, CRC validation and first-boot-only `secrets.h` migration. The user ran both strict C++11 host suites, Arduino IDE Verify/upload and physical tests, including the invalid-compile-time-credentials proof that the live connection uses NVS.
- [x] Rerun `sh scripts/test-wifi-profile-store.sh` after the final automated-review fixes; both strict C++11 suites passed on the final PR head. All five inline review threads were answered and resolved; PR #54 is merged.
- [x] Build network scan, selection, password-entry, save, preferred-network and forget flows in PR #55; the user confirmed final validation and merged it into `main` at `4ba2017a02eb6e614b94c0f3df79e7540ed81e12`.
- [x] Add first-boot-only migration from compile-time `secrets.h` credentials when the NVS profile key is absent. Existing corrupt/unsupported records are not overwritten; a valid intentionally empty store does not resurrect the legacy profile.
- [x] Run `sh scripts/test-connectivity-manager.sh` on `phase2/05-connectivity-retry-policy`; the user confirmed `ConnectivityManager tests passed.`
- [x] The preceding periodic-refresh revision passed Arduino IDE Verify and firmware upload/hash verification on the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM target, ESP32 core 3.3.12 and esptool 5.3.1. User-supplied log (2026-11-25) reports 1,201,603 bytes program storage (38% of 3,145,728 bytes); 99,940 bytes global dynamic memory (30% of 327,680 bytes), leaving 227,740 bytes. The 1,201,744-byte application image was written and hash-verified, followed by hard reset via RTS. These figures do not validate the subsequent snapshot/connection-edge changes.
- [x] Add periodic saved-profile availability scanning to the Profiles screen: immediate scan on entry, 30-second refresh while visible, 5-second retry after a failed scan, no overlapping scan and pause on other settings screens. The policy and refresh host suite passed.
- [x] Arduino IDE Verify/upload and user-confirmed physical regression for the latest snapshot/connection-edge implementation. The user confirmed the full physical regression passes, including retained badge values during background scans and in-place `AVAILABLE` / `UNAVAILABLE` updates when connection edges trigger refreshes.
- [x] User re-ran `sh scripts/test-connectivity-manager.sh` and `sh scripts/test-wifi-availability-refresh-policy.sh` on 2026-11-25; both passed.
- [x] Add `WiFiAvailabilitySnapshot` to retain the last successfully completed scan independently from the live scanner. Starting or failing a refresh no longer clears visible badge information; `UNKNOWN` is used only before any successful scan.
- [x] Remove the transient `CHECKING` badge state from saved profiles. They retain their last `AVAILABLE` / `UNAVAILABLE` value during background scans, then update after a completed scan.
- [x] Detect connected/disconnected edges in the platform loop. While Saved Profiles is visible, either edge bypasses the 30-second cadence and starts an immediate background scan; the screen redraws on the connection edge and again when new scan results complete.
- [x] The new `WiFiAvailabilitySnapshot` strict C++11 host suite passed locally, covering first-scan unknown, retained results while scanning, retention after scan failure, successful replacement, empty successful results and reset.
- [x] User ran `sh scripts/test-wifi-availability-snapshot.sh` on the final PR #56 checkout; the strict C++11 snapshot suite passed.
- [x] Arduino IDE Verify and upload/hash verification for the final PR #56 head, followed by normal boot and user-confirmed physical retry/recovery plus badge-refresh regression on the Waveshare board. The supplied 2026-11-25 log reports 1,202,271 bytes program storage, 100,740 bytes global dynamic memory, 226,940 bytes remaining, a hash-verified application upload and hard reset via RTS. The implementation retries the active configured profile twice after the initial attempt, with 2 s then 4 s backoff (8 s cap), accepts driver recovery while waiting, restarts recovery after link loss and cancels pending retries on explicit disconnect. At boot the configured profile is the saved preferred profile; deliberate profile changes remain user-driven and only persist as preferred after successful association. Automatic roaming across other saved profiles is out of scope.
- [x] Move Google Wi-Fi positioning's scan/BSSID/RSSI/channel capability out of `LocationService` into `WiFiGeolocationScanner` plus `Esp32WiFiGeolocationScanBackend` (PR #57). The user reran the strict C++11 host script after the final workspace-buffer refinement; Arduino Verify/upload and general physical regression passed on 2026-11-26. Provider-failure API fault injection is deliberately deferred and non-blocking; the fallback code remains but those branches are unverified.
- [x] Review and narrow the HTTP/TLS boundary: `HttpRequestClient` now owns `NetworkClientSecure` from the ESP32 `NetworkClient` stack rather than the `WiFiClientSecure` alias. Existing HTTPClient request semantics, timeouts and explicit TLS policy remain unchanged.
- [x] Remove the remaining app-level Wi-Fi connection-state assumption from Weather icon preparation; it now gates through `ConnectivityManager.isConnected()`. Wi-Fi-only scan, RSSI and settings functionality intentionally remains in the platform composition root and Wi-Fi adapters.

**Current limitations:** Wi-Fi association no longer blocks the application loop, but Google Wi-Fi scanning/geolocation, IP geolocation, due TimeService/TimeAPI, HTTP/TLS and icon asset operations remain synchronous within their hooks/stages. PRs #56 and #57 are merged and their recorded validation remains unchanged; Google/IP provider-failure fault injection was deliberately deferred and those branches remain unverified/non-blocking. The current follow-up uses ESP32 `NetworkClientSecure` with `HTTPClient`, removing the `WiFiClientSecure` alias dependency, but still depends on the ESP32 `NetworkClient` IP stack. This does not implement a cellular modem transport: PPP/IP integration must be validated against the selected modem, and AT-command-native HTTP requires a separate adapter. TLS certificate verification is still not enforced by the existing explicit `InsecureCompatibility` call-site policy and remains a separate security task. The requests and icon preparation remain synchronous. The profile store persists credentials in NVS, but this code does not enable NVS/flash encryption; credential confidentiality at rest still depends on device configuration. Retry policy applies only to the configured profile and does not silently roam across saved profiles.

Initially, the manager can have only a Wi-Fi backend. Its interface should allow a future cellular backend without requiring application rewrites. See [Phase 2 connectivity design and handover](docs/PHASE2_CONNECTIVITY_MANAGER.md) for state transitions, ownership and follow-up slices.

**Acceptance criteria:**

- A user can change between saved Wi-Fi networks without recompiling or reflashing.
- Saved networks survive reboot.
- Incorrect or unavailable networks fail gracefully without locking up the UI.
- Weather and existing network-dependent features work through the shared service.
- The Weather app does not own Wi-Fi connection setup or modem-specific behaviour.

### Phase 3 — Reusable UI and interaction components

**Status: COMPLETE — PRs #59, #60 and #61 merged.** PRs #27–#33 delivered touch sampling, gesture recognition/arbitration and stateless scroll calculations. PR #40 extracted persistent Weather view selection; PRs #41–#51 completed focused renderer boundaries. PR #59 extracted per-view scroll state, PR #60 reconciled common scroll ranges, and PR #61 extracted the Forecast List/Graph selector presentation. Existing Weather input ownership, gesture policy, view state and screen composition remain with Weather where intended.

Tasks:

- [x] Extract raw touch sampling and semantic gesture recognition (PRs #27–#31).
- [x] Extract contact ownership/arbitration (PR #32).
- [x] Implement stateless scroll calculations (PR #33).
- [x] Extract persistent Weather view selection and canonical offsets (PR #40).
- [x] Extract incremental Weather, Forecast List and Graph rendering foundations (PRs #41–#51).
- [x] Separate per-view scroll-state ownership and pixel-to-viewport mapping (PR #59).
- [x] Reconcile shared scroll ranges across metric cards, Forecast List and Forecast Graph (PR #60).
- [x] Preserve graph-specific interaction policy and physical regression (PR #60).
- [x] Audit remaining UI patterns and extract `ForecastModeSelectorRenderer` (PR #61, merged at `451f3d158a892b00513fca462c24fa3ba3e2bc8b`).

The user confirmed host runner, Arduino Verify, upload/hash verification and full physical regression for PR #61. No generic button framework was introduced because the Wi-Fi settings painter has no second independent consumer.

### Phase 4 — Application Manager, launcher and shared platform services

**Status: Phase 4 lifecycle/launcher, P1 global location snapshot/background one-shot, Weather and Remote Control ownership, foreground input dispatch, Weather input ownership, explicit Weather/Remote suspend/resume specialisation, persistent Remote presets/runtime, the user-facing Remote preset editor and the Maps application are merged into main (PRs #62–#76 and #82–#84). Phase 5 decoded NEC learning is complete via PR #75. GNSS P2–P5 are merged through PR #81. PR #84 completed the raster tiled viewport and Wi-Fi settings restoration; the final strict C++11 workflow passed ([run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136)). The user confirms all Maps device checks pass, including Wi-Fi overlay restoration, tile-boundary panning, zoom/tile/cache behaviour, outdoor follow/recenter and extended runtime. Maps MVP acceptance is complete; offline maps, routing, geocoding and production provider review remain future scope.

#### Completed platform/application foundations

- [x] Add the platform-neutral `Application` lifecycle contract and fixed-capacity `ApplicationManager`.
- [x] Convert Weather into the first managed application and preserve its state across launcher leave/re-entry.
- [x] Add launcher-first boot, the platform-level swipe-up launcher, and the six-icon catalogue (Weather plus five visual placeholders).
- [x] Keep Wi-Fi association/retry and TimeService synchronisation in the platform loop.
- [x] Complete the Weather shared-header/Current Conditions identity/layout cleanup.
- [x] Implement and validate the P1 platform-owned location snapshot/background one-shot service in PR #67; the 13 reported host suites, Arduino IDE Verify, physical regression and successful-path runtime heap/stack measurements are complete.

PR #66 merged the launcher catalogue into `main` at `069adcbf32fae9141d92bcf32b686a5c8ad0257e`. PR #67 then merged the global location service into `main` at `6b3b04dd5a1dbbac8cf9c299a709a7d449a38ccc`. The shared location service is a completed platform capability. The WPI430 / NEO-7M provider is integrated through PRs #77–#79; PR #80 adds typed quality metadata and source/freshness arbitration. The receiver remains continuously powered/read because no power-enable line is wired; P5 now connects P2 tracking sessions to a separate GNSS sample publisher, without changing UART cadence or receiver power.

#### Completed second application — Remote Control (merged PR #68)

**Merge:** [PR #68 — Add Remote Control as second managed application](https://github.com/mdrmx/esp32-gadget/pull/68), merged into `main` on 2026-12-01 at `5357f2d9dc4a4dcd8d604d7b4b5c11865644920d`.

- [x] Add `RemoteCommandCatalog` with the 15 captured commands. Every entry uses NEC, 32 bits, address `0x04`; all 15 standalone transmissions were confirmed working by the user.
- [x] Add platform-owned transmit-only `IRTransceiverService` on GPIO 18. The fixed-catalogue app does not start or poll the IR receiver; this avoids the recurring receiver timer that previously interfered with touch. IR learning/capture is intentionally deferred to a separately designed mode.
- [x] Isolate the IRremote 4.7.1 implementation in `src/services/IrTransceiverService.cpp`. The initial integrated Arduino Verify exposed a `MATCH` identifier collision between IRremote's global function and PNGdec's global enum in the sketch translation unit; `IrTransceiverService.h` is now library-free, and only the dedicated `.cpp` includes IRremote. The user confirms the final firmware upload succeeds.
- [x] Add `RemoteControlApp` with stable ID `remote`, using the existing launcher tile and the shared `Application` lifecycle contract.
- [x] Add a dedicated 3×5 touch layout and renderer; platform touch sampling dispatches taps to Remote only while that app is active.
- [x] Add strict C++11 host test source and runner: `sh scripts/test-remote-control-app.sh`.
- [x] Run `sh scripts/test-remote-control-app.sh` after the PR review fixes; the user confirms `RemoteControlApp tests passed.` The suite covers command-grid coordinates, text cursor offsets and the guarded Wi-Fi restoration path in addition to existing catalogue, lifecycle, touch and timing coverage.
- [x] Complete final Arduino IDE firmware upload and physical validation on the Waveshare ESP32-S3; the user confirms the finished Remote Control UI works, with responsive touch, all 15 commands, 120 ms post-release highlight, no sent-command footer and incremental redraw.
- [x] Keep the integrated service transmit-only. The standalone receiver/transmitter tests remain confirmed; combined receive/transmit operation is not part of this slice, and receiver learning/capture remains deferred.
- [ ] Optional additional regression: rerun the existing ApplicationManager, launcher renderer, bottom-edge gesture and Weather state/asset host suites on the PR #68 merged `main` baseline. Prior passing results on `refinement/phase4-cleanup` are recorded separately; these four suites are not reported as rerun on the PR #68 merge head.

The merged PR #68 baseline used the fixed command catalogue and a transmit-only IR service. Subsequent PRs #72–#74 completed persistent user-defined presets and the touchscreen editor. Decoded NEC learning is implemented separately in Phase 5 / PR #75; raw timing capture, additional protocol families, combined receive/transmit mode and configurable repeat/hold behaviour remain later decisions.

#### Completed Weather input ownership — merged PR #70

**Merge:** [PR #70 — Extract Weather input and drag ownership into app controller](https://github.com/mdrmx/esp32-gadget/pull/70), merged into `main` on 2026-12-01 at `67902e675f7c23a6b7715679dc37391d043e7ee8`.

- [x] Add the Arduino-independent `WeatherInputController` as an owned member of `WeatherApp`; dispatch normalised foreground `ApplicationInputEvent` samples through it.
- [x] Move Weather-specific metrics/List/Graph/selector hit-testing, drag-intent resolution, interaction ownership, gesture arbitration, snapping, redraw throttling and duplicate-gesture suppression out of `weatherDashboard.ino`.
- [x] Keep CST816 sampling, raw-to-logical coordinate conversion, coarse platform gesture recognition, launcher/Wi-Fi priority and physical rendering adapters platform-owned.
- [x] Add 13 focused strict C++11 controller tests and the WeatherApp owned-controller integration assertion.
- [x] Pass all six strict C++11 Phase 4 host suites in GitHub Actions [run 46743436876](https://github.com/mdrmx/esp32-gadget/actions/runs/46743436876), including the Remote Control/Wi-Fi-modal regression guard.
- [x] Complete the supplied Arduino build/upload with flash hash verification and board reset; the user confirms the physical regression tests passed. The supplied build log does not contain a source commit SHA, so it cannot independently tie the uploaded image to the exact PR head.

This completes the Weather input ownership boundary. The platform delivers normalised input and owns hardware sampling/rendering; Weather owns the meaning and policy of its own interactions.

#### Completed Weather and Remote lifecycle specialisation — merged PR #71

**Merge:** [PR #71 — Specialise Weather and Remote application lifecycle](https://github.com/mdrmx/esp32-gadget/pull/71), merged into `main` on 2026-12-01 at `1f100c4ba5dab398269b1ed15b3ccd4320d08267`.

- [x] Make Weather `begin()` first-activation-only and move retained-state recovery into explicit `resume()`.
- [x] Preserve Weather's workflow stage, refresh cadence, selected view, fetched data, data service, asset cache and platform hooks across suspension; clear only transient input state.
- [x] Make Remote Control first activation and re-entry explicit; suspension cancels partial touch and temporary highlighting without transmitting.
- [x] Redraw Remote on resume while preserving last-command/send-result history.
- [x] Add regression assertions for lifecycle preconditions, state retention and transient-state cleanup.
- [x] Pass all six strict C++11 Phase 4 host suites on the merged PR branch in [GitHub Actions run 46754956230](https://github.com/mdrmx/esp32-gadget/actions/runs/46754956230).
- [x] The supplied Arduino log records a successful ESP32-S3 build/upload, flash hash verification and RTS reset. The user confirms all physical regressions pass. The log does not contain a source SHA, so the uploaded binary cannot independently be tied to the exact PR head.

This completes the explicit Weather/Remote lifecycle specialisation.

#### Completed Remote preset store foundation — merged PR #72

**Merge:** [PR #72 — Remote preset store foundation](https://github.com/mdrmx/esp32-gadget/pull/72), merged into `main`; the resulting main baseline is `ce23d8f8d9b6ee44d02e9826f2fbadf4179bef5a`.

- [x] Add the platform-neutral, injected-storage `RemotePresetStore` with capacity for four named presets and 15 logical command slots per preset.
- [x] Store NEC protocol, address and command value per logical slot, plus optional custom labels. Empty labels use the existing `RemoteCommandCatalog` label.
- [x] Add `PreferencesRemotePresetStorage` using the dedicated NVS namespace `remote_presets` and key `presets`.
- [x] Use a fixed-size, versioned and CRC32-checksummed encoded store. Reject corrupt/unsupported records rather than silently resetting them.
- [x] Pass the strict C++11 store and Preferences adapter tests in PR workflow [run 46757801525](https://github.com/mdrmx/esp32-gadget/actions/runs/46757801525).

#### Completed Remote preset runtime integration — merged PR #73

**Merge:** [PR #73 — Integrate persisted Remote presets into the running app](https://github.com/mdrmx/esp32-gadget/pull/73), merged into `main` on 2026-12-01 at `a80d73def53663e87255045c94700e169cdc45a1`. Final PR head: `81efe6c699c12e5761ed27c06cc23de42da262c4`.

- [x] In PR #73, initially compose `PreferencesRemotePresetStorage`, `RemotePresetStore` and `RemotePresetRuntime` in the sketch; PR #76 subsequently moves the store/runtime/editor ownership into `RemoteControlApp`.
- [x] On an empty store, persist a factory `Default` preset from the existing 15-command NEC catalogue; on later boots, load the persisted active preset.
- [x] Resolve each logical Remote button through the active preset and transmit its stored NEC address/value through the platform-owned `IRTransceiverService`.
- [x] Pass active-preset labels into both full and incremental renderer paths; retain catalogue labels for empty custom labels.
- [x] Fail closed: if storage is unavailable, corrupt or unsupported, disable transmission instead of silently overwriting saved data.
- [x] Address the three PR review comments about template-dependent `Preset` initialisation by removing constructor `memset` and using C++11 value assignment. All three review threads are resolved.
- [x] Pass all seven strict C++11 host runners in both the final PR workflow [run 46767962793](https://github.com/mdrmx/esp32-gadget/actions/runs/46767962793) and push workflow [run 46767973798](https://github.com/mdrmx/esp32-gadget/actions/runs/46767973798).
- [x] User-confirmed device validation: after a reboot, startup again reported `[IR] Active preset 'Default' ready (15 commands)`; all 15 Remote commands were tested and each operated the TV as intended. The supplied serial log does not carry a source SHA, so it cannot independently identify the exact binary.

The PR #73 runtime was an intermediate composition: the subsequent PR #76 moves `RemotePresetStore`, `RemotePresetRuntime` and `RemotePresetEditor` into `RemoteControlApp`. The user-facing editor and its SAVE / SAVE AS / DISCARD / confirmed DELETE flows are complete in PR #74, and bounded decoded NEC learning/capture is complete in PR #75. Normal operation remains transmit-only; periodic receiver sampling remains disabled because it previously interfered with touch.

#### Location work — retained and paused

- [x] P1 global snapshot and background one-shot lookup from boot; Weather is a read-only snapshot consumer.
- [x] P2 bounded consumer one-shot demand and tracking-session management — merged through PR #78; P5 connects session demand to a separate GNSS sample stream with cadence/movement filtering.
- [x] P3 GNSS provider — WPI430 UART adapter/provider and shared-snapshot publication merged through PR #79; user-confirmed acquisition-order tests passed.
- [x] Implement the first provider-neutral Maps app consumer and merge PR #82 into `main` at `315ceb5bea7fff7c98b7a31873aaeb162cb1b7c9`: register launcher ID `map`, consume the shared location snapshot and tracking publisher, expose explicit tracking start/stop, and display source/GNSS/tracking diagnostics.

See [Phase 4 Location Coordination](docs/PHASE4_LOCATION_COORDINATION.md) for the completed P1 contract, measurements and explicitly deferred follow-ups.

#### Other Phase 4 follow-ups

- [x] Move `WeatherViewState` (tab, scroll positions and forecast presentation mode) and `WeatherAssetCache` into `WeatherApp`; remove the former global state objects and six sketch aliases on `phase4/06-active-application-input-dispatch`.
- [x] Move `WeatherDataService` and its current/forecast models into `Esp32WeatherApp`, an ESP32-specific subclass of the Arduino-free `WeatherApp`; remove the sketch-level service object, model references and field aliases.
- [x] Move Weather metrics/list/graph transient gesture and drag state, control-touch state, gesture suppression/debounce state and interaction arbiter into app-owned `WeatherInputState`; reset this state on app suspension while retaining view/data/cache.
- [x] Move detailed Weather hit-testing, drag calculations and gesture/action policy into the app-owned `WeatherInputController` (merged PR #70).
- [x] Complete foreground application input dispatch and explicit lifecycle work in merged PR #69; all five strict C++11 host suites, Arduino build/upload and Waveshare physical regression passed.
- [x] Specialise suspend/resume behaviour for Weather and Remote Control in merged PR #71; both apps now define explicit first-start, resume and suspend policies.
- [x] Implement the Remote presets foundation in merged PR #72: bounded named presets, 15 NEC mappings per preset, optional custom labels and a platform-neutral versioned/CRC32 NVS store.
- [x] Integrate persisted presets into the running app in merged PR #73: first-boot Default creation, active-preset loading, mapped transmissions, dynamic labels and fail-closed storage handling. User-confirmed reboot persistence and all 15 command transmissions.
- [x] Complete the user-facing Remote preset list/editor in merged PR #74: SETTINGS entry point, label/NEC mapping edits, SAVE, SAVE AS, DISCARD, confirmed DELETE, final-preset protection, active-preset fallback and incremental redraw.
- [x] Complete the Remote Control application-ownership boundary in merged PR #76: `RemoteControlApp` owns `RemotePresetStore`, `RemotePresetRuntime`, `RemotePresetEditor`, editor drafts, preset initialisation/retry, mapping resolution and foreground interaction. The platform composition root retains the Preferences storage adapter and physical IR services; the platform-owned renderer receives the app-owned editor by reference.
- [x] On Remote suspension, discard unsaved editor state and cancel active NEC learning while retaining persisted presets and healthy runtime state. Keep `IRNecCaptureService.update()` advancing from the platform loop regardless of foreground application or modal state.
- [x] Keep the normal Remote app transmit-only and do not start the periodic IR receiver sampler; the separate Phase 5 learning service uses explicitly started RMT RX capture.
- [x] Complete physical decoded NEC learning validation in Phase 5. Raw timing learning, extra protocols, combined receive/transmit and repeat/hold remain outside the IR MVP.

### Phase 5 — IR Remote MVP completion: decoded NEC learning

**Status: COMPLETE AND MERGED — PR #75 merged on 2026-12-02 at `07a8730f8b3bbed28a688e3b5ea548e329538d18`; host CI, firmware build/upload and all physical acceptance checks passed**

The existing Remote Control application sends the 15 captured NEC commands, persists editable presets and provides the complete preset UI. This phase adds the final minimum user-facing capability: learn one decoded NEC command from an existing remote and assign it to the currently selected button.

**Implemented on `phase5/01-bounded-nec-learning` (PR #75):**

- [x] Add a platform-neutral NEC frame decoder for standard and extended 32-bit NEC frames.
- [x] Validate command/inverse bytes and reject malformed or truncated frames. Repeat frames are recognised but never accepted as a new mapping.
- [x] Add a bounded ESP32-S3 RMT RX capture service. Reception starts only after the user taps LEARN; no receiver is started at boot and no periodic IRremote receiver sampler is reintroduced.
- [x] Bound each capture session to 8 seconds, with at most four malformed complete-frame attempts. Empty receive windows and valid NEC repeats do not consume the malformed-frame budget. Success, timeout, error and cancel release the RMT channel.
- [x] Add a LEARN page to the existing per-button editor, with listening, captured, timeout, invalid-frame, receiver-error and unconfigured states.
- [x] Show the decoded address and command for review. USE copies the values into the editor's unsaved working copy; the existing SAVE action remains required to persist the mapping. RETRY and CANCEL are provided where appropriate.
- [x] Add strict C++11 host tests for the decoder, capture-service lifecycle, bounded timeout/attempt semantics and editor integration. The `strict-cpp11` checks passed on implementation/review-fix commit `95fc1b9c63c4012c8b8a6540f81e080bacc83fca` (PR run [46865281481](https://github.com/mdrmx/esp32-gadget/actions/runs/46865281481), push run [46865269353](https://github.com/mdrmx/esp32-gadget/actions/runs/46865269353)).
- [x] Confirm receiver hardware and wiring: Elegoo demodulating receiver OUT→GPIO6 (Waveshare ESP32-S3-Touch-LCD-2 P1 pin 5 / board pin 26), VCC→3V3 and GND→common ground. `src/hardware/IRHardwareConfig.h` sets `IR_RECEIVER_INPUT_PIN = 6`. The existing IR transmitter remains on GPIO18 with its emitter PCB and 220 Ω series resistor.
- [x] User-confirmed on-device NEC happy path using an Aura A40 U26012 remote: LEARN starts capture, the NEC command is decoded and previewed, USE applies it to the working copy, and SAVE completes the mapping workflow.
- [x] User-confirmed Arduino IDE Verify/upload on the PR branch using ESP32 core 3.3.12. The uploaded log reports 1,264,786 bytes program storage (40% of 3,145,728 bytes), 104,916 bytes global dynamic memory (32% of 327,680 bytes), `Hash of data verified.` and `Hard resetting via RTS pin...`. The supplied log does not embed the Git SHA; the user confirms this build/upload was performed on the PR head.
- [x] Physical DISCARD isolation: the original saved preset remains unchanged after learning/USE and DISCARD.
- [x] Physical eight-second capture timeout.
- [x] Physical RETRY starts a fresh bounded session.
- [x] Physical CANCEL exits capture and releases the RMT receive resource.
- [x] Unsupported/malformed signals are rejected without producing a mapping.
- [x] NEC repeat frames are ignored rather than accepted as new mappings.
- [x] Capacitive touch remains responsive during active capture.
- [x] All 15 existing IR transmitter commands continue to work after receive capture and cleanup.

**Acceptance result:** all nine user-reported physical checks and both final-head strict C++11 CI workflows are complete. PR #75 merged into `main` on 2026-12-02 at `07a8730f8b3bbed28a688e3b5ea548e329538d18`. The decoded NEC-learning MVP is closed. Do not expand it into raw timing capture or additional protocols without a separate decision.

Keep normal Remote operation transmit-only. Do not add raw timing capture, arbitrary protocol decoding, continuous receive, combined receive/transmit or repeat/hold transmitter behaviour to this MVP. Those remain separate future decisions.

### Phase 6 — Raspberry Pi Home Portal, household interface and remote home control

**Status: PAUSED BY USER DIRECTION. HOME PORTAL PLATFORM AND HOUSEHOLD KIOSK REMAIN DEPLOYED; BOILER PROTOCOL INVESTIGATION, GADGET CLIENT AND SECURE NETWORK ACCESS ARE ON HOLD.**

The user explicitly requested that Phase 6 be paused while other ideas are discussed. Do not continue the CC1101 boiler investigation, adapter, Gadget Home client or secure network-access work unless the user explicitly reopens Phase 6.

This phase establishes the Pi as the **authoritative home control plane and shared home-state service**, with the attached touchscreen as the household's definitive interface and the ESP32 Gadget as an authenticated client. The existing boiler/thermostat RF system via CC1101 is the first device integration. This is not a generic RF experimentation phase.

**Confirmed platform and deployed Home Portal baseline:**

- Raspberry Pi 3 Model B Rev 1.2.
- Debian GNU/Linux 13.8 (Trixie), ARM64; Node.js 26.14.0 and npm 11.21.3.
- Official DSI touchscreen at 800 × 480; display and FT5x06 touch input validated.
- Home Portal Express/SQLite service deployed under the home-portal systemd service.
- Household Chromium kiosk, server-side authenticated state/event bridge, stale-observation presentation and Labwc autostart deployed and reboot-validated.
- Production API remains bound to 127.0.0.1:8787; it has not been opened to the LAN or public internet.
- CC1101 is connected for receive-side investigation. The observed target transmission baseline is approximately 433.920 MHz OOK. The exact thermostat/receiver make/model and verified protocol semantics remain to be established.

The Home Portal implementation lives in the separate [mdrmx/home-portal repository](https://github.com/mdrmx/home-portal). Its deployed foundation provides device/capability registration, separate desired and observed state, authenticated scoped API clients, persistent idempotent command lifecycle, a unified home-event journal with authenticated SSE replay/live delivery, a simulated adapter and the household kiosk. Its documented Pi validation includes the production systemd service, loopback listener and kiosk autostart; see the [Home Portal roadmap](https://github.com/mdrmx/home-portal/blob/main/docs/HOME_PORTAL_ROADMAP.md).

**Product and authority boundary:** the Pi is the brain of the home. All home-scoped devices registered with it are controlled through the Pi's command service and represented in its shared home state. The home touchscreen is the family-facing definitive interface, usable whether or not the Gadget is present. The Gadget is a client of the same Home API. It remains independently authoritative for its personal domain and may communicate directly with personal/non-home devices that are not registered as home assets.

**Phase 6A — Pi, Home Portal and authoritative home-state foundation:**

- [x] Raspberry Pi boots and runs Debian 13.8 (Trixie, ARM64).
- [x] Validate the official 800 × 480 touchscreen display and touch input.
- [x] Establish the systemd service lifecycle, restart and logging conventions.
- [x] Create the modular Node.js/Express Home Portal service with SQLite persistence.
- [x] Define stable home-device identities and capability descriptions.
- [x] Implement the authoritative Home State Manager, including separate desired/reported state, observation provenance, timestamp and freshness.
- [x] Implement authenticated API clients, scoped bearer tokens, expiry/revocation and request limiting.
- [x] Implement persistent command handling, idempotency and conservative handling of uncertain outcomes.
- [x] Implement the unified persistent home-event journal and authenticated SSE replay/live delivery.
- [x] Implement and deploy the household touchscreen interface, same-origin server-side state/event bridge and stale-observation labels.
- [x] Configure kiosk autostart and verify launch/dashboard behaviour after reboot.
- [x] Keep the production API loopback-only and the household UI credential server-side.
- [ ] Expose the Home API to the home LAN through a deliberately secured access boundary for the Gadget.
- [ ] Implement secure remote ingress to the same Home API; do not expose it directly to the public internet or use unauthenticated port forwarding.

**Phase 6B — CC1101 and target boiler system:**

- [ ] Identify the exact thermostat and boiler receiver make/model.
- [x] Establish an observed target frequency of approximately 433.920 MHz.
- [x] Establish an OOK receive/capture baseline and verify CC1101 identity (PARTNUM 0x00, VERSION 0x14).
- [x] Capture multiple direction-labelled heat-demand ON/OFF transitions; the current investigation records 11 captures.
- [ ] Complete the agreed continuous capture across several labelled DAY/NIGHT transitions.
- [ ] Confirm frame boundary, bit order, payload structure, checksum/parity and command semantics. Candidate A/B words are provisional; bit 32 correlates with demand direction in the current capture set but may still be a state field or parity/checksum effect.
- [ ] Confirm the final CC1101 breakout revision, crystal/frequency variant, antenna, supply/logic requirements and complete wiring record.
- [ ] Validate the full receive path and timing before considering transmission.
- [ ] Check applicable UK frequency, output-power, antenna and duty-cycle conditions before any transmission.
- [ ] Only after evidence is sufficient, implement the minimum target-specific protocol adapter.
- [ ] Retain the original thermostat, boiler receiver and manufacturer safety controls; do not bypass safety circuitry.

**Phase 6C — Gadget Home client and local acceptance:**

- [ ] Register the Gadget-facing Home/Smart Home app behind the existing Smart Home launcher tile (currently artwork-only).
- [ ] Create a least-privilege Gadget client identity and connect it through the secured Home API LAN boundary.
- [ ] Expose the boiler capability and later home devices through the Home Portal's authenticated Home API.
- [ ] Validate command/state flow from the household UI and Gadget against the same Pi-owned home state.
- [ ] Distinguish command accepted, RF transmitted, protocol acknowledged and state confirmed/observed.
- [ ] Do not report confirmed boiler state when the underlying one-way protocol cannot prove it.
- [ ] Handle Home Portal restart, API timeout and LAN loss gracefully.
- [ ] Confirm the Home Portal remains useful when the Gadget is absent.
- [ ] Confirm the Gadget's personal functions remain independent when the Pi is unavailable.

**Phase 6D — Secure remote access:**

- [ ] Provide a secure authenticated remote ingress path to the same Home API.
- [ ] Validate away-from-home access through a Wi-Fi uplink (for example, a phone hotspot); cellular remains unimplemented and deferred.
- [ ] Confirm household state and command semantics remain the same for local and remote Gadget use.

**Acceptance criteria:** the Home Portal platform and household touchscreen are deployed independently of the Gadget; the target heating protocol is established before transmission; the Pi owns one authoritative home-state/command model; registered home commands route through the Pi; state reporting reflects what can actually be confirmed; the Gadget accesses the same API through secured local and remote paths; and the original heating safety arrangements remain intact.

### Phase 7 — GNSS provider integration

**Status: GNSS/TRACKING FOUNDATION AND MAPS MVP COMPLETE (PRs #77–#84 MERGED); OPTIONAL QUANTITATIVE TRACKING-POLICY PROFILING AND FUTURE NAVIGATION FEATURES REMAIN SEPARATE.**

The selected receiver is the Whadda WPI430 using a u-blox NEO-7M. Hardware bring-up is complete on the Waveshare ESP32-S3 Touch LCD 2: 3V3 supply, common ground, receiver TXD to GPIO44 (ESP32 RX), receiver RXD to GPIO43 (ESP32 TX), 9600 baud, 8N1. The receiver has no separately wired power-enable pin, so the provider remains powered and continuously drains its UART stream outside deterministic demo mode. See [GNSS Hardware Validation](docs/GNSS_HARDWARE_VALIDATION.md).

- [x] Acquire the selected WPI430 / NEO-7M module and verify supply, UART wiring and NMEA output.
- [x] Obtain a sustained outdoor autonomous 3D fix; raw-NMEA coordinate was user-verified within 2–4 metres. Integrated firmware test on 2026-12-17 reported 53.528735, -2.267590 within approximately 2–3 metres.
- [x] Complete the platform-neutral NMEA parser and strict C++11 host tests (PR #77).
- [x] Implement the bounded P2 one-shot request and tracking-session contract (PR #78).
- [x] Add the bounded Serial1 stream adapter/provider and main-loop publication of coherent RMC/GGA fixes (PR #79); GNSS-first and Wi-Fi-first acquisition orders validated.
- [x] Add typed GGA/GSA snapshot metadata for fix quality/type, satellites used and DOP, preserving separate timestamps and never converting DOP to metre accuracy.
- [x] Add source-priority and freshness arbitration: GNSS 5 seconds, network sources one hour; stale GNSS permits Wi-Fi/IP fallback and fresh GNSS regains priority (PR #80).
- [x] Exercise source handover on-device, including configured fallback / Google Wi-Fi / GNSS and network fallback after GNSS staleness.
- [x] Connect GNSS tracking capability and P2 session demand to a separate interval/movement-filtered sample stream while keeping UART draining and the shared latest-known snapshot continuous (PR #81).
- [x] Pass P5 strict C++11 host CI — all 17 workflow stages passed ([run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268)).
- [x] Implement Maps as the first tracking consumer (PR #82); the app starts/stops sessions explicitly and releases its token on suspension. The 18-stage strict C++11 workflow passed ([run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601)).
- [x] Add the MapTiler raster tile foundation and background worker (PR #83); the 18-stage strict C++11 workflow passed ([run 50291591922](https://github.com/mdrmx/esp32-gadget/actions/runs/50291591922)).
- [x] Add the interactive tiled viewport, six-entry PSRAM LRU cache, pan, zoom 13–19, live follow, recenter and full-frame Wi-Fi-modal restoration (PR #84).
- [x] Pass final PR #84 strict C++11 host CI ([run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136)).
- [x] Confirm the user-reported Waveshare device regressions: Wi-Fi settings restoration, tile-boundary panning, zoom/tile/cache behaviour, outdoor follow/recenter and extended runtime without observed memory pressure, rendering artefacts or stalled tile requests.
- [ ] Optional extended tracking-policy measurement: quantitatively instrument the 1,000 ms / 5 m publication thresholds, stationary operation, final-session release, freshness loss/recovery and suspend/resume. This is not an outstanding Maps MVP acceptance gate.
- [ ] Optional follow-up: exercise GNSS 2D/3D/no-fix transitions under controlled conditions if those states need additional product-level evidence.

Maps MVP scope is closed. MapTiler Cloud Free remains a non-commercial/prototyping provider choice requiring a user key and attribution. Production provider review, persistent offline storage, routing and geocoding remain future decisions, not part of this completed phase.

### Phase 8 — NFC reader/writer application

**Status: DEFERRED — HARDWARE PURCHASE PENDING**

Preferred purchase candidate discussed: Seeed Grove NFC using the PN532, rather than making the older MFRC522-based Velleman VMA405 the preferred new purchase. The exact purchased module, interface configuration and board revision must be confirmed before wiring or library decisions.

- [ ] Acquire the selected PN532 module.
- [ ] Confirm supply, logic, UART/I²C configuration and pin availability on the ESP32-S3.
- [ ] Verify module communication and reliable tag detection.
- [ ] Read UIDs from the supplied/test tags.
- [ ] Identify tag families and memory layout before defining data formats.
- [ ] Test authenticated reads and writes on sacrificial test tags only.
- [ ] Define the first user-facing NFC utility and its storage/security model.
- [ ] Add focused host tests for platform-neutral tag handling and physical tests for the hardware adapter.
- [ ] Validate NFC polling alongside touch, Weather and Remote operation.

Do not assume universal phone, payment-card or credential compatibility. Keep card emulation, secure credentials and unsupported NFC technologies outside the first scope unless separately agreed.

### Phase 9 — Integrated IR transceiver hardware upgrade

**Status: DEFERRED — HARDWARE PURCHASE PENDING**

Preferred simple assembled-board candidate discussed: Adafruit ADA5990, combining a 940 nm IR emitter/driver and 38 kHz receiver. This is a hardware upgrade to the completed NEC MVP, not a reopening of Phase 5.

- [ ] Acquire the ADA5990 module and suitable cable.
- [ ] Confirm power budget, signal levels and GPIO mapping against the Waveshare board.
- [ ] Validate simultaneous/alternating transmit and receive behaviour.
- [ ] Preserve all existing NEC commands, saved presets, editor and decoded learning workflow.
- [ ] Validate range, orientation and reception reliability.
- [ ] Confirm touch responsiveness and all existing application regressions.
- [ ] Keep raw timing learning and additional IR protocol families as separate decisions.

### Phase 10 — LoRa companion ecosystem and tiered voice investigation

**Status: DEFERRED — LOW PRIORITY; USER-TRIGGERED INVESTIGATION ONLY.**

Explore a small private ecosystem of pocket-sized ESP32 companion devices for an initial group of approximately 3–10 people. The refined user-approved architecture has two independent communications planes:

**Permanent LoRa data plane**

- All text messages, GNSS position reports, SOS events/acknowledgements, presence and device-status data always use LoRa.
- Adaptive location reporting balances movement, freshness, battery, link quality, group size and legal airtime constraints.
- Optional LoRa data-message relaying may be investigated separately.
- Data/text do not silently fall back to Wi-Fi or cellular when LoRa is unavailable.

**Tiered voice plane**

1. **Local voice:** BLE for nearby peer discovery and session negotiation; Wi-Fi carries encrypted audio over a local network without internet. Use 2.4 GHz as the initial common-band candidate for compatibility with the existing ESP32-S3 Gadget, but measure festival congestion.
2. **Cellular voice:** 4G LTE IP push-to-talk, with 5G optional, through a group communications service. The service coordinates sessions and forwards end-to-end encrypted media. Onboard modem and SIM/eSIM per companion remain candidates, not decisions.
3. **Independent radio voice:** direct encrypted digital half-duplex radio if local Wi-Fi and cellular paths are unavailable. CC1101 continuous streaming plus Codec2 is an experimental candidate; other properly authorised digital-radio arrangements may be more suitable.

A future `VoiceTransportManager` should select a usable bearer based on authenticated peer reachability, measured loss/latency/jitter, cellular health, radio quality, group compatibility and power policy. Use hysteresis to avoid flapping. Start with one common bearer per group; mixed-bearer routing is later work. If no safe/compliant bearer exists, voice is unavailable while LoRa data continues where possible.

**Festival coexistence and privacy are design requirements.** Do not assume PMR446 or another shared licence-exempt channel is private or free from interference. Do not transmit on venue/security/medical/emergency assignments or autonomously scan and transmit on an apparently quiet frequency. Tier 3 must remain disabled until its UK regulatory, equipment-conformity and site-specific operating profile is validated. Encrypt voice end-to-end across all bearers and authenticate group membership independently of RF reachability.

The user's proposed Waveshare ESP32-C5-LCD-1.47-M and preliminary alternatives (Heltec WiFi LoRa 32 V4, Heltec Wireless Tracker V2, LILYGO T3-S3, Waveshare ESP32-S3-LCD-1.47 and LILYGO T-LoRa Pager) remain research candidates only. No board, radio variant, modem, antenna, codec, server or protocol is selected.

The main Gadget remains the richer user interface and Maps display. Its local `LocationSnapshotStore` and GNSS arbitration continue to represent the Gadget itself. Remote companions require a separate platform-owned peer-location collection; Maps may render it as a separate overlay without replacing the local position. The existing Gadget `ConnectivityManager` is not automatically the future voice selector.

When the user explicitly activates this investigation, assess local Wi-Fi discovery/media, cellular PTT, direct-radio feasibility and UK rules, automatic selection/failover, mixed-bearer group routing, end-to-end privacy, LoRa airtime, power, antennas, battery, enclosure and venue deployment. Deliver a measured feasibility and prototype proposal. Do not purchase hardware or implement firmware automatically.

The detailed proposal is in [LoRa Companion Ecosystem Investigation](docs/LORA_COMPANION_ECOSYSTEM_INVESTIGATION.md) and [Companion Voice Transport Architecture](docs/COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md). Phase 10 remains deferred and does not displace the user's selected work; Phase 6 remains separately paused.

### Deferred — broader RF exploration

The boiler/thermostat integration in Phase 6 is the first specific CC1101 use case. It replaces the earlier idea of starting with a generic 433 MHz receive/scanner experiment. Do not start a broad RF phase ahead of the boiler target.

Additional RF devices, generic sub-GHz scanning, sensor networking, digital voice and other protocols remain later investigations. Confirm each target device's frequency, protocol, security and applicable UK radio requirements before extending the CC1101 work.

### Deferred — Cellular integration (formerly Phase 5)

**Status: DEFERRED — NOT PART OF THE NEXT IMPLEMENTATION SEQUENCE**

The A7670E Cat-1 / GNSS HAT has been discussed as a candidate, but cellular integration remains a separate future decision. Revisit modem purchase, regional band support, networking mode, TLS, power delivery and battery suitability when cellular is explicitly reprioritised.

### Maps MVP complete — future navigation extensions deferred

**Status: MAPS MVP IMPLEMENTED, MERGED AND HARDWARE-VALIDATED (PRs #82–#84).**

PR #82 introduced the provider-neutral Maps application as the first P5 tracking consumer. PR #83 added the first MapTiler raster tile. PR #84 completed the interactive tiled viewport and merged into main on 2026-12-19 at 8b300f4723359ba015fc1e049b9a952642c5f8b9.

The delivered MVP includes:
- Shared Location Service and tracking-publisher consumption; no app-owned GNSS UART, NMEA or network geolocation implementation.
- MapTiler Cloud Streets raster XYZ PNG tiles at native 256 × 256 resolution.
- 304 × 128 viewport, six-entry PSRAM LRU cache and low-priority single-flight HTTPS tile worker.
- Touch drag-to-pan, zoom levels 13–19, live follow and recenter.
- Region-limited redraw for map/tile updates and full Maps-frame restoration after Wi-Fi preferences closes.
- Map attribution and user-owned local API-key handling; no key is committed.

The final PR #84 strict C++11 workflow passed in [run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136). The user confirms that Wi-Fi overlay restoration, tile-boundary panning, zoom/tile/cache behaviour, outdoor follow/recenter and extended runtime all pass on the Waveshare device. No further Maps MVP device validation remains outstanding. See [Maps raster-tile MVP](docs/MAPS_RASTER_MVP.md).

**Future scope deliberately not included:** persistent/offline regional maps, routing, route geometry, geocoding, address/place search and turn-by-turn guidance. Reassess provider terms before commercial/public distribution; the current MapTiler Cloud Free choice is for non-commercial prototyping and requires attribution and a user-owned key.

## 7. Validation and regression principles

Every phase must protect the working device.

### Existing Weather regression checklist

At minimum, re-test the following on the physical Waveshare board after relevant changes:

- Display initialisation, orientation, backlight and overall rendering.
- Touch controller detection and raw touch sampling.
- Swipe between current weather and forecast.
- Vertical scrolling of metric cards.
- Forecast list scrolling and boundaries.
- Switching between forecast list and graph.
- Graph drag, point selection/positioning and gesture suppression.
- Return navigation and tab transition behaviour.
- Clock display and time synchronisation.
- Weather and hourly forecast requests.
- Google Wi-Fi geolocation and IP fallback.
- Offline/demo behaviour and graceful network failure.
- Periodic refresh without interaction becoming unresponsive.

Use the offline demo mode for UI and interaction work where possible. Use live API mode only when validating network integrations. Keep the documented demo-mode setting aligned with the actual firmware.

### Memory and performance

- Record free heap, largest free block and PSRAM use where available.
- Compare canvas allocation and buffer lifetime before and after refactors.
- Avoid allocating large per-app buffers without a demonstrated need.
- Investigate buffer reuse through shared display services.
- Check that connection attempts and API operations do not starve touch polling or rendering.
- Measure rather than assume that an abstraction is lighter or faster.

### Credentials and security

- Never commit secrets.h, Wi-Fi passwords, API keys or SIM credentials.
- Do not paste secrets into source comments, PR descriptions or logs.
- Review current TLS certificate-validation behaviour as a separate security improvement; current insecure TLS configuration should not be silently propagated as the final platform standard.
- Keep cellular APN and SIM configuration out of application code.

## 8. Development workflow and change control

- Work from a dedicated feature branch created from an up-to-date `main` for code and feature work.
- Keep code changes grouped into small, understandable PRs.
- Do not push code changes directly to `main`. Documentation-only status/handover maintenance may be committed directly to `main` when the user explicitly instructs it; in that case, do not create a separate documentation branch.
- Do not merge a PR unless the user explicitly asks.
- Preserve a known-good firmware baseline and make rollback straightforward.
- Each PR should state what changed, what did not change, what was tested and any manual hardware checks still required.
- Avoid combining architecture extraction with unrelated UI redesign or new application features.
- Prefer a behaviour-preserving extraction before optimising or redesigning the extracted code.
- Update this roadmap when a phase is completed, a decision is made, or the agreed direction changes.

## 9. Decisions intentionally left open

These questions should be resolved through Phase 0 or the phase where the relevant hardware becomes available:

1. Exact source-file and folder layout compatible with the current Arduino toolchain.
2. Exact C++ interfaces and whether selected components should use classes, plain structs, templates or function callbacks.
3. The boundary between Connectivity Manager, network-interface backends and HTTP/TLS request services.
4. Exact A7670E board / modem SKU, regional band support and supported networking mode.
5. Cellular power architecture, including whether the existing battery is adequate or must be upgraded.
6. Wi-Fi profile capacity, ordering, hidden-network support and recovery/reset UX.
7. Application launcher design and app state-persistence policy.
8. Shared framebuffer strategy and memory budget.
9. Map tile, routing and geocoding providers, including their terms and operational limits.
10. Exact Touch LCD 2 board revision; reconciliation of software `LCD_BL` / schematic `LCD_RST` / `LCD_BL` assignments; verified PWM backlight-control GPIO; `BAT_ADC` MCU GPIO and revision-specific divider ratio; V2 charge-status signal mapping; and photoresistor ADC1 pin availability against connected peripherals.
11. Battery state-of-charge calibration for the actual cell; time-to-empty remains open until current/energy consumption is measured.

Do not resolve these by guesswork simply to make progress. Record the evidence and decision in the relevant PR or update this document.

## 10. Handover instructions for future development sessions

### Current handover — 2026-12-22 (PR #88 merged; Settings MVP complete; Phase 6 paused; Phase 10 parked)

The latest merged firmware feature is [PR #88 — Settings application and persistent device preferences](https://github.com/mdrmx/esp32-gadget/pull/88), merged into `main` at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`. Settings is the fourth registered app; `ApplicationManager` now has eight fixed registration slots and the launcher is an eight-tile 4×2 grid. The Settings MVP contains Display, Text and Network pages, a bounded versioned CRC32-checked `device_settings` NVS record, incremental row/body redraws, direct Network-tab access to the existing Wi-Fi modal and shared Small/Standard/Large typography. Standard uses the original 5×7 typeface; Small/Large use 4×6 and 6×8 variants. The strict C++11 host workflow passed all stages in [run #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445), including storage, app lifecycle, rendering, font metrics/line spacing and representative direct renderers. The user accepted Settings as the completed MVP. A separate Verify/upload record for the exact merged PR #88 revision is not recorded in this handover.

Device UX Steps 1–5 are complete and merged. Step 6 battery monitoring/header indication is in progress in PR #89. The branch reads the onboard `BAT_ADC` route (GPIO5, nominal ×3 divider) and displays a provisional percentage; strict C++11 CI passed in workflow #473. GPIO18 charging state remains disabled pending electrical level/polarity validation, and Arduino Verify/upload plus meter calibration/physical tests remain. Do not estimate remaining hours/minutes until real device current consumption and runtime have been measured. The final 5% adaptive-brightness dark-floor check from PR #87 remains a separate hardware follow-up.

The sequence of Maps work is:

- PR #82 — [Add Maps app as the GNSS tracking consumer](https://github.com/mdrmx/esp32-gadget/pull/82), merge commit 315ceb5bea7fff7c98b7a31873aaeb162cb1b7c9.
- PR #83 — [Add first raster tile basemap to Maps](https://github.com/mdrmx/esp32-gadget/pull/83), merge commit 0cc304594b95e2a698e645468369e8d24aaa7b11.
- PR #84 — [Add interactive tiled Maps viewport and fix Wi-Fi overlay restoration](https://github.com/mdrmx/esp32-gadget/pull/84), merge commit 8b300f4723359ba015fc1e049b9a952642c5f8b9.

Maps was the third registered application after Weather and Remote Control; Settings is now the fourth. Maps uses platform-owned location and tracking services, MapTiler Streets raster XYZ tiles, a 304 × 128 viewport and a six-entry PSRAM LRU cache. It supports drag-to-pan, zoom 13–19, follow mode, recenter and the full-frame Wi-Fi preferences restoration path. Tile I/O remains on the low-priority single-flight worker; cache ownership, PNG decoding and display writes remain on the main loop.

The PR #84 final head passed the strict C++11 host workflow ([run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136)). The user confirms the complete device regression: Wi-Fi preferences restoration; tile-boundary panning; zoom, tile loading and cache behaviour; outdoor follow/recenter; and extended runtime without observed memory pressure, rendering artefacts or stalled tile requests. Maps MVP validation is closed. Provider and scope boundaries are documented in [docs/MAPS_RASTER_MVP.md](docs/MAPS_RASTER_MVP.md).

**Phase 6 is paused by explicit user direction.** The separate [Home Portal project](https://github.com/mdrmx/home-portal) retains its deployed Node/Express/SQLite service, persistent state/command/event model and household kiosk on the Raspberry Pi. Its API remains loopback-bound at 127.0.0.1:8787. The CC1101 receive investigation and all remaining boiler/Gadget integration work are on hold until the user explicitly reopens Phase 6. Do not treat the older Phase 6 implementation sequence as the current next task.

Step 6, battery monitoring and the shared header indicator, is in progress in PR #89. The voltage reader and provisional percentage are implemented, and strict C++11 CI passed in workflow #473. On-device Arduino Verify/upload, multimeter calibration and charge-signal electrical validation remain; do not implement remaining-time estimation until actual consumption is measured. The agreed scope and acceptance criteria are in [docs/DEVICE_UX_POWER_MANAGEMENT.md](docs/DEVICE_UX_POWER_MANAGEMENT.md). Phase 10 remains a low-priority, user-triggered investigation. Its proposed architecture keeps text/location/SOS on LoRa at all times and automatically selects voice from local BLE-discovered Wi-Fi, cellular IP PTT or a pre-authorised direct-radio tier. Privacy and festival spectrum coexistence are explicit requirements. The proposal is documented in [docs/LORA_COMPANION_ECOSYSTEM_INVESTIGATION.md](docs/LORA_COMPANION_ECOSYSTEM_INVESTIGATION.md) and [docs/COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md](docs/COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md); no implementation or hardware selection is authorised. Phase 1 structural/memory follow-ups remain recorded but are not automatically promoted to active work.

Phase 1 also remains open for broader module-boundary cleanup and a comparison against the Phase 0 memory baseline. Phase 2 and 3 are complete, with TLS verification, provider-failure injection and fuller runtime memory profiling retained as follow-ups. Keep new work reviewable and branch/PR-based; directly commit to main only for explicitly requested documentation-only maintenance.

### Historical handover — 2026-12-18 (PR #81 merged; Maps application was next)

PR #81, **Connect GNSS tracking sessions to filtered sample stream**, merged into `main` at `564b74cc7ea387b3ae802ff6383a2e2c6454fe59`. The final review-fixed head passed all 17 strict C++11 workflow stages in [run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268).

The platform has two distinct location products:
- `LocationSnapshotStore` remains the global latest-known position, continuously updated by accepted GNSS fixes and network fallback.
- `LocationTrackingPublisher` exposes a separate session-scoped GNSS-only stream. It emits the first fresh fix immediately, then applies merged minimum interval and movement thresholds. Current-input freshness, GNSS loss/recovery, and stop/restart generation are handled independently of the last emitted sample.

**Integration gap:** the Map launcher tile is still unregistered artwork. No application currently calls `startTracking()` / `stopTracking()` or reads `platformLocationTrackingPublisher()`. Do not claim P5 physical tracking validation until Maps (or a deliberate diagnostic consumer) exists. The next code slice is the Maps application foundation: register ID `map`, consume the shared snapshot and publisher, expose a clear user-controlled tracking lifecycle, and render source/fix/sample/freshness diagnostics. The Maps app must not own UART/NMEA or network geolocation. Keep basemap/tile, routing and geocoding provider decisions separate.

P4 source arbitration has since been exercised on the Waveshare device: configured fallback → Google Wi-Fi → GNSS → Google Wi-Fi after the GNSS snapshot became stale. The supplied log demonstrates stale-snapshot fallback but does not show an explicit receiver no-fix report immediately before the final transition.

### Historical handover — 2026-12-02 (PRs #75 and #76 merged; Personal Gadget / Home Portal architecture agreed)

**Latest completion — Remote Control application-ownership boundary (PR #76):** [PR #76 — Complete Remote Control application ownership boundary](https://github.com/mdrmx/esp32-gadget/pull/76) is merged into `main` at `3fbc30effecdacc2aaf9e8a39741ee1880f199da` (PR head `3eb1f8d7334866d397e04ad8694b5ffc3cb276ec`). The strict C++11 workflow passed all ten host-test stages in [run 46912321451](https://github.com/mdrmx/esp32-gadget/actions/runs/46912321451). The final review thread is resolved. The user confirms the final physical regression passes: presets are editable and usable, and the complete Remote UI behaves as intended.

- `RemoteControlApp` owns `RemotePresetStore`, `RemotePresetRuntime` and `RemotePresetEditor`, along with preset initialisation/retry policy, active mapping resolution, unsaved editor state, touch interaction and command feedback.
- The platform retains `PreferencesRemotePresetStorage`, `IRTransceiverService`, `IRNecCaptureService`, GPIO/hardware services, the display/clock and `RemotePresetEditorRenderer`. The renderer receives the editor instance from the app rather than owning editor state.
- Preset storage is initialised on first Remote activation; a failed initialisation can be retried on a later resume, while a healthy runtime is retained. Suspending Remote discards an unsaved editor draft and cancels learning capture without deleting persisted presets or resetting healthy runtime/history.
- Keep `IRNecCaptureService.update()` in the platform loop unconditionally so capture timeouts continue while another app or a modal is foregrounded. Normal Remote operation remains transmit-only; learning uses explicitly user-started ESP32-S3 RMT RX.
- This closes the Remote Control application-ownership boundary. Phase 1 overall remains in progress for broader logical-module cleanup and the Phase 0 memory comparison; the next major implementation workstream is the Raspberry Pi Home Portal / CC1101 boiler integration.


PR #75 — [Add bounded, user-enabled NEC learning to Remote Control](https://github.com/mdrmx/esp32-gadget/pull/75) — is merged into `main` at `07a8730f8b3bbed28a688e3b5ea548e329538d18`. Both final strict C++11 CI workflows passed on PR head `7428601` ([PR run 46869098251](https://github.com/mdrmx/esp32-gadget/actions/runs/46869098251), [push run 46869092998](https://github.com/mdrmx/esp32-gadget/actions/runs/46869092998)). The user's Arduino IDE Verify/upload evidence records ESP32 core 3.3.12, 1,264,786 bytes program storage (40%), 104,916 bytes global dynamic memory (32%), flash hash verification and successful board reset. All nine user-confirmed physical acceptance checks passed. Phase 5 is closed.

**Current ESP32 application baseline:** Weather and Remote Control are registered with the fixed-capacity ApplicationManager. Remote uses stable ID `remote`; its 15 NEC commands, persistent named presets, editor and bounded user-started NEC learning are merged. Normal Remote operation remains transmit-only; periodic Arduino-IRremote receive sampling must not be reintroduced because it previously interfered with touch. The separate learning path uses ESP32-S3 RMT RX only when the user starts LEARN. Keep raw timing learning and additional protocol families out of the NEC MVP.

**Confirmed existing IR hardware:** Elegoo demodulating receiver OUT→GPIO6 (Waveshare ESP32-S3-Touch-LCD-2 P1 pin 5 / board pin 26), VCC→3V3 and GND→common ground. Existing transmitter remains on GPIO18 with its emitter PCB and 220 Ω resistor. The Aura A40 U26012 completes LEARN → decoded preview → USE → SAVE. All nine physical acceptance checks are complete.

**Agreed product architecture — Personal Gadget and Home Portal:**

- The ESP32 Gadget is the user's portable personal **skeleton key for their life** and privileged personal controller. For registered home devices, it sends commands to and reads state from the Pi; it remains independent in its private personal domain.
- The Raspberry Pi Home Portal is the brain and authoritative coordinator for the home. The family-facing touchscreen is the definitive household interface, and the Gadget is an authenticated client of the same Home API.
- “Public-facing” means household-facing, not exposed to the public internet by default.
- All commands to registered home devices pass through the Pi. Direct Gadget-to-device paths remain for personal/non-home devices outside the home registry.
- At home the Gadget reaches the Pi over the LAN; away from home it uses secure authenticated remote ingress to the same Home API. The Pi's API is not exposed directly to the public internet. Keep permissions explicit and report accepted/transmitted/acknowledged/confirmed state truthfully.

The full decision is recorded in [docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md](docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md).

**Confirmed Home Portal hardware/preparation:** the user confirms the Raspberry Pi 3B+ is now running. Its official touchscreen is attached and the CC1101 module is already available. The exact OS/version and touchscreen validation are not yet recorded. The Pi is intended to sit beside the thermostat/heating receiver.

**Current agreed implementation order:**

1. Implement the authoritative Raspberry Pi Home Portal, household touchscreen interface and Home API, then integrate the CC1101 boiler/thermostat system as its first real device capability. The Pi is running; record OS/version and validate touch input.
2. Implement the Gadget Home/Smart Home client and secure away-from-home access to the same Home API. The first remote pilot needs a Wi-Fi uplink (such as a phone hotspot); cellular remains deferred.
3. Resume GNSS, NFC and integrated IR hardware work as the selected modules are purchased; resume Maps after GNSS and map-data decisions. Broader RF/audio and cellular remain separate future decisions.

**Phase 6 RF boundary:** the first radio objective is specifically communication with the user's existing boiler/thermostat system through the Pi gateway. Do not begin a generic 433 MHz scanner or broad RF test phase. Confirm the exact thermostat/receiver model, RF frequency, modulation, protocol, CC1101 module variant and antenna before transmitting. Do not assume 433 MHz. Preserve the existing heating receiver and manufacturer safety controls. The Pi owns CC1101 control; the ESP32 Gadget requests home capabilities over an authenticated local API. Consider a helper microcontroller only if measurements show that direct Pi control cannot meet radio timing/receive requirements.

**Hardware purchase candidates still deferred:** GNSS — Whadda WPI430 with integrated ceramic patch intended for internal enclosure mounting; NFC — Seeed Grove PN532; upgraded IR — Adafruit ADA5990 integrated transceiver. No purchase or final pin/library selection is assumed until the actual modules are in hand.

Recheck live repository state, current hardware, target thermostat details and user confirmation before marking future implementation or acceptance items complete. Documentation changes do not count as implementation or hardware validation.

### Completed P1 location coordination — historical implementation record

The P1 work was developed on `phase4/05-platform-location-coordinator` and merged to `main` by PR #67 at `6b3b04dd5a1dbbac8cf9c299a709a7d449a38ccc`. The earlier sketch-owned Weather resolver was replaced by a platform-owned worker; the main loop publishes a shared latest-known snapshot, and Weather consumes it read-only. The network worker retains the Google Wi-Fi → IP → configured-fallback sequence; a separate GNSS provider now has higher overall source priority through PR #80.

- `LocationSnapshotStore` provides a fixed-size snapshot with validity/status, provenance, optional accuracy, monotonic observation time, optional display name and revision. A failed refresh retains the last-known measured fix.
- `Esp32LocationLookupWorker` runs the sequential provider workflow on a low-priority core-0 FreeRTOS task with bounded queues and fixed-size messages. Only the platform loop publishes returned records.
- The worker posts coordinates first and waits for main-loop acknowledgement before optional reverse geocoding. Wi-Fi settings scans and connectivity retries are arbitrated against worker ownership.
- Weather receives a const snapshot reference via its hooks and no longer initiates geolocation. Its HTTP stages wait until the worker releases its synchronous network work.
- All 13 reported P1/adjacent host suites, Arduino IDE Verify, the physical regression and successful-path heap/PSRAM/worker-stack measurements were user-confirmed passing. Provider-failure injection and pre/post worker-allocation heap-delta profiling were explicitly deferred as non-blocking follow-ups.

The P1 implementation and validation record is in `docs/PHASE4_LOCATION_COORDINATION.md`. Do not restart P2/P3/P4 location work as part of the current Remote Control task; the P1 boot-time service remains active and unchanged.



- **PR #27:** `TouchSample` value-type extraction is merged after successful compile, upload and physical input regression.
- **PR #28:** `DisplayManager` extraction and resource-lifecycle fixes are merged after successful compile, upload and physical display/input regression. Exact post-change heap comparison remains unrecorded.
- **PR #29:** `Cst816Reader` extraction and review fixes are merged at `5ee7ce7d1a42e31d275cc7fa2e2899544d6d9a42`. The user confirmed successful compile, upload and full physical input regression. The feature branch was deleted.
- **PR #22 / #24 / #25:** permanent Step 4 audit, handover refresh and Phase 0 memory/profile documentation are merged.
- **PR #23 / #26:** temporary diagnostics and Arduino source-layout spike were closed without merging; reusable results are recorded in Phase 0 docs.
- **Phase 0:** complete. Extended fault-path, animation and touch-to-visible-response checks remain documented follow-ups.
- **Phase 1:** in progress. PRs #27–#51 are merged into `main`. PR #50 and PR #51 viewport renderer host tests, Arduino IDE Verify, upload/boot and physical Waveshare regression are complete and user-confirmed. The broader Phase 1 acceptance criteria remain open: final module-boundary review, state/resource ownership reconciliation and memory comparisons against the Phase 0 baseline where available. Phase 2–6 remain as listed below.
- **PR #30 scope/result:** `src/input/GestureCode.h` defines the typed CST816 values and a `constexpr` decoder. The existing `0x00`–`0x04` mapping and `Unknown` fallback are unchanged. The user reports running and testing the latest code with all gestures intact.
- **PR #31 scope (at merge):** `src/input/GestureRecognizer.h` converts a raw `TouchSample` into `GestureObservation`: raw gesture value, typed `GestureCode`, raw-register transition flag/previous value, and touch-present/start/release flags. At that stage, Weather still owned contact arbitration and metric/list/graph drag behaviour. PR #32 now extracts only the active-owner latch; hit-testing and view-specific interaction policy remain in the sketch.
- **PR #32 result:** [merged pull request](https://github.com/mdrmx/esp32-gadget/pull/32), merge commit `343eb7ed0120d947990cab48cec0c688177f4ec5`. Arduino Verify passed (1,149,179 bytes program storage; 97,212 bytes global dynamic memory); upload/boot and physical interaction regression were confirmed passed by the user.
- **PR #31 validation/result:** merged at `3568e34cc397b5ad42827d9bdce2ee2c8908b6b9`. Arduino IDE Verify passed on 2026-11-02 with the recorded ESP32 core 3.3.12 and 16 MB / OPI PSRAM configuration. Build result: 1,149,427 bytes program storage (36%) and 97,212 bytes global dynamic memory (29%). The user confirmed upload and full physical regression passed. The debug-only unused-local cleanup was committed as `e556e13ae38c42224946a5a67b3b320303644cfd`; it does not alter gesture handling.
- **PR #32 scope:** `src/input/InteractionArbiter.h` tracks a single active contact owner: `MetricPanel`, `ForecastList`, `ForecastGraph` or `ForecastControl`. The sketch retains region hit-testing, candidate thresholds, horizontal-intent release, graph hold/quick-swipe policy, release grace periods, graph quiet-period suppression and Weather actions. Metric/list owners are claimed only after vertical drag intent activates, preserving the existing controller-gesture pass-through while a contact is still only a candidate. Owner state is cleared on contact release.
- **PR #32 validation/result:** merged at `343eb7ed0120d947990cab48cec0c688177f4ec5`. Arduino Verify passed with ESP32 core 3.3.12 and the recorded FQBN: 1,149,179 bytes program storage and 97,212 bytes global dynamic memory; the build generated the ESP32-S3 image successfully. The user confirmed upload/boot and all physical interaction regression tests passed.
- **Toolchain:** Arduino IDE 2.3.10, ESP32 core 3.3.12, GCC 14.2.0 and the recorded ESP32-S3 FQBN with 16 MB flash and OPI PSRAM. Keep the local sketch folder named `weatherDashboard` and preserve the ignored local `secrets.h`.
- **Memory baseline:** settled startup internal 8-bit heap was 213,608 bytes free with a largest block of 118,772 bytes and a since-boot minimum of 110,532 bytes. The three display canvases were in PSRAM in the pre-extraction baseline.

### Latest merged Phase 1 extraction — PR #33: shared scroll calculations

- **Base:** live `main` at `05da9c718702f5c94838e09f7b44a75060835a20` when the branch was created.
- **Branch:** `phase1/07-scroll-controller`.
- **New helper:** `src/ui/ScrollController.h` provides stateless drag-delta, elastic-resistance, elastic-bound and nearest-step snap calculations. It has no per-view offsets, heap state, drawing or timing.
- **Sketch integration:** metric cards, forecast list and graph delegate their shared arithmetic to the helper. The existing overscroll cap (20 px), resistance divisor (3), row/point spacing, C++ integer-division rounding and per-view maximum-scroll calculations remain supplied by Weather.
- **Preserved Weather responsibilities:** per-view offsets and drag state, hit-testing, candidate/intent thresholds, interaction ownership, rendering and animation cadence, metric/list release grace periods, graph hold/quick-swipe classification, graph point selection and horizontal paging.
- **Deterministic checks:** compile-time assertions cover drag direction and zero movement, lower/upper overscroll resistance, elastic bounds, negative and positive snap rounding, final-position clamping and graph point spacing. The header compiled independently with a C++14 host compiler. This is a helper-level check, not an Arduino firmware Verify result.
- **Validation result:** the user confirmed on 2026-11-02 that Arduino IDE Verify passed with IDE 2.3.10, ESP32 core 3.3.12 and the recorded Waveshare FQBN; upload/boot passed on the Waveshare ESP32-S3 Touch LCD 2; and physical metric-card, forecast-list and graph scrolling regression passed, including edge resistance, snapping and graph-specific hold/quick-swipe behaviour. Exact PR #33 build-size figures were not supplied and are not recorded here.
- Keep this extraction isolated; do not combine it with view lifecycle, rendering, navigation, networking or service extraction.

PR #33 merged at the commit recorded above. Its scope remains limited to shared scroll arithmetic; all per-view interaction and rendering policy stays in Weather.

### Latest merged Phase 1 extraction — PR #34: TimeService boundary

- **Branch:** `phase1/08-time-service`, based on current `main` after PR #33 and its handover update.
- **New module:** `src/services/TimeService.h` owns the Europe/London TZ/DST rule, minimum valid system epoch, header clock value, TimeAPI fetch/JSON validation/epoch conversion/system-clock update, and five-minute retry / six-hour resynchronisation schedule.
- **Composition boundary:** Weather supplies the current Wi-Fi-connected state and current `millis()` value. TimeService never starts/stops Wi-Fi. Header redraw timing and last-drawn string remain Weather presentation state.
- **Timezone separation:** `locationTimezoneOffset` remains owned by Weather forecast data and is not read or written by TimeService. Google Wi-Fi location → IP fallback and reverse-geocoding remain untouched for the next Location Service slice.
- **Request transport:** TimeService still uses the existing synchronous `WiFiClientSecure` / `HTTPClient` path and current `setInsecure()` behaviour. On non-200 status, it now calls `http.end()` directly rather than allocating an unused error-body `String`. A common request executor and TLS policy remain a later, separate boundary; do not silently expand this PR.
- **Merge:** PR #34 merged at `b11416b62ff91b7f917f16c8a484d0d2e6b7f02d` on 2026-11-02.
- **Validation:** the user confirmed the physical test passed on 2026-11-02. The PR review follow-up removes `http.getString()` from the non-200 error path to avoid buffering a discarded response body; the inline review thread is replied to and resolved. Arduino IDE Verify status is not separately confirmed.

### Latest completed extraction — PR #35: LocationService boundary

- **Merged branch:** `phase1/09-location-service`, merged into `main` at `fbd87e9b73b4a21e4b2579a7e2d0c15708e410cb`.
- **Module:** `src/services/LocationService.h` owns Google Wi-Fi positioning, IP geolocation fallback and OpenWeather reverse-geocoding coordination.
- **Result contract:** `LocationFix` carries latitude, longitude, `Source` (`Gnss`, `GoogleWifi`, `IpGeolocation`, `ConfiguredFallback`), optional accuracy radius, `observedAtMs` from the monotonic `millis()` clock and a coordinate-validity flag. IP geolocation remains coarse and never claims an accuracy radius.
- **Composition boundary:** Weather supplies network-connected state, API keys and configured fallback coordinates. LocationService reuses the existing Wi-Fi connection and never starts, stops or reconfigures it. Its network-provider order remains Google Wi-Fi → IP geolocation → configured coordinates; overall platform arbitration ranks fresh GNSS above these network candidates.
- **Preserved Weather behaviour:** existing latitude/longitude and resolved-location state, display-name preference, OpenWeather reporting-station fallback and forecast `locationTimezoneOffset` remain separate and unchanged.
- **Validation:** the user confirmed the physical provider/fallback and Weather regression passed on the Waveshare ESP32-S3 Touch LCD 2 on 2026-11-02. Arduino IDE Verify completed successfully using the exact recorded FQBN: 1,150,279 bytes program storage (36%), 97,228 bytes global dynamic memory (29%) and 230,452 bytes remaining. The log reused cached sketch/library objects and completed link/image generation; it does not establish a forced clean rebuild. See `docs/PHASE0_REGRESSION_CHECKLIST.md` for the recorded test matrix.

### Completed extraction — PR #36: shared HTTP request client

- **Branch:** `phase1/10-http-request-client`, based on `main` at PR #35 merge checkpoint `fbd87e9b73b4a21e4b2579a7e2d0c15708e410cb` (including the post-merge documentation updates).
- **New module:** `src/services/HttpRequestClient.h` owns one synchronous request session: the secure socket, `HTTPClient` lifetime, connection/response timeouts, HTTP GET/POST, headers and response access.
- **Migrated callers:** `TimeService` TimeAPI GET, and `LocationService` reverse-geocode GET, Google Geolocation POST and ipwho.is GET.
- **Preserved boundaries:** URL construction, status interpretation, domain parsing, location-provider fallback, clock update and UI decisions stay in their existing domain owners. TimeAPI buffers its complete response into a `String`; reverse-geocode and IP-location responses remain parsed from their streams; Google Geolocation now reads its small success body through `getString()` so HTTPClient can handle transfer encoding, while its non-200 preview remains capped at 220 bytes.
- **TLS policy:** each migrated call explicitly opts into the existing `setInsecure()` compatibility mode. The wrapper exposes root-CA configuration for a future reviewed certificate-validation change; this PR does not change TLS trust policy.
- **Not migrated yet:** Weather icon, current-conditions and One Call forecast requests remain directly owned by `weatherDashboard.ino`. Their migration and Weather data/model separation are follow-on work.
- **Merge:** PR #36 merged at `2cf68e08ddf7b569ea57777ca12147069f506b26`.
- **Validation:** final parser-follow-up Arduino IDE Verify passed using FQBN `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`, ESP32 core 3.3.12 and esptool 5.3.1. Build: 1,151,215 bytes program storage (36% of 3 MiB), 97,228 bytes global dynamic memory (29%), 230,452 bytes remaining. ESP32-S3 image and merged 16 MB image were generated successfully. The output reused cached sketch/library objects and completed the link/image stage; record it as a successful Verify with cache reuse, not as a clean rebuild.
- **Physical regression:** the initial parser test returned Google `InvalidInput` and correctly fell back to IP geolocation. After the parser fix, the user uploaded and booted the updated firmware. Startup confirmed 15 Wi-Fi networks scanned, 9 eligible BSSIDs, Google Wi-Fi coordinates 53.528682, -2.267461 with an 18 m reported accuracy radius, OpenWeather reverse-geocoded place `Bury`, and selected `GoogleWifi` with a valid fix observed at 5,607 ms. The user also confirmed the local clock displays correctly, all tested interactions work and all current-weather/hourly-forecast data loads correctly.

### Latest completed extraction — PR #37: Weather HTTP requests through shared client

- **Branch:** `phase1/11-weather-http-requests`; merged into `main` at `65b3019ef6ae5a89ba25591430532bf646e3e51e`.
- **Scope:** icon PNG download, current-weather GET and One Call hourly forecast page GET now use `HttpRequestClient`; the sketch no longer directly includes or instantiates `WiFiClientSecure` / `HTTPClient`.
- **Preserved behaviour:** explicit insecure-TLS compatibility policy, 10,000 ms icon and 15,000 ms weather/forecast timeouts, PNG content-length/signature validation, 20,000-byte upper bound, 8-second stream-read budget, cache replacement/freeing, HTTP error mapping, JSON parsing, current-weather-before-forecast order, sequential pagination, three-page maximum, fixed 48-record capacity, duplicate filtering and partial forecast retention.
- **Validation:** Arduino Verify passed (1,151,707 bytes program storage; 97,228 bytes global dynamic memory; 230,452 bytes remaining) on the recorded 16 MB / OPI PSRAM Waveshare FQBN and ESP32 core 3.3.12. The user uploaded the firmware and confirmed all tests passed, including icon download/cache, current conditions, One Call hourly forecast, UV/rain metrics, paging/partial-data behaviour, navigation and full touch interaction.

### Latest completed extraction — PR #38: WeatherDataService and data model extraction

- **Branch:** `phase1/12-weather-data-service`, based on `main` after PR #37 merge.
- **Merge:** `716670c118cec37488cd895117d533a69c31d407` on 2026-11-12.
- **New module:** `src/services/WeatherDataService.h` owns current-weather and One Call requests/parsing, `WeatherCurrentData` / `WeatherForecastData`, forecast pagination, validity/error state and the deterministic offline demo fixture.
- **Sketch retains:** Wi-Fi association, `connectWiFi()`, LocationService/provider selection, selected coordinates, icon PNG download/cache, loading/error rendering, Weather screen state, offsets, drawing and input handling.
- **Compatibility facade:** temporary references keep existing renderer field names readable; the obsolete `locationTimezoneOffset` and `weatherMain` aliases have been removed. Forecast provider timezone remains in `WeatherForecastData`, separate from TimeService's Europe/London device clock.
- **Preserved behaviour:** current-weather defaults and availability; current-weather-before-forecast order; 15 s data request timeouts; existing TLS compatibility; 48-record capacity; three-page maximum; duplicate filtering; partial-data retention; first-valid-hour UV/rain selection; forecast timestamp formatting; 24-record offline demo fixture; no concurrent requests.
- **Review fixes:** One Call non-200 diagnostics read at most 240 bytes using `NetworkClient::readBytes()` into a 241-byte stack buffer. Unused aliases were removed and all three review threads addressed/resolved.
- **Validation:** the user confirms PR #38 hardware testing passed. Under the project's convention, merge also records Verify and upload/boot as passed. Exact build-size/memory figures were not supplied.

### Merged implementation — PR #39: WeatherApp application shell

- **Branch:** `phase1/13-weather-app-shell`, based on the PR #38 merged `main` checkpoint.
- **New module:** `src/apps/weather/WeatherApp.h` owns Weather application begin/update/end lifecycle, initial current-weather-before-forecast retrieval, initial rendering decision, input/time/clock callback orchestration, and the ten-minute data refresh cadence.
- **Sketch integration:** `weatherDashboard.ino` supplies fixed function-pointer adapters for its existing `pollTouch()`, TimeService synchronisation, header clock, fetch methods, active tab and draw functions. `setup()` still performs platform display/touch/time setup and live location resolution before calling `WeatherApp::begin()`; `loop()` delegates to `WeatherApp::update()` then retains the existing 30 ms pacing delay.
- **Ownership deliberately not moved in PR #39:** Weather view state, individual renderers, canvas/display resources, asset cache, input policies and domain service implementations remained in their existing owners. PR #40 subsequently moves the persistent view-state fields into `WeatherViewState`; renderer/input ownership remains separate.
- **Embedded constraints:** static function pointers only; no `std::function`, dynamic callback allocation, async work or new dependencies. Current-weather then forecast order and the existing synchronous refresh behaviour are retained.
- **Review follow-ups:** clock refresh timing now starts from the timestamp recorded after initial render (avoids an immediate redundant clock check); the error-render adapter safely handles a null message with an `Unknown error` fallback. Both inline review threads were replied to and resolved.
- **Host checks:** C++11 host lifecycle test passed for missing-hook rejection, startup call order, one-second clock cadence, scheduled refresh, forecast-tab redraw and shutdown.
- **Validation:** user confirms physical validation checks passed on the Waveshare hardware. Per project convention, Verify and upload/boot are recorded as passed. Live Weather/Forecast, touch, ten-minute refresh and offline demo checks are marked passed in the regression checklist. Exact build-size/memory figures were not supplied. PR #39 merged at `3c613363f3b57bebe4245350cc57a3d6aa7a52d6`.

### Merged implementation — PR #40: WeatherViewState

- **Branch:** `phase1/14-weather-view-state`; merge commit `266ef646022353dd57bb552fc17a7ba523ad8708`.
- **New module:** `src/apps/weather/WeatherViewState.h` owns the persistent current-tab index, Weather metric offset, forecast-list offset, forecast-graph hour/pixel offsets and List/Graph mode.
- **Sketch integration:** `weatherDashboard.ino` creates one `WeatherViewState` and exposes temporary references with the former global names. Main-tab reset and List/Graph switching delegate canonical state changes to the module. Transient drag pixels, contact state, hit-testing, gesture arbitration and animation remain in the sketch.
- **Host checks:** `sh scripts/test-weather-view-state.sh` passed using C++11 with `-Wall -Wextra -Werror -pedantic`; defaults, tab reset and mode-switch reset semantics are covered.
- **Validation:** the user confirmed physical Waveshare regression passed before merge. By project convention Arduino Verify and upload/boot are also recorded as passed. Exact firmware build-size and memory figures were not supplied.

### Merged implementation — PR #41: TextRenderer

- **Branch:** `phase1/15-text-renderer`; merge commit `108805abfeb290e0b87b497960acff8e85bc7a3d`.
- **New module:** `src/ui/TextRenderer.h` owns direct/centred text drawing, width/height measurement, bounded two-line wrapping and the centred Weather-line helper.
- **Render-target handling:** the renderer holds a reference to `DisplayManager` and resolves `target()` on each operation, following the physical display and tab-transition canvas while owning no display or canvas resources.
- **Review fixes:** all public target-dependent methods guard a null target; drawing is a safe no-op and measurement/wrapping returns 0. Over-wide centred text is clamped at x = 4 after the right-edge adjustment. Both Gemini review threads were answered and resolved.
- **Validation:** strict C++11 host tests passed. The user merged the final review-fixed branch; under the project convention Arduino Verify, upload/boot and Waveshare regression are treated as passed. The recorded figures (1,164,219 bytes program storage, 97,380 bytes global dynamic memory, 230,300 bytes remaining) are for pre-review revision `36c4d634dc9ee3a66ed6c9ca4286d41b0b216700` only; no metrics are attributed to the final merge.

### Merged implementation — PR #42: HeaderRenderer

- **Merge checkpoint:** PR #42 merged into `main` at `ba92b8b53da8457caa18bb454f53c0d51ca6687a`.
- **Module:** `src/ui/HeaderRenderer.h` owns the fixed header background, location and clock text placement, divider and clock-only redraw region.
- **Ownership:** Weather continues to resolve the location string, read `TimeService`, maintain `lastHeaderClock` and decide when to redraw; theme colours are supplied to the renderer.
- **Validation:** strict C++11 host checks, Arduino IDE build/upload/flash and complete user-confirmed Waveshare physical regression passed before merge. Build figures (1,164,667 bytes program storage, 97,396 bytes global dynamic memory and 230,284 bytes remaining) apply only to tested firmware revision `af09b7cf8388f60db81bcdce19fc5563d70b7d0c`. Both HeaderRenderer and TextRenderer repository scripts passed. No physical timing or runtime memory-profile figures are claimed.

### Merged implementation — PR #44: StatusScreenRenderer

- **PR:** [#44 — refactor: extract Weather StatusScreenRenderer](https://github.com/mdrmx/esp32-gadget/pull/44).
- **Merge commit:** `4a567bef43a07a8f50ecd9deb434c67051104b70`.
- **Branch:** `phase1/17-status-screen-renderer`, based directly on PR #42 merge commit `ba92b8b53da8457caa18bb454f53c0d51ca6687a`.
- **Module:** `src/ui/StatusScreenRenderer.h` owns loading/error screen composition: background clear, existing header composition via `HeaderRenderer`, loading title/message and error title/message/retry guidance via `TextRenderer`.
- **Ownership:** Weather retains message/status selection, Wi-Fi lifecycle, location resolution, `TimeService` access, clock-cache policy and theme definitions. It supplies resolved location and clock strings, message text and a colour palette.
- **Render-target handling:** the renderer resolves the active `DisplayManager::target()`, safely avoids partial drawing when no target is available, and follows the tab-transition canvas.
- **Host coverage:** all three strict C++11 repository runners passed: `StatusScreenRenderer tests passed.`, `HeaderRenderer tests passed.` and `TextRenderer tests passed.`. Coverage includes loading/error geometry, text positions/sizes/colours, null-target no-op and transition-canvas routing.
- **Firmware and physical validation:** the user confirmed firmware compilation and upload succeeded, all physical Waveshare tests passed and all existing interactions are preserved. No build-size or memory figures were supplied.
- **Status:** merged and validated.

### Completed extraction — PR #50: WeatherMetricsViewportRenderer

- **Merge:** `9bcddc503ab6a0d1eb15b1d32ecba9c255db80ca`.
- **Module:** `src/ui/WeatherMetricsViewportRenderer.h` composes visible metric rows: bounded row window, row placement, viewport background fill and delegation to `WeatherMetricCardRenderer`.
- **Data boundary:** Weather supplies one formatted Item at a time; labels, value formatting and metric selection remain in the sketch. The renderer adds no metric-data copy or persistent row buffer and reuses one Item/String buffer set across the row loop.
- **Validation:** checked-in strict C++11 host runner passed; Arduino Verify passed on ESP32 core 3.3.12 / recorded Waveshare FQBN (1,167,163 bytes program storage; 97,444 bytes dynamic/global memory; 230,236 bytes remaining). The user confirmed upload/boot and complete physical metric viewport regression with all existing interactions preserved.
- **Status:** merged and validated.

### Merged extraction — PR #51: ForecastListViewportRenderer

- **Merge:** `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276`.
- **Module:** `src/ui/ForecastListViewportRenderer.h` owns Forecast List-mode viewport row-window selection, base-offset bounds, positioning, neighbouring partial-row selection, clipped-card delegation and the settled direct-display fallback.
- **Data and interaction boundary:** Weather provides existing forecast records and compact-time labels through a callback. Weather retains forecast model ownership, List/Graph selection, scroll/clamping, touch/gesture/animation policy, canvas lifecycle/flush, Graph rendering, controls/footer and full screen/transition composition.
- **Host coverage:** both viewport-focused strict C++11 repository suites pass on merged `main`: `sh scripts/test-weather-metrics-viewport-renderer.sh` and `sh scripts/test-forecast-list-viewport-renderer.sh`.
- **Firmware/device validation:** the user confirmed Arduino IDE Verify, firmware upload/boot and physical Waveshare regression passed on 2026-11-25, with all existing interactions preserved. Arduino IDE Verify completed on 2026-11-25 using FQBN `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`, ESP32 core 3.3.12 and esptool 5.3.1. The build log generated the ESP32-S3 image and merged 16 MB flash image and reused cached object files. Program storage: 1,167,139 bytes (37% of the 3,145,728-byte app partition). Global dynamic memory: 97,444 bytes (29% of 327,680 bytes), leaving 230,236 bytes.
- **Status:** merged and validated. The PR description's unchecked-at-merge boxes have been superseded by the post-merge test results and user confirmation.

### Standing handover procedure

When resuming work after a context reset:

1. Read this roadmap first.
2. Check the live repository, current `main` commit, relevant branches and all open PRs; this handover can become stale.
3. Check the current firmware and related documentation rather than assuming recorded snapshots are unchanged.
4. Identify the latest completed phase and next incomplete acceptance criteria.
5. Confirm implementation decisions in code, PR discussion and user instruction.
6. Report the current state and next small task before making changes.
7. Continue from an existing branch/PR where appropriate; do not overwrite work or create a duplicate branch.
8. Use complete, copy-paste-ready code when code is requested; use feature branches and PRs; **never merge without the user's explicit instruction**. Treat a merged PR as hardware-validated only when its PR discussion, user confirmation or other recorded project evidence confirms the required Arduino Verify, upload/boot and physical regression. If the PR body leaves those checks outstanding or no result is recorded, keep validation marked unconfirmed and request a post-merge check. Record exact build/memory figures only when supplied.

**Source of truth:** the live repository is authoritative for implementation. This roadmap is authoritative for the agreed direction and staged plan. If they differ, explain the discrepancy and update the roadmap deliberately rather than silently assuming either is current.

## 11. Roadmap status

| Phase | Description | Status |
|---|---|---|
| 0 | Codebase audit and baseline | Complete — source/runtime/build audits, hardware baselines, regression checklist and Arduino src/ compile spike recorded; selected fault-path and memory follow-ups remain |
| 1 | Project structure and shared foundations | In progress — shared foundations and PRs #27–#51 plus Remote Control ownership boundary PR #76 are merged; broader logical-module cleanup and Phase 0 memory comparison remain |
| 2 | Wi-Fi management and shared connectivity | Complete — PRs #52–#58 merged; TLS verification, provider-failure injection and integrated runtime profiling remain discrete follow-ups |
| 3 | Reusable UI and interaction components | Complete — PRs #59–#61 merged |
| 4 | Application Manager and shared platform services | Core platform/app lifecycle, shared services and four registered apps (Weather, Remote Control, Maps, Settings) are merged |
| 5 | IR Remote MVP completion | Complete — PR #75 merged; strict C++11 CI, Arduino build/upload and nine physical acceptance checks passed |
| 6 | Raspberry Pi Home Portal and CC1101 boiler gateway | Paused by explicit user direction — Home Portal foundation/kiosk remain deployed; CC1101, boiler adapter, Gadget client and secure network work are on hold until reopened |
| 7 | GNSS provider, tracking and Maps MVP | Complete — PRs #77–#84 merged; user confirms all Maps MVP hardware validation passes. Quantitative tracking-policy profiling and navigation extensions are optional/deferred |
| UX | Device UX and Power Management | Steps 1–5 merged (PRs #86–#88); Step 6 battery monitor/header indicator is in PR #89 and strict C++11 CI passed in workflow #473. Meter/GPIO18 validation and physical acceptance remain; final 5% adaptive dark-floor check is separate |
| 8 | NFC reader/writer application | Deferred — exact received module model/revision must be confirmed before selecting interface/library |
| 9 | Integrated IR transceiver hardware upgrade | Deferred — Adafruit ADA5990 remains a candidate upgrade to the completed NEC MVP |

The roadmap document itself is a planning and handover artefact. Its creation does not count as completion of Phase 0.

## 12. Change history

- **2026-12-20 — Version 5.85:** Added the agreed Device UX and Power Management stage as the next implementation workstream before further hardware-focused features. Recorded display brightness/blackout/wake, photoresistor adaptive brightness, Settings application and persistent preferences, global typography and battery-status UI. Corrected the current battery arrangement to direct connection to the board's 3.7V MX1.25 battery connector with no PowerBoost, and documented the manufacturer's onboard `BAT_ADC` path as the first battery-monitoring candidate pending revision/GPIO verification. Updated the current priority, handover and status table; reconciled the Phase 6 paused state and historical active-priority text. Documentation-only; no source, firmware, tests or scripts changed.

- **2026-12-20 — Version 5.86:** Refined the hardware audit after comparing the Waveshare ESP32-S3 Touch LCD 2 V1/V2 schematics with current firmware: recorded the revision-specific `BAT_ADC` divider values, V2 charge-status nets, and the unresolved `LCD_BL` software-label versus schematic `LCD_RST` / `LCD_BL` mapping. Backlight PWM and battery GPIO assumptions remain explicitly unverified until the installed revision is identified and traced. Documentation-only; no source, firmware, tests or scripts changed.

- **2026-12-02 — Version 5.64:** Updated the Home Portal product and authority model following confirmation that the Raspberry Pi 3B+ is running. The Pi is now explicitly the authoritative coordinator and shared state service for registered home devices; the household touchscreen and ESP32 Gadget use the same Home API. All registered home-device commands route through the Pi. Added local-LAN and secure away-from-home access requirements, while retaining Wi-Fi/hotspot as the first Gadget uplink assumption because cellular remains deferred. Added desired-vs-reported state, device-originated observation, household/Gadget state synchronisation and remote-access acceptance requirements. Corrected Phase 6 to record Pi bring-up complete while leaving OS/version and touchscreen validation outstanding.

- **2026-12-02 — Version 5.63:** Recorded PR #76 merged into `main` at `3fbc30effecdacc2aaf9e8a39741ee1880f199da`, closing the Remote Control application-ownership boundary. `RemoteControlApp` now owns the preset store/runtime/editor and its application state; the platform retains storage/hardware services and renderer adapters. Recorded passing strict C++11 workflow run 46912321451, resolution of the final review thread and the user's confirmation that presets are editable/usable and all Remote UI physical regression tests pass. Updated the next implementation order: Raspberry Pi Home Portal / CC1101 boiler integration is now the next major workstream. Phase 1 overall remains in progress for broader logical-module cleanup and the Phase 0 memory comparison.

- **2026-12-01 — Version 5.58:** Corrected the PR #73 CI count throughout the current status and handover. The final PR and push workflows each ran seven host-test scripts: the six established Phase 4 suites plus `test-remote-preset-store.sh`, which executes the store, Preferences adapter and runtime test binaries. Historical PR #70 and PR #71 six-suite records remain unchanged.

- **2026-12-01 — Version 5.57:** Reconciled the roadmap and handover after Remote preset foundation PR #72 and runtime integration PR #73 merged into `main`. Recorded the four-preset/15-command platform-neutral NEC store, versioned CRC32 NVS persistence, first-boot Default creation, active-preset command/label resolution and fail-closed storage behaviour. Recorded all seven strict C++11 host runners passing in both final PR/push CI runs, the resolution of all three PR #73 review threads, and user-confirmed reboot persistence plus all 15 working IR commands. Updated the next Phase 4 task to the user-facing preset editor/save/discard workflow; explicit NEC capture remains a separate opt-in mode and periodic receiver sampling remains disabled.

- **2026-12-01 — Version 5.55:** Reconciled Phase 4 after PR #70 merged into `main`. Marked Weather input ownership complete, recorded the six-suite strict C++11 CI run and the supplied ESP32-S3 build/upload plus user-confirmed physical regression evidence. Updated the handover and Phase 4 status. The next implementation slice is explicit Weather/Remote suspend-resume specialisation on `phase4/08-app-lifecycle-specialisation`; Remote presets/editor/learning remain the prioritised subsequent workflow.

- **2026-12-01 — Version 5.54:** Reconciled the roadmap after PR #69 merged into `main`. Recorded the final five-suite CI run, successful Arduino build/upload and user-confirmed Waveshare regression; corrected the handover to the merged-main baseline. The next implementation slice is `WeatherInputController` extraction on `phase4/07-weather-input-controller`.

- **2026-12-01 — Version 5.49:** Fixed the strict C++11 Weather host build on `phase4/06-active-application-input-dispatch`. The Weather state/input extraction caused `GestureCode.h` to be included by the `WeatherApp` host fixture; its switch-based `decodeGestureCode()` was declared `constexpr`, which is not valid C++11 with multiple return statements. Changed it to an ordinary `inline` function. The decoder is only called at runtime by `GestureRecognizer`; all raw gesture mappings and the `Unknown` fallback are unchanged. An isolated Clang C++11 strict-warning compile passed; the full Weather runner must be rerun on the user's checkout.


- **2026-12-01 — Version 5.53:** Closed the PR #69 validation gate on `phase4/06-active-application-input-dispatch`. All five strict C++11 host suites passed in GitHub Actions run [46677335673](https://github.com/mdrmx/esp32-gadget/actions/runs/46677335673). The Wi-Fi overlay redraw race is fixed and guarded by the Remote test. Arduino compilation/image generation and firmware upload passed on ESP32 core 3.3.12 / esptool 5.3.1 using the Waveshare 16 MB / OPI PSRAM FQBN; build footprint is 1,239,198 program bytes (39%) and 101,996 global dynamic bytes (31%), leaving 225,684 bytes. Upload completed, the application flash hash verified and the board hard-reset via RTS. The user confirmed the full physical regression passes. PR #69 was subsequently merged into `main`.

- **2026-12-01 — Version 5.52:** Fixed a display ownership race on `phase4/06-active-application-input-dispatch`: `ApplicationManager::update()` now runs only while Wi-Fi settings is closed, so Remote's 120 ms highlight expiry cannot redraw button cells over the platform modal. The main platform loop continues connectivity, Wi-Fi scan, location and clock work. Added a regression source guard to `test-remote-control-app.sh` and a GitHub Actions workflow that runs all five strict C++11 Phase 4 suites. The workflow passed all five suites (run [46677167897](https://github.com/mdrmx/esp32-gadget/actions/runs/46677167897), commit `9e0b5c0`). Arduino Verify, firmware upload and Waveshare physical regression were still pending at that checkpoint. Detailed Weather hit-testing/action policy, lifecycle specialisation and richer Remote workflows remain follow-ups.

- **2026-12-01 — Version 5.51:** Extended `phase4/06-active-application-input-dispatch` with `WeatherInputState`, transferring all Weather-specific metrics/list/graph transient contact, drag, gesture suppression/debounce and arbitration state from sketch globals into the `WeatherApp` instance. Weather suspension resets transient input state but preserves view, fetched data and icon-cache state. Added host assertions for those reset/preserve semantics; execution remains pending. Detailed Weather hit-testing and action policy still runs in the sketch and remains the next app-boundary extraction.

- **2026-12-01 — Version 5.50:** Extended `phase4/06-active-application-input-dispatch` with `Esp32WeatherApp`, an ESP32-specific subclass of the Arduino-free `WeatherApp` that owns `WeatherDataService` and exposes current/forecast models. Removed the global WeatherDataService object, its current/forecast model reference aliases and the Weather current/forecast field aliases from `weatherDashboard.ino`; sketch rendering/data adapters now access models through the app. Remaining Weather input-controller/transient gesture extraction and all host/device validation remain pending.

- **2026-12-01 — Version 5.49:** Extended `phase4/06-active-application-input-dispatch`: moved `WeatherViewState` and `WeatherAssetCache` into the `WeatherApp` instance, replaced the previous global state/cache with app accessors, and removed the six sketch-level tab/scroll reference aliases. Added a host regression to assert view selection, all scroll offsets and the decoded icon cache survive `suspend()`/`resume()`. The strict C++11 suite remains unexecuted, and Arduino Verify/upload and Waveshare physical validation remain pending. The sketch-composed WeatherDataService/models and transient Weather gesture/controller state remain outstanding extraction work.

- **2026-12-01 — Version 5.48:** Started `phase4/06-active-application-input-dispatch` from the PR #68 merged main baseline. Added a normalised `ApplicationInputEvent`, foreground-only input dispatch through `ApplicationManager`, moved Remote tap tracking into `RemoteControlApp`, and routed Weather samples through a WeatherApp input hook while leaving detailed gesture policy in the existing adapter. Added explicit `begin()`/`resume()`/`suspend()` semantics with backward-compatible defaults and per-app first-start tracking. Moved `WeatherViewState` and `WeatherAssetCache` into the `WeatherApp` instance and removed the global Weather view/cache objects and six sketch aliases. Added `Esp32WeatherApp`, an ESP32-specific subclass that owns `WeatherDataService`; removed the sketch-level service object, current/forecast model references and field aliases. Added `WeatherInputState` for transient metrics/list/graph contacts, drag and gesture state, and reset it on Weather suspension while preserving view/data/cache. Added strict C++11 regression assertions for dispatch, lifecycle and Weather state/cache/input reset, but execution is pending. Arduino Verify, upload and Waveshare physical regression are also pending. Updated the Phase 4 handover with the prioritised Remote presets/editor/detector workflow and its bounded NEC/NVS-first scope.

- **2026-11-30 — P1 build-log fix:** The first user-supplied Arduino compile stopped at `restoreWeatherScreenAfterWiFiSettings()` because it still switched on the removed `WeatherApp::State::ResolvingLocation`. Updated that case and its loading text to `WaitingForLocation` / `Waiting for location...` on `phase4/05-platform-location-coordinator`. The supplied log ends at this compiler error; a subsequent successful Verify has not yet been recorded.
- **2026-11-30 — Version 5.30:** Implemented the P1 platform-location slice on `phase4/05-platform-location-coordinator` after the documentation-first 5.29 design update. Added the fixed-size shared `LocationSnapshotStore`, ESP32 FreeRTOS lookup worker and bounded queues, coordinate/name resolution split, platform-loop acquisition/publication, Wi-Fi scan mutual exclusion, stale/retry policy, Weather snapshot reads and Weather waiting-state test coverage. Added focused host test source and runner. Weather receives the shared snapshot through a read-only hook/accessor. The worker waits for a main-loop acknowledgement after publishing coordinates and reports the task stack high-water mark (ESP32-S3 byte units) after a lookup. Validation is intentionally left open: host runners have not been executed; Arduino Verify/upload, physical responsiveness and measured heap/stack/PSRAM headroom are pending. P2 tracking sessions, P3 GNSS and P4 Maps remain future slices.

- **2026-11-30 — Version 5.29:** Reconciled the roadmap and handover with the PR #65/#66 main baseline. Reordered Phase 4 around shared location: global snapshot and asynchronous platform-owned one-shot acquisition first, active-tracking sessions second, GNSS provider third and Maps integration fourth. Added `docs/PHASE4_LOCATION_COORDINATION.md` as the implementation contract. Started `phase4/05-platform-location-coordinator` from `main` at `069adcbf32fae9141d92bcf32b686a5c8ad0257e`; documentation is committed before P1 implementation. The current code still invokes synchronous geolocation from WeatherApp and no background-location validation is claimed.

- **2026-11-25 — Version 4.63:** Recorded PR #54 merge into `main` at `4ebd4a5469f20677ee8759fc1bc3f2dae531be2b`. Reconciled the Phase 2 profile-store status, latest merged firmware checkpoint and remaining-work plan. Both strict C++11 host suites passed again after final review fixes; all five inline review threads were answered and resolved. The latest post-review firmware startup reported `[WIFI] Loaded the saved preferred network profile.` Earlier Arduino IDE Verify and upload/hash verification results and the recorded build footprint remain tied to the earlier validation build; no newer footprint figures were supplied.

- **2026-11-25 — Version 4.62:** Reconciled the Phase 2 slice 3 validation record across the roadmap and handover. Recorded user-confirmed host-suite passes, Arduino IDE Verify, upload/hash verification, normal boot/reset reconnect, preservation of existing interactions and the decisive NVS source-isolation test using intentionally invalid compiled `secrets.h` Wi-Fi credentials; the original local secrets and normal firmware were restored afterwards. Addressed and resolved four automated review threads by making Preferences reads read-only, failing on oversized stored records and bounding key copies in the host stub. The host runner and Arduino Verify must be repeated against these final review-fix commits before merging PR #54.

- **2026-11-25 — Version 4.61:** Opened draft PR #54 on `phase2/03-persistent-wifi-profiles` for versioned bounded Preferences/NVS Wi-Fi profile storage and first-boot `secrets.h` migration. GitHub reports a clean merge base and no branch divergence. Strict C++11 host runners are checked in but have not been executed in the current environment; Arduino Verify, upload/boot and physical validation remain pending. No CI workflow/status checks are configured for this branch.

- **2026-11-25 — Version 4.60:** Implemented the next Phase 2 slice on `phase2/03-persistent-wifi-profiles`. Added a versioned binary `WiFiProfileStore` with a fixed five-profile limit, CRC32 validation, preferred selection, same-SSID credential replacement, forget semantics and safe refusal of corrupt/unsupported schemas. Added `PreferencesWiFiProfileStorage` and composition-root integration that imports `secrets.h` only when no stored record exists, then keeps a device-lifetime RAM copy for `WiFiBackend`'s borrowed pointers. Added strict C++11 host suites for store semantics and the Preferences adapter; execution is pending. Arduino Verify, upload/boot and physical validation are also pending. Explicitly documented that this code does not enable NVS/flash encryption and that network-management UI/retry policy remain separate work.

- **2026-11-25 — Version 4.59:** Recorded successful Phase 2 slice 2 validation on `phase2/02-nonblocking-weather-startup` / PR #53. Arduino IDE Verify passed using ESP32 core 3.3.12 / esptool 5.3.1 and the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN (1,169,075 bytes program storage; 97,492 bytes global dynamic memory; 230,188 bytes remaining). The 1,171,456-byte application image was written and hash-verified; bootloader/partition/boot-app writes were verified and the board hard-reset via RTS. The user confirmed all physical tests passed. Updated branch validation checklists and corrected stale WeatherApp lifecycle comments. Runtime heap/largest-block/PSRAM sampling remains outstanding; HTTP/geolocation/icon/time operations remain synchronous.

- **2026-11-25 — Version 4.58:** Implemented the next Phase 2 slice on `phase2/02-nonblocking-weather-startup`. `WeatherApp` now advances connection, location, current-weather, forecast, asset-preparation and render steps from `update()`; periodic refresh also waits on manager state without blocking for association. Removed `connectWiFi()` and the synchronous Wi-Fi polling delay from the sketch, and made current/forecast data adapters consume connection state without attempting to reconnect. Added strict C++11 state-machine coverage for success, offline fallback, refresh re-association, view-specific rendering and stale Weather data. The local host harness passed. Physical validation for this new branch remains pending. The individual LocationService, HTTP/TLS and icon-preparation stages are still synchronous and are explicitly not claimed to be non-blocking. NVS profiles, network UI and manager-owned retry/backoff remain open.

- **2026-11-25 — Version 4.57:** Recorded PR #52 as merged into `main` at `bc1948019c31ce466ea97be34f205373d05c7954`. The first Phase 2 connectivity slice passed both strict C++11 host suites and Arduino IDE Verify (1,168,551 bytes program storage; 97,476 bytes global dynamic memory). The uploaded 1,168,704-byte application image and bootloader/partition images were hash-verified; upload ended with hard reset via RTS. The user confirmed physical tests passed. Full Phase 2 remains in progress because Weather startup still uses the synchronous compatibility adapter, and NVS profiles, network UI, manager-initiated retry/backoff and full non-blocking startup remain open.

- **2026-11-25 — Version 4.56:** Recorded Phase 2 reviewer fixes and successful Arduino IDE Verify for the working tree on `phase2/01-connectivity-manager-wifi-backend`. The manager now mirrors backend/driver background reconnection; Wi-Fi open-network profiles preserve and pass a null password; host tests explicitly cover both behaviours. Verify used ESP32 core 3.3.12 / esptool 5.3.1 and generated the ESP32-S3 application and merged 16 MB flash images (1,168,551 bytes program storage; 97,476 bytes global dynamic memory; 230,204 bytes remaining). Upload/boot and physical regression remain pending. The `connectWiFi()` compatibility path is still synchronous; NVS profiles, network UI, manager-initiated retry/backoff and non-blocking Weather startup remain open.

- **2026-11-25 — Version 4.55:** Started Phase 2 with the first connectivity slice on `phase2/01-connectivity-manager-wifi-backend`. Added a transport-neutral `ConnectivityBackend` interface, ESP32 `WiFiBackend`, non-blocking `ConnectivityManager` state machine, strict C++11 host tests, and a Weather compatibility integration. Recorded explicitly that `connectWiFi()` still pumps the manager synchronously pending a later WeatherApp state-machine slice; NVS profiles, network UI, reconnect policy, request-transport portability and Arduino/device validation remain outstanding.

- **2026-11-25 — Version 4.54:** Recorded the post-merge validation of PR #50 and PR #51: both strict C++11 viewport host runners passed on `main`, Arduino IDE Verify passed, upload/boot and physical Waveshare regression were user-confirmed. Updated the latest firmware footprint (1,167,139 bytes program storage; 97,444 bytes global dynamic memory; 230,236 bytes remaining), README, regression checklist, module-boundary plan and runtime data-flow handover. Kept Phase 1 overall in progress for broader architecture and memory close-out.

- **2026-11-24 — Version 4.52:** Recorded PR #50 as merged and fully validated, updated the merged firmware checkpoint/build figures, reconciled the PR #50 completion status throughout the handover, and started PR #51 (`ForecastListViewportRenderer`) as the next isolated Forecast List viewport extraction.

- **2026-11-24 — Version 4.48:** Started PR #50 on `phase1/23-weather-metrics-viewport-renderer`, extracting the Weather metric viewport's visible-row selection, placement, viewport background and card delegation into `WeatherMetricsViewportRenderer`. Weather retains formatted metric values, target/canvas selection, flush/fallback, scroll and animation policy. Added strict C++11 host coverage and runner; an isolated local C++11 harness passed, while the complete repository host runner, Arduino Verify, upload/boot and physical Waveshare regression remain pending. PR #50 is not merged; the latest merged firmware baseline remains PR #49.
- **2026-11-24 — Version 4.49:** Addressed Gemini Code Assist's PR #50 heap-churn comment by constructing one `WeatherMetricsViewportRenderer::Item` before the visible-row loop and reusing its `String` buffers across rows. Replied to the inline comment and resolved the review thread.
- **2026-11-24 — Version 4.50:** The user ran `sh scripts/test-weather-metrics-viewport-renderer.sh` from the project checkout after pulling the latest branch commits. The checked-in strict C++11 repository test passed on head `c36dfd06c2566aa7b410adc22dc3762e72490d26` (`WeatherMetricsViewportRenderer tests passed.`). Arduino Verify, upload/boot and physical Waveshare regression remain pending.
- **2026-11-24 — Version 4.51:** Reconciled PR #50 validation status after the user confirmed the checked-in strict C++11 host runner passed on the latest branch head `c36dfd06c2566aa7b410adc22dc3762e72490d26`. Cleaned the PR description's duplicate heap-reuse note and recorded the checked-in host pass; Arduino Verify and physical validation remain pending.

- **2026-10-31 — Version 1.0:** Initial roadmap agreed. Records the platform-refactor direction, connectivity abstraction, persistent Wi-Fi management, reusable UI/interaction components, application lifecycle, cellular integration and Maps application. Phase 0 remains the first implementation stage.
- **2026-10-31 — Version 1.1:** Phase 0, Step 1 marked complete and linked to `docs/PHASE0_STEP1_CODE_INVENTORY.md`. Phase 0 remains in progress; the runtime data-flow map and remaining audit work are outstanding.
- **2026-10-31 — Version 1.2:** Phase 0, Step 2 marked complete and linked to `docs/PHASE0_STEP2_RUNTIME_DATA_FLOW.md`. The map records startup, loop scheduling, touch arbitration, rendering, network / location / time flow and source-configured blocking operations. Remaining Phase 0 verification is still outstanding.
- **2026-10-31 — Version 1.3:** Added the Step 3 repository-side build/toolchain audit and a placeholder-only `secrets.example.h`. Documented the Arduino sketch-folder naming constraint and clean-checkout procedure.
- **2026-10-31 — Version 1.4:** Completed Phase 0 Step 3 after capturing the working IDE, ESP32 core, GCC toolchain, board configuration and direct library versions; a successful compile, physical upload and boot were verified on the Waveshare ESP32-S3 Touch LCD 2.
- **2026-11-01 — Version 1.5:** Added the Phase 0 Step 4 static blocking-operation audit. Identified synchronous Wi-Fi and HTTP/TLS paths, render-triggered icon downloads and delay-based animations; added a physical measurement matrix.
- **2026-11-01 — Version 1.6:** Recorded initial physical startup, idle, weather, forecast and full-refresh measurements in the Step 4 audit. Captured the user's observation that touchscreen interaction remained subjectively uninterrupted during network tests, while retaining measured loop gaps as a technical finding. Marked the initial physical baseline complete; extended fault-path, animation and remaining Phase 0 audit work stay open.
- **2026-11-01 — Version 1.7:** Updated the handover after PR #22 merged. Recorded the verified main checkpoint, temporary PR #23 status, measured Step 4 baseline, current live/demo-mode behaviour and the next task (on-device memory/PSRAM profiling). Corrected stale Step 1/2 handover notes and reconciled `DEVELOPMENT_MODE.md` with the live firmware default.
- **2026-11-01 — Version 1.8:** Updated the handover after PR #24 merged and the temporary PR #23 diagnostics branch gained live-mode-safe heap/PSRAM snapshots, canvas allocation reporting and repeatable icon cache-miss testing. Recorded the exact pending branch head and hardware validation steps; no diagnostics code was merged into production.
- **2026-11-01 — Version 1.9:** Recorded the completed on-device memory/PSRAM profile, including PSRAM canvas placement, startup/internal-heap observations, stable weather/forecast refreshes and icon-cache recovery. Added the reproducible regression checklist and proposed data-ownership/module-boundary plan, documented the diagnostic touch-gap reporting-window caveat, and corrected two source/documentation mismatches. Phase 0 remains open pending a compile-only Arduino source-layout spike and final review.
- **2026-11-01 — Version 2.0:** Recorded the successful Arduino `src/` compile/link spike using the exact IDE 2.3.10, ESP32 core 3.3.12 and Waveshare board configuration. The minimal `.cpp` object was included in the final link and an ESP32-S3 image was generated. No firmware upload or production extraction was performed. Phase 0 now requires final review before Phase 1.
- **2026-11-01 — Version 2.1:** Recorded Phase 0 as complete with documented follow-up tests, reconciled the PR #23 / #26 closed-without-merge state, and started Phase 1 with PR #27 extracting the data-only `TouchSample` type into `src/input/TouchSample.h`. Build and hardware input regression remain pending.

- **2026-11-01 — Version 2.2:** Recorded successful compile, upload and physical input regression for PR #27 and its merge into `main`. Started the next isolated Phase 1 extraction in PR #28, moving ST7789 setup, dimensions, canvas allocation/lifetime and tab-transition target selection behind `DisplayManager`; build and physical display regression remain pending.

- **2026-11-01 — Version 2.3:** Recorded the user's successful compile, upload and physical display/input regression for PR #28 and marked the PR ready for review. Exact post-change canvas memory-region and internal-heap figures were not supplied, so the numeric baseline comparison remains unrecorded.

- **2026-11-01 — Version 2.4:** Recorded the PR #28 review follow-up: `DisplayManager` now owns and releases its resources, cleans up failed initialisation and replaces canvases without retaining the previous framebuffer. Concrete Arduino_GFX display and SPI bus pointer types are retained for safe deletion because the installed library's abstract base types do not declare virtual destructors. The initial extraction had passed board tests; the lifecycle follow-up awaits fresh Verify and hardware revalidation.

- **2026-11-01 — Version 2.5:** Recorded successful revalidation of PR #28 after the resource-lifecycle review fixes. The updated firmware compiled, uploaded and passed the reported physical display/input regression; PR #28 is ready to merge. Exact post-change memory diagnostic figures remain unrecorded.

- **2026-11-01 — Version 2.6:** Recorded PR #28 merge at `31029cc4f3b9902bdc038ad1aab721b397ef4bc6` and started PR #29, extracting CST816 I2C setup, device detection and raw sample decoding into `src/hardware/Cst816Reader.h` while leaving gesture and view interaction logic in the sketch.

- **2026-11-01 — Version 2.7:** Confirmed PR #28 is merged and `main` is at merge commit `31029cc4f3b9902bdc038ad1aab721b397ef4bc6`. Opened draft PR #29 for the isolated CST816 raw-reader extraction; compilation and physical input regression are pending.

- **2026-11-01 — Version 2.8:** Addressed PR #29 review comments in commit `d787bef1c8a112f9c59a1c9c7bfefd35faa5575d`: added optional bus initialisation with `begin(bool initBus = true)` and changed the `requestFrom()` result variable to `size_t`. Both inline review comments received replies. Fresh compile/upload/physical regression after these changes remains pending.

- **2026-11-01 — Version 2.9:** Recorded the user's successful Verify, upload and full physical input regression for PR #29 after review fixes. PR #29 is ready to merge; the next Phase 1 task remains gesture/interaction separation and is intentionally deferred to the next session.

- **2026-11-01 — Version 3.0:** Recorded PR #29 merge at `5ee7ce7d1a42e31d275cc7fa2e2899544d6d9a42` after the user's successful compile, upload and physical regression of the final review-fixed branch. The next task is gesture/interaction separation, deferred to the next session.

- **2026-11-02 — Version 3.1:** Corrected the handover after PR #29 merge and remote branch deletion. Set the next Phase 1 task to gesture/interaction separation; the first proposed slice is a typed `GestureCode` and pure raw-byte decoder, leaving polling arbitration, drag/suppression state and Weather actions in the sketch.

- **2026-11-02 — Version 3.2:** Started PR #30 on `phase1/04-gesture-code`, adding the typed `GestureCode` enum and pure raw-byte decoder while retaining raw transition diagnostics, polling arbitration, drag/suppression ownership and Weather actions in the sketch.

- **2026-11-02 — Version 3.2:** Started PR #30 on `phase1/04-gesture-code`, adding typed `GestureCode` values and a pure raw-byte decoder while retaining raw transition diagnostics, polling arbitration, drag/suppression ownership and Weather actions in the sketch. Build and hardware validation are pending.
- **2026-11-02 — Version 3.3:** Recorded PR #30 merge at `630ab67bc37528f0c46159b118b019e6760f7c73`. The user reports that the latest code was run and tested and all gestures remain intact. Started PR #31 on `phase1/05-gesture-recognizer`, extracting controller-level gesture observation and touch contact edges while preserving Weather interaction arbitration.

- **2026-11-02 — Version 3.4:** Recorded a successful Arduino IDE Verify for PR #31 using the specified ESP32-S3 FQBN and ESP32 core 3.3.12. The reported build uses 1,149,427 bytes program storage and 97,212 bytes global dynamic memory. Upload and physical input regression remain pending.

- **2026-11-02 — Version 3.5:** Recorded the user's confirmation that PR #31 upload and physical regression testing passed. Addressed the review comment about an unused production-build local by logging `observation.rawGesture` directly (commit `e556e13ae38c42224946a5a67b3b320303644cfd`); replied to and resolved the review thread.
- **2026-11-02 — Version 3.6:** Recorded PR #31 merge at `3568e34cc397b5ad42827d9bdce2ee2c8908b6b9` after the user confirmed Verify, upload and physical regression. Updated the next task from gesture recognition to the separate interaction-ownership/arbitration boundary.
- **2026-11-02 — Version 4.0:** Started PR #32 on `phase1/06-interaction-arbiter`. Added `src/input/InteractionArbiter.h` to track one current touch owner and centralise the decision to suppress duplicate controller gestures. Weather retains region hit-testing, drag intent, graph policy, release timing and navigation.
- **2026-11-02 — Version 4.1:** Recorded PR #32 merge at `343eb7ed0120d947990cab48cec0c688177f4ec5`. Arduino Verify passed at 1,149,179 bytes program storage and 97,212 bytes global dynamic memory; the user confirmed upload/boot and physical interaction regression passed. Updated the next Phase 1 task to the isolated shared scroll-mechanics extraction; metric/list/graph state and policies remain separate.
- **2026-11-02 — Version 4.2:** Started PR #33 on `phase1/07-scroll-controller`. Added a stateless `src/ui/ScrollController.h` for shared drag-delta, elastic-overscroll, bounded-position and nearest-step snap calculations, with compile-time arithmetic checks. Metric/list/graph offsets, drag lifecycles, animations, rendering and graph-specific policies remain in Weather. Standalone C++14 header compilation passed.
- **2026-11-02 — Version 4.3:** Recorded the user's confirmation that PR #33 passed Arduino IDE Verify with the recorded toolchain/FQBN, upload/boot on the Waveshare ESP32-S3 Touch LCD 2 and physical metric-card, forecast-list and graph scroll regression. No unreported build-size figures were inferred.
- **2026-11-02 — Version 4.4:** Recorded PR #33 merge at `4f3aeae4713b8c6252266112e476a9e50cb86c52`. Phase 1 now has PRs #27–#33 merged; the next work remains the subsequent module extraction sequence.
- **2026-11-02 — Version 4.5:** Started PR #34 on `phase1/08-time-service`. Extracted system clock validity, Europe/London TZ/DST configuration, TimeAPI sync/validation and retry scheduling into `src/services/TimeService.h`. Weather retains header redraw state and the separate forecast timezone offset; the existing Wi-Fi location provider chain remains unchanged.
- **2026-11-02 — Version 4.6:** Recorded the user's physical-test confirmation, the OOM review fix removing discarded HTTP error-body buffering, and the PR #34 merge at `b11416b62ff91b7f917f16c8a484d0d2e6b7f02d`. The review reply was posted and the inline thread resolved. Arduino IDE Verify status remains unconfirmed.
- **2026-11-02 — Version 4.9:** Reviewed the uploaded PR #35 Arduino Verify output: successful ESP32-S3 link/image generation, 1,150,279 bytes program storage, 97,228 bytes global dynamic memory and 230,452 bytes remaining. The output reused cached sketch/library objects, so it is an incremental Verify rather than a forced clean rebuild. Started PR #36 on `phase1/10-http-request-client`, adding `HttpRequestClient` and migrating TimeService/LocationService without changing endpoint parsing, timeout values or TLS policy.
- **2026-11-02 — PR #35 review follow-up:** Google Geolocation checks HTTP status before reading the response. Non-200 diagnostics are capped at 220 bytes in a fixed stack buffer; successful JSON is deserialized directly from the response stream. The reviewer reply was posted and the outdated inline thread was resolved; the user subsequently confirmed the physical regression passed.

- **2026-11-02 — Version 4.10:** Recorded successful Arduino IDE Verify for PR #36 on the exact Waveshare ESP32-S3 FQBN and ESP32 core 3.3.12. The build reports 1,151,199 bytes program storage, 97,228 bytes global dynamic memory and 230,452 bytes remaining; ESP32-S3 image and merged flash image generation completed.
- **2026-11-03 — Version 4.11:** Recorded the first PR #36 device startup: 14 Wi-Fi networks scanned, 8 usable BSSIDs, Google success-response deserialization returned `InvalidInput`, and IP geolocation plus OpenWeather reverse geocoding successfully selected Manchester. Committed `71763848dea2cd745faced3157d3a09a553568d1` to parse Google's small success body using `HTTPClient.getString()` instead of the raw response stream.
- **2026-11-03 — Version 4.13:** Recorded successful upload/boot of the parser follow-up. Google Wi-Fi positioning returned 53.528682, -2.267461 with an 18 m accuracy radius from 9 usable BSSIDs; OpenWeather reverse geocoded `Bury`. The user confirmed the dashboard displays the correct local time and all tested interactions work. Standalone Verify of this follow-up commit and broader current-weather/forecast data regression remain pending.

- **2026-11-03 — Version 4.14:** Recorded PR #36 merge at `2cf68e08ddf7b569ea57777ca12147069f506b26` and the final parser-follow-up Verify: 1,151,215 bytes program storage, 97,228 bytes global dynamic memory and 230,452 bytes remaining using the exact 16 MB / OPI PSRAM Waveshare FQBN on ESP32 core 3.3.12. The user confirmed current weather and forecast data load, correct local clock, Google Wi-Fi positioning and all tested interactions. Started PR #37 on `phase1/11-weather-http-requests` to migrate icon/current/One Call requests to the shared transport without changing domain parsing or UI ownership.
- **2026-11-03 — Version 4.16:** Recorded PR #37 merge at `65b3019ef6ae5a89ba25591430532bf646e3e51e`. The user confirmed the uploaded firmware passed all physical regression tests. Verify figures remain 1,151,707 bytes program storage, 97,228 bytes global dynamic memory and 230,452 bytes remaining on the 16 MB / OPI PSRAM Waveshare FQBN with ESP32 core 3.3.12. Started PR #38 on `phase1/12-weather-data-service` to extract the Weather data service/model while keeping Wi-Fi lifecycle, location selection, icon cache and rendering in the sketch.

- **2026-11-12 — Version 4.18:** Recorded PR #38 merge at `716670c118cec37488cd895117d533a69c31d407`. `WeatherDataService` now owns current-weather and One Call request/parsing, bounded models, pagination, validity/error state and offline fixture data. Review fixes include the 240-byte bounded diagnostic, unused sketch-alias removal, preserved first-valid-hour UV/rain semantics and service-owned forecast-unavailable state. PR documentation lists Verify/upload/physical regression as pending; confirm these separately. Next Phase 1 slice: design and extract the Weather application/view boundary while preserving existing renderers and input behaviour.
- **2026-11-12 — Version 4.19:** Recorded the user's confirmation that PR #38 hardware regression passed. Clarified the working convention that merged PRs imply Arduino Verify, upload/boot and required hardware regression passed unless explicitly stated otherwise. Exact PR #38 build-size and memory values were not supplied and remain unrecorded.
- **2026-11-13 — Version 4.20:** Started PR #39 on `phase1/13-weather-app-shell`. Added `src/apps/weather/WeatherApp.h` as a callback-injected application lifecycle shell, moving initial fetch/render coordination, touch/time/clock orchestration and the ten-minute refresh cadence out of the sketch loop while retaining the existing views, renderers, display resources and touch policies. C++11 host lifecycle tests passed.
- **2026-11-13 — Version 4.21:** Recorded the user's confirmation that PR #39 physical validation checks passed on the Waveshare hardware. Updated the regression checklist to passed, including Verify/upload/boot and the physical Weather/Forecast, touch, refresh and demo checks. PR #39 had not yet been merged at the time of this entry; exact build-size/memory figures were not supplied.
- **2026-11-13 — Version 4.22:** Recorded PR #39 merge at `3c613363f3b57bebe4245350cc57a3d6aa7a52d6`. Started PR #40 on `phase1/14-weather-view-state`, extracting persistent Weather tab, scroll and forecast-mode state into `WeatherViewState`; added C++11 host coverage for defaults and reset/switch behaviour.
- **2026-11-13 — Version 4.23:** Recorded PR #40 merge at `266ef646022353dd57bb552fc17a7ba523ad8708` after user-confirmed physical regression. Started PR #41 on `phase1/15-text-renderer`, moving shared text drawing/measurement/wrapping into `src/ui/TextRenderer.h`; host GFX-stub tests cover drawing, layout, truncation and render-target switching. Arduino Verify passed with 1,164,219 bytes program storage and 97,380 bytes global dynamic memory.
- **2026-11-13 — Version 4.24:** Recorded user-confirmed upload/boot and Waveshare physical regression on PR #41 pre-review revision `36c4d634dc9ee3a66ed6c9ca4286d41b0b216700`. Addressed Gemini review feedback with null-target guards and corrected wide-text clamping; both inline threads were replied to and resolved. Latest C++11 host tests pass; re-Verify and hardware retest for the review-fix head remain pending.
- **2026-11-13 — Version 4.25:** Recorded PR #41 merge at `108805abfeb290e0b87b497960acff8e85bc7a3d`; under the project convention, the final merged revision is treated as Verify/upload/boot and Waveshare regression validated. The previously recorded build figures remain explicitly tied to the earlier pre-review revision. Started PR #42 on `phase1/16-header-renderer`, extracting fixed header/clock drawing into `src/ui/HeaderRenderer.h`, with a focused host test and runner; local C++11 smoke checks passed, while repository-runner, Arduino Verify and device regression remain pending.
- **2026-11-13 — Version 4.26:** Recorded PR #42 Arduino IDE compile and upload/flash success on the current head using ESP32 core 3.3.12 and the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM configuration: 1,164,667 bytes program storage (37% of 3 MiB), 97,396 bytes global dynamic memory (29% of 327,680 bytes), 230,284 bytes remaining. The merged 16 MB image was generated; upload completed, written-data hashes verified and the board hard-reset. The repository host runner and functional Waveshare display/interaction regression remain outstanding.
- **2026-11-13 — Version 4.27:** Recorded the user's confirmation that PR #42 firmware booted and passed complete Waveshare physical validation. Header location/clock layout, clock-only refresh, wide clock handling, tab-transition composition, Weather/Forecast navigation, loading/error screens and existing touch/scroll/graph behaviour are preserved. The repository host test runner remains pending.
- **2026-11-13 — Version 4.28:** Recorded successful user-run strict C++11 host test scripts for HeaderRenderer and TextRenderer after the shared graphics stub change. Both reported their respective tests passed. PR #42 now has build, flash, physical regression and host-test validation recorded; no outstanding validation items are known.

- **2026-11-14 — Version 4.29:** Recorded PR #42 merge at `ba92b8b53da8457caa18bb454f53c0d51ca6687a`. Started PR #44 on `phase1/17-status-screen-renderer`, extracting loading/error composition into `src/ui/StatusScreenRenderer.h`; added strict C++11 host coverage and a runner for layout, colours, null-target and transition-canvas behaviour. The local compatibility-harness compile/test passed. Repository host runners, Arduino IDE Verify, upload/boot and physical Waveshare regression remain pending; no PR #44 build or memory metrics are claimed.

- **2026-11-14 — Version 4.30:** Recorded successful validation for PR #44. The user ran all three repository host suites and confirmed their pass messages; firmware compilation and upload succeeded; all physical Waveshare tests passed with all existing interactions preserved. No build-size or memory figures were supplied. PR #44 was still open at this handover checkpoint; it was subsequently merged as recorded in Version 4.31.

- **2026-11-14 — Version 4.31:** Recorded PR #44 merge into `main` at `4a567bef43a07a8f50ecd9deb434c67051104b70`. The three repository renderer host suites passed; the user confirmed firmware compilation and upload, successful physical Waveshare regression and preservation of all existing interactions. No build-size or memory figures were supplied. Updated the handover to select the next isolated Weather/Forecast rendering extraction for review.


- **2026-11-14 — Version 4.32:** Started PR #45 on `phase1/18-forecast-list-item-renderer`, extracting hourly forecast list-card composition, compact vector condition icons and clipped edge-card drawing into `src/ui/ForecastListItemRenderer.h`. Weather retains model access, compact time formatting, viewport layout, list/graph selection, scroll state, canvas lifecycle and screen composition. Added a strict C++11 host test and runner; execution, Arduino Verify/upload and physical Waveshare regression remain pending.

- **2026-11-16 — Version 4.33:** Recorded seven PR #45 inline review comments addressed and resolved. The review changes add explicit `<algorithm>` / `<cmath>` usage, qualify `std::round`, `std::min` and `std::max`, and extend the host Arduino `String` stub with integer construction and substring `indexOf` support. The user ran `sh scripts/test-forecast-list-item-renderer.sh` successfully on macOS (`ForecastListItemRenderer tests passed.`). Arduino IDE Verify, upload/boot and physical Waveshare regression remain pending.

- **2026-11-16 — Version 4.34:** Recorded PR #45 validation complete. The user confirmed Arduino IDE Verify, upload/flash, successful boot and full Waveshare physical regression, with all existing interactions preserved. The strict C++11 host runner passed. The tested firmware code revision is `5a916276049bc5e84a0e1ac759b0e5bee2fd3c0e`; build output reports 1,165,831 bytes program storage (37% of the 3 MiB application partition) and 97,420 bytes global dynamic memory (29%), leaving 230,260 bytes. Flash data hashes verified and the board hard-reset.

- **2026-11-16 — Version 4.35:** Recorded PR #45 merge into `main` at `eebbfde0c1ac8fa45f95bc9de50762895656103d`. Started PR #46 on `phase1/19-weather-metric-card-renderer`, extracting the visual composition and clipping of one Weather metric card into `src/ui/WeatherMetricCardRenderer.h`. Weather retains metric data selection/formatting, panel layout, visible-row selection, scroll/animation policy, canvas lifecycle, transition composition and direct-render fallback. Added strict C++11 host coverage and a runner; execution, Arduino Verify/upload and physical regression remain pending.

- **2026-11-16 — Version 4.36:** Recorded successful focused strict C++11 host runs for PR #46 with both GCC and Clang, using copies of the repository Arduino/GFX host stubs. The tests cover full-card geometry, label/value layout and colours, short/long value sizing, top/bottom clipping, fully offscreen no-op and null-target behaviour. Arduino IDE Verify, upload/boot and physical Waveshare regression remain pending.

- **2026-11-16 — Version 4.37:** Recorded the PR #46 review follow-up for Arduino `min`/`max` macro collisions. The renderer now calls `(std::max)(...)` and `(std::min)(...)`; the host test defines simulated function-like macros before including the renderer. The strict C++11 host test passes with GCC and Clang, the inline review thread was replied to and resolved. Arduino IDE Verify, upload/boot and physical Waveshare regression remain pending.


- **2026-11-16 — Version 4.38:** Recorded PR #46 merge at `f760713ac496fd3db57f55ccd7763f6b98fb92cd`; the user confirmed host tests, Arduino IDE Verify, upload/boot and full Waveshare regression passed with all existing interactions preserved. No build-size or memory figures are claimed for that revision. Started PR #47 on `phase1/20-weather-conditions-renderer`, extracting the responsive current-weather description/temperature/feels-like text layout into `src/ui/WeatherConditionsRenderer.h`, with strict C++11 host coverage and a runner. Added a temporary root `README.md` progress tracker, explicitly marked for removal after the agreed Phase 1 rendering extraction sequence is complete.

- **2026-11-16 — Version 4.39:** Recorded PR #47 merge at `f983535c52adeaa3cf9e303960bb8c92af5545a6`; the user confirmed strict C++11 host tests, Arduino Verify, upload/boot and physical Waveshare validation passed. Started PR #48 on `phase1/21-weather-asset-cache` to give the icon buffer/cache an explicit owner and move cache-miss downloads to a WeatherApp pre-render hook. Added host coverage for cache validation/ownership and hook ordering; firmware and physical regression remain pending.

- **2026-11-16 — Version 4.40:** The user ran both PR #48 strict C++11 host suites successfully. Review refinement now skips Weather icon preparation when a refresh leaves the app on Forecast, avoiding an unnecessary icon HTTP request. Added explicit Weather-view and Forecast-view refresh ordering assertions. Arduino Verify, upload/boot and physical Waveshare regression remain pending.

- **2026-11-16 — Version 4.42 (PR #49 start checkpoint):** Recorded PR #48 merge at `e59a8e508670959e99115c33dbff38c200503e9a` after both strict C++11 host suites, Arduino Verify, upload/boot and full physical Waveshare regression passed. Build figures were recorded for that tested build: 1,166,523 bytes program storage, 97,428 bytes global dynamic memory and 230,252 bytes remaining. Started PR #49 on `phase1/22-forecast-graph-renderer`, extracting the visual composition of the Forecast Graph into `src/ui/ForecastGraphRenderer.h`; Weather retains forecast data, graph scroll/clamping, touch/gesture policy, animation, canvas lifecycle and screen composition. At this initial PR #49 checkpoint, the new host suite had been added but test execution, Arduino Verify, upload/boot and physical graph regression were still pending; those gates were subsequently completed and the PR was merged.


- **2026-11-17 — Version 4.43 (validation checkpoint before merge):** User ran `sh scripts/test-forecast-graph-renderer.sh` on `phase1/22-forecast-graph-renderer`; strict C++11 host suite passed (`ForecastGraphRenderer tests passed.`). PR #49 was still in draft at this checkpoint.
- **2026-11-17 — Version 4.44:** The user confirmed Arduino IDE Verify passed on the PR #49 branch using ESP32 core 3.3.12 and esptool 5.3.1 with the recorded ESP32-S3 16 MB / OPI PSRAM FQBN. Build output: 1,166,767 bytes program storage (37% of the 3,145,728-byte app partition), 97,444 bytes dynamic/global memory (29% of 327,680 bytes), leaving 230,236 bytes.
- **2026-11-17 — Version 4.45 (immediately before merge):** The user confirmed PR #49 firmware upload/boot and the complete physical Waveshare hardware regression passed. Forecast Graph visuals, scrolling, touch/gesture behaviour, List/Graph navigation and existing Weather/Forecast interactions were reported working. At this checkpoint the PR was still open in draft; it was merged shortly afterwards as recorded in Version 4.47.
- **2026-11-17 — Version 4.47:** Recorded PR #49 merge into `main` at `90311b142993465c37c6460b2a79ff56ac136c25`. Updated the Phase 1 status, PR checklist, current handover and latest firmware checkpoint to treat ForecastGraphRenderer as merged and hardware-validated.
- **2026-11-17 — Version 4.46:** Reconciled the Phase 1 roadmap and current handover with the completed PR #49 validation. Marked the ForecastGraphRenderer extraction and all host/build/device validation gates complete, distinguished the validated PR branch from the still-merged PR #48 `main` firmware checkpoint, and set the next task to review remaining Weather screen composition boundaries.


- **2026-11-25 — Version 4.53:** Recorded PR #51 merge into `main` at `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276`. Reconciled PR #50's stale in-progress section, updated Phase 1 and the latest merged firmware checkpoint, and recorded PR #51's renderer boundary. Kept host-runner, Arduino Verify and physical regression unconfirmed because the PR body left those checks unchecked and the merge commit exposes no CI status checks.
- **2026-11-25 — Version 4.65:** Recorded completion of PR #55's Wi-Fi management validation. The user confirmed all hardware tests passed and every Wi-Fi UI element was interactive on the Waveshare ESP32-S3 Touch LCD 2. The uploaded Arduino build log confirms ESP32 core 3.3.12 / esptool 5.3.1, the 16 MB / OPI PSRAM FQBN, successful image generation and firmware upload, with hash verification and hard reset. Build reported 1,195,063 bytes program storage (37% per Arduino output), 99,844 bytes global dynamic memory (30%) and 227,836 bytes remaining. All five inline review threads were already resolved; PR #55 is moved from draft to ready for review, not merged.
- **2026-11-25 — Version 4.66:** Added the user's additional PR #55 acceptance confirmation: Wi-Fi scanning discovers other networks and the device successfully joins those networks through the UI. This supplements the previously recorded report that all hardware tests passed and every UI element works; PR #55 remains ready for review, not merged.

- **2026-11-25 — Version 4.67:** Recorded the Wi-Fi scan-page redraw issue found during additional hardware testing: tapping navigation controls produced a diagonal redraw artefact. `drawWiFiSettingsScreen()` now composes each modal frame in the already allocated full-screen tab-transition canvas and performs a single RGB565 flush, instead of issuing many individual SPI drawing operations directly to the panel. The redundant second body clear was removed because `fillScreen()` already clears the canvas. No additional framebuffer allocation was introduced. PR #55 was returned to draft pending a fresh Arduino Verify and physical regression of every Wi-Fi screen, especially repeated scan-page navigation; previous scan/join functionality had been hardware-confirmed before this redraw change.

- **2026-11-25 — Version 4.68:** Added the requested Wi-Fi UI refinements on `phase2/04-wifi-network-management`: saved profiles now show scan-derived Available / Unavailable tags (with Checking / Unknown states while results are pending or the scan fails); the password field has a Show / Hide control; the tapped keyboard key illuminates while pressed and for 180 ms after release; and the header WIFI text button is replaced by a Wi-Fi glyph reflecting a five-sample rolling RSSI average (one sample per second) with a crossed-out glyph when disconnected. Added `WiFiSignalMeter` and its strict C++11 host test (`sh scripts/test-wifi-signal-meter.sh`), which passed locally with `-Wall -Wextra -Werror -pedantic`. The current branch head has not yet been Arduino-verified or hardware-retested; keep PR #55 in draft until the redraw and new UI changes pass device validation.

- **2026-11-25 — Version 4.69:** Added a small Wi-Fi UI coordination safeguard: selecting a saved profile from the main menu is deferred while the automatic availability scan is still running. The UI displays a brief wait message and clears it when the scan completes, preventing the initial discovery scan from overlapping a profile connection attempt.

- **2026-11-25 — Version 4.70:** Refined PR #55's available-networks screen. Replaced PREV/NEXT paging buttons with a CST816 coordinate-driven vertical list scroll using the extracted `ScrollController` drag/clamp/snap helpers; the visible list snaps to network-row boundaries and the footer now contains only Saved and Rescan. The header Wi-Fi signal button now closes the settings modal when tapped while it is open, while retaining its existing open-settings action on Weather/Forecast. Added a swipe-to-scroll hint and precise footer hit targets. The previous Wi-Fi UI revision had passed Arduino Verify/upload and user-confirmed physical regression; this new touch-scroll and modal-close follow-up still requires fresh Verify/upload and physical validation, so PR #55 is in draft.

- **2026-11-25 — Version 4.71:** Matched the available-network list's motion to the metric-card scrolling behaviour. The list renders fractional row positions while following the finger, uses the shared 20 px / divisor-3 resisted overscroll at both edges, and eases back to the nearest row over six frames at 8 ms intervals using the existing smoothstep curve. Partial rows are masked to the scan viewport so the title, status and Saved/Rescan footer remain fixed; hit-testing includes the fractional scroll offset. The user subsequently confirmed that the physical scroll, bounded elasticity and settle animation all work correctly.

- **2026-11-25 — Version 4.76:** Expanded the header Wi-Fi touch target to 64×36 px (`x=186..249`, `y=0..35`) while keeping the visible glyph's 42×28 px drawing bounds unchanged. The touch target stops immediately before the clock's earliest possible x position (250 px) and is shared by the Weather/Forecast open gesture and settings-modal close gesture. This gives the header control a larger target without changing its appearance or overwriting the adjacent clock. Fresh Arduino Verify/upload and physical regression are required.

- **2026-11-25 — Version 4.77:** Unified the Saved Profiles and Available Networks lists on PR #55. Both use 43 px row slots, 41 px cards, size-2 SSID text, a three-row viewport at y=72 and the same touch-following fractional scroll, 20 px / divisor-3 edge resistance, clipping and six-frame / 8 ms smoothstep snap. All five saved profiles remain accessible through scrolling; Preferred/Current and availability occupy the row's lower line. Profile selection now accounts for the scroll offset. Switching between Saved and Scan returns each list to its top. This exact revision requires Arduino Verify/upload and physical regression; PR #55 remains draft.

- **2026-11-25 — Version 4.78:** Refined saved-profile rows on PR #55. Removed the PREFERRED/CURRENT text labels and replaced the selected-profile text marker with an accent outline around the preferred or active card. The size-2 SSID and availability badge now share one line and are vertically centred within the 41 px card, with dynamic SSID shortening to preserve space for the badge. Fresh Arduino Verify/upload and physical regression are required; PR #55 remains draft.

- **2026-11-25 — Version 4.79:** Inset the saved-profile availability badge 8 px from the card's right edge, retaining its existing width and vertical centring; SSID shortening uses the moved badge position. Fresh Arduino Verify/upload and physical regression are required; PR #55 remains draft.

- **2026-11-25 — Version 4.82:** Added automatic saved-profile availability refresh to draft PR #56. The Profiles screen scans immediately on entry and refreshes every 30 seconds while visible; failed scan starts/completions are retried after 5 seconds. Added `WiFiAvailabilityRefreshPolicy` with strict C++11 host coverage for first scan, cadence, visibility/overlap guards, failed-scan retry and `millis()` rollover. The policy suite passed a local strict compile/run; Waveshare Verify/upload and physical confirmation of the badge-refresh behaviour remain pending.

- **2026-11-25 — Version 4.84 (historical checkpoint, superseded by Versions 4.85–4.87):** Reconciled the canonical roadmap with PR #56's merge at `32a9e3908b5af96759590c94cd8a3a123a1ac223`. Recorded the user-confirmed pass of all three strict C++11 connectivity/availability suites, the full physical regression, and the final Arduino Verify/upload metrics (1,202,271 bytes program storage, 100,740 bytes global dynamic memory, 226,940 bytes remaining; application hash verified and board hard-reset via RTS). At that checkpoint PR #57's Arduino Verify/upload and physical regression were still pending; those checks were subsequently completed and are recorded in Versions 4.85–4.87.

- **2026-11-25 — Version 4.83:** Fixed the saved-profile availability lifecycle on draft PR #56. `WiFiAvailabilitySnapshot` keeps the last successful scan separate from the active scanner, so a periodic/connection-triggered check no longer clears badges or displays CHECKING. A connected/disconnected edge while Profiles is open starts an immediate scan, redraws the connection status, and redraws availability again when new scan results complete. Failed scans keep the prior snapshot; UNKNOWN is limited to the initial no-successful-scan state. The user re-ran the ConnectivityManager and refresh-policy host suites successfully; the new snapshot suite passed locally. The previous periodic-refresh firmware passed Verify/upload at 1,201,603 bytes program storage and 99,940 bytes global dynamic memory, but that log predates this snapshot change, so current-head Verify/upload and physical confirmation remain pending.


- **2026-11-26 — Version 4.85:** Updated PR #57 device validation on `phase2/06-wifi-geolocation-scan-capability`. The user confirmed physical regression passed. The supplied ESP32-S3 / ESP32 core 3.3.12 / esptool 5.3.1 log reports 1,203,379 bytes program storage (38%), 100,748 bytes global dynamic memory (30%), 226,932 bytes remaining, and successful hash verification for bootloader, partition table, boot-app and application image followed by hard reset via RTS. The log confirms flash verification, not runtime heap/PSRAM profiling. The user has no device mechanism to force Google/IP provider failures, so Google → IP → configured-coordinate fault-path behaviour remains unverified on hardware. A strict C++11 host run passed before the final in-place workspace-buffer refinement; a post-refinement rerun remains to be recorded. PR #57 remains open and unmerged.
- **2026-11-26 — Version 4.86:** Recorded the user's post-refinement `sh scripts/test-wifi-geolocation-scanner.sh` pass (`WiFiGeolocationScanner tests passed.`) for PR #57. Reconciled the final device-validation record with the supplied ESP32-S3 log: 1,203,379 bytes program storage, 100,748 bytes global dynamic memory, 226,932 bytes remaining, all image hashes verified and board hard-reset via RTS. The user confirmed general physical regression passed. Explicitly marked Google/IP API-failure fault injection as deferred and non-blocking by user decision; those fallback branches remain unverified and are not a PR merge gate.
- **2026-11-26 — Version 4.87:** Finalized PR #57's validation and merge-gate status. Confirmed the user reran `sh scripts/test-wifi-geolocation-scanner.sh` after the in-place workspace-buffer refinement and it passed; Arduino Verify/upload, hash verification and general physical regression are also complete (1,203,379 program bytes; 100,748 global dynamic bytes; 226,932 bytes remaining). Explicitly record Google/IP API-failure fault injection as intentionally deferred and non-blocking, with those fallback branches remaining unverified rather than failed. Updated the current handover and limitation summary; Phase 2 next work remains HTTP/TLS boundary review, remaining app-level Wi-Fi assumptions and runtime heap/PSRAM profiling.

- **2026-11-26 — Version 4.88:** Recorded PR #57 merged at `8185eff26c955e5d24f425a2bb34856b1b87fc77` and started the next Phase 2 transport-boundary slice on `phase2/07-network-http-transport-boundary`. `HttpRequestClient` now uses `NetworkClientSecure` instead of the `WiFiClientSecure` alias; Weather icon preparation checks `ConnectivityManager` rather than `WiFi.status()`. Added a structural regression runner. This keeps the existing synchronous HTTP/TLS behaviour and explicit legacy insecure-TLS policy; it does not implement cellular modem transport. Arduino Verify/upload and physical regression remain pending.
- **2026-11-26 — Version 4.89:** Recorded PR #58 validation on `phase2/07-network-http-transport-boundary`: the user ran `sh scripts/test-network-transport-boundary.sh` successfully, Arduino IDE Verify passed on ESP32-S3 / Arduino-ESP32 3.3.12 / esptool 5.3.1, and the user confirmed all physical regression tests passed. Build footprint: 1,203,415 bytes program storage (38% of the 3,145,728-byte app partition), 100,748 bytes global dynamic memory (30% of 327,680 bytes), 226,932 bytes remaining. These are compile-time figures; runtime heap/largest-block/PSRAM profiling remains outstanding. At that point PR #58 remained open and draft; it was subsequently merged as recorded in Version 4.90.
- **2026-11-26 — Version 4.90:** Recorded PR #58 merged at `807c850afb1afb1588a874cb2e0acdc25032c3b3` after the structural source-boundary runner, Arduino IDE Verify and user-confirmed physical regression passed. Reconciled Phase 2 as merged through PR #58 and formally began Phase 3 after accounting for existing early-delivered input, scroll-math, view-state and renderer foundations. Started `phase3/01-weather-scroll-state-boundary` to move canonical per-view scroll state and pixel-to-viewport mapping into a host-testable model; drawing, input ownership, drag lifecycle and graph-specific gesture policy remain outside it.
- **2026-11-26 — Version 4.91:** Recorded PR #59's Arduino IDE Verify, successful upload with esptool flash hash verification, and user-confirmed physical regression. All existing interactions were preserved. The build uses 1,203,491 bytes program storage and 100,748 bytes global dynamic memory; runtime heap/PSRAM profiling and a full-repository host-test run remain outstanding.
- **2026-11-26 — Version 4.92:** Recorded PR #59 merged at `429d4c1662243ffa1019dfe096763331711e3889` and started the next Phase 3 slice on `phase3/02-shared-scroll-range-calculation`. Centralised maximum pixel-range calculation for metric, list and graph content in `WeatherScrollState::maximumScrollPixels`, reused `maximumOffset` throughout the Weather sketch, and added host cases for empty/short/exact-fit content and invalid spacing. A focused strict C++11 range harness passed under GCC and Clang; full repository and device validation were then pending.
- **2026-11-26 — Version 4.93:** Recorded PR #60 validation on `phase3/02-shared-scroll-range-calculation`. The user ran `sh scripts/test-weather-scroll-state.sh` in the full repository checkout and it passed. Arduino IDE Verify, upload and flash hash verification passed on the Waveshare ESP32-S3 Touch LCD 2 (ESP32 core 3.3.12 / esptool 5.3.1). The build uses 1,203,471 bytes program storage (38% of 3,145,728 bytes) and 100,748 bytes global dynamic memory (30% of 327,680 bytes), leaving 226,932 bytes. The user confirmed all hardware and physical regression tests passed. PR #60 was subsequently merged at `4b70e154698f7266e43b0029b238484fcf607b76`. Runtime heap/largest-block/PSRAM profiling remains outstanding.
- **2026-11-26 — Version 4.94:** Started the focused `ForecastModeSelectorRenderer` extraction on `phase3/03-forecast-mode-selector-renderer`. The renderer owns the fixed Forecast List/Graph selector geometry and selected/unselected label styling; Weather retains mode state, touch hit-testing and gesture policy. Added a strict C++11 host test for layout, both selected modes, safe null-target behaviour and DisplayManager transition-target routing. The UI audit deliberately leaves Wi-Fi settings button drawing local because it has no second independent consumer, avoiding a generic abstraction without demonstrated reuse.

- **2026-11-26 — Version 4.95:** Recorded PR #61 reviewer fixes and complete validation. The checked-in strict C++11 renderer test passed; Arduino IDE Verify, upload and flash hash verification passed on the Waveshare ESP32-S3 Touch LCD 2 using ESP32 core 3.3.12 / esptool 5.3.1. Build: 1,203,887 program bytes, 100,764 global dynamic bytes, 226,916 bytes remaining. The user confirmed all physical regressions passed after a transient touch issue cleared with reboot/reflash. Temporary diagnostics were removed. PR #61 is ready for review and remains unmerged.

### PR #61 reviewer follow-up (2026-11-26)

The review suggestions were applied on `phase3/03-forecast-mode-selector-renderer`:

- Replaced the anonymous enum geometry constants in `ForecastModeSelectorRenderer` with explicitly typed `static constexpr` members (`int16_t` for coordinates/dimensions and `uint8_t` for text size).
- The graph-only scroll redraw and graph viewport branch now pass `Mode::Graph` directly rather than going through the Weather-state-dependent selector helper. The general selector helper remains mode-dependent for initial List/Graph composition.
- Preserved the post-flush selector redraw order in both graph canvas paths.

The checked-in `sh scripts/test-forecast-mode-selector-renderer.sh` runner passed in the full repository checkout. Arduino IDE Verify and upload/flash hash verification passed on the Waveshare ESP32-S3 Touch LCD 2 using the recorded ESP32-S3 FQBN, ESP32 core 3.3.12 and esptool 5.3.1. Build footprint: 1,203,887 bytes program storage (38% of 3,145,728 bytes), 100,764 bytes global dynamic memory (30% of 327,680 bytes), 226,916 bytes remaining. The user confirmed all physical regressions passed, including tab switching, selector operation, buttons, touch gestures, scrolling and tab transitions. An initial touch-input interruption cleared after a board reboot and reflash; no persistent firmware regression remained. Temporary serial diagnostics used during diagnosis have been removed. PR #61 is ready for review; the reviewer suggestions are applied. Runtime heap/largest-block/PSRAM profiling remains a separate outstanding item.


- **2026-11-26 — Version 4.96:** Recorded PR #61 merged at `451f3d158a892b00513fca462c24fa3ba3e2bc8b`, completing the planned Phase 3 UI extraction. Started Phase 4 on `phase4/01-application-manager-lifecycle`: added the hardware-neutral `Application` interface and fixed-capacity/no-heap `ApplicationManager`; adapted WeatherApp to the lifecycle, registered it in setup and routed the main loop through the manager. Added lifecycle and Weather integration host coverage. Launcher UI, second-app integration and physical app-switch validation remain future gates.

- **2026-11-26 — Version 4.97:** Recorded PR #62 review follow-ups and device validation. The host test fixture's `fetchForecast` callback was corrected to match the `void (*)()` hook contract after the user's first runner attempt exposed the mismatch. Arduino IDE compile/upload and flash hash verification passed; the user confirmed the full Weather physical regression passed with no issues noted. The corrected checked-in host runner still requires a rerun. Physical app-to-app switching, launcher UI and second-app integration remain future gates.

- **2026-11-26 — Version 4.98:** Recorded the user's successful post-fix run of `sh scripts/test-application-manager.sh` (`ApplicationManager tests passed.`). PR #62 now has passing focused host coverage, Arduino IDE compile/upload, flash hash verification and full existing Weather physical regression. Physical app-to-app switching, launcher UI and second-app integration remain future gates.

- **2026-11-26 — Version 4.99:** Recorded PR #62 merged at `bf4e0120d3be330f5b4113aa5e80bb3ff3eb9f14` and started the app-launcher slice on `phase4/02-application-launcher`. Added manager registration enumeration, a platform-neutral launcher controller, a two-column launcher renderer, a header launcher button and platform-loop touch routing so the launcher is reachable while no app is active. Added host coverage for application enumeration, launcher selection, failed-start handling and returning to the previous app. The expanded host runner, Arduino Verify/upload and physical launcher regression are pending; Weather remains the only registered application.

- **2026-11-26 — Version 5.00:** Refined the launcher header to keep the clock and Wi-Fi signal visible, remove the redundant availability subtitle and vertically centre the title. Added platform-level clock refresh while the launcher is open. Updated Weather lifecycle semantics so opening the launcher suspends rather than discards the current workflow stage and cached data; returning while the shared Wi-Fi link is online redraws the cached view and does not initiate a new connection. Added host assertions for online resume and offline initial connection. Expanded host suites and physical launcher validation remain pending.

- **2026-11-26 — Version 5.01:** Reconciled the Phase 4 roadmap wording with the implemented resume behaviour: selecting Weather or BACK restores the retained workflow/cache when the shared Wi-Fi link remains connected; it does not restart the startup path or request another association.


- **2026-11-26 — Version 5.02:** Replaced the persistent header launcher button with a quick bottom-edge swipe-up gesture and added strict C++11 gesture coverage. Device setup now opens the app launcher before initiating the saved Wi-Fi profile from the platform layer; connection/retry proceeds in the background while the launcher stays drawn and the signal icon tracks the link. Weather no longer owns a Wi-Fi start hook and only observes the shared platform connection. The launcher omits BACK when booted without a previous app, and release outside a real control no longer triggers a redraw. Addressed all three open PR #63 Weather review threads by restoring cached Weather in the offline Ready path and using the cached-view helper in both offline refresh resume paths. New and expanded host suites, Arduino Verify/upload and physical regression remain to be run.


- **2026-11-26 — Version 5.03:** Narrowed the global launcher swipe-up activation zone to a centred 64 px-wide band within the bottom 24 px. On the 320 px display this is x=128–191. Swipes beginning elsewhere along the bottom edge are not captured, so metric-card scrolling and other app gestures remain available. Updated the strict C++11 gesture suite for both band boundaries and off-band non-capture; the new suite and physical gesture regression remain pending.


- **2026-11-26 — Version 5.04:** Recorded successful Arduino IDE Verify/compile and upload for PR #63 on the Waveshare ESP32-S3 Touch LCD 2 using ESP32 core 3.3.12 / esptool 5.3.1. The supplied log reports 1,209,815 bytes program storage (38% of 3,145,728 bytes), 100,868 bytes global dynamic memory (30% of 327,680 bytes), leaving 226,812 bytes. The 1,044,480-byte image (730,023 compressed) was written, flash data hash verified and the board hard-reset via RTS. The user confirmed the launcher changes work correctly on hardware: launcher-first boot, background Wi-Fi, central-band swipe navigation, launcher touch/redraw behaviour and Wi-Fi settings access. The focused host test suites remain unverified on this branch. The 5.05 icon-grid and e-ink palette changes are not covered by the previously recorded firmware/device pass; they need fresh validation. Second-app integration and runtime heap/largest-block/PSRAM profiling remain outstanding.


- **2026-11-26 — Version 5.05:** Reworked the launcher from labelled wide cards into a mobile-style 2×2 icon grid. The single Weather icon is centred; it uses the supplied cloudy PNG converted to a 32×32 monochrome PROGMEM bitmap, with no app label or OPEN/LAST USED text. Every launcher tile uses a paper fill with an ink outline; the launcher has no BACK button or SELECT AN APP prompt. Apps without icon artwork receive a neutral plus glyph pending per-app metadata when a second app is integrated. Applied a shared e-ink-inspired OS palette across Weather, Forecast, Wi-Fi and status UI: the supplied paper `#FEF3E2` (`0xFF9C`), light burnt-orange selector highlight `#F4AE52` (`0xF56A`), burnt-orange accents/status `#D4621A` (`0xD303`) and dark-brown text/icons `#2A1A0E` (`0x28C1`). Updated PNG transparency blending to match the paper background. Expanded launcher renderer coverage for icon draw coordinates, text-free tiles, single-icon centring and tap targets. Host tests and Arduino/device validation for this newest revision remain pending.


- **2026-11-26 — Version 5.06:** Replaced the provisional e-ink palette with the user's selected four-colour scheme: warm paper `#FEF3E2` / RGB565 `0xFF9C`, light burnt-orange selector highlight `#F4AE52` / `0xF56A`, burnt-orange emphasis `#D4621A` / `0xD303`, and dark-brown ink `#2A1A0E` / `0x28C1`. Secondary emphasis, connected Wi-Fi and error states reuse the burnt-orange accent rather than adding extra colours. Updated PNG transparency blending for the exact paper colour and aligned the launcher renderer fixture and docs. The icon-grid/palette visual revision still needs host tests, Arduino Verify/upload and physical appearance validation.


- **2026-11-27 — Version 5.07:** Applied the latest visual refinement to PR #63. The shared header now uses the same paper background as every screen; clock and Wi-Fi indicators are ink-only with no orange backing, and the divider is a two-pixel ink rule. Removed the launcher BACK button and SELECT AN APP prompt; tapping the previous app icon resumes it. Weather metric cards, hourly Forecast cards, Wi-Fi rows/controls and launcher tiles now use paper fill with ink outlines, including visible edges on partially clipped scrolling cards. Weather and Forecast labels use ink. The List/Graph selector has a paper track, ink border and ink labels, with the lighter burnt-orange `#F4AE52` selected segment. Forecast graph labels and grid dividers are ink while the plot keeps its burnt-orange emphasis. `#F4AE52` is documented as light burnt orange, not amber. Strict host suites, Arduino Verify/upload and physical visual regression for this revision remain pending.


- **2026-11-27 — Version 5.08:** Fixed the launcher compile regression introduced by removing its footer: the shared single-row tileTop() calculation no longer references the deleted FooterTop constant and instead centres icons within the full body below the 36 px header (y=104 for a single row on the 320×240 display). The two-row grid is also centred in the body (y=64 and y=144). Updated launcher hit-target/bitmap-coordinate tests accordingly. Confirmed the shared header and partial redraw colour configuration remains paper/ink, status/Weather text is ink, and card fills/outlines retain the requested paper/ink treatment. Host suites and a fresh Arduino Verify/upload are still pending; the user's compiler output was the pre-fix failure, not a verification of this latest commit.

- **2026-11-27 — Version 5.09:** Reconciled Phase 4 documentation after PR #63 merged. Recorded merge commit `0af82bf94d2419f8d59be9aecb1d13f67e5d10c` and source head `ca6ba974e5e473e91b1c6a0bc7c1b622f0e9e035`; updated the current status and handover to show the launcher slice as merged. Recorded the user's confirmation that the final icon-grid, shared-header, card-outline and four-colour palette revision passed full hardware regression on 2026-11-27. Kept expanded strict C++11 host-suite confirmation explicitly outstanding rather than inferring it from hardware testing. Clarified that Weather is still the only registered app and that second-app integration, Weather-boundary cleanup and runtime heap/largest-block/PSRAM profiling remain open.


- **2026-11-27 — Version 5.10:** Started the Phase 4 refinement/cleanup branch and corrected the clock lifecycle boundary. `TimeService` synchronisation and one-second shared-header redraw now run from the platform loop rather than `WeatherApp::update()`, so the boot launcher can obtain and display valid time while no application is active. Removed the WeatherApp time/clock hooks and updated focused host fixtures. Documentation now records the platform-owned behaviour. Strict C++11 host tests, Arduino IDE Verify/upload and cold-boot hardware regression remain pending; do not treat the code change as physically validated until those checks pass.

- **2026-11-27 — Version 5.11:** Completed validation of the Phase 4 clock-ownership refinement on `refinement/phase4-cleanup`. TimeAPI synchronisation and the one-second shared-header clock redraw run in the platform loop, independently of the active application, allowing the boot launcher to obtain and display time without opening Weather. All four focused strict C++11 suites passed: ApplicationManager, WeatherApp state/asset preparation, launcher renderer and bottom-edge swipe gesture. The user confirmed cold-boot, offline boot followed by Wi-Fi/time recovery, repeated launcher/Weather switching and Wi-Fi settings hardware regression all passed. The no-RTC limitation remains: a fresh offline boot cannot establish accurate time until TimeAPI responds. Second-app integration, remaining Weather-boundary cleanup and runtime heap/largest-block/PSRAM profiling remain outstanding.

- **2026-11-27 — Version 5.12:** Merged the completed Phase 4 platform-clock refinement from `refinement/phase4-cleanup` into `main` in [PR #64](https://github.com/mdrmx/esp32-gadget/pull/64), merge commit `c2d2f77ab5590c2cba58c43685c1a109c3c586b2`. The merge carries the four passing strict C++11 host suites, user-confirmed cold-boot/offline-to-online/launcher-switching/Wi-Fi-settings hardware regression, and the corresponding README, Phase 4, and TimeAPI documentation updates. The clock now synchronises and redraws independently of active-app lifecycle; the no-RTC offline-start limitation remains documented.

- **2026-11-27 — Version 5.13:** Started `phase4/03-weather-header-current-conditions` for the Weather app identity and Current Conditions layout cleanup. The shared header now receives the app title (`Weather`) instead of the resolved place name; the location is displayed in the Current Conditions body. Reworked the current-conditions text layout into a left-side location heading followed by a vertically stacked 84×84 px provider icon, condition description, temperature and feels-like reading, with the existing three-visible-card metrics viewport retained on the right and moved to y=39. The 2× OpenWeather icon is scanned for visible alpha bounds, then decoded again to draw only the crop, proportionally scaled and centred into the 84×84 px slot. The PNGdec alpha mask uses a threshold of 24; transparent colour-key handling is also covered for truecolour/grayscale images. The render pass blends retained transparent pixels against the paper background. All masks and source/output line buffers are fixed-size stack arrays; no full-image or heap buffer is added. The description, temperature and feels-like rows move down to y=156, y=192 and y=216 respectively to accommodate the larger icon. Updated the HeaderRenderer and WeatherConditionsRenderer host fixtures, Phase 4 handover, README and TimeAPI header documentation. Host test execution, Arduino Verify/upload and physical layout regression are still pending.

- **2026-11-27 — Version 5.14:** Increased the Current Conditions provider icon from 64×64 to 84×84 px (approximately 31% larger), keeping it horizontally centred in the left column. Expanded the fixed stack line buffer and output-dimension guards to 84 pixels so icon scaling remains allocation-free. Moved the description to y=156, current temperature to y=192 and feels-like reading to y=216 to keep the vertical stack clear of the enlarged icon. Updated the WeatherConditionsRenderer strict C++11 test coordinates and the Phase 4/README handover. Host tests, Arduino Verify/upload and physical visual regression remain pending.

- **2026-11-27 — Version 5.15:** Added automatic transparent-padding removal for the Current Conditions provider icon. The first PNGdec pass scans per-pixel/palette alpha (threshold 24) and transparent colour keys to find visible bounds; the second pass draws only that rectangle, scaled proportionally and centred in the existing 84×84 px slot. Transparent pixels inside the crop are still rendered as the paper background, preserving holes and soft edges. The path uses fixed-size stack masks and line buffers, with no full image or heap allocation. Host tests, Arduino Verify/upload and physical visual regression remain pending.

- **2026-11-27 — Version 5.16:** Reduced the alpha-cropped Current Conditions provider icon from 84×84 to 70×70 px and re-centred it in the same column (x=61 on the 320 px display, y=66). The description begins at y=142, close below the smaller icon. Temperature and feels-like positions are calculated from the actual rendered description and temperature heights, keeping a consistent 4 px gap between the description and current temperature and between the two temperature lines. The positions adapt to one- or two-line descriptions. Reduced the output line buffer and crop bounds checks to 70 pixels. Updated WeatherConditionsRenderer host expectations and Phase 4/README handover. Host test execution, Arduino Verify/upload and physical visual regression remain pending.

- **2026-11-27 — Version 5.17:** Standardised all Weather metric-card values to a fixed size-2 font and consistent vertical baseline; metric labels remain size 1. Full and clipped cards use the same value sizing/position. Reordered cards to Rain Chance, Wind and UV Index first, followed by Humidity, Pressure, Cloud Cover, Visibility and Rain (1H). Added `WeatherMetricCatalog` for stable metric IDs, labels and presentation order, with a strict C++11 host test runner. Wind values retain one decimal below 100 km/h and use integer precision at or above 100 km/h so all size-2 values fit the 114 px inner card width. Updated metric-card renderer tests and Phase 4/README/module-boundary documentation. Host test execution, Arduino Verify/upload and physical metric-card regression remain pending.

- **2026-11-27 — Version 5.18:** Refined `ForecastModeSelectorRenderer` so the selected List/Graph segment sits uniformly one pixel inside the 137×26 px outer track. The List segment is 67×24 px at (180, 42); the Graph segment is 68×24 px at (247, 42). The inner widths are derived from the track dimensions, retaining the ink outline evenly around the selected fill. Expanded the strict C++11 selector renderer test to assert both selected states and transition-canvas geometry. Recorded the user's successful metric-card, metrics-viewport and metric-catalog host test runs. The updated selector host runner still requires local execution; Arduino Verify/upload and physical visual regression remain pending.

- **2026-11-27 — Version 5.19:** Fixed Forecast List scroll redraws overwriting the bottom edge of the List/Graph selector. The scrolling forecast canvas now starts at screen y=72 with a 144 px height, below the selector; the first row remains at y=72 and the viewport bottom remains y=216. Existing partial-card scrolling is preserved at the viewport edge, while cards fully above that edge are skipped. Canvas flushes no longer write into the selector region. Adjusted Graph's canvas origin by −8 px so the plot remains at its previous physical coordinates. Expanded `forecast_list_viewport_renderer_test.cpp` to cover partial top-edge visibility and the point at which a fully scrolled-off card is no longer drawn. The user's metric renderer, viewport, catalog and selector host test runs are recorded as passing; the updated Forecast List viewport runner, Arduino Verify/upload and physical scroll regression remain pending.

- **2026-11-27 — Version 5.20:** Audited icon paths across Forecast List, Forecast Graph and the app launcher. Forecast List and Graph condition symbols are drawn as vector primitives through `ForecastListItemRenderer` (Graph delegates to its same `drawConditionIcon()` path), so they contain no transparent bitmap canvas or padding to strip. The Current Conditions provider PNG already removes transparent bounds before drawing, and the launcher plus placeholder is vector-drawn. The Weather launcher mask was the only raster app icon: its original 32×32 source occupied x=0..31 and y=2..29. Removed the two empty rows at the top and bottom, then nearest-neighbour enlarged the visible 32×28 mask to 40×35 for the 68 px tile. The new one-bit PROGMEM mask reaches all four bitmap edges. Added host checks for full bitmap bounds and confirmed List/Graph condition icons do not use a bitmap draw path. The user's Forecast List viewport test passed, and the earlier Forecast Graph renderer run passed before an additional no-bitmap assertion was added. The updated application-launcher, Forecast List item and Forecast Graph suites still need local reruns. Arduino Verify/upload and physical icon appearance validation remain pending.

- **2026-11-27 — Version 5.21:** Reverted the Weather app-launcher glyph to its original 32×32 one-bit PROGMEM bitmap and original centred draw coordinates after the enlarged 40×35 crop looked pixelated on the device. Refined Forecast Graph presentation: removed the middle horizontal gridline, increased the temperature curve to a two-pixel stroke, and expanded the visible window from six points at 56 px spacing to eight points at 40 px spacing across the existing 280 px plot. Graph-only condition icons now use the shared vector primitives at 120% scale, move 4 px closer to the plot and are centred in their new 20 px footprint; Forecast List icon size and card layout are unchanged. The sketch's graph scroll range and renderer spacing are updated together. Host fixtures now cover the original launcher frame, eight visible graph points, two gridlines, line stroke calls and enlarged graph icon geometry. The updated launcher, Forecast List item and Forecast Graph strict C++11 suites need local reruns. Arduino Verify/upload and physical visual regression remain pending.

- **2026-11-27 — Version 5.22:** Reduced the Forecast Graph visible-hour count from eight to seven after the eighth point appeared crowded. Increased point spacing from 40 px to 46 px across the unchanged 280 px plot, placing the seven points at x=23, 69, 115, 161, 207, 253 and 299 on the 320 px display. Updated `FORECAST_GRAPH_POINTS` and `FORECAST_GRAPH_POINT_SPACING` in the Weather sketch to match `ForecastGraphRenderer`, keeping maximum-scroll, snap and touch positioning aligned. Updated graph host-test expectations for seven plotted points, seven two-pixel curve segments including edge continuity and the revised rightmost graph icon coordinate. The eighth record remains included as a neighbouring sample for vertical-scale continuity, but is not rendered as an eighth hour. The Forecast Graph strict C++11 runner needs rerunning after its elastic-scroll expectation correction. Launcher and Forecast List item test status is not separately recorded; the user has confirmed the latest hardware regression passes.

- **2026-11-27 — Version 5.23:** Balanced the seven-point Forecast Graph horizontally without changing its 46 px scroll/snap interval. Reduced `LEFT_INSET` from 23 px to 22 px, moving the plotted points to x=22, 68, 114, 160, 206, 252 and 298 on the 320 px display. The first and seventh hour now have matching 22 px outer edge padding. Updated the graph renderer host-test expectation; strict C++11 test rerun, Arduino Verify/upload and physical validation remain pending.

- **2026-11-27 — Version 5.24:** Corrected the Forecast Graph host test for negative elastic overscroll. A -20 px scroll intentionally shifts graph content 20 px to the right while visible-range selection remains anchored at zero; the seventh point is then beyond the right plot edge, leaving six visible points and 18 printed labels. Updated the test to expect 18 labels and 24 fill circles (six plot points plus the three-circle cloud icon for each). No renderer or hardware layout change was made. The user confirms the latest hardware regression is clean; the graph host runner must be rerun to verify the corrected assertion.

- **2026-11-27 — Version 5.25:** Recorded the user's successful rerun of `sh scripts/test-forecast-graph-renderer.sh` (`ForecastGraphRenderer tests passed.`) after the -20 px elastic-scroll expectation was corrected. The metric-card, metrics-viewport, metric-catalog, selector and Forecast List viewport host runners were also previously confirmed passing. The latest seven-hour graph spacing, equal 22 px edge padding, gridline/curve/icon styling and overall Weather UI revision passed the user's Waveshare hardware regression. Launcher and Forecast List item renderer host-test status remains unconfirmed; no result is inferred. The Weather identity/Current Conditions/Forecast presentation branch is ready for PR review.

- **2026-11-27 — Version 5.26:** Addressed all seven inline review threads on PR #65 concerning feels-like temperature formatting. The Weather sketch now emits a space before the Celsius unit, matching the current-temperature value; the WeatherConditionsRenderer host fixtures and assertions were updated for every affected sample, including zero and transition cases. All seven review threads were replied to and resolved. The existing Forecast Graph host result and Waveshare hardware regression remain valid; rerun `sh scripts/test-weather-conditions-renderer.sh` to confirm this last formatting/test update.

- **2026-11-27 — Version 5.27:** Updated the `WeatherConditionsRenderer` host test's centred feels-like text coordinate from x=60 to x=57 to account for the additional space before `C` (one extra 6 px glyph at text size 1). This is an expected text-width/centering change only; no renderer positioning constants or hardware layout were changed. `sh scripts/test-weather-conditions-renderer.sh` must be rerun after this assertion update.

- **2026-11-27 — Version 5.28:** Recorded the user's successful rerun of `sh scripts/test-weather-conditions-renderer.sh` (`WeatherConditionsRenderer tests passed.`) after updating the centred feels-like label expectation to x=57 for the newly space-separated Celsius unit. The seven inline review threads on PR #65 remain resolved. The Weather UI branch's hardware regression and the previously confirmed metric/viewport/selector/graph host suites remain passing.

- **2026-11-27 — Version 5.29:** Started `phase4/04-launcher-icon-catalog` from the post-PR #65 `main` baseline. Added five supplied 64×64 PNG assets (Map, NFC, Plant, Remote and Smart Home) to a fixed six-tile 3×2 launcher catalogue alongside Weather. The original Weather 32×32 PROGMEM bitmap remains unchanged. The PNG source files remain in `src/ui/icons/`; matching PNG byte arrays are embedded in `LauncherPngAssets.h` in flash and decoded with the existing `weatherPngDecoder` via `openFLASH()`, avoiding a second PNG decoder workspace and filesystem dependency. Catalogue presentation is independent of `ApplicationManager` registration: the five placeholder tiles are visible but inert, while tile hit-testing resolves only registered stable IDs. The updated renderer test covers grid coordinates, callback coordinates, and manager-index mapping for a registered placeholder. This is not yet second-app/lifecycle validation. The strict C++11 launcher renderer test, Arduino Verify/upload and physical icon appearance regression remain pending.

- **2026-11-27 — Version 5.30:** Refined the launcher placeholder artwork after the initial 64×64 render appeared substantially larger than the original Weather glyph. The five RGBA PNGs now render at 32×32, centred in their 68×68 tiles, matching the Weather bitmap's source footprint. The 64×64 source files and flash-resident PNG data are retained; the renderer downsamples each decoded PNG row pair and pixel pair with a 2×2 RGB565 box filter after alpha blending against the paper background. This preserves transparent edges and gives smoother reduction than simply dropping alternate pixels. Host tests now assert the shared 32×32 artwork size and updated centre coordinates. The strict C++11 launcher renderer test, Arduino Verify/upload and physical appearance regression remain pending.

- **2026-11-28 — Version 5.32:** Increased the five launcher PNGs from 32×32 to 36×36 while keeping the 68×68 tiles, three-column/two-row grid, tile positions and touch targets unchanged. Each 64×64 RGBA source is now rendered with bilinear interpolation in RGB565 channel space after alpha blending against the paper background. The output is centred with a 16 px inset inside each tile. Weather's original 32×32 PROGMEM bitmap is unchanged. Host-test expectations now cover the 36×36 output size and new callback coordinates. The strict C++11 launcher renderer test, Arduino Verify/upload and physical appearance regression remain pending.

- **2026-11-28 — Version 5.31:** Replaced the embedded Smart Home launcher artwork with the newly supplied `src/ui/icons/smart-home.png` (64×64 RGBA, 1,881 bytes). The previous `smart-home-icon.png` source was removed from this branch so the folder has one unambiguous Smart Home asset. Regenerated only the `SmartHomeIconPng` flash-resident array in `LauncherPngAssets.h` and updated the host-test expected byte count to 1,881. Verified byte-for-byte that the embedded array exactly matches the new source PNG and confirmed the test fixture uses `size_t` for asset lengths. The user confirmed `sh scripts/test-application-launcher-renderer.sh` passes after the earlier size-type correction; rerun the suite after this asset replacement, then perform Arduino Verify/upload and display validation.


- **2026-11-30 — Version 5.33:** Recorded the first user-run P1 host-test results: `test-location-snapshot`, `test-weather-app-asset-preparation`, `test-application-launcher-renderer` and `test-bottom-edge-swipe-gesture` passed. `test-application-manager` failed at compile time because its Weather fixture still assigned the removed `Hooks::resolveLocation` member and expected the removed `State::ResolvingLocation`. Updated that fixture to initialise a configured-fallback `LocationSnapshotStore`, provide `locationAcquisitionComplete`, and expect `WaitingForLocation`. The ApplicationManager runner must be rerun after this test-only correction. No results are inferred for connectivity/scanner tests, Arduino Verify, upload/boot, physical responsiveness or worker memory profiling.

- **2026-11-30 — Version 5.34:** Closed the ApplicationManager host-test follow-up: after changing `tests/host/application_manager_test.cpp` to initialise the shared fallback snapshot and use the P1 Weather hooks/state, the user reran `sh scripts/test-application-manager.sh` and reported `ApplicationManager tests passed.` This completes the five currently reported P1-related host suites: location snapshot, Weather asset preparation, ApplicationManager, launcher renderer and bottom-edge swipe. The user also confirmed hardware validation passes on the Waveshare device: initial location acquisition is performed in the background without freezing the UI, and Weather skips its location-wait stage when the shared snapshot already contains a usable fix. No build-size, runtime heap, PSRAM or worker stack measurements are inferred. Connectivity/scanner host suites and explicit slow/failure-provider interaction coverage remain outstanding.


- **2026-11-30 — Version 5.35:** Extracted the P1 platform location scheduling rules from `weatherDashboard.ino` into the hardware-neutral `src/services/LocationAcquisitionPolicy.h`. The policy now decides when the first lookup may start, waits for worker readiness/connectivity and Wi-Fi scan availability, keeps the first lookup eligible while an app (including Weather) is waiting, defers later retries/refreshes while an app is active, applies the five-minute failed-attempt backoff and one-hour measured-fix stale threshold, and exposes the connectivity-retry ownership gate. Added `tests/host/location_acquisition_policy_test.cpp` and `sh scripts/test-location-acquisition-policy.sh` with strict C++11 coverage including retry timing across `millis()` rollover. The sketch now supplies current state and carries out the selected worker request. The new runner has been authored but its execution, firmware Verify and device slow/failure-path validation are not yet reported; the previously confirmed five P1 host suites and basic device responsiveness remain unchanged.


- **2026-11-30 — Version 5.37:** Started `phase4/06-remote-control-app` from the merged PR #67 baseline. Added the 15 user-captured NEC commands (32-bit, address `0x04`) as a platform-neutral catalog, a platform-owned IR receiver/transmitter service on GPIO 2/18, a `RemoteControlApp` using the existing `Application` lifecycle, a 3×5 touch layout/renderer and platform-loop touch/IR integration. Registered `remote` as the second app using the existing launcher tile. Added strict C++11 host coverage for command values, non-overlapping hit targets, service availability, app lifecycle and Weather ↔ Remote launcher switching. Corrected platform Wi-Fi overlay restoration to redraw the currently active app and defer pending Weather refresh until Weather resumes. Updated README, Phase 4 application and location records, and this handover to make clear P1 location is merged/validated and P2/P3/P4 location work is paused pending GNSS hardware. A local strict C++11 fixture covering the new app/lifecycle logic passed; execution of the checked-in host runner, Arduino IDE Verify/upload and combined device/app-switch regression remain outstanding. The standalone IR receiver/transmitter and all 15 command replays are user-confirmed working.


- **2026-12-01 — Version 5.38:** Investigated the first integrated Arduino IDE Verify log for `phase4/06-remote-control-app`. Compilation stopped because PNGdec's `inflate.h` declares a global `MATCH` enum value while IRremote 4.7.1's `IRremoteInt.h` declares a global `MATCH(uint16_t, uint16_t)` function; both were pulled into the merged sketch translation unit through `IrTransceiverService.h`. Corrected the boundary by removing all IRremote includes from the service header and sketch implementation path, moving the IRremote calls to a new dedicated `src/services/IrTransceiverService.cpp` translation unit, and keeping only the library-free service declaration in `weatherDashboard.ino`. This avoids modifying either installed library. The initial diagnostic is addressed in source, but a post-fix Arduino Verify and integrated device regression are still required; the uploaded log contains no later successful compile result.


- **2026-12-01 — Version 5.39:** Added a source-boundary assertion to `scripts/test-remote-control-app.sh`: `IRremote.hpp` must not be included by `weatherDashboard.ino` or `IrTransceiverService.h`, and the isolated `IrTransceiverService.cpp` must include it. This keeps the PNGdec/IRremote global `MATCH` collision fix from regressing. Updated the Phase 4 handover and README to record the first Verify diagnostic, the source-level correction and the still-pending post-fix Verify result.


- **2026-12-01 — Version 5.40:** Recorded the first integrated firmware result and touch regression on `phase4/06-remote-control-app`: Arduino IDE compiled and uploaded the branch image (1,250,794 bytes program storage, 102,156 bytes global dynamic memory; flash hash verified), but physical testing found no touch response on Weather, Remote Control or Wi-Fi settings. The user reflashed `main` and confirmed touch works normally, isolating the fault to the branch. The new branch-only always-on `IrReceiver.begin()` starts IRremote's recurring 50 µs receive timer even though the fixed-command Remote Control app only sends. Removed receiver setup/polling and retained GPIO 18 transmission only. Corrected the IRremote 4.7.x sender initialization: `NO_LED_SEND_FEEDBACK_CODE` plus `IrSender.begin(TransmitterPin)`, since the second argument is now an LED pin rather than a Boolean feedback flag. Added test-runner guards against reintroducing the receiver sampler. The uploaded build result applies to the pre-mitigation source. This is a source-level mitigation, not a confirmed hardware fix: rerun the host runner, Verify/upload and touch-first hardware regression before merge.


- **2026-12-01 — Version 5.41:** Recorded user-confirmed hardware success for the transmit-only Remote Control integration: touch works again and all 15 on-screen commands operate the TV. Investigated the remaining redraw artifact and traced it to the shared full-screen draw callback being reused for every tap. Split the callback behaviour into full redraw (app entry/explicit display restoration) and incremental update (tap). The incremental renderer restores only the previous button, paints the new button state, and clears/repaints only the footer status strip; it does not call `fillScreen` or redraw the shared header. Updated the host fixture to assert full redraw on entry/return and partial redraw on tap, and updated the README and Phase 4 handover. Run the strict host runner and then verify on the Waveshare device; the artifact fix is not yet hardware-confirmed.


- **2026-12-01 — Version 5.42:** Recorded the user's confirmation that the transmit-only Remote Control integration now works on hardware: touch is responsive again, the TV responds to the 15 on-screen commands, and the incremental redraw issue is resolved. Implemented a further UI refinement: a successful or attempted button tap is highlighted for 120 ms after touch release, then the app's non-blocking update loop restores only that button to its normal fill. The deadline comparison is wrap-safe across `millis()` rollover. Removed the entire command-status footer and separator; the renderer now draws only the shared header and 15 buttons. Expanded the strict C++11 host fixture for pre-expiry persistence, expiry redraw, replacing an active highlight with a new button and `millis()` rollover. The supplied pre-refinement firmware build is 1,240,454 bytes program storage and 102,076 bytes global dynamic memory; the newly changed source still needs host execution, Verify/upload and brief hardware confirmation of the new highlight/footer behaviour.

- **2026-12-01 — Version 5.43:** Closed the Remote Control second-application validation gate on `phase4/06-remote-control-app`. The user ran `sh scripts/test-remote-control-app.sh` and confirmed `RemoteControlApp tests passed.` The strict C++11 fixture covers the IRremote translation-unit and transmit-only boundaries, all 15 NEC catalogue values, touch hitboxes, app lifecycle/dispatch, the 120 ms post-release highlight, incremental expiry redraw and wrap-safe `millis()` rollover. The user also confirms final firmware upload and successful physical validation of the finished Remote Control UI: touch is responsive, all 15 IR commands work, the highlight clears after release, the sent-command footer/divider are absent and redraw remains incremental. The branch is ready for PR review. The supplied pre-refinement build figures (1,240,454 bytes program storage; 102,076 bytes global dynamic memory) remain historical and are not attributed to the final firmware.

- **2026-12-01 — Version 5.44:** Addressed the three inline review comments on PR #68. `RemoteControlLayout` now uses a bounds-checked inverse command-index-to-grid-position array instead of a linear search; the host fixture asserts the expected grid coordinates for every command. Text centring now subtracts both `getTextBounds` offsets (`x1` and `y1`) via a hardware-neutral geometry helper, with host coverage for positive, negative and zero offsets. `restoreActiveApplicationScreenAfterWiFiSettings()` now lets only the `weather` ID enter the Weather-specific redraw path; a null or unrecognised ID returns to the launcher. The focused test runner guards this restoration rule. Rerun `sh scripts/test-remote-control-app.sh` after these review changes.

- **2026-12-01 — Version 5.45:** Recorded the user's successful post-review rerun of `sh scripts/test-remote-control-app.sh`: `RemoteControlApp tests passed.` This validates the strict C++11 host fixture after all three PR #68 review fixes, including the inverse command-grid map/expected geometry, text-centering offset helper and Wi-Fi restoration source guard. The focused Remote Control host-test gate is closed. The additional ApplicationManager/launcher/gesture/Weather suites remain documented as prior baseline results rather than newly rerun on this branch.

- **2026-12-01 — Version 5.46:** Reconciled the canonical roadmap and handover after PR #68 merged into `main` at `5357f2d9dc4a4dcd8d604d7b4b5c11865644920d`. Recorded Remote Control as the second registered app alongside Weather, with the transmit-only GPIO 18 IR service, 15-command NEC catalogue, 3×5 UI, 120 ms post-release highlight, incremental redraw and removed command footer. Recorded the user's post-review `RemoteControlApp tests passed.` result and final firmware upload/physical validation. Replaced the pre-merge feature-branch handover with a main-based current handover. Clarified that Phase 4 remains in progress for Weather-specific state/input boundary cleanup and richer app suspend/resume policy; P2 tracking, P3 GNSS and P4 Maps remain paused pending GNSS hardware. Phase 5 cellular remains unstarted pending hardware/network/power decisions, and Phase 6 Maps remains not started. Clarified that explicitly requested documentation-only maintenance may be committed directly to `main`, while code work continues to use feature branches and PRs.

- **2026-12-01 — Version 5.47:** Final documentation consistency pass after the PR #68 merge. Confirmed the post-merge `main` diff contains documentation only (`README.md`, this roadmap, `docs/PHASE4_APPLICATION_MANAGER.md` and `docs/PHASE4_LOCATION_COORDINATION.md`), removed duplicate deferred Remote Control scope wording in the Phase 4 handover, and marked the Phase 1 sequencing item (Weather remains the only registered app during Phase 1) complete while preserving the outstanding structural/memory follow-ups.

- **2026-12-02 — Version 5.60:** Reconciled the README, roadmap and Phase 4 application handover with merged PR #74 and the current PR #75 implementation. Recorded the confirmed Elegoo receiver wiring (OUT to GPIO6, 3V3 and common GND), Aura A40 U26012 NEC happy-path hardware result (LEARN, decode/preview, USE and SAVE), current PR head/CI status, and the edge-case/coexistence checks still required before merge. Corrected stale Phase 4 editor status and the Phase 5/6/7 roadmap summary.

- **2026-12-02 — Version 5.61:** Recorded completion of all nine user-confirmed Phase 5 physical acceptance checks and the supplied Arduino IDE Verify/upload log. Captured ESP32 core 3.3.12 build figures (1,264,786 bytes program storage / 40%; 104,916 bytes global memory / 32%), successful flash hash verification and RTS reset. Recorded both final-head strict C++11 workflows passing on PR head `7428601`, resolved review threads and PR #75 ready-for-review status. Phase 5 NEC MVP acceptance is complete; merge remains subject to review and explicit user instruction.

- **2026-12-02 — Version 5.62:** Recorded PR #75 as merged at `07a8730f8b3bbed28a688e3b5ea548e329538d18` and closed Phase 5. Added the agreed Personal Gadget / Home Portal architecture: the ESP32 Gadget is the user's portable personal skeleton key and primary personal controller; the Raspberry Pi Home Portal is a separate household-facing, home-scoped gateway and does not govern the gadget's private domain. Reprioritised the implementation order to finish the remaining ESP32 application-ownership boundary, then build the already-owned Raspberry Pi 3B+ Home Portal with the already-owned CC1101 boiler/thermostat gateway as its first real device integration. Recorded the attached official Raspberry Pi touchscreen and OS imaging in progress. Deferred GNSS, NFC and upgraded integrated IR until the relevant hardware is purchased; kept Maps, cellular and broader RF exploration deferred. Added `docs/PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md` as the detailed decision record.

## GNSS hardware bring-up update (2026-12-17)

The Whadda WPI430 / u-blox NEO-7M has completed physical bring-up on the Waveshare ESP32-S3 Touch LCD 2. The ESP32 receives 9600-baud NMEA on Serial1 using GPIO44 RX and GPIO43 TX; the outdoor capture contained 168 consecutive valid RMC/GGA/GSA epochs, all with active RMC status, autonomous GGA fix quality 1 and 3D GSA mode. The receiver used 6–8 satellites; HDOP ranged from 0.97 to 2.46 (median 1.75), PDOP from 1.63 to 3.42 and VDOP from 1.31 to 2.60. The user verified that the final reported coordinate was within 2–4 metres of their actual position. The complete record, antenna caveats and limitations are in [docs/GNSS_HARDWARE_VALIDATION.md](docs/GNSS_HARDWARE_VALIDATION.md).

This closes hardware bring-up, not software integration. The platform-neutral NMEA parser is merged in PR #77 and P2 demand management is merged in PR #78. The current PR adds the ESP32 UART adapter/provider and snapshot publication. The existing LocationSnapshotStore already has Source::Gnss, but it does not yet carry satellite count, fix type or DOP metadata. NMEA DOP values must not be converted into an accuracy radius; the WPI430 sentences in the supplied capture do not provide a compatible horizontal accuracy-radius estimate. Applications must continue to consume the shared platform snapshot and must not access the receiver directly.


- **2026-12-17 — Version 5.67:** Recorded merged P3 provider integration (PR #79) and user-confirmed Arduino Verify/upload plus GNSS-first and Wi-Fi-first runtime acquisition tests. Began P4 on phase7/04-gnss-metadata-freshness-arbitration: added typed, separately timestamped GGA/GSA metadata; five-second GNSS and one-hour network coordinate freshness; priority arbitration allowing a lower-priority source only after the current fix is stale; GNSS reacquisition precedence; and source-transition-only diagnostics. Added strict C++11 metadata and arbitration tests. Tracking-session provider lifecycle/power policy remains separate because no power-enable line is wired.

- **2026-12-17 — Version 5.68:** Updated GNSS hardware validation and project handover after the integrated outdoor P4 firmware test. Recorded the user-verified 53.528735, -2.267590 position (approximately 2–3 m from ground truth), GGA/GSA/DOP observations, the close Google Wi-Fi candidate and correct rejection of that lower-priority candidate and its reverse-geocoded place name. Recorded indoor quality variability and one-run worker stack/heap/PSRAM diagnostics without making an indoor accuracy or memory-leak claim. Reconciled README, location coordination, application, connectivity and regression docs with PRs #77–#80. P4 Arduino Verify and fix-loss/stale-fallback/reacquisition device checks remain; P2 tracking-session demand is not yet connected to GNSS lifecycle/cadence.

- **2026-12-17 — Version 5.69:** Implemented the next GNSS platform slice on `phase7/05-gnss-tracking-demand-integration`. The P2 demand manager's tracking capability is now configured from the live Serial1 provider. Added `LocationTrackingPublisher`, a separate GNSS-only sample stream that applies the merged active-session update interval and minimum movement threshold; first fresh fix is emitted immediately, and the final session release clears/deactivates the stream. The global location snapshot continues receiving every valid GNSS fix and the UART is continuously drained because the WPI430 has no wired power-enable line. Added strict C++11 host coverage and a new CI stage; all 17 host workflow stages passed. P5 Arduino Verify and device session start/stop/cadence/movement validation remain outstanding. Updated README, location architecture, GNSS validation and regression handover. P4 Arduino Verify and physical fix-loss/fallback/reacquisition checks also remain outstanding.


- **2026-12-17 — Version 5.70:** Addressed all five inline review threads on PR #81. Replaced the tracking distance calculation and comparison with single-precision `float` maths and `sinf`/`cosf`/`sqrtf`/`atan2f`. A fresh fix arriving before the minimum interval is due is no longer marked as evaluated, so the same fix can be reconsidered on the next platform-loop pass. Tracking availability now follows the latest current GNSS input timestamp rather than the age of the last filtered sample; stale/lost input makes the stream unavailable, and the first fresh reacquired fix republishes immediately even when movement/interval gates would otherwise suppress it. `LocationDemandManager` now exposes a generation incremented on each zero-to-one tracking-session transition, allowing `LocationTrackingPublisher` to reset its sample and filter baseline after stop/restart even if no inactive update was observed. Added strict C++11 regressions for interval jitter, stationary freshness, GNSS recovery, and stop/restart with and without an intervening publisher update. The updated strict C++11 workflow passed all 17 stages on the final review-fix head in [run 50160900813](https://github.com/mdrmx/esp32-gadget/actions/runs/50160900813). PR #81 remains open and unmerged; Arduino Verify/upload, P5 physical tracking checks and the separate P4 fix-loss/fallback/reacquisition device checks remain outstanding.


- **2026-12-17 — Version 5.71:** Addressed the additional five inline review threads on PR #81. The interval-boundary test now explicitly asserts one successful due publication followed by suppression of the duplicate. Recovery detection checks the age of the previous current-GNSS observation before overwriting it, so the first fresh fix after a >5-second gap is published even when the publisher did not run during the gap. Fixes rejected only by the movement threshold are not marked as consumed, allowing the cached current fix to be reconsidered when a new session tightens the merged threshold. The distance helper subtracts coordinate values before radians conversion and wraps longitude to the shortest signed delta across the antimeridian, while retaining single-precision arithmetic. Added strict C++11 regressions for all cases and corrected the stationary-freshness fixture to model continuing observed GNSS epochs. The final 17-stage workflow passed on the updated branch head in [run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268). PR #81 remains open and unmerged; Arduino Verify/upload and physical P5/P4 device validation remain outstanding.


- **2026-12-18 — Version 5.72:** Recorded PR #81 as merged into `main` at `564b74cc7ea387b3ae802ff6383a2e2c6454fe59`, with all 17 strict C++11 workflow stages passing on the final review-fixed head. Corrected the P5 status: the tracking manager and sample publisher are merged, but no application currently starts/stops a tracking session or consumes the sample stream. Updated the next priority to build the first Maps application consumer before physical P5 session validation, and kept basemap/routing/geocoding provider decisions open. Recorded the user's on-device source-arbitration sequence: configured fallback → Google Wi-Fi → GNSS → Google Wi-Fi after GNSS staleness. Documentation-only update; no firmware or source code changed.


- **2026-12-18 — Version 5.73:** Recorded the first Maps application consumer in open PR #82. The app registers launcher ID `map`, consumes the shared latest-location snapshot and P5 tracking publisher, and implements explicit session start/stop plus release-on-suspend. Added provider/source/GNSS/sample freshness presentation and an explicit not-configured basemap state. The Maps host suite passes as part of the 18-stage strict C++11 workflow ([run 50241100990](https://github.com/mdrmx/esp32-gadget/actions/runs/50241100990)). Arduino Verify/upload and physical app/tracking validation remain; map data/routing/geocoding provider decisions remain open.


- **2026-12-18 — Version 5.74:** Addressed PR #82 Maps rendering and input review. `MapsApp` no longer redraws on every location/tracking revision or unconditionally every second; it compares the values actually displayed and raises dirty flags only for changed location, GNSS status, tracking row or control. `MapsRenderer` repaints only those regions. The sketch stages full Maps frames in the existing tab-transition canvas and flushes once on entry/resume/restoration; incremental updates compose into the same canvas and transfer one bounding dirty rectangle from its framebuffer. Direct full/region rendering remains the allocation-failure fallback. The staged header is kept coherent with platform-owned clock/Wi-Fi updates. Added the foreground `map` → `Maps` title for Wi-Fi overlay headers. Moved the tracking button fully above the bottom-edge gesture band and included release coordinates in tap-slop detection. Added host regressions proving visible-value diffs avoid no-op redraws, GNSS polling does not trigger full-screen draws, freshness updates stay incremental and tap/drag boundaries are respected. All 18 strict C++11 stages pass on the final review-fix head in [run 50243477264](https://github.com/mdrmx/esp32-gadget/actions/runs/50243477264). Arduino Verify/upload and physical Maps flicker/tracking validation remain outstanding.


- **2026-12-18 — Version 5.75:** Completed the PR #82 review fixes for Maps. The app now invalidates from visible presentation values only, not raw snapshot revisions or one-second age ticks. The location label shows FRESH/STALE without a continuously incrementing age counter, so an idle non-tracking screen does not redraw solely because time passes. Coordinates are keyed with double-precision decimal scaling to match the renderer's five-decimal formatting exactly. Maps full frames use the existing tab-transition staging canvas and one flush on entry/resume/explicit restore; incremental changes are composed in that canvas and sent as one dirty bounding rectangle, with direct-render fallback if canvas allocation fails. The header retains Maps identity in the Wi-Fi settings overlay. The Start/Stop hitbox is above the bottom-edge gesture band, and release coordinates are considered by tap-slop detection. Six inline review threads are answered/resolved. All 18 strict C++11 workflow stages pass on the final PR head in [run 50244085766](https://github.com/mdrmx/esp32-gadget/actions/runs/50244085766). Arduino Verify/upload and physical Maps flicker/tracking validation remain outstanding; PR #82 remains open and unmerged.


- **2026-12-18 — Version 5.76:** Addressed the final outstanding Copilot review thread on PR #82. Replaced approximate integer display keys with fixed-buffer `snprintf` comparisons using the Maps renderer's exact formats: `%.5f` for coordinates, `%.0f` for provider radius and `%.1f` for PDOP. This preserves signed-zero and halfway-rounding distinctions for both the location and live-tracking rows. Added host regressions for the reported halfway coordinate pair, signed zero, provider-radius rounding and PDOP rounding. All 11 inline review threads are now answered and resolved. The final documentation-updated PR head passes all 18 strict C++11 workflow stages in [run 50281590091](https://github.com/mdrmx/esp32-gadget/actions/runs/50281590091). The user confirms the physical Maps Start control and in-car live-coordinate smoke test pass; the absence of Serial output on Start is expected because that handler emits no diagnostic line. Updated README, GNSS validation, Phase 4 location coordination, application-manager and regression-checklist handovers. PR #82 remains open for the user to merge; no merge was performed.


- **2026-12-18 — Version 5.77:** Completed human assessment of the final Copilot review summary. The missed-repaint concern is covered by exact formatted-value comparison and signed-zero/halfway regressions; the user's physical in-car test confirms the live incremental location display updates while moving. Improved the remaining text-contrast concern: the small “BASEMAP NOT CONFIGURED” label now uses ink on paper, and the active Stop button uses dark ink on the lighter burnt-orange fill. All 18 strict C++11 workflow stages pass after these refinements in [run 50282348063](https://github.com/mdrmx/esp32-gadget/actions/runs/50282348063). All 11 inline review threads are resolved, PR #82 remains open and mergeable for the user to merge.


- **2026-12-18 — Version 5.78:** Tightened Maps host regressions in response to the Copilot human-assessment summary. After a Start tap, the suite now verifies the exact Balanced accuracy preference, 1,000 ms update interval and 5 m minimum movement. Location-only coordinate changes and GNSS-only metadata changes must select only their corresponding dirty region, alongside existing no-op redraw, freshness and lifecycle checks. All 18 strict C++11 workflow stages pass on this final code/test head in [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601). PR #82 remains open for the user to merge.


- **2026-12-18 — Version 5.79:** Recorded the merge of PR #82 into `main` at `315ceb5bea7fff7c98b7a31873aaeb162cb1b7c9`. Maps is now the third registered app and the first consumer of the P5 tracking publisher. The final 18-stage C++11 workflow passed before merge ([run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601)); the user confirmed the Start control and in-car live-coordinate smoke test. The immediate next implementation decision is the Maps data/rendering strategy: choose basemap source, attribution/licensing, request limits, cache/offline behaviour and memory budget before implementing tiles; consider routing and geocoding separately. Extended P5 cadence/threshold and session-lifecycle measurements remain optional device regression, not blockers for the merged app foundation.


- **2026-12-18 — Version 5.79:** Recorded PR #82 merged into `main` at `315ceb5bea7fff7c98b7a31873aaeb162cb1b7c9`. Maps is the third registered application and first consumer of the P5 tracking publisher. The final 18-stage strict C++11 workflow passed before merge ([run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601)); the user confirmed the on-device Start control and in-car live-coordinate smoke test. The next implementation decision is the Maps data/rendering strategy: select the basemap source, attribution/licensing constraints, request limits, cache/offline behaviour and memory budget before implementing tiles. Routing and geocoding remain separate decisions. Extended P5 cadence/threshold and session-lifecycle measurements remain optional device regression rather than blockers to the merged Maps foundation.


- **2026-12-18 — Version 5.81:** Implemented the first raster Maps slice on `phase7/07-raster-map-tile-foundation`: WGS84-to-XYZ coordinate conversion, one bounded PSRAM PNG tile, a background MapTiler Cloud request worker, existing PNGdec/display rendering, map dirty-region updates and strict C++11 host regressions. MapTiler Cloud Free is recorded as a non-commercial/prototyping provider choice requiring the user's own API key and MapTiler/OpenStreetMap attribution; it is not a production-provider decision. The 18-stage strict C++11 host workflow passes on branch head `e5b232afd6f3c7ace108562b887b5a2530bb10c0` ([run 50291591922](https://github.com/mdrmx/esp32-gadget/actions/runs/50291591922)). Firmware compilation and physical Waveshare tile validation remain outstanding. Pan/zoom, persistent offline maps, routing and geocoding remain deferred. No merge to `main` was performed.


- **2026-12-19 — Version 5.82:** Reconciled the documentation after PRs #82–#84 merged. Recorded PR #84 merge commit 8b300f4723359ba015fc1e049b9a952642c5f8b9, final strict C++11 workflow pass ([run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136)) and user-confirmed device acceptance for Wi-Fi settings restoration, tile-boundary panning, zoom/tile/cache behaviour, outdoor follow/recenter and extended runtime. Updated the Maps MVP, Phase 4 application/location records, GNSS validation record, README and current handover; Maps MVP is now marked complete while offline maps, routing/geocoding and provider production review remain deferred. Reconciled Phase 6 to the deployed Home Portal foundation/kiosk and current CC1101 receive investigation, while keeping the boiler protocol, Gadget Home client and secure LAN/remote path outstanding. This is a documentation-only update; no firmware, source, test or script files are changed.

- **2026-12-19 — Version 5.83:** Recorded Phase 6 as paused by explicit user direction and removed it as the assumed next workstream. Added Phase 10 as a low-priority, user-triggered LoRa companion investigation. Documentation-only; no code files changed.

- **2026-12-20 — Version 5.84:** Refined Phase 10 around the user's tiered voice proposition. LoRa remains the permanent transport for text, location, SOS and device data. Voice may select local BLE-discovered Wi-Fi, cellular IP PTT or an independently validated direct-radio tier; automatic quality-based selection, hysteresis, end-to-end group encryption, mixed-bearer future routing and festival spectrum coexistence are recorded. Added a dedicated voice-transport architecture note and clarified remote-peer location and connectivity boundaries in the relevant development documents. Documentation-only; no firmware, source, test, script or other code files were changed.


- **2026-12-21 — Version 5.90:** Began the agreed Device UX and Power Management implementation on `device-ux/01-display-power-management`. Added a platform-neutral `DisplayPowerPolicy` with a 60-second default inactivity timeout, a retained 1–100% manual brightness preference, rollover-safe timeout handling and first-contact wake suppression. Extended `DisplayManager` with 5kHz / 8-bit LEDC control on the audited GPIO1 backlight, retaining on/off fallback if PWM attachment is unavailable. Integrated policy transitions before normal touch dispatch so the wake contact cannot activate the launcher, Wi-Fi overlay or active app; platform services and app updates continue while the backlight is off. Added strict C++11 host coverage and a Phase 4 workflow stage. The initial 100% brightness preserves the existing appearance; a user-facing brightness control is deferred to the Settings application. CI, Arduino Verify/upload and physical brightness/blackout/wake regression remain pending. The IR TX GPIO17 reassignment from PR #85 is loaded on the device but IR transmission testing remains explicitly deferred to a dedicated future session.


- **2026-12-21 — Version 5.91:** Addressed PR #86 review findings: the 8-bit LEDC duty maximum is 255, and wake suppression recovers on a new CST816 DOWN event if the previous UP sample was missed. Added dedicated GestureRecognizer host coverage for this recovery. Both PR review threads are answered and resolved. The final 22-stage strict C++11 workflow passed on head `49be74b` in [run 50916999222](https://github.com/mdrmx/esp32-gadget/actions/runs/50916999222). PR #86 remains open and unmerged; Arduino Verify/upload and physical brightness, blackout, wake and whole-device regression remain pending.


- **2026-12-21 — Version 5.92:** Recorded PR #86 merged into `main` at `ea1b43073947e334aa483526ba9ce268f2317dd7`. The user confirmed the complete physical regression for manual backlight brightness, inactivity blackout, tap-to-wake and wake-touch suppression. The supplied Arduino-ESP32 3.3.12 log confirms a successful compile, firmware upload and esptool hash verification; the 22-stage strict C++11 suite passed in [run 50916999222](https://github.com/mdrmx/esp32-gadget/actions/runs/50916999222). Began Step 3 on `device-ux/02-photoresistor-adaptive-brightness`: added a 12-bit ADC1 GPIO2 photoresistor reader sampled every 250ms, a platform-neutral AdaptiveBrightnessPolicy with manual/automatic modes, calibrated raw endpoints, bounded output limits, 1/16 EMA filtering, a three-point target deadband and gradual 2%-per-100ms output slew. Added raw/filtered/target/output serial diagnostics and host tests for the reader and policy. All 24 strict C++11 host workflow stages passed in [run 50920487854](https://github.com/mdrmx/esp32-gadget/actions/runs/50920487854) on the tested code/test head `49bcf9827c5eb8f3d6df7ea3be706ccc6d800df5`; subsequent commits in this branch are documentation-only. GPIO2 is shared with camera CAM_D7, so the camera connector must remain empty. Sensor divider wiring, calibration, firmware Verify/upload and physical light-response testing remain outstanding. IR transmission testing remains deferred as a separate regression. This work is on the feature branch only; no changes were made to `main`.


- **2026-12-22 — Version 5.93:** Recorded user-confirmed photoresistor divider wiring and physical sensor response (covered sensor ~415 ADC, ordinary ceiling light ~2,965 ADC, close iPhone torch saturating at 4,095). Adjusted automatic brightness limits from 20–100% to 20–95%. Strengthened the sensor EMA from 1/8 to 1/16 and target deadband from two to three percentage points to suppress brightness flutter caused by short-term ADC noise and mains-powered lamp flicker; the first valid reading seeds the target directly. Added regression tests for noisy samples, sustained-light responsiveness and output slew. All 24 strict C++11 host-test stages passed in [workflow run 50932994035](https://github.com/mdrmx/esp32-gadget/actions/runs/50932994035). Firmware Verify/upload and post-change hardware validation remain pending. Changes stay on the existing feature branch; `main` is untouched.


- **2026-12-22 — Version 5.94:** Recorded successful revised adaptive-brightness CI run #414 (`50932994035`): all 24 strict C++11 host-test stages pass, including noise rejection, sustained-light response and output-slew regressions. Physical divider wiring and initial dark/indoor/torch response are user-confirmed; revised firmware upload and on-device flicker assessment remain outstanding. PR #87 remains open for user review; `main` is unchanged.


- **2026-12-22 — Version 5.95:** Recorded the second flicker-mitigation revision on PR #87. `PhotoresistorReader` now collects 21 ADC samples at least 1ms apart across approximately 20ms and returns their rounded average, while scheduling one conversion per platform-loop call to avoid a blocking delay. The existing 250ms sample interval and 1/16 policy EMA remain. Added deterministic coverage for an alternating high/low light waveform, burst completion/cadence, and `millis()` rollover. All 24 strict C++11 host-test stages passed in [workflow run 51012668929](https://github.com/mdrmx/esp32-gadget/actions/runs/51012668929). The user has reported visible flicker with the earlier filter-only firmware; revised firmware upload and hardware assessment remain outstanding. Changes remain on the PR branch; `main` is unchanged.

- **2026-12-22 — Version 5.96:** Recorded the user's physical assessment of the non-blocking 21-sample photoresistor firmware under daylight with no LED lighting: burst averaging reduced the flicker, but a residual blink and small brightness changes remained noticeable. Reframed the remaining issue as controller sensitivity / output stepping rather than mains-light flicker. On PR #87, widened the automatic target deadband from three to five percentage points and reduced the output ramp from two points every 100ms to one point every 150ms (about 6.7 percentage points per second). Updated strict C++11 regressions for the slower ramp, target stability and `millis()` rollover. All 24 strict C++11 stages passed on the latest code/test head `571669da1db3c915321721365c3fed00aa0ceae3` in [run 51018079344](https://github.com/mdrmx/esp32-gadget/actions/runs/51018079344). Physical assessment of the newest firmware remains pending. PR #87 remains open and unmerged; `main` is untouched.

- **2026-12-22 — Version 5.97:** Recorded the user's acceptance of the revised adaptive-brightness smoothing behaviour and request to dim further in complete darkness. Reduced the default automatic minimum from 20% to 5% and aligned the default dark ADC calibration from 250 to 415, using the user's previously measured covered-sensor response (~415 ADC). Kept the 95% bright ceiling, 1/16 EMA, five-point target deadband, 1%-per-150ms output slew and 21-sample burst unchanged. Added a strict C++11 regression proving the covered-sensor default maps to the new 5% floor. All 24 strict C++11 workflow stages passed, including the new dark-end regression, in [run 51033122276](https://github.com/mdrmx/esp32-gadget/actions/runs/51033122276). Arduino Verify/upload and physical darkness/daylight validation remain pending; PR #87 remains open and unmerged, and `main` is unchanged.

- **2026-12-22 — Version 5.98:** Recorded PR #87 merged into `main` at `d2c84af399a866da3d27078a3804ea687683468b`, completing the photoresistor/adaptive-brightness implementation. The final defaults are 5–95% automatic brightness with dark/bright ADC endpoints 415/3500; the controller uses a 1/16 EMA, five-point target deadband, one-point-per-150ms output slew and non-blocking 21-sample burst averaging. All 24 strict C++11 host stages passed in [workflow 51033122276](https://github.com/mdrmx/esp32-gadget/actions/runs/51033122276). The user confirmed that the smoothing behaviour is acceptable. Arduino Verify/upload and physical validation of the final 5% dark floor remain outstanding. Updated README, Device UX status, current handover and priority/status table. Documentation-only; no source, firmware, tests or scripts changed.

- **2026-12-22 — Version 5.99:** Began Step 4 of Device UX and Power Management on `device-ux/03-settings-application`. Added the platform-neutral `DeviceSettingsStore` and isolated Preferences adapter, with bounded versioned encoding, CRC validation, safe defaults and explicit restore-defaults recovery for corrupt/unsupported records. Added a Settings app with Display, Text and Network pages; persisted brightness mode/levels, automatic bounds, inactivity timeout and text-scale preference; connected Network to the existing Wi-Fi modal and added restoration to Settings after the modal closes. Increased the fixed application capacity to eight and changed the launcher to an eight-slot 4×2 grid with a dedicated Settings glyph. Added strict C++11 storage, adapter, app interaction, launcher and renderer tests plus a CI stage. Global typography consumption remains Step 5. All 25 strict C++11 host-test suites passed in [workflow 51093845047](https://github.com/mdrmx/esp32-gadget/actions/runs/51093845047), and all four inline review threads were addressed and resolved. Arduino Verify/upload and physical firmware/device validation remain pending; PR #88 is open and unmerged, and no merge to `main` was performed.

- **2026-12-22 — Version 6.00:** Expanded PR #88 to address device validation feedback. Settings button taps now use an incremental draw hook: page changes repaint below the shared header, Display controls repaint only their row, and text/network body updates avoid full-screen composition. The Network tab opens the existing Wi-Fi modal directly; the redundant intermediate Open Wi-Fi button was removed. Added shared Typography Small/Standard/Large mapping and applied it at boot and when changed across TextRenderer, Maps/Wi-Fi/header/shared UI, direct Weather metric/forecast/graph renderers, and direct Remote command/preset-editor renderers. Standard preserves base sizes; Small reduces base sizes above the minimum GFX size; Large increases by one step (up to 4). Added renderer/App tests and the typography regression to the Device Settings test script. All host workflow steps passed on code/test head `89f762bc0fc9c60b47e1f284ef36256c02132b02` in [run #449](https://github.com/mdrmx/esp32-gadget/actions/runs/51185988374). Arduino Verify/upload and physical UI regression remain outstanding. PR #88 remains open/unmerged; `main` is untouched.

- **2026-12-22 — Version 6.01:** Refined global typography after device feedback that the original integer font-size steps were too extreme. Standard retains the original Arduino_GFX 5x7 typeface; Small and Large use proportionally resized 4x6 and 6x8 glyph variants while preserving renderer base magnification. Shared and direct renderers use the selected font for both drawing and measurement. Added custom-font metrics coverage and linked the Typography implementation into affected renderer test runners. The strict C++11 host workflow passed on code/test head `08d1ab709a77408ce670acd3ba511c034834f29c` in [run #462](https://github.com/mdrmx/esp32-gadget/actions/runs/51190472836). Arduino Verify/upload and physical visual regression remain outstanding; PR #88 remains open and unmerged, and `main` is untouched.

- **2026-12-22 — Version 6.02:** Recorded PR #88 merged into `main` at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`, closing the Settings/persistent preferences/global typography MVP. Updated the canonical status to four registered apps, eight fixed ApplicationManager slots and the eight-tile 4×2 launcher. Recorded the Display/Text/Network pages, bounded CRC32-checked device-settings NVS record, incremental Settings redraw, direct Wi-Fi modal entry and proportional 4×6 / 5×7 / 6×8 typography. The final strict C++11 host workflow passed all stages in [run #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445). Recorded Step 6 battery monitoring/header indication as in progress in PR #89; strict C++11 CI passed in workflow #473, with meter/GPIO18 calibration and physical acceptance remaining. Retained the separate final 5% adaptive dark-floor hardware check. Reconciled README, Device UX guide and Phase 4 app-manager guide; documentation-only on `main`, with no firmware source, tests or scripts changed.

- **2026-12-23 — Version 6.03:** Recorded Device UX Step 6 battery monitoring/header indication in progress in PR #89. Added the GPIO5 calibrated ADC1 reader, nominal ×3 cell-voltage policy, provisional voltage-derived percentage, independent shared-header battery region, non-blocking sampling and strict C++11 test coverage. Full host workflow passed in [run #473](https://github.com/mdrmx/esp32-gadget/actions/runs/51203437596). Documented that GPIO18 charging detection remains disabled until electrical level/polarity are verified, and that Arduino Verify/upload, multimeter calibration and physical acceptance are still outstanding. No remaining-runtime estimate is included.
