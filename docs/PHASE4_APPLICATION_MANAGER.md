# Phase 4 — Application Manager and lifecycle

**Status:** Lifecycle manager PR #62, launcher PR #63, platform clock PR #64, Weather identity/layout PR #65 and launcher catalogue PR #66 are merged into `main`. PR #66 merge commit is `069adcbf32fae9141d92bcf32b686a5c8ad0257e`. P1 platform location is implemented in source on `phase4/05-platform-location-coordinator`: shared snapshot, ESP32 worker, main-loop publication and Weather snapshot consumption. User-reported P1 host checks on 2026-11-30 passed for location snapshot, Weather app asset preparation, launcher renderer, bottom-edge swipe and ApplicationManager (after its fixture was aligned with the current snapshot hooks/state). The user also confirmed Waveshare hardware validation passes: background location acquisition does not freeze the UI, and Weather skips its location-wait stage when a usable snapshot is available. Connectivity/scanner host suites, detailed worker-memory measurements and explicit slow/failure-provider interaction coverage remain outstanding. Weather is still the only registered application; Map remains an inert catalogue placeholder.
**Base:** PR #62 merge `bf4e0120d3be330f5b4113aa5e80bb3ff3eb9f14`; launcher PR #63 merge `0af82bf94d2419f8d59be9aecb1d13f67e5d10c`.  
**Goal:** Give the platform one bounded, transport- and hardware-neutral way to register, start, update, switch and stop applications.

## Ownership

- `Application` (`src/apps/Application.h`) is the small lifecycle contract: stable id, `begin()`, `update()` and `end()`.
- `ApplicationManager` (`src/apps/ApplicationManager.h`) stores non-owning application pointers in a fixed-capacity array of four entries. It performs no heap allocation and does not own or initialise display, touch, connectivity, location, time or storage services.
- The sketch remains the composition root. It constructs platform services and application instances, configures each application's borrowed callbacks, registers applications and starts the initial app.
- `ApplicationLauncherController` coordinates launcher open/select/return lifecycle through the manager; it owns no application instances or platform services. The visible launcher has no BACK control; the previously active app is resumed by selecting its icon again. `ApplicationLauncherRenderer` owns a fixed visual catalogue that is independent of manager registration, while touch selection is limited to catalogue IDs that are actually registered.
- `WeatherApp` implements `Application`. Its state machine still owns Weather startup/refresh sequencing; Weather-specific data, view state and rendering stay in their existing modules.

## Lifecycle semantics

1. `registerApplication()` rejects empty/null ids, duplicate ids and registrations beyond the fixed capacity. Registration does not transfer ownership.
2. `start(id)` starts an application only when none is active. Re-requesting the active id is idempotent; attempting to start a different id requires `switchTo()`.
3. `update()` advances only the active application's `update()`. With no active app it is a no-op.
4. `switchTo(id)` validates the destination before stopping the current app. It calls the outgoing app's `end()`, then the destination's `begin()`. If destination startup fails, the manager attempts to restart the previous app. If restoration also fails, no app is active.
5. `stopActive()` ends app-owned update work but leaves all platform-owned services alive. Individual apps may retain state across this inactive interval and resume it in `begin()`.

An application implementation must leave itself inactive when `begin()` returns false. Registered application objects and platform services must outlive the manager's registrations.

## Launcher visual catalogue — merged PR #66

PR #66 merged into `main` at `069adcbf32fae9141d92bcf32b686a5c8ad0257e`. It keeps the launcher artwork separate from application lifecycle registration:

- The fixed six-tile, three-column/two-row catalogue shows Weather plus Map, NFC, Plant, Remote and Smart Home.
- The five supplied 64×64 PNGs remain in `src/ui/icons/` and are also embedded as flash-resident byte arrays in `LauncherPngAssets.h` for firmware use. The Smart Home source is `smart-home.png` (replacing the earlier `smart-home-icon.png`), and the superseded source file has been removed from this branch. At draw time each RGBA source is reduced to a centred 36×36 footprint with bilinear interpolation in RGB565 channel space after alpha blending against the paper background. This avoids depending on a filesystem or SD card.
- Launcher PNGs are decoded with the existing `weatherPngDecoder` instance via `openFLASH()`; no second PNG decoder workspace or application registration is added.
- Weather remains the only registered app in this slice. The other five tiles are artwork-only and taps on them are ignored. A future app can become selectable by registering its corresponding stable ID (`map`, `nfc`, `plant`, `remote` or `smart-home`).
- The final strict C++11 launcher renderer host test passed on the PR branch (`ApplicationLauncherRenderer tests passed.`). Arduino Verify/upload and physical appearance regression for PR #66 were not recorded as completed at merge and remain a device-validation follow-up.

