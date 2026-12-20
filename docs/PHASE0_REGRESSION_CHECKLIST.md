# Phase 0 — Weather firmware regression checklist

> **Current status (2026-12-20):** This document retains the historical Phase 0 and PR-by-PR regression evidence. The Maps MVP is complete and hardware-validated through PRs #82–#84; the earlier PR #82-only sections below are historical. The user confirms Wi-Fi overlay restoration, tile-boundary panning, zoom/tile/cache behaviour, outdoor follow/recenter and extended runtime on the Waveshare device. No Maps MVP hardware acceptance blocker remains. Exact 1 s / 5 m tracking-policy measurements and an instrumented session lifecycle soak remain optional quantitative follow-ups, not blockers. The integrated P4 source-arbitration round trip is also recorded as device-validated above.


**Purpose:** preserve the existing Weather dashboard while platform responsibilities are extracted.  
**Reference implementation:** `main` at PR #35 merge commit `fbd87e9b73b4a21e4b2579a7e2d0c15708e410cb`.  
**Hardware:** Waveshare ESP32-S3 Touch LCD 2, 320 × 240 landscape.  
**Build environment:** see [Step 3 — Build and toolchain baseline](PHASE0_STEP3_BUILD_TOOLCHAIN.md).  
**Memory comparison:** see [Phase 0 memory profile](PHASE0_MEMORY_PROFILE.md).

This is a manual physical-device checklist. The repository currently has no checked-in automated firmware test project or CI test suite. Do not report an automated test pass when these manual checks are performed.

## 1. Before a test run

- [ ] Start from a clean working tree and record the branch and commit being tested.
- [ ] Use the recorded board FQBN and ESP32 core version in the Step 3 document.
- [ ] Confirm the sketch is compiled from a folder named `weatherDashboard`, matching the root `weatherDashboard.ino` sketch name.
- [ ] Create local `secrets.h` from `secrets.example.h` only when live-mode credentials are needed. Confirm it is ignored by Git and never include its contents in logs or commits.
- [ ] Record whether the build uses live mode (`USE_DEMO_WEATHER_DATA 0`) or offline demo mode (`1`).
- [ ] Use demo mode for repeatable UI/touch tests; use live mode only for network, location, time and real-data validation.
- [ ] Record power source, USB connection, Wi-Fi environment and any attached peripherals that could affect results.

## 2. Build and boot

| Check | Procedure | Pass condition | Baseline status |
|---|---|---|---|
| Clean compile | Compile with the documented board options and installed libraries | Build succeeds without errors | Verified in Step 3 |
| Upload / boot | Upload to the Waveshare board and restart | Firmware starts; no reboot loop or display-init failure | Verified in Step 3; repeat after each relevant extraction |
| Display setup | Observe orientation, backlight, colours and full-screen layout | 320 × 240 landscape image is legible and correctly aligned | Existing baseline |
| Touch controller | Observe CST816 detection and tap/swipe | Controller is detected and input is registered | Existing baseline; repeat after input changes |
| Canvas allocation | Capture framebuffer region and heap summary where available | Existing canvases are available or use their documented fallback; on the recorded build all three are in PSRAM | Verified in memory profile |

## 3. Weather and forecast rendering

| Check | Procedure | Pass condition |
|---|---|---|
| Current Weather screen | Boot into Weather or return from Forecast | Location/header, current conditions, icon and metric cards render |
| Metric content | Check all available metric values and labels | Values are aligned, readable and clipped within the intended panel |
| Weather conditions stack | Check one-line and wrapped descriptions, a normal icon and a missing/failed icon | Temperature and feels-like lines move with the measured description height and do not overlap |
| Metric vertical drag | Drag the metric panel vertically | Cards scroll without unintended tab navigation |
| Metric boundaries | Drag to both ends and release | Scroll stays within limits; elastic overscroll and snap behaviour remain consistent |
| Forecast list | Open Forecast in list mode | Hourly entries render with time, conditions, temperature/feels-like and precipitation probability |
| Forecast list drag | Drag the list up and down | List follows the drag and remains clipped to the viewport |
| Forecast list boundaries | Drag to the first and last available entries | No blank/out-of-range content; final position is bounded |
| List/graph selector | Switch between List and Graph | Correct view appears; selector state is accurate |
| Forecast graph | Inspect plotted values, time labels and temperature range | Graph uses the available forecast records and labels remain legible |
| Graph drag / hold | Hold and drag along the graph | Point/scroll interaction works; graph retains ownership where intended |
| Graph gesture suppression | Finish a graph drag and attempt a swipe | One physical gesture is not processed twice as both drag and tab navigation |
| Forecast return navigation | Swipe from Forecast back to Weather | Weather returns without a stale transition frame |
| Tab transition | Switch tabs repeatedly | Transition renders correctly; fallback remains usable if transition canvas is unavailable |

## PR #33 — Scroll-controller extraction regression (passed)

The user confirmed on 2026-11-02 that Arduino IDE Verify, upload/boot and the following physical checks passed on the Waveshare ESP32-S3 Touch LCD 2.

- [x] Metric cards: drag within the panel in both directions; 1:1 movement inside bounds, resisted/capped overscroll at both ends, and return to the nearest valid row on release passed.
- [x] Forecast list: drag within the list viewport in both directions; edge resistance and nearest-row snap remained correct without changing list offset ownership or redraw throttling.
- [x] Forecast graph: horizontal drag after the existing hold threshold retained resisted/capped overscroll at both ends and snapped to the nearest forecast point spacing.
- [x] Graph-specific behaviour: quick rightward tab return, hold-to-drag distinction, point selection and horizontal paging remained unchanged.
- [x] Cross-view behaviour: switching between Weather and Forecast and immediately starting a fresh touch after release produced no stale scroll position or ownership leakage.

The PR #33 helper is stateless and does not own offsets, drag state, release timing, rendering or animation. The user confirmed that the physical-device checks above passed on the PR #33 firmware.

## 4. Input and interaction

- [ ] Test each accepted horizontal tab gesture in both directions.
- [ ] Test forecast vertical gesture fallback in both directions.
- [ ] Verify vertical gestures starting outside the metric panel do not scroll metrics.
- [ ] Verify horizontal intent over the metric panel navigates tabs rather than starting a vertical drag.
- [ ] Verify touch-down, movement, release, snap and controller-gesture suppression do not double-apply one gesture.
- [ ] Repeat the same gesture after a neutral/no-gesture sample to check that a latched gesture does not block the next attempt.
- [ ] Test tap targets in the forecast selector and any visible controls.
- [ ] Test interaction during metric snap animation and tab transition.
- [x] Confirm metric-panel and forecast-list contacts remain unclaimed candidates until vertical intent is established; horizontal intent must still reach tab navigation.
- [x] Confirm vertical drag activation claims the correct view owner and suppresses the controller's duplicate gesture until the release grace period expires.
- [x] Confirm graph contacts remain owned from touch-down to release, including coordinate dropout; held horizontal drag and quick rightward tab return retain their existing distinction.
- [x] Confirm the forecast selector owns a stationary tap until release, while movement beyond tap slop cancels the control and leaves horizontal navigation available.
- [x] Start a new touch immediately after release and confirm no stale owner suppresses its gesture.

The PR #32 interaction-ownership checks above were physically regression-tested on the Waveshare ESP32-S3 Touch LCD 2 and confirmed passed by the user on 2026-11-02. The exact coordinate/gesture arbitration is documented in [Step 2 — Runtime data-flow map](PHASE0_STEP2_RUNTIME_DATA_FLOW.md). Treat it as regression-sensitive; do not simplify the separate metric, forecast-list and graph state just because some values look similar.

## PR #34 — TimeService extraction regression (physical test passed)

The user confirmed the PR #34 physical test passed on 2026-11-02. Individual checklist detail was not included in the confirmation, so the specific scenarios below remain unmarked rather than inferred.

- [x] Arduino IDE Verify passed on 2026-11-02 with Arduino IDE 2.3.10, ESP32 core 3.3.12 and the exact Waveshare ESP32-S3 FQBN recorded in the toolchain baseline. Build output: 1,151,199 bytes program storage (36% of 3 MiB app partition); 97,228 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,452 bytes. ESP32-S3 image and merged 16 MB flash image generation succeeded.
- [ ] Upload and boot; confirm the header renders without a crash while the system clock is initially invalid or waiting for its first successful sync.
- [ ] With Wi-Fi and TimeAPI available, confirm the header changes from `--:--` to the correct Europe/London local time after a successful response.
- [ ] Confirm the clock advances and the header redraws only when its displayed minute changes; it must not trigger a TimeAPI request every loop or every header redraw.
- [ ] Confirm the retry policy remains five minutes after a failed initial/periodic attempt and the successful-sync interval remains six hours (verify by source/scheduler inspection rather than waiting six hours during a manual session).
- [ ] In demo mode, confirm the fixed 2026-10-28 18:00 Europe/London clock is set and advances normally without network access.
- [ ] Confirm forecast list/graph labels still use the weather provider's `locationTimezoneOffset`, not the device's Europe/London timezone or TimeService state.