This is a presentation/catalogue preparation step only; it does not yet validate switching between multiple registered applications.

## Weather integration

- Setup builds the existing `WeatherApp::Hooks`, binds them once with `configure()`, registers Weather and starts it through the manager.
- The device loop continues to update platform connectivity and Wi-Fi settings before calling `ApplicationManager::update()`.
- Touch sampling now runs at platform-loop level before manager updates. Launcher input therefore remains available when the launcher has stopped the active app; Weather-specific gesture handling is dispatched only while `weather` is active.
- Weather retains connection/current-weather/forecast/asset/render sequencing. Its hooks receive a `const LocationSnapshotStore*` pointing to the platform-owned shared snapshot, and `sharedLocationSnapshot()` exposes that read-only interface. The `locationAcquisitionComplete` hook only gates Weather's data HTTP stage until the first provider workflow completes; Weather never triggers a scan or geolocation HTTP request. The configured fallback remains in the snapshot during acquisition and is used if providers fail.
- On `end()`, Weather becomes inactive and no longer processes Weather input or refresh work. It retains its current state-machine stage, last-refresh timestamp, fetched data and platform hook bindings, so re-entry resumes the same instance without rebuilding shared services. Time synchronisation and shared-header clock redraw are platform-loop responsibilities and continue while no app is active.
- Weather observes the platform-owned connection state; it does not start Wi-Fi association. The launcher starts the saved preferred profile at boot and `ConnectivityManager` advances/retries it from the platform loop, independently of which app is selected. Weather waits for the shared connection when starting and keeps cached data visible during offline resume/refresh paths. `WeatherDataService`, `WeatherViewState` and `WeatherAssetCache` remain platform-composed objects and are not destroyed by an app switch.

## Weather app identity and Current Conditions layout refinement — merged PR #65

- The shared header identifies the active application rather than the resolved weather location. The Weather app displays `Weather`; the clock and Wi-Fi indicator retain their shared-header positions.
- The resolved location remains visible as a title within Current Conditions, directly below the header. Current and feels-like temperature strings use the same space-separated Celsius unit format (for example, `18.2 C` and `Feels: 17.5 C`). The user confirmed `sh scripts/test-weather-conditions-renderer.sh` passes after the formatting and centred-x expectation updates (2026-11-27).
- Current Conditions uses a two-column composition: the left side contains the location heading followed by the provider icon, condition description, temperature and feels-like temperature in a vertical stack; the right side retains the existing three-visible-card metric viewport and its eight metric records.
- The metric cards now render every value at the same size-2 font and keep labels at size 1. Value baselines are consistent for complete and clipped cards. Card order is Rain Chance, Wind, UV Index, then Humidity, Pressure, Cloud Cover, Visibility and Rain (1H). `WeatherMetricCatalog` owns stable metric identities, labels and card order; live values remain formatted by the Weather sketch. Wind speed drops its decimal precision at 100 km/h and above so the uniform value size fits the card width. The focused strict C++11 runners are `sh scripts/test-weather-metric-card-renderer.sh`, `sh scripts/test-weather-metrics-viewport-renderer.sh` and `sh scripts/test-weather-metric-catalog.sh`. The user confirmed all three runners passed on 2026-11-27.
- The Forecast List viewport now starts at screen y=72, immediately below the List/Graph selector's reserved control area, and ends at y=216. Its canvas is positioned at the same origin and reduced to 144 px high. The first row remains at its original screen position (y=72), and the existing clipped-card animation is retained: a card can be partially visible at the viewport edge as it moves, but nothing is drawn above y=72 and the card is skipped once it has moved completely out of view. The canvas flush therefore never touches the selector, so it cannot erase the selector border or selected segment during scroll/snap redraws. Graph rendering uses an inverse 8 px canvas-origin offset to preserve its previous on-screen plot coordinates.
- Forecast List condition icons remain at their original compact vector size. Graph uses the same vector primitives at 120% scale, positioned 4 px lower and centred over each hourly point; neither view has raster backing or transparent bitmap padding. The graph now fits seven hourly points at 46 px spacing across the 320 px display, with matching 22 px outer edge padding (previously eight at 40 px), removes the middle horizontal gridline, and draws the temperature curve with a two-pixel stroke. The eighth forecast record remains a neighbouring sample for vertical-scale continuity, not a displayed hour. The Current Conditions provider PNG already uses its alpha-bound crop path.
- The metrics viewport begins at y=39 and retains its 177 px height, 54 px card height, 59 px row step, canvas-backed redraw and touch-scroll boundaries. The 2× provider icon is scanned for visible alpha bounds before rendering; transparent canvas padding is cropped away, then the crop is proportionally scaled and centred within a 70×70 px footprint. The scan uses PNGdec's alpha mask (threshold 24) and a second decode draws the crop with transparent pixels blended to the paper background. Truecolour/grayscale colour-key transparency is handled explicitly. All masks and line buffers are fixed-size stack arrays; no full-image or heap buffer is added. The icon starts at y=66 and the description at y=142. Temperature and feels-like positions are calculated from the actual rendered text heights, keeping a consistent 4 px gap between the description and temperature and between the two temperature lines, whether the description occupies one or two lines.
- The Weather and header renderer host tests have been updated for app-title and new content positioning. The metric-card, metrics-viewport, metric-catalog, selector, Forecast List viewport and Forecast Graph strict C++11 host suites are user-confirmed passing (2026-11-27). The user also confirms the latest Waveshare hardware regression passes. The Forecast Graph runner passes after correcting its negative-elastic-scroll expectation: at -20 px, the seventh point moves beyond the right plot edge, leaving six visible label triplets (18 prints). The launcher host test result recorded above predates the six-tile catalogue change and must be rerun on `phase4/04-launcher-icon-catalog`; the Forecast List item renderer test status has not been separately reported. PR #65 review feedback also standardised the space before `C` in feels-like readings and updated the `WeatherConditionsRenderer` test fixtures/assertions. The added character moves the centred feels-like string's left edge from x=60 to x=57; the user confirmed the corresponding host runner passes after this expectation update. No renderer positioning constants changed.

## Application launcher slice

- A quick upward swipe that starts within the centred 64 px-wide band of the bottom 24 px opens the platform launcher. On the 320 px-wide panel the activation band is x=128–191. The swipe must travel at least 52 px upward, stay within 40 px horizontal drift and complete within 650 ms. Touches starting elsewhere along the bottom edge are not claimed by this gesture, so metric-card/list interactions remain available. There is no launcher button in the header.
- The launcher presents a fixed six-icon catalogue in a three-column, two-row grid on the 320×240 display. Tiles are 68 px rounded squares with paper-coloured fill and a dark-ink outline, positioned at x=38, 126 and 214 and y=60 and 148. There are no app-id, OPEN, LAST USED or SELECT AN APP labels, and no BACK button. Weather retains its original 32×32 one-bit monochrome PROGMEM bitmap. Map, NFC, Plant, Remote and Smart Home use their supplied 64×64 RGBA PNG source artwork, downsampled to a centred 36×36 footprint with bilinear interpolation after alpha blending against the paper background; the source PNG files remain in `src/ui/icons/`, with flash-resident copies in `LauncherPngAssets.h` decoded via the existing PNGdec instance. The launcher catalogue is separate from `ApplicationManager`: tiles are displayed regardless of registration, but only the tile whose stable ID is registered is selectable. Currently Weather is the only registered application, so the five new tiles are inert placeholders. The shared clock and live Wi-Fi signal indicator remain visible and continue updating while the launcher is open.
- Opening the launcher records the previous app id and calls `stopActive()`; platform display, touch, connectivity, location, time and storage services remain alive.
- Selecting a tile starts that registered app through `switchTo()`. To resume the previously active app, select its icon again; the launcher has no separate BACK control. A failed app start leaves the launcher visible with a brief diagnostic message.
- The same central-band bottom-edge gesture is handled at platform level before app/modal touch processing, so the launcher can be opened from any app or platform screen, including Wi-Fi settings. It only claims contacts that begin inside the central band; ordinary metric-card/list gestures outside that band continue to their app.
- At boot, the launcher is opened with no active application, then the platform starts the saved preferred Wi-Fi profile without waiting. The launcher stays drawn while association/retry proceeds; the header signal icon changes from disconnected to connected/strength as the manager reports the link. The launcher presents only app icons and optional failure feedback; it does not show a BACK button or selection prompt.
- The platform loop calls `maybeSyncTimeFromAPI()` independently of `ApplicationManager::update()`, then refreshes the shared header clock at a one-second cadence. This ensures the boot launcher can obtain valid time while no application is active and keeps the shared clock independent of Weather lifecycle.
- The Wi-Fi header target is dispatched before the launcher's catch-all touch handler, including while the launcher itself is open. This keeps network settings reachable from the boot launcher; once open, the modal owns touch interaction and the central-band swipe returns to the launcher.