TimeService deliberately does not own Wi-Fi association, header drawing/redraw cadence, or forecast timezone conversion. The Google Wi-Fi → IP location fallback is unchanged and is not part of PR #34.

## PR #35 — LocationService extraction regression (passed)

The user confirmed on 2026-11-02 that the LocationService firmware works in physical testing on the Waveshare ESP32-S3 Touch LCD 2. The full provider, fallback, display, Wi-Fi ownership and forecast-timezone regression matrix below is recorded as passed.

**Arduino IDE Verify:** passed using Arduino IDE 2.3.10, ESP32 core 3.3.12 and the exact Waveshare FQBN above. The uploaded output reports 1,150,279 bytes program storage (36%), 97,228 bytes global dynamic memory (29%) and 230,452 bytes remaining. The output reused cached sketch/library objects, then completed the link and ESP32 image generation; it was not a forced clean rebuild.

- [x] Build with Arduino IDE 2.3.10, ESP32 core 3.3.12 and the exact Waveshare ESP32-S3 FQBN recorded in the toolchain baseline.
- [x] Upload and boot in live mode; confirm the Weather screen, header and weather requests behave as before.
- [x] With a valid Google Geolocation key and at least two eligible nearby BSSIDs, confirm Google Wi-Fi positioning succeeds and the returned coordinates are used for current weather and hourly forecast requests.
- [x] Confirm the selected fix reports source `GoogleWifi`, a valid coordinate flag and an observation time from `millis()`; display an accuracy radius only when Google's response supplies one.
- [x] Disable/omit the Google key or force the Wi-Fi positioning path to fail; confirm the service attempts IP geolocation next rather than skipping directly to configured coordinates.
- [x] With ipwho.is available after Google fails, confirm source `IpGeolocation`, valid coordinates and no claimed accuracy radius; confirm the returned city name remains the fallback display name if reverse geocoding fails.
- [x] Make both providers fail; confirm source `ConfiguredFallback` and the configured latitude/longitude remain the final fallback.
- [x] Confirm reverse geocoding changes only the display name and never replaces the Google/IP coordinates.
- [x] Confirm LocationService does not start, stop or reconfigure Wi-Fi; Weather continues to own Wi-Fi connection lifecycle.
- [x] Confirm when the configured fallback is selected, the existing OpenWeather current-weather response may still supply its reporting-station coordinates, while a resolved Google/IP fix is not overwritten.
- [x] Confirm forecast labels continue to use `locationTimezoneOffset` and are unaffected by LocationFix metadata or the Europe/London device clock.

LocationService deliberately retains the existing synchronous HTTPS and `setInsecure()` policy for PR #35. The shared request-client extraction is tracked separately in PR #36; TLS policy and GNSS integration remain separate decisions.

## PR #36 — shared HTTP request client extraction (merged; Verify and device regression passed)

`HttpRequestClient` is a single-use synchronous request session used by TimeService and LocationService. PR #36 merged at `2cf68e08ddf7b569ea57777ca12147069f506b26`.

- [x] Final parser-follow-up Arduino IDE Verify passed using Arduino IDE 2.3.10, ESP32 core 3.3.12, esptool 5.3.1 and the exact Waveshare ESP32-S3 FQBN: `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`.
- [x] Build result: 1,151,215 bytes program storage (36% of 3 MiB); 97,228 bytes global dynamic memory (29% of 327,680 bytes); 230,452 bytes remaining. ESP32-S3 image and merged 16 MB flash image generation completed successfully. The output reused cached sketch/library objects and completed linking/image generation; it is recorded as a successful Verify with cache reuse, not a clean rebuild.
- [x] Upload and boot of the parser-follow-up firmware on the Waveshare ESP32-S3 Touch LCD 2.
- [x] Google Wi-Fi positioning succeeded: 15 scanned networks, 9 usable BSSIDs, coordinates 53.528682, -2.267461, reported accuracy radius about 18 m, selected source `GoogleWifi`, valid flag `1`, observed at 5,607 ms.
- [x] OpenWeather reverse geocoding returned `Bury` for the Google Wi-Fi fix.
- [x] Confirmed the device displays the correct UK local time.
- [x] User confirmed all tested touch interactions and navigation controls work.
- [x] User confirmed current-weather and hourly-forecast data load correctly.
- [x] Earlier failure-path test confirmed Google response parse failure falls back to IP geolocation: ipwho.is returned Manchester coordinates (`53.48095, -2.23743`) and reverse geocoding returned `Manchester`.
- [x] TimeService retains its 5,000 ms connect/response timeout; LocationService retains its existing per-request timeouts and response handling.
- [x] Google Geolocation retains the 10,000 ms connection timeout, 12,000 ms response timeout, JSON content-type header and bounded 220-byte error preview.
- [x] Migrated TimeService and LocationService calls explicitly retain the existing insecure-TLS compatibility policy.
 
## PR #37 — Weather requests through shared HTTP request client (merged; all device tests passed)

This slice migrates only transport ownership for the remaining Weather HTTPS calls. JSON parsing, Weather state, forecast pagination and icon cache ownership remain in `weatherDashboard.ino`.

- [x] Arduino IDE Verify passed using Arduino IDE 2.3.10, ESP32 core 3.3.12, esptool 5.3.1 and FQBN `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`. Build: 1,151,707 bytes program storage (36% of 3 MiB); 97,228 bytes global dynamic memory (29% of 327,680 bytes); 230,452 bytes remaining. ESP32-S3 image and merged 16 MB flash image generated successfully.
- [x] User uploaded and booted the PR #37 firmware on the Waveshare ESP32-S3 Touch LCD 2; startup completed and proceeded into location resolution.
- [x] Location smoke test passed after upload: 14 Wi-Fi networks scanned, 9 eligible BSSIDs, Google Wi-Fi returned 53.528695, -2.267449 with an 18 m accuracy radius, OpenWeather reverse geocoded `Bury`, and `Google Wi-Fi` was selected as a valid fix observed at 6,537 ms.
- [x] User confirmed all remaining PR #37 device regression tests passed, including icon PNG fetch/cache, current-weather display/data, One Call hourly forecast, UV/rain metrics, page loading/pagination, partial-data behaviour and full touch/navigation regression.
- [x] Confirm OpenWeather icon download still validates content length and PNG signature, caches the image and reuses a matching cached icon.
- [x] Confirm icon download retains the 10,000 ms connect/response timeouts, 20,000-byte maximum and 8-second stream-read budget.
- [x] Confirm current-weather GET retains its URL parameters, 15,000 ms connect/response timeouts, HTTP status mapping, JSON parse and weather-field updates.
- [x] Confirm One Call page GET retains its URL/pagination handling, 15,000 ms connect/response timeouts, bounded 240-character non-200 body diagnostic and error mapping.
- [x] Confirm One Call JSON parsing retains timezone offset, next-page URL, weather fields, UV/rain availability and duplicate-timestamp handling.
- [x] Confirm forecast requests remain sequential, follow at most three pages and never exceed 48 records.
- [x] Confirm partial forecast data remains available if a later page fails after earlier pages succeeded.
- [x] Confirm current weather is fetched before the hourly forecast at startup and on scheduled refresh; no concurrent requests are introduced.
- [x] Confirm all three migrated call sites explicitly select the existing insecure-TLS compatibility policy.
- [x] Confirm all request sessions end on success and each failure path, including icon stream-unavailable and incomplete-download paths.
- [x] Confirm the UI, touch interactions, clock, location provider selection and current/forecast data remain unchanged after the transport migration.

The wrapper supports root-CA configuration before request initialisation, but PR #36 does not install a certificate or change the existing insecure-TLS behaviour.

## PR #38 — WeatherDataService and data model extraction (merged and hardware-validated)

`WeatherDataService` owns current-weather and One Call requests/parsing, forecast pagination, weather-data validity and fixed-capacity data models. Wi-Fi association, LocationService/provider selection, icon PNG download/cache, loading/error UI and rendering remain outside the service. The One Call non-200 diagnostic reads a maximum of 240 bytes into a fixed stack buffer. Unused sketch aliases `locationTimezoneOffset` and `weatherMain` were removed. The service preserves first-valid-hour UV/rain selection order, including when an initial record is skipped as a duplicate. The sketch delegates Wi-Fi-unavailable forecast state to the service. PR #38 merged at `716670c118cec37488cd895117d533a69c31d407` on 2026-11-12. The user confirms hardware regression passed. Per project convention, Verify and upload/boot are treated as passed on merged PRs; exact build-size/memory figures were not supplied.