## Shared platform location — revised Phase 4 priority

On the pre-P1 main baseline, `weatherAppResolveLocation()` called synchronous `LocationService::resolve()` from WeatherApp's `ResolvingLocation` state. That historical path has been removed on the current feature branch; the platform worker now owns acquisition and the platform loop publishes the shared snapshot.

The implemented P1 slice changes ownership and scheduling:

- The platform keeps one shared latest-known snapshot containing coordinates, source, optional accuracy, observation time, validity/status, optional display name and revision.
- A snapshot read never starts acquisition. Weather reads the snapshot only.
- The platform starts a one-shot acquisition after Wi-Fi connectivity becomes available, regardless of whether the launcher or an app is visible. An offline boot uses the configured fallback immediately and starts acquisition after reconnection.
- The synchronous provider sequence runs in one platform-owned low-priority worker, not on the UI/main-loop task. The worker posts bounded fixed-size messages; only the platform loop publishes them.
- Coordinate fixes are published before optional reverse geocoding. The worker waits for a main-loop acknowledgement of snapshot publication before it starts the reverse lookup; a later place-name result updates only the display name and snapshot revision.
- The worker and Wi-Fi settings scanner must not perform Wi-Fi scans concurrently. No worker code may draw, mutate Weather state or call application callbacks.
- A later Maps consumer will request an explicit active-tracking session. The platform will own provider activation, cadence, arbitration and release. The current baseline has no GNSS provider integrated, so Wi-Fi/IP geolocation is not live tracking.

The implementation is staged as P1 shared snapshot/background one-shot, P2 bounded tracking-session manager, P3 GNSS provider, then P4 Maps integration. P1 is implemented in source on `phase4/05-platform-location-coordinator`, with validation pending; its contract and test/device gates are recorded in [PHASE4_LOCATION_COORDINATION.md](PHASE4_LOCATION_COORDINATION.md).

## P1 platform location — implementation on feature branch

The current main baseline's Weather-triggered synchronous resolver has been replaced on `phase4/05-platform-location-coordinator` by a platform-owned one-shot flow.

- `LocationSnapshotStore` is the shared fixed-size snapshot. It distinguishes configured fallback from Google Wi-Fi, IP and future GNSS sources, tracks optional accuracy, fix time, place name, status and revision, and retains a last-known measured fix after a failed refresh.
- `Esp32LocationLookupWorker` runs the sequential existing provider workflow on a low-priority core-0 FreeRTOS task. Request/result/acknowledgement queues are bounded; results are fixed-size records. The worker sends coordinates to the loop and blocks until the loop acknowledges snapshot publication before optional reverse geocoding.
- The platform loop starts the initial acquisition after connectivity is available, independent of launcher/app selection, and publishes the returned records. Wi-Fi settings scans and the Google location scan are mutually exclusive; ConnectivityManager association retries also defer while the worker owns the interface. The worker waits for a main-loop acknowledgement after coordinate publication before it begins reverse geocoding. TimeAPI defers while the worker owns synchronous HTTPS; later retries or stale-fix refreshes run only while no application is active, avoiding concurrent HTTP use with Weather.
- Weather no longer invokes a location resolver. It receives the read-only snapshot pointer through `WeatherApp::Hooks` and exposes it through `sharedLocationSnapshot()`. `locationAcquisitionComplete` prevents its HTTP stage overlapping the initial location workflow. The data adapters read measured coordinates from the same shared store. Weather input continues to be processed while the platform lookup is pending.
- The new strict C++11 test source/runner is `tests/host/location_snapshot_test.cpp` / `scripts/test-location-snapshot.sh`; the WeatherApp state test now covers waiting for the shared snapshot without initiating acquisition. The user reported both focused runners passing on 2026-11-30. The same validation also passed the launcher-renderer, bottom-edge-swipe and ApplicationManager suites. The ApplicationManager test initially failed because its fixture retained `Hooks::resolveLocation` and `State::ResolvingLocation`; after the fixture was updated to initialise the shared fallback snapshot, provide `locationAcquisitionComplete` and expect `WaitingForLocation`, the user reran `sh scripts/test-application-manager.sh` and confirmed `ApplicationManager tests passed.` The user also confirmed the physical device path: background location acquisition does not freeze the UI, and Weather skips its location-wait stage once a usable shared fix is available. Connectivity/scanner results and detailed worker memory measurements remain unreported.
- The worker reserves a 16 KB stack and reports its minimum unused stack via `uxTaskGetStackHighWaterMark()` in the completion message (ESP32-S3 value in bytes). Actual stack headroom, free-heap/largest-block/PSRAM effects, build, upload and slow-provider touchscreen responsiveness must be measured on the Waveshare board before merge.