- [x] Arduino IDE Verify using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN and ESP32 core 3.3.12 after the review-fix commits.
- [x] Upload and boot on the Waveshare ESP32-S3 Touch LCD 2.
- [x] Confirm current conditions, weather availability, descriptions, icon code and all metric values match the pre-extraction firmware.
- [x] Confirm One Call forecast page parsing, timezone offset, next-page URL and forecast record mapping remain correct.
- [x] Confirm sequential pagination stops after at most three pages or 48 records and filters duplicate timestamps.
- [x] Confirm partial forecast data remains available if a later page fails after earlier records have been received.
- [x] Confirm a first-page failure marks the forecast unavailable and preserves the existing error mapping.
- [x] Confirm a later-page failure marks the forecast as available and retains the earlier records while exposing the page error in `FetchResult`.
- [x] Confirm forecast timezone remains separate from the Europe/London device clock.
- [x] Confirm UV index/rain probability values and their availability flags retain existing semantics, including first-valid-hour selection before duplicate timestamp filtering.
- [x] Confirm the offline demo fixture still loads the same current weather and 24 forecast entries without network calls.
- [x] Confirm Wi-Fi association and LocationService/provider selection remain outside WeatherDataService.
- [x] Confirm icon PNG download/cache stays in the sketch and continues to work.
- [x] Confirm loading/error rendering, screen state, metric/list/graph rendering, clock and all touch interactions remain unchanged.
- [x] Confirm current weather is fetched before hourly forecast; no concurrent requests are introduced.


## PR #39 — WeatherApp application shell (merged and hardware-validated)

`WeatherApp` coordinates the application lifecycle while the sketch retains all current view, render and input implementations. The shell is injected with fixed function pointers and has no Arduino, networking, display or concrete Weather-model dependencies. Startup remains current weather then forecast; scheduled refresh remains synchronous, every ten minutes, and redraws the active tab. The device loop retains its 30 ms pacing delay.

- [x] C++11 host compile with `-Wall -Wextra -Werror`.
- [x] Host lifecycle test: reject incomplete hooks and do not activate.
- [x] Host lifecycle test: initial current-weather fetch precedes forecast fetch and initial Weather render.
- [x] Host lifecycle test: clock refresh cadence is driven by the injected millis callback.
- [x] Host lifecycle test: periodic refresh runs current weather then forecast and redraws the active Forecast tab.
- [x] Host lifecycle test: `end()` makes the app inactive and subsequent updates invoke no callbacks.
- [x] Review follow-up: start the one-second clock cadence from the timestamp recorded after initial Weather rendering, avoiding a redundant immediate first-loop check.
- [x] Review follow-up: error-render adapter uses an `Unknown error` fallback for a null message.
- [x] Arduino IDE Verify using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN and ESP32 core 3.3.12.
- [x] Upload and boot on the Waveshare ESP32-S3 Touch LCD 2.
- [x] Confirm current-weather/forecast startup, time sync and clock refresh remain unchanged.
- [x] Confirm metric cards, forecast list/graph, scrolling, tab navigation and touch interactions remain unchanged.
- [x] Confirm the 10-minute refresh redraws whichever Weather tab is active.
- [x] Confirm offline demo mode still starts and runs without network calls.

The user confirms the PR #39 physical validation checks passed on the Waveshare hardware. Arduino Verify, upload/boot and all physical regression checks in this section are therefore recorded as passed. PR #39 merged at `3c613363f3b57bebe4245350cc57a3d6aa7a52d6`; exact build-size and memory figures were not supplied.

## PR #40 — WeatherViewState extraction (passed)

`WeatherViewState` owns the active tab, canonical Weather metric and forecast scroll offsets, and List/Graph mode. The user confirmed the physical Waveshare regression passed before merge. By project convention, Arduino IDE Verify and upload/boot are also recorded as passed. Exact build-size and memory figures were not supplied.

- [x] Compile the standalone state test with C++11, `-Wall -Wextra -Werror -pedantic`.
- [x] Confirm default state is Weather tab, first metric/hour, and List mode.
- [x] Confirm main-tab reset clears metric/list/graph offsets while preserving the selected tab and forecast mode.
- [x] Confirm selecting Graph resets list and graph offsets and selects Graph mode.
- [x] Confirm selecting List resets list and graph offsets and selects List mode.
- [x] Run `sh scripts/test-weather-view-state.sh`; host test reports `WeatherViewState tests passed.`
- [x] Arduino IDE Verify, upload and boot on the Waveshare ESP32-S3 Touch LCD 2 (recorded by project convention after user-confirmed physical validation).
- [x] Confirm startup, Weather/Forecast drawing and active-tab refresh remain unchanged.
- [x] Confirm metric-card scrolling, forecast-list drag/gesture scrolling and graph drag/scroll remain unchanged.
- [x] Confirm switching the main tab resets canonical scroll positions while retaining the selected List/Graph forecast mode.
- [x] Confirm List/Graph selector taps still reset forecast position to the first hour and update only the selected presentation.
- [x] Confirm the ten-minute refresh and offline demo mode remain unchanged.

Merged at `266ef646022353dd57bb552fc17a7ba523ad8708`. No firmware build-size or memory figures are recorded.

## PR #41 — TextRenderer extraction (merged at `108805abfeb290e0b87b497960acff8e85bc7a3d`)

`TextRenderer` moves shared text primitives from `weatherDashboard.ino` into `src/ui/TextRenderer.h`: direct/centred drawing, width/height measurement, bounded two-line wrapping and the centred Weather-line helper. It resolves `DisplayManager::target()` at each operation, preserving physical-display and tab-transition drawing. The final merged revision includes null-target guards and the corrected over-wide centred-text clamp.

- [x] Strict C++11 host tests, including null-target behaviour and text wider than the display.
- [x] Both Gemini inline review comments replied to and resolved.
- [x] PR #41 merged at `108805abfeb290e0b87b497960acff8e85bc7a3d`.
- [x] Under the project convention, Arduino IDE Verify, upload/boot and required Waveshare regression are recorded as passed on the final merged revision.
- [x] No build-size figures were inferred for the final review-fixed merge. The previously recorded 1,164,219 bytes program storage, 97,380 bytes global dynamic memory and 230,300 bytes remaining are tied only to pre-review revision `36c4d634dc9ee3a66ed6c9ca4286d41b0b216700`.

## PR #42 — HeaderRenderer extraction (merged at `ba92b8b53da8457caa18bb454f53c0d51ca6687a`)

`HeaderRenderer` moves the fixed 36 px header background, location/clock text placement, divider and clock-only redraw region into `src/ui/HeaderRenderer.h`. Weather retains location resolution, Weather data access, `TimeService`, `lastHeaderClock` and the refresh decision; colours are passed into the renderer. The component uses `TextRenderer` and the active `DisplayManager::target()`.

- [x] Add the renderer and route full-header / clock-only draw calls through it.
- [x] Add strict C++11 host coverage for header geometry, location/clock text and colours, divider, clock-only repaint, long-clock x-clamp, null target and transition-canvas routing.
- [x] User ran `sh scripts/test-text-renderer.sh` after the shared graphics stub change; output: `TextRenderer tests passed.`
- [x] Equivalent local C++11 strict-warning host checks passed.
- [x] User ran `sh scripts/test-header-renderer.sh`; output: `HeaderRenderer tests passed.`
- [x] Arduino IDE compile / Verify succeeded on the current PR #42 head using ESP32 core 3.3.12 and FQBN `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`.
- [x] Build output: 1,164,667 bytes program storage (37% of 3 MiB); 97,396 bytes global dynamic memory (29% of 327,680 bytes); 230,284 bytes remaining. ESP32-S3 image and merged 16 MB flash image generated successfully.
- [x] Upload/flash completed on `/dev/cu.usbmodem101`; written-data hashes verified and final hard reset completed.
- [x] User confirmed the board booted successfully and physical validation passed on 2026-11-13.
- [x] Confirm normal header location/clock layout is preserved.
- [x] Confirm clock-only redraw at minute change, long clock text clamp and header drawing through tab-transition composition.
- [x] Confirm Weather/Forecast navigation, loading/error screens and all existing touch/scroll/graph behaviour remain unchanged; user reports everything is preserved.

Arduino build, upload/flash, both repository host tests and the complete physical regression are recorded as passed. No physical timing or runtime memory-profile measurements are claimed.


## PR #44 — StatusScreenRenderer extraction (merged at `4a567bef43a07a8f50ecd9deb434c67051104b70`)

`StatusScreenRenderer` moves only the Weather loading/error screen composition into `src/ui/StatusScreenRenderer.h`. Weather continues to select status messages, manage Wi-Fi and data outcomes, resolve the header location, read `TimeService`, maintain the clock redraw cache and supply theme colours. The renderer composes the background, existing header and status text using the active `DisplayManager::target()`.

- [x] Add `StatusScreenRenderer` with explicit location/clock strings and a supplied colour palette.
- [x] Route `drawLoading()` and `drawError()` through the new renderer without moving status/message policy out of Weather.
- [x] Add strict C++11 host coverage for loading/error layout, geometry, text sizes/colours, null-target no-op and transition-canvas routing.
- [x] Add `sh scripts/test-status-screen-renderer.sh`.
- [x] User ran `sh scripts/test-status-screen-renderer.sh`; output: `StatusScreenRenderer tests passed.`
- [x] User ran `sh scripts/test-header-renderer.sh`; output: `HeaderRenderer tests passed.`
- [x] User ran `sh scripts/test-text-renderer.sh`; output: `TextRenderer tests passed.`
- [x] User confirmed firmware compilation and upload succeeded.
- [x] User confirmed all physical Waveshare tests passed and all existing interactions are preserved.

PR #44 is merged at `4a567bef43a07a8f50ecd9deb434c67051104b70`. All three repository renderer suites passed; the user confirmed firmware compilation and upload succeeded, all physical Waveshare tests passed and all existing interactions were preserved. No build-size or memory figures were supplied for this firmware revision.

## PR #45 — ForecastListItemRenderer extraction (merged at `eebbfde0c1ac8fa45f95bc9de50762895656103d`)

`ForecastListItemRenderer` moves hourly forecast list-card composition, compact vector condition icons, precipitation percentage formatting/clamping and clipped edge-card drawing into `src/ui/ForecastListItemRenderer.h`. Weather retains forecast data selection, compact time formatting, list/graph selection, viewport placement, scroll state, canvas lifecycle and screen composition.

- [x] Run `sh scripts/test-forecast-list-item-renderer.sh` with strict C++11 warnings; user confirmed `ForecastListItemRenderer tests passed.` on macOS (2026-11-16).
- [x] Arduino IDE Verify passed on the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM configuration and ESP32 core 3.3.12 (2026-11-16).
- [x] Upload completed; flash data hashes verified; board hard-reset and successful boot confirmed (2026-11-16).
- [x] Physical forecast List mode regression passed: time, condition icons (clear/cloud/rain/snow/thunder/mist), temperature, feels-like and precipitation labels.
- [x] First/last partially visible cards, vertical scrolling, overscroll/snap, List/Graph switching and tab transitions passed physical regression.
- [x] Graph mode, Weather screen, loading/error screens and all touch interactions remain unchanged; user confirmed all existing interactions were preserved.

The strict C++11 host runner, Arduino IDE Verify, upload/flash, boot and complete physical Waveshare regression all passed (user-confirmed 2026-11-16). Build figures for tested firmware code revision `5a916276049bc5e84a0e1ac759b0e5bee2fd3c0e`: 1,165,831 bytes program storage (37% of 3 MiB application partition); 97,420 bytes global dynamic memory (29%), leaving 230,260 bytes. Flash data hashes verified; board hard-reset. All existing interactions were preserved.

## PR #46 — WeatherMetricCardRenderer extraction (merged at `f760713ac496fd3db57f55ccd7763f6b98fb92cd`)

`WeatherMetricCardRenderer` moves the composition of one Weather metric card into `src/ui/WeatherMetricCardRenderer.h`: panel background, label and value drawing, responsive value text size/centering, and partial edge-card clipping. Weather retains metric label/value selection and formatting, visible-row selection, panel geometry, scroll/animation policy, canvas lifecycle, transition composition and the direct-render fallback.

- [x] Strict C++11 host suite passed; focused runs passed with GCC and Clang, including Arduino `min` / `max` macro-collision coverage.
- [x] User confirmed Arduino IDE Verify, upload/boot and complete physical Waveshare regression passed.
- [x] User confirmed all existing interactions were preserved, including Weather/Forecast navigation and metric/forecast/graph interactions.
- [x] PR #46 merged into `main` at `f760713ac496fd3db57f55ccd7763f6b98fb92cd`.

No firmware build-size or memory figures are claimed for the PR #46 revision.

## PR #47 — WeatherConditionsRenderer extraction (merged at `f983535c52adeaa3cf9e303960bb8c92af5545a6`)

`WeatherConditionsRenderer` moves the current-weather description/temperature/feels-like text layout into `src/ui/WeatherConditionsRenderer.h`. It receives already-formatted strings, the measured icon height and the three text colours. It owns the existing wrapped description layout and the responsive vertical placement of the temperature and feels-like lines through `TextRenderer`. Weather keeps metric data selection, provider icon loading/cache/decode, header, metric viewport, scrolling, canvas lifecycle and screen/footer composition.

- [x] Add the renderer with explicit text colours and a measured icon-height input.
- [x] Route the existing `drawWeather()` conditions stack through the renderer without moving icon loading, data formatting, metric panel or tab-indicator work.
- [x] Add strict C++11 host coverage for icon-present layout, one-line description, two-line wrapping, missing-icon layout, null-target no-op and transition-canvas routing.
- [x] Add `sh scripts/test-weather-conditions-renderer.sh`.
- [x] Run `sh scripts/test-weather-conditions-renderer.sh` with strict C++11 warnings; user confirmed the host test passed.
- [x] Arduino IDE Verify on the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM configuration and ESP32 core 3.3.12.
- [x] Upload and confirm successful boot.
- [x] Physical Waveshare regression passed, including the Weather conditions layout and preservation of Weather/Forecast, touch, scroll, graph and tab-transition behaviour (user-confirmed).
- [x] Confirm full Weather screen composition and provider icon cache behaviour remain unchanged.

Firmware verification, upload/boot and physical Waveshare validation passed for PR #47. No build-size or memory figures are claimed for that revision.

## PR #48 — WeatherAssetCache extraction (merged at `e59a8e508670959e99115c33dbff38c200503e9a`)

`WeatherAssetCache` owns the single current-weather icon code and PNG buffer, including validation, replacement and freeing. The sketch downloads and prepares a missing asset through the optional WeatherApp pre-render hook after data retrieval; `drawOpenWeatherIcon()` performs only cache lookup and PNG decode/display. A cache miss during drawing uses the safe no-icon fallback and does not initiate HTTP.

- [x] Strict C++11 host suites passed on the latest review-fixed branch: `sh scripts/test-weather-asset-cache.sh` and `sh scripts/test-weather-app-asset-preparation.sh`.
- [x] Cache tests cover valid/invalid identity, PNG validation, replacement and ownership; WeatherApp tests cover startup/refresh ordering, unavailable data, optional-hook compatibility and skipping preparation during Forecast refresh.
- [x] Gemini review follow-ups addressed; both inline review threads resolved.
- [x] Arduino IDE Verify passed using ESP32 core 3.3.12 and esptool 5.3.1 on the recorded ESP32-S3 16 MB / OPI PSRAM FQBN.
- [x] Build output: 1,166,523 bytes program storage (37% of 3,145,728 bytes); 97,428 bytes global dynamic memory (29%), leaving 230,252 bytes.
- [x] Firmware upload/boot and full physical Waveshare regression passed, user-confirmed 2026-11-16; existing Weather/Forecast behaviour and interactions were preserved.

PR #48 is merged and fully validated. The following PR extracts only graph drawing; graph interaction and scroll policy stay in Weather.


## PR #49 — ForecastGraphRenderer extraction (passed — complete 2026-11-17)

`ForecastGraphRenderer` moves only the hourly graph's visual composition into `src/ui/ForecastGraphRenderer.h`: horizontal grid lines, interpolated temperature curve and points, forecast condition icons via the existing list-item renderer, compact time/temperature labels, and precipitation bars/labels. Weather supplies an item-reader callback referencing the existing model and passes the active target, logical display width, origin and already-clamped scroll position.

- [x] Add `ForecastGraphRenderer` with no dependency on WeatherDataService; it receives small point values via a callback and does not copy the forecast array.
- [x] Keep graph offsets, scroll clamping, gestures, hold/quick-swipe policy, animation, canvas lifecycle and Forecast screen composition in Weather.
- [x] Add strict C++11 host coverage and `sh scripts/test-forecast-graph-renderer.sh`.
- [x] User ran `sh scripts/test-forecast-graph-renderer.sh` with strict C++11 warnings on 2026-11-17; output: `ForecastGraphRenderer tests passed.`
- [x] Arduino IDE Verify passed on 2026-11-17 using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM configuration, ESP32 core 3.3.12 and esptool 5.3.1. Build: 1,166,767 bytes program storage (37% of 3,145,728-byte app partition); 97,444 bytes dynamic/global memory (29% of 327,680 bytes), leaving 230,236 bytes.
- [x] Firmware uploaded to the Waveshare ESP32-S3 Touch LCD 2 and successful boot confirmed by the user on 2026-11-17.
- [x] Physical graph curve/points, labels, condition icons, rain bars, edge clipping, graph scrolling/overscroll/snap, List/Graph switching, touch/gesture behaviour, tab transitions and canvas fallback regression passed; user reported all hardware checks working on 2026-11-17.
- [x] Weather and Forecast List mode and existing interactions remain working, as confirmed by the user on 2026-11-17.