The P1–P4 design and acceptance gates are in [PHASE4_LOCATION_COORDINATION.md](PHASE4_LOCATION_COORDINATION.md). P2 consumer-triggered one-shot request and tracking-session management, P3 GNSS provider integration and P4 Maps registration are not implemented.

## Scope deliberately deferred

- Register and validate a second independent application, then verify launcher use and shared platform services while that app is active.
- Move remaining sketch-owned Weather aliases, presentation state and Weather-specific input fully behind the Weather boundary.
- Define more detailed state preservation and suspend/resume policy for longer-lived apps.
- Register a second app and connect it to its existing visual catalogue entry by stable ID; the current five placeholder entries remain inert until then. Weather retains its original 32×32 monochrome source frame.
- The application manager itself remains synchronous and single-active-app. The location platform service may use one explicitly owned worker task and bounded result queue; apps do not own tasks or parallelise HTTP requests.

## Host validation

Run both strict C++11 host suites:

```sh
sh scripts/test-application-manager.sh
sh scripts/test-application-launcher-renderer.sh
sh scripts/test-bottom-edge-swipe-gesture.sh
sh scripts/test-weather-app-asset-preparation.sh
```

Validation completed on `refinement/phase4-cleanup` (user-confirmed 2026-11-27): `sh scripts/test-application-manager.sh` → `ApplicationManager tests passed.`; `sh scripts/test-weather-app-asset-preparation.sh` → `WeatherApp state and asset preparation tests passed.`; `sh scripts/test-application-launcher-renderer.sh` → `ApplicationLauncherRenderer tests passed.`; `sh scripts/test-bottom-edge-swipe-gesture.sh` → `BottomEdgeSwipeGesture tests passed.`. The expanded coverage includes manager enumeration, launcher-controller selection/restore, cached Weather resume and offline recovery, launcher icon geometry/touch targets, and the bounded bottom-edge swipe recogniser.



## Remaining Phase 4 validation and development

- Validate P1 shared snapshot/background one-shot in host tests, Arduino Verify/upload and on-device responsiveness tests; verify that slow lookup does not block launcher, touch, clock or Weather.
- Add P2 bounded active-tracking sessions, then integrate and validate a GNSS provider in P3.
- Register Maps as the second app in P4 and verify snapshot consumption, tracking-session release and launcher switching.
- Continue moving remaining Weather-specific sketch state and compatibility aliases behind the Weather application boundary.
- Refine state-preservation and suspend/resume policy for longer-lived applications.

## Firmware and device validation

### PR #62 lifecycle baseline (2026-11-26)

- Arduino IDE compile/upload passed using ESP32 core 3.3.12 / esptool 5.3.1 and the Waveshare ESP32-S3 Touch LCD 2 FQBN (`esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`).
- Build footprint: 1,204,579 bytes program storage and 100,788 bytes global dynamic memory; uploaded image hash verified and board hard-reset via RTS.
- The user confirmed the full physical Weather regression passed.

### PR #63 base launcher firmware validation (2026-11-26)