**PR #49 validation is complete and the change is merged into `main` at `90311b142993465c37c6460b2a79ff56ac136c25`.**

## PR #50 — WeatherMetricsViewportRenderer extraction (passed; merged)

`WeatherMetricsViewportRenderer` extracts the Weather metric viewport's row-window selection, card positioning, background fill and delegation to `WeatherMetricCardRenderer`. Weather retains data selection/formatting, panel geometry, active canvas/target choice, canvas flush and direct-display fallback, scroll positions, drag/snap animations, transition composition and full Weather screen rendering.

- [x] Strict C++11 repository runner passed: `sh scripts/test-weather-metrics-viewport-renderer.sh` → `WeatherMetricsViewportRenderer tests passed.`
- [x] Gemini Code Assist heap-churn feedback addressed by reusing one `Item` and its Arduino `String` buffers across the visible-row loop; inline review thread resolved.
- [x] Arduino IDE Verify passed with Arduino IDE 2.3.10, ESP32 core 3.3.12 and the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN.
- [x] Verify build: 1,167,163 bytes program storage (37% of 3 MiB app partition), 97,444 bytes dynamic/global memory (29%), leaving 230,236 bytes.
- [x] User confirmed firmware upload/boot and physical Waveshare metric viewport regression, including row order/value formatting, partial-card clipping, metric drag/overscroll/snap, canvas/direct fallback and Weather/Forecast transition composition; all existing interactions remained intact.
- [x] Merged into `main` at `9bcddc503ab6a0d1eb15b1d32ecba9c255db80ca`.

## PR #51 — ForecastListViewportRenderer extraction (passed; merged)

`ForecastListViewportRenderer` extracts Forecast List-mode viewport composition into `src/ui/ForecastListViewportRenderer.h`. It selects neighbouring partial rows plus settled visible rows, bounds the requested base offset, calculates row placement and delegates clipped card rendering to `ForecastListItemRenderer`. The direct-display fallback intentionally retains the existing settled-row layout. Weather keeps forecast model access/time-label formatting, List/Graph selection, scroll state/clamping, touch/gesture/animation policy, canvas selection/clear/flush, Graph rendering, controls/footer and full screen/transition composition.

- [x] Strict C++11 host runner passed on merged `main`: `sh scripts/test-forecast-list-viewport-renderer.sh` → `ForecastListViewportRenderer tests passed.` (user-confirmed 2026-11-25).
- [x] Companion Weather metrics viewport host runner passed on merged `main`: `sh scripts/test-weather-metrics-viewport-renderer.sh` → `WeatherMetricsViewportRenderer tests passed.`
- [x] Arduino IDE Verify passed using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN, ESP32 core 3.3.12 and esptool 5.3.1.
- [x] Verify build: 1,167,139 bytes program storage (37% of the 3,145,728-byte application partition); 97,444 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,236 bytes.
- [x] The ESP32-S3 application image and merged 16 MB flash image were generated. The log shows cached object reuse followed by successful link and image generation; this is not described as a forced clean rebuild.
- [x] User confirmed firmware upload and normal boot on the Waveshare ESP32-S3 Touch LCD 2.
- [x] User confirmed physical Forecast List row order and compact time labels; first/last-page card continuity; top/bottom partial-card clipping; direct-display/transition fallback; bidirectional drag, bounded overscroll and snapping.
- [x] User confirmed List/Graph and Weather/Forecast switching, graph drawing, selector controls, footer, header, tab transitions and all existing touch/gesture interactions remain unchanged.
- [x] Merged into `main` at `1763b30cc77a9ab0e04919ae5e4cc2f1ce4e7276`.

**Validation note:** the PR body left the host-runner execution, Arduino Verify, upload/boot and physical regression unchecked at merge. These post-merge results were subsequently confirmed by the user on 2026-11-25. Build footprint figures do not replace the separate runtime heap/PSRAM profile.

## 5. Clock and location

| Check | Procedure | Pass condition | Status |
|---|---|---|---|
| Time sync | Start live mode with internet access | TimeAPI sets a valid system clock; header displays UK local time | Existing baseline |
| Clock continuity | Leave device running across a minute change | Clock advances locally and updates without a request every second | Existing baseline |
| Offline reboot | Restart demo/offline or live mode with network unavailable | Demo clock is deterministic; live mode clearly indicates unavailable time until sync succeeds | Documented behaviour |
| Wi-Fi positioning | Restart live firmware with Google key and access points available | Scan and successful location result are logged; source and available accuracy metadata are retained in the LocationFix | PR #35 physical regression passed (user-confirmed 2026-11-02) |
| IP fallback | Test with Google lookup unavailable/disabled | IP location is attempted; configured coordinates remain the final fallback | PR #35 physical regression passed (user-confirmed 2026-11-02) |
| Location display | Inspect header and weather requests after location resolution | The selected location name and coordinates are used consistently | PR #35 physical regression passed (user-confirmed 2026-11-02) |

## 6. Network and data refresh

| Check | Procedure | Pass condition | Status |
|---|---|---|---|
| Current-weather request | Trigger or wait for a live refresh | Weather data updates or the existing error/stale-data path remains usable | Healthy request measured |
| Hourly forecast request | Trigger or wait for forecast refresh | Paginated hourly data loads, up to the configured capacity | Healthy two-page request measured |
| Combined refresh | Exercise current weather followed by forecast | Both data sets update and the active view redraws | Measured; see Step 4 / memory profile |
| Cached icon | Redraw Weather with the current icon already cached, including during a tab transition | The cache entry is reused; drawing performs no HTTP request or download-buffer allocation | PR #48 hardware regression passed (user-confirmed 2026-11-16) |
| Icon cache miss | Cause the current-weather icon code to change during a live refresh | The pre-render asset hook downloads and validates the PNG before screen drawing; the cache replaces the previous buffer and the icon decodes correctly | PR #48 hardware regression passed (user-confirmed 2026-11-16) |
| Failed/missing icon | Simulate a failed icon download or a cache miss while drawing | The screen uses the no-icon fallback; drawing does not retry HTTP and the next preparation pass can retry | PR #48 hardware regression passed (user-confirmed 2026-11-16) |
| HTTP failure | Cause a controlled request failure without exposing credentials | Error/stale-data state is clear; input recovers after the operation | Pending |
| Wi-Fi unavailable at startup | Boot with the access point unavailable | UI reaches a defined fallback/error state and can recover when network returns | Pending |
| Wi-Fi loss while running | Disconnect the access point during normal use | UI remains recoverable and reconnect behaviour is understood | Pending |
| Periodic refresh | Leave device running until scheduled refresh | Refresh occurs and the dashboard returns to the active view | Basic path documented; longer soak pending |

## 7. Responsiveness and animation

- [ ] Record idle loop/touch cadence before a change.
- [ ] Measure touch-poll gap during metric scroll/snap animation.
- [ ] Measure touch-poll gap during tab transition.
- [ ] Measure touch-poll gap during a healthy weather request.
- [ ] Measure touch-poll gap during forecast pagination.
- [ ] Measure touch-poll gap during a forced icon cache miss.
- [ ] Measure physical touch-to-visible-response latency for representative taps and drags.
- [ ] Repeat the above after any change to scheduling, network work, input ownership or rendering.

The initial Step 4 measurements include idle gaps of 32–33 ms, weather request durations around 718–726 ms and forecast duration around 907 ms. The later memory session measured a 564 ms icon cache miss and a 1,207 ms maximum full-refresh loop. See [Step 4](PHASE0_STEP4_BLOCKING_RESPONSIVENESS_AUDIT.md) for conditions and limitations.

**Important:** the temporary diagnostic's full-refresh summary contained a known reporting-window mismatch between maximum loop duration and maximum touch-poll gap. Do not use its 31 ms full-refresh touch-gap value as a pass result. Physical touch-to-response latency has not yet been measured.

## 8. Memory and resource checks

For a change that affects buffers, models, strings, caches, networking or app lifecycle:

- [ ] Record current free internal 8-bit heap and largest block before the operation.
- [ ] Record the same values after data loading and after rendering.
- [ ] Record PSRAM free space and largest block.
- [ ] Check each framebuffer pointer's memory region and requested size.
- [ ] Compare low-water marks separately; they are since-boot measurements.
- [ ] Repeat the operation to look for progressive loss or shrinking largest blocks.
- [ ] Confirm failure/fallback paths release temporary allocations.
- [ ] Compare results with the [Phase 0 memory profile](PHASE0_MEMORY_PROFILE.md).

Reference values after startup on the recorded board/configuration were 213,608 bytes free internal heap, 118,772 bytes largest internal block and 110,532 bytes minimum-ever internal free. All three canvases were in PSRAM. Treat these as comparison data, not universal acceptance thresholds.

## 9. Credentials and security

- [ ] Confirm `secrets.h` is ignored and is not staged.
- [ ] Never commit Wi-Fi passwords, API keys, APN values, SIM identifiers or modem credentials.
- [ ] Do not copy live secrets into serial logs, screenshots or PR descriptions.
- [ ] Keep TLS certificate validation visible as a separate security issue; do not silently treat `setInsecure()` as a final platform policy.

## Phase 2 — Connectivity Manager and Wi-Fi backend (first slice)

The manager and backend were introduced in `phase2/01-connectivity-manager-wifi-backend` and merged into `main` in PR #52 at `bc1948019c31ce466ea97be34f205373d05c7954`. This slice preserves the current Weather startup/refresh sequence through a temporary synchronous `connectWiFi()` adapter; it does not remove the up-to-20-second association wait from the application path. The manager mirrors backend/driver background reconnection, but manager-initiated retry/backoff is not implemented.

- [x] Strict C++11 manager host suite: `sh scripts/test-connectivity-manager.sh` (passed in the implementation workspace).
- [x] Strict C++11 Wi-Fi backend host suite: `sh scripts/test-wifi-backend.sh` (passed in the implementation workspace).
- [x] Arduino IDE Verify passed for the Phase 2 working tree using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN, ESP32 core 3.3.12 and esptool 5.3.1. The ESP32-S3 application image and merged 16 MB flash image were generated successfully. Build: 1,168,551 bytes program storage (37% of 3,145,728 bytes); 97,476 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,204 bytes.
- [x] Firmware upload performed on the Waveshare ESP32-S3 Touch LCD 2. The upload log records successful writes and `Hash of data verified` for the bootloader, partition table, boot-app image and 1,168,704-byte application image, followed by hard reset via RTS.
- [x] User confirmed the physical regression tests passed after the upload (2026-11-25).
- [ ] With the configured access point unavailable, confirm the existing loading/fallback/error sequence and 20-second connection timeout remain intact; note that this path still blocks while the compatibility adapter is in use.
- [ ] Disconnect Wi-Fi during normal operation; confirm manager state becomes `Disconnected`, then confirm that a driver-managed background reconnection is reflected as `Connected` without a new `connect()` call. Confirm a subsequent Weather network attempt can also start a new connection when the driver has not recovered.

**Validation record:** host tests, Arduino IDE Verify, firmware upload/hash verification and user-confirmed physical tests are complete for PR #52. The source still has the documented synchronous compatibility adapter. A controlled unavailable-AP test and a physical driver-managed disconnect/reconnect test are not separately recorded here. Compile-time program/global memory is 1,168,551 bytes / 97,476 bytes; no new on-device free-heap, largest-block or PSRAM snapshot was supplied.

## 10. Test record

For each extraction PR, record:

| Field | Value |
|---|---|
| Branch / commit | |
| Board FQBN / core | |
| Demo or live mode | |
| Hardware / power / network conditions | |
| Checks run | |
| Checks passed / failed | |
| Memory before / after | |
| Timing observations | |
| Known limitations | |
| Reviewer / date | |

Only mark a check as passed when the procedure has actually been performed on the stated firmware revision and hardware. Static code inspection is useful evidence, but it is not a substitute for physical validation.


## Phase 2 — WeatherApp non-blocking startup/refresh slice (PR #53)

**Branch:** `phase2/02-nonblocking-weather-startup`  
**Status:** Firmware, upload/boot and physical regression passed (user-confirmed 2026-11-25). PR #53 is merged at `7650072bc0ab4e778f97e05519ec475e8f33fba4`.

- [x] Replace the synchronous Weather startup wait with explicit `WeatherApp` states: connection, location, current weather, forecast, asset preparation and ready.
- [x] Keep `ConnectivityManager.update(millis())` in the platform loop and keep Weather input/time hooks running while association is pending.
- [x] Reuse the state-driven connection wait for periodic refresh; only start one connection attempt for a refresh.
- [x] Remove the sketch-level `connectWiFi()` helper and confirm current/forecast fetch adapters no longer start or wait for Wi-Fi association.
- [x] Preserve configured-location fallback on failed association; do not start an additional IP-geolocation request when there is no network.
- [x] Strict C++11 WeatherApp state-machine host harness passed with `-Wall -Wextra -Werror -pedantic`. Coverage includes pending and successful association, offline fallback, sequential first load, refresh re-association, Forecast view asset skipping and stale Weather rendering.
- [x] Arduino IDE Verify using ESP32 core 3.3.12 / esptool 5.3.1 and FQBN `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`.
- [x] Upload/boot on the Waveshare ESP32-S3 Touch LCD 2. Bootloader and partition table were verified; boot-app and application writes reported `Hash of data verified`, followed by a hard reset via RTS.
- [x] Live startup: input remains serviced while Wi-Fi association is pending and the 20-second timeout progresses to fallback without an association wait in the application path.
- [x] Confirm location, current-weather and forecast loading after successful association.
- [x] Controlled unavailable-AP test: timeout/fallback and unavailable Weather presentation passed.
- [x] Disconnect/reconnect regression: driver-managed background recovery is observed and the next periodic Weather refresh follows the connection state.
- [x] Confirm Weather/Forecast, List/Graph, touch, gesture, scrolling, graph interaction and tab transitions remain unchanged; user confirmed all physical tests passed.

**Build footprint (2026-11-25):** 1,169,075 bytes program storage (37% of the 3,145,728-byte application partition); 97,492 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,188 bytes. The uploaded application image was 1,171,456 bytes. These are compile-time/build and image-size figures, not runtime heap measurements.

- [ ] Record runtime internal free heap/largest block and PSRAM separately from compile-time footprint. This remains a separate memory-profile measurement, not an outstanding firmware or physical-regression gate.

**Scope limitation:** Wi-Fi association is now state-driven and does not block the WeatherApp call stack. A due TimeService/TimeAPI request, LocationService geolocation, current/forecast HTTP/TLS requests and icon asset downloads remain synchronous within their individual hooks/stages; input processing is delayed while one of those operations is executing. This slice does not claim a fully asynchronous networking stack.


## Phase 2 — versioned Wi-Fi profile storage (merged PR #54)

**Merge:** `4ebd4a5469f20677ee8759fc1bc3f2dae531be2b` into `main`  
**Status:** Implementation, host validation and physical connectivity validation passed. All five inline review threads were answered and resolved. Both strict C++11 host suites passed again after the final automated-review fixes; the latest uploaded firmware after those fixes booted and reported the saved preferred profile loaded.

- [x] Add a platform-independent `WiFiProfileStore` with a fixed maximum of five profiles, a versioned binary schema and CRC32 validation.
- [x] Support preferred-profile selection, duplicate-SSID credential replacement, bounded profile capacity, forget semantics and open-network credentials.
- [x] Add the ESP32 Preferences/NVS adapter using one versioned blob key.
- [x] Import the legacy `secrets.h` network only when the NVS profile key is absent; do not overwrite corrupt/unsupported records or repopulate a valid empty store.
- [x] Copy the selected credentials to a device-lifetime RAM object before configuring the backend, preserving the borrowed-pointer lifetime.
- [x] Add strict C++11 host suites for profile lifecycle/format validation and the Preferences adapter: `sh scripts/test-wifi-profile-store.sh`.
- [x] Run `sh scripts/test-wifi-profile-store.sh` before the review fixes; both strict C++11 suites passed.
- [x] **Final post-review rerun:** the user reran `sh scripts/test-wifi-profile-store.sh` on the latest PR head after the read-only Preferences, oversized-read and host-stub key-bound changes. Both `WiFiProfileStore tests passed.` and `PreferencesWiFiProfileStorage tests passed.` were reported.
- [x] Arduino IDE Verify on the pre-review-hardening implementation revision using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN and ESP32 core 3.3.12; the tested build reported 1,172,523 bytes program storage (37%) and 98,092 bytes global dynamic memory (29%), leaving 229,588 bytes.
- [x] Latest review-fixed firmware was uploaded and booted; startup reported `[WIFI] Loaded the saved preferred network profile.` No new program/global-memory footprint figures were supplied for this final revision.
- [x] Upload/boot on the Waveshare ESP32-S3 Touch LCD 2; bootloader, partition table, boot-app and application writes completed with hash verification, followed by hard reset.
- [x] First-boot migration: the device booted and connected using the one network/password previously held in `secrets.h`; the migration was followed by a subsequent reset/reconnect.
- [x] Existing NVS profile: startup logged `[WIFI] Loaded the saved preferred network profile.`
- [ ] Empty profile store: device UI does not yet expose a forget-last-profile action. The store's valid-empty behaviour is covered by the host suite; no compile-time fallback is restored for an intentionally empty loaded store.
- [ ] Corrupt/unsupported profile blob: not injected into live device NVS; store tests cover rejection and preservation, and code uses the compile-time fallback on unavailable/corrupt data.
- [x] Verify secured-network association and reconnect after initial association. Open-network association remains untested on hardware; open-profile persistence/validation is covered by host tests.
- [x] Confirm all existing Weather/Forecast, touch, scroll, graph, time and location behaviour remains intact; user confirmed all existing interactions were preserved.
- [x] **NVS source-isolation proof:** temporarily replaced the compiled `secrets.h` SSID/password with deliberately invalid values, uploaded without erasing flash, and observed the saved-profile startup message followed by successful Google Wi-Fi positioning and OpenWeather reverse geocoding. This demonstrated live network access using the NVS profile rather than the compile-time fallback.
- [x] Restored the original local `secrets.h` and uploaded the normal firmware again.
- [x] Repeat the host runner after the final review-fix commits; both suites passed.
- [x] Confirm latest firmware startup after review fixes; device reported `[WIFI] Loaded the saved preferred network profile.`