- Arduino IDE Verify/compile and upload passed with the same Waveshare ESP32-S3 FQBN, ESP32 core 3.3.12 and esptool 5.3.1.
- Build footprint: 1,209,815 bytes program storage (38% of the 3,145,728-byte app partition) and 100,868 bytes global dynamic memory (30% of 327,680 bytes), leaving 226,812 bytes.
- The log reports 1,044,480 bytes written (730,023 compressed), successful flash-data hash verification and hard reset via RTS.
- The user confirmed launcher-first boot, background Wi-Fi, central-band swipe, launcher redraw/touch behaviour and Wi-Fi settings access for the base navigation revision.

### Final launcher visual revision — post-merge hardware regression (2026-11-27)

- PR #63 merged into `main` at `0af82bf94d2419f8d59be9aecb1d13f67e5d10c`; source head: `ca6ba974e5e473e91b1c6a0bc7c1b622f0e9e035`.
- The user confirmed the full hardware regression passed for the final icon-grid, shared-header, paper/ink card-outline and four-colour palette revision.
- This confirmation covers the final physical regression, but no separate expanded host-suite output has yet been recorded here. Run the four commands in the Host validation section and append their actual results when available.

### Clock ownership refinement — host and hardware validation (2026-11-27)

- Merged into `main` in [PR #64](https://github.com/mdrmx/esp32-gadget/pull/64) at `c2d2f77ab5590c2cba58c43685c1a109c3c586b2`.
- TimeAPI synchronisation and the one-second shared-header clock refresh are owned by the platform loop, not `WeatherApp::update()`. They continue while the boot launcher is visible and no application is active.
- All four focused strict C++11 host suites listed above passed on the final refinement branch.
- The user confirmed the physical regression passed: cold boot with the launcher left open, cold boot without Wi-Fi followed by online time recovery, repeated launcher/Weather switching, and opening/closing Wi-Fi settings while checking that the clock remains visible and updates.
- The device has no RTC; after a fresh offline boot it cannot display accurate time until TimeAPI synchronisation succeeds. This is the documented design limitation, not a regression.

Independent multi-app switching remains deferred because only Weather is registered. Runtime heap/largest-block/PSRAM profiling remains outstanding.


## Shared visual treatment (2026-11-27)

- Every shared header uses the same paper background as the screen. Clock text and the Wi-Fi glyph are dark ink, with no coloured rectangle behind either indicator. The horizontal header divider is a two-pixel ink rule and is restored by clock/Wi-Fi partial redraws.
- Weather metric cards, hourly list cards, Wi-Fi network rows/fields/buttons and launcher icon tiles use the paper background with a dark-ink outline. Partially clipped Weather/Forecast cards draw the visible outline edges during scrolling.
- All Weather view text, including loading/error status, conditions, metric labels and values, uses the dark ink colour. Forecast list/graph labels use ink as well.
- The List/Graph selector track uses the paper background and ink outline. The selected segment uses the lighter burnt-orange tone (`#F4AE52`); both labels remain ink. The selected segment is inset uniformly by one pixel inside the track: the track is 137×26 px at (179, 41), the List segment is 67×24 px at (180, 42), and the Graph segment is 68×24 px at (247, 42). `ForecastModeSelectorRenderer` derives these dimensions from the track geometry so the outer outline remains evenly visible. The user confirmed the updated selector renderer host test passed on 2026-11-27.
- Graph grid/divider lines and all graph text use ink. The plotted temperature/rain series retain burnt-orange emphasis.

## E-ink-inspired OS palette (2026-11-26)

The shared UI palette is based on the four supplied colours and is applied across the launcher, Weather, Forecast, Wi-Fi settings and status screens:

| Role | Hex | RGB565 | Use |
|---|---|---:|---|
| Paper | `#FEF3E2` | `0xFF9C` | Main screen background |
| Light burnt orange | `#F4AE52` | `0xF56A` | Selected List/Graph segment |
| Burnt orange | `#D4621A` | `0xD303` | Plot emphasis and stronger accents |
| Dark brown | `#2A1A0E` | `0x28C1` | Text, icons, card outlines and dividers |

All UI roles use those four supplied colours; generic cards and panels use the paper colour, with no grey card fills or green text/status palette. PNG weather-icon transparency blends against the exact paper colour (`00BBGGRR = 0x00E2F3FE`). The Weather launcher bitmap is monochrome and flash-resident: it requires no runtime PNG decoding, network request or heap allocation.