**Security limitation:** the code does not enable NVS encryption or ESP32 flash encryption. Credential confidentiality at rest depends on the board's flash-encryption configuration. No profile passwords should appear in logs, diagnostics or PR descriptions.

**Review follow-up:** all five inline review threads covering four distinct code/test requests were answered and resolved. Oversized Preferences reads now return failure, Preferences opens read-only for reads, and the test stub checks key lengths before copying in `getBytes()` and `putBytes()`. The final post-review host suites passed and the latest device startup confirmed the saved preferred profile was loaded. PR #54 is merged into `main`.

**Scope boundary:** this slice provides the persistence and credential-lifetime foundation only. Network scanning and selection/password-entry UI were added in merged PR #55; manager-owned retry/backoff and saved-profile availability refresh were added in merged PR #56. Autonomous roaming remains intentionally out of scope.

## Phase 2 — manager-owned retry and saved-profile availability (merged PR #56)

**Merge:** `32a9e3908b5af96759590c94cd8a3a123a1ac223` into `main`  
**Status:** Strict C++11 host validation, Arduino Verify/upload and full physical regression passed (user-confirmed 2026-11-25).

- [x] `sh scripts/test-connectivity-manager.sh` — retry budget, timeout/backoff, link-loss recovery, driver reconnect while waiting, explicit-disconnect cancellation and scan deferral.
- [x] `sh scripts/test-wifi-availability-refresh-policy.sh` — immediate entry scan, 30-second visible refresh, 5-second failed-scan retry, no overlap, screen visibility, connection-edge refresh and rollover.
- [x] `sh scripts/test-wifi-availability-snapshot.sh` — UNKNOWN before first result, retain last successful snapshot during scanning/failure, replace on success, empty successful scan and reset.
- [x] Arduino IDE Verify on Waveshare ESP32-S3 16 MB / OPI PSRAM, ESP32 core 3.3.12 / esptool 5.3.1.
- [x] Build footprint: 1,202,271 bytes program storage (38%); 100,740 bytes global dynamic memory (30%); 226,940 bytes remaining.
- [x] Upload: application image hash verified; board hard-reset via RTS.
- [x] Physical regression: user confirmed full hardware test pass, including retry/recovery, pending-association responsiveness, unavailable-AP fallback, saved-profile availability updates during refresh and preservation of existing Weather/Forecast/List/Graph/touch/scroll/gesture/transition interactions.
- [x] Confirm saved-profile badges retain AVAILABLE/UNAVAILABLE while a background scan is running or fails; update only when a successful scan completes. No CHECKING state is displayed.

Runtime internal free-heap/largest-block and PSRAM profiling remains a separate measurement and is not inferred from the program/global-memory figures.

## Phase 2 — Google Wi-Fi geolocation scan capability (PR #57; open)

**Branch:** `phase2/06-wifi-geolocation-scan-capability`  
**PR:** [#57 — Extract Google Wi-Fi geolocation scan capability](https://github.com/mdrmx/esp32-gadget/pull/57)  
**Status:** Implementation, final strict C++11 scanner test, Arduino Verify/upload and general physical regression passed on 2026-11-26. Google → IP → configured-coordinate API-failure fault injection is deliberately deferred by user decision; those branches remain unverified and are non-blocking for PR #57.

- [x] Extract the neutral BSSID/RSSI/channel observation and backend contract into `WiFiGeolocationScanner.h`.
- [x] Move BSSID eligibility, reserved/zero MAC rejection, RSSI bounds, de-duplication and strongest-15 descending ranking into the platform-neutral scanner.
- [x] Add `Esp32WiFiGeolocationScanBackend.h` for the existing passive synchronous ESP32 scan and scan-buffer lifecycle.
- [x] Inject the scanner into `LocationService`; confirm the service no longer includes `WiFi.h` or calls `WiFi.status()`, `WiFi.scanNetworks()`, `WiFi.BSSID()`, `WiFi.RSSI()`, `WiFi.channel()` or `WiFi.scanDelete()`.
- [x] Preserve the Google request payload, two-access-point minimum and Google → IP → configured-coordinate fallback order.
- [x] Rerun `sh scripts/test-wifi-geolocation-scanner.sh` after the final in-place workspace-buffer refinement with `-std=c++11 -Wall -Wextra -Werror -pedantic`; user confirmed `WiFiGeolocationScanner tests passed.` on 2026-11-26.
- [x] Arduino IDE Verify using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN, ESP32 core 3.3.12 / esptool 5.3.1.
- [x] Build footprint: 1,203,379 bytes program storage (38%); 100,748 bytes global dynamic memory (30%); 226,932 bytes remaining.
- [x] Upload/hash verification: bootloader, partition table, boot-app and application image all reported `Hash of data verified`; board hard-reset via RTS.
- [x] General physical regression: user confirmed the tests passed on 2026-11-26.
- [x] The user-confirmed physical regression passed on the final scan-extraction firmware; the Google Wi-Fi scan path remains in normal use.
- [ ] **Deferred — non-blocking by user decision:** fault-inject insufficient/failed Google scans to exercise IP geolocation, then fault-inject IP failure to exercise configured coordinates. No device fault-injection mechanism is currently available; these branches remain unverified and are not a merge requirement.

**Validation boundary:** scanner unit tests, firmware Verify/upload and general physical regression passed. Google/IP API-failure fault injection is deliberately deferred by user decision, remains unverified and is non-blocking for PR #57. The existing Google → IP → configured-coordinate order remains in the code. A deterministic provider-result test seam may be added later if useful, but is not required for this change.

**Known constraint:** this extraction preserves the current synchronous passive scan and synchronous HTTP/TLS requests. It does not yet make LocationService non-blocking or replace the Wi-Fi-specific HTTP transport.

## PR #80 — GNSS metadata and source arbitration — merged and device-validated (2026-12-17 to 2026-12-18)

**Branch:** `phase7/04-gnss-metadata-freshness-arbitration`  
**PR:** [#80 — Add GNSS metadata and stale-source arbitration](https://github.com/mdrmx/esp32-gadget/pull/80)  
**Status:** PR #80 is merged. The 16-stage strict C++11 host workflow passed. Subsequent integrated firmware logs also demonstrated source arbitration on the Waveshare device.

### User-confirmed integrated outdoor result

- [x] GNSS selected coordinate: `53.528735, -2.267590`; user independently checked it against actual position and reported approximately 2–3 m agreement.
- [x] GGA quality 1 with six satellites; a subsequent GSA observation reported fix type 3 (3D) with six satellites.
- [x] DOP with the 3D status: PDOP 3.30, HDOP 2.00, VDOP 2.62. These are not metre-based accuracy values.
- [x] Google Wi-Fi returned candidate `53.528716, -2.267614`, with an API-reported accuracy radius of approximately 20 m; the candidate was rejected while fresh GNSS remained preferred.
- [x] Google candidate reverse geocode returned `Bury`; exact-fix identity guard ignored that name because the candidate was no longer selected.
- [x] Coordinate separation between GNSS and Google Wi-Fi results was approximately 2.6 m. This is a consistency check, not a claim that either solution has 2.6 m absolute accuracy.

### P4 device validation — source arbitration round trip

- [x] Compile, upload and boot the integrated P5 firmware containing the merged P4 source policy; flash hash verification succeeded in the supplied Arduino/esptool output.
- [x] Initial no-fix startup selected Google Wi-Fi from the configured fallback, with a successful scan and provider-reported accuracy radius.
- [x] A subsequent coherent GNSS fix displaced the selected Google Wi-Fi location.
- [x] When that GNSS snapshot became stale, a new Google Wi-Fi candidate was accepted and selected. The supplied log demonstrates stale-snapshot fallback; it does not include an explicit receiver no-fix status immediately before this final transition.
- [x] Receiver metadata logs showed no-fix/2D observations in the indoor runs and a later GGA quality 1 / GSA type 3 observation; GGA and GSA are independent timestamps and should not be treated as one epoch.
- [ ] Run a longer repeated-lookup soak and compare worker stack, internal free heap, largest block and PSRAM to the single-run observations in [GNSS Hardware Validation](GNSS_HARDWARE_VALIDATION.md).

### Indoor observation

The subsequent indoor receiver logs showed GGA quality 0/1, GSA fix type 1/2/3, three to four satellites and wide DOP variation (PDOP approximately 4.45–50.45; HDOP 2.91–50.44; VDOP 1.00–3.97). This confirms intermittent acquisition and poor/variable indoor geometry, not reliable indoor positional accuracy. The user's report of a more specific Weather place name is recorded as an application observation; the log does not independently establish the accepted reverse-geocoding source.

## P5 — GNSS tracking-demand integration (merged PR #81)

**PR:** [#81 — Connect GNSS tracking sessions to filtered sample stream](https://github.com/mdrmx/esp32-gadget/pull/81), merged at `564b74cc7ea387b3ae802ff6383a2e2c6454fe59`.  
**Scope:** connect P2 tracking-session demand to a separate session-scoped GNSS sample stream. The shared location snapshot and Serial1 UART ingestion remain continuous because the WPI430 has no wired power-enable control.

### Host validation

- [x] Add `LocationTrackingPublisher` as a platform-neutral strict-C++11 service.
- [x] Publish the first available fresh GNSS fix immediately after tracking demand becomes active.
- [x] Apply the merged minimum update interval and minimum movement threshold to subsequent samples. Movement is measured from the last emitted sample so small movements accumulate.
- [x] Reject stale GNSS and non-GNSS network candidates as tracking samples.
- [x] Clear/deactivate the tracking stream when the final session is released.
- [x] Test session aggregation and relaxation after stopping one of multiple sessions.
- [x] Verify a fix seen just before the interval expires is reconsidered without waiting for another receiver epoch.
- [x] Verify `hasFreshSample(nowMs)` remains true for a stationary session while fresh GNSS input continues, even when the last emitted sample is older than the GNSS freshness window.
- [x] Verify stale/lost GNSS makes the stream unavailable and a nearby reacquired fix immediately republishes despite interval/movement thresholds.
- [x] Verify stop/restart resets the publisher both with and without an intervening inactive update, using the demand manager's lifetime generation.
- [x] Verify a fix rejected by the movement threshold remains eligible when a new tracking session tightens the merged threshold, without requiring another GNSS epoch.
- [x] Verify short latitude deltas are subtracted before radians conversion and longitude deltas are wrapped correctly across the antimeridian.
- [x] Add `sh scripts/test-location-tracking-publisher.sh` to the Phase 4 strict C++11 workflow and extend the demand-manager suite for generation transitions.
- [x] First review-fix validation: the strict C++11 workflow passed all 17 stages (run [50160900813](https://github.com/mdrmx/esp32-gadget/actions/runs/50160900813)).
- [x] Additional review validation: interval-boundary duplicate suppression, stale-gap detection without intermediate publisher polling, movement-threshold-change reconsideration, short-latitude precision and antimeridian-crossing regressions all pass; the final 17-stage workflow passed on the merged head (run [50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268)).

### Historical P5 device-validation checklist — remaining quantitative items optional

**Historical dependency note:** PR #82 introduced Maps as the first tracking consumer; PRs #83–#84 subsequently completed the raster basemap and interactive viewport. The user has confirmed the complete Maps MVP hardware validation, recorded in [Maps raster-tile MVP](MAPS_RASTER_MVP.md) and the [GNSS hardware validation record](GNSS_HARDWARE_VALIDATION.md). The checks below are optional quantitative profiling of the tracking policy and session lifecycle, not outstanding MVP acceptance requirements.

The following are optional follow-ups if measured tracking-policy evidence is later required:

- [ ] Capture diagnostics to quantify the configured 1,000 ms update interval and 5 m movement threshold under controlled movement.
- [ ] Exercise multiple simultaneous sessions with different intervals/thresholds and record aggregation/relaxation behaviour on hardware.
- [ ] Exercise explicit Stop, final-session release, suspend/resume and GNSS loss/reacquisition with a diagnostic capture.
- [ ] Run a longer tracking soak and compare internal heap, largest free block, PSRAM and worker stack against the recorded baseline.

The user has already confirmed the Maps MVP's outdoor follow/recenter and extended-runtime hardware checks. The WPI430 has no wired power-enable line, so no receiver power cycling or UART pause is expected. These optional measurements must not be represented as unverified Maps MVP acceptance blockers.


## PR #82 — Maps application as the first GNSS tracking consumer (merged 2026-12-18)

**Branch:** `phase7/06-maps-application-foundation`  
**PR:** [#82 — Add Maps app as the GNSS tracking consumer](https://github.com/mdrmx/esp32-gadget/pull/82)  
**Status:** Merged into `main` at `315ceb5bea7fff7c98b7a31873aaeb162cb1b7c9`; all 18 strict C++11 host workflow stages passed before merge in [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601). All 11 inline review threads were resolved.

### Host validation

- [x] Register Maps under the existing launcher ID `map`.
- [x] Consume `LocationSnapshotStore` and `LocationTrackingPublisher` through platform-owned references; no app-level UART/NMEA or HTTP access.
- [x] Start a Balanced tracking session only on explicit Start tap, with 1,000 ms update interval and 5 m minimum movement.
- [x] Stop the session on explicit Stop and release it when Maps is suspended; resume starts with tracking stopped.
- [x] Test provider-unavailable reporting, tap-versus-drag handling, first-sample visibility and tracking freshness expiry.
- [x] Run the 18-stage strict C++11 workflow, including the new Maps app suite.
- [x] Make the lack of a basemap explicit; tile/routing/geocoding provider choice is not silently assumed.

### Physical Maps smoke validation

- [x] User confirms the Maps Start Tracking control responds on the Waveshare device.
- [x] In-car smoke test: live coordinates updated in real time and followed vehicle movement.
- [ ] Extended regression (optional follow-up): measure the configured 1 s interval and 5 m movement threshold with diagnostic capture.
- [ ] Extended regression (optional follow-up): exercise stationary behaviour, explicit Stop/final-session release, suspend/resume and GNSS loss/reacquisition.

No Serial Monitor line is expected when Start is pressed: the Maps button handler currently starts the tracking session and updates the UI without emitting diagnostic Serial output. The drive test was not logged, so it does not establish measured interval/threshold compliance.

The PR does not add basemap tiles, address search, routing, geocoding or offline caching. Those remain separate data-provider and rendering decisions.


### Maps rendering and input review fixes

- [x] Initial Maps entry/resume uses the existing full-screen tab-transition staging canvas and one full-frame flush.
- [x] Location/GNSS/tracking changes compare displayed values rather than snapshot revisions; unchanged NMEA metadata timestamps cause no redraw.
- [x] Changed location, GNSS status, tracking and control rows are repainted independently; incremental output is composed in the staging canvas and transferred as one dirty bounding rectangle.
- [x] Preserve a direct-render fallback when the tab-transition canvas/framebuffer is unavailable.
- [x] Recompose the platform-owned clock/Wi-Fi header in the staging canvas before incremental frame transfers so its backing frame remains coherent.
- [x] Move the Start/Stop control fully above the y=216 bottom-edge gesture band (hitbox y=178–211).
- [x] Include final UP coordinates in the 12 px tap-slop check; DOWN at (160,210) followed directly by UP at (180,210) does not toggle tracking.
- [x] Verify a visible coordinate/GNSS status change repaints only its dirty area, while a revision/timestamp change with identical displayed values causes no draw callback.
- [x] Full 18-stage strict C++11 workflow passes on the final code/test head: [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601).
- [x] User-confirmed physical Maps Start control and in-car live-coordinate smoke test pass. The in-car observation was not logged; additional incremental-rendering/flicker inspection is an optional extended regression.


### Final PR #82 Maps redraw regression

- [x] Maps displays FRESH/STALE rather than a ticking location-age counter; advancing time without a visible state change does not trigger an app draw.
- [x] A GNSS metadata revision with identical displayed values does not call either full or incremental drawing.
- [x] Coordinates that format differently at five decimals generate a dirty location-region update.
- [x] Display comparison uses the renderer's exact `snprintf` formats for coordinates (`%.5f`), provider radius (`%.0f`) and PDOP (`%.1f`).
- [x] Regressions cover signed-zero coordinate changes and halfway-rounding cases for coordinates, provider radius and PDOP.
- [x] The final pre-merge PR head passed all 18 strict C++11 workflow stages in [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601).
- [ ] Optional extended regression: visually inspect the Waveshare display during GNSS polling for flicker or incremental-render artefacts.
