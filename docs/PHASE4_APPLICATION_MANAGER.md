# Phase 4 — Application Manager and lifecycle

**Status (updated 2026-12-22):** Phase 4 lifecycle/launcher foundations, shared location coordination, Weather and Remote ownership, foreground input dispatch, lifecycle policies and Remote preset workflow are merged through PRs #62–#76. GNSS P1–P5 are merged through PRs #77–#81, and the Maps MVP is complete and hardware-validated through PRs #82–#84. The Settings application is now the fourth registered app after Weather, Remote Control and Maps. PR #88 expands the bounded `ApplicationManager` capacity to eight and adds the Settings app, 4×2 eight-tile launcher, persistent device preferences, incremental Settings rendering, direct Wi-Fi modal entry and shared Small/Standard/Large typography. PR #88 merged into `main` on 2026-12-22 at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`; all strict C++11 host stages passed in [workflow #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445). The user accepted Settings as the completed MVP. Phase 6 Home Portal/boiler integration remains paused by user direction; its existing Pi platform and kiosk remain deployed. The current Device UX follow-on is Step 6, battery monitoring and a shared header indicator; see [Device UX and Power Management](DEVICE_UX_POWER_MANAGEMENT.md).
**Base:** PR #62 merge `bf4e0120d3be330f5b4113aa5e80bb3ff3eb9f14`; launcher PR #63 merge `0af82bf94d2419f8d59be9aecb1d13f67e5d10c`.  
**Goal:** Give the platform one bounded, transport- and hardware-neutral way to register, start, update, switch and stop applications.

## Personal Gadget and Home Portal architecture direction — 2026-12-02

The ESP32 Gadget is the user's portable personal skeleton key and privileged personal controller. The Raspberry Pi Home Portal is the brain and authoritative coordinator for the home: it owns home-device commands and shared home state, with the official touchscreen as the household's definitive interface. The Gadget is a client of the same Home API, locally over the home LAN or remotely through secure authenticated ingress. Registered home-device commands go through the Pi; direct Gadget paths remain for personal/non-home devices. The Pi does not own the Gadget's private domain.

The Pi 3B+ is running Debian GNU/Linux 13.8 (Trixie, ARM64) with Node.js 26.14.0. The official 800 × 480 DSI touchscreen and touch input are validated, and the separate Home Portal service, authenticated state/event bridge and household kiosk are deployed. Its API remains bound to 127.0.0.1:8787; the Gadget Home client, secured LAN exposure and remote ingress remain to be built. Phase 6 CC1101 receive-side boiler/thermostat investigation is paused by user direction; the existing captures and provisional analysis are historical evidence, not an active workstream.

## Ownership

- `Application` (`src/apps/Application.h`) defines a small lifecycle and input contract: stable id, first-time `begin()`, subsequent `resume()`, foreground `handleInput()`, `update()`, temporary `suspend()` and legacy/final `end()`.
- `ApplicationManager` (`src/apps/ApplicationManager.h`) stores non-owning application pointers in a fixed-capacity array of eight entries and records whether each app has completed its first start. It performs no heap allocation and does not own or initialise display, touch, connectivity, location, time or storage services.
- Four applications are currently registered: Weather (`weather`), Remote Control (`remote`), Maps (`map`) and Settings (`settings`). Four bounded registration slots remain available for future apps.
- The sketch remains the composition root. It constructs platform services and application instances, configures each application's borrowed callbacks, registers applications and starts the initial app.
- `ApplicationLauncherController` coordinates launcher open/select/return lifecycle through the manager; it owns no application instances or platform services. The visible launcher has no BACK control; the previously active app is resumed by selecting its icon again. `ApplicationLauncherRenderer` owns a fixed visual catalogue that is independent of manager registration, while touch selection is limited to catalogue IDs that are actually registered.
- `WeatherApp` implements `Application`. Its state machine owns Weather startup/refresh sequencing, `WeatherViewState`, `WeatherAssetCache`, `WeatherInputState` and `WeatherInputController`. The firmware's `Esp32WeatherApp` adapter derives from that host-testable base and owns the Arduino-backed `WeatherDataService`; it exposes current/forecast models through app accessors. The sketch no longer declares the service, model references, field aliases or transient touch-state globals. Detailed Weather hit-testing, drag/gesture policy and interaction state are app-owned; physical display drawing and animation remain composition-root adapters.

## Settings application — merged PR #88

**Merge:** [PR #88 — Add Settings application and persistent device preferences](https://github.com/mdrmx/esp32-gadget/pull/88), merged into `main` on 2026-12-22 at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`.

The Settings MVP adds three pages under the existing application lifecycle:

- **Display:** manual/automatic brightness, manual brightness level, automatic minimum/maximum and inactivity blackout timeout, using the existing display-power and adaptive-brightness policies.
- **Text:** persisted Small, Standard and Large global typography. Standard preserves the original 5×7 bitmap font; Small and Large use derived 4×6 and 6×8 bitmap variants. The typography preference applies at boot and at runtime across shared and direct application renderers.
- **Network:** opens the existing platform Wi-Fi settings modal directly from the Network tab and restores Settings when the modal closes. It does not add a second network manager or credential store.

Device-wide preferences use the versioned, bounded, CRC32-checked NVS record in namespace `device_settings`, key `settings`. Invalid/unsupported stored records are not silently overwritten; recovery requires explicit user confirmation. Settings interactions use incremental rendering: page changes repaint below the shared header and ordinary control changes redraw the affected row/body rather than the full screen.

The eight-slot `ApplicationManager` and 4×2 launcher accommodate the four current apps without dynamic allocation. The final strict C++11 host workflow passed in [run #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445), including Settings storage/lifecycle/rendering, incremental redraw, direct Network entry and typography regressions. The user accepted this as the completed MVP. A separate firmware Verify/upload record for the exact merged revision is not included in this guide.

## Remote preset storage and runtime

- `RemotePresetStore` is Arduino-independent and uses injected storage. It supports up to four named presets, with 15 logical command slots per preset. Each slot stores an NEC address/value mapping and an optional label; an empty label falls back to the corresponding `RemoteCommandCatalog` label.
- `PreferencesRemotePresetStorage` stores the fixed-size, versioned and CRC32-checked record as one NVS blob under namespace `remote_presets`, key `presets`. Corrupt or unsupported records are rejected; they are not silently reset.
- `RemotePresetRuntime` owns first-boot factory initialisation and the active-preset snapshot. An empty store is populated with a persisted `Default` preset built from the existing 15-command catalogue; later boots load the persisted active preset.
- The platform composition root owns the `PreferencesRemotePresetStorage` adapter and physical IR services. `RemoteControlApp` owns the `RemotePresetStore`, `RemotePresetRuntime` and `RemotePresetEditor`, resolves logical button indices through its active runtime and sends the resulting NEC address/value through the platform-owned `IRTransceiverService`. Custom labels are supplied to both complete and incremental renderer paths.
- A preset-storage/runtime failure disables Remote transmission rather than falling back to unpersisted command values or overwriting existing data. The IR service remains transmit-only; no periodic receiver sampling is started.

## Remote Control application-ownership boundary — merged PR #76

**Merge:** [PR #76 — Complete Remote Control application ownership boundary](https://github.com/mdrmx/esp32-gadget/pull/76), merged into `main` on 2026-12-02 at `3fbc30effecdacc2aaf9e8a39741ee1880f199da` (PR head `3eb1f8d7334866d397e04ad8694b5ffc3cb276ec`).

`RemoteControlApp<Storage, LearningService>` owns the complete Remote application domain:

- `RemotePresetStore`, `RemotePresetRuntime` and `RemotePresetEditor` are app-owned members; the platform sketch no longer declares those objects or delegates their lifecycle through editor-open/tap/discard callbacks.
- The app owns lazy preset-store initialisation, retry after a failed read on a later resume, active-preset mapping resolution, editor draft state, touch routing, command dispatch policy and suspend/resume behaviour.
- The platform still owns `PreferencesRemotePresetStorage`, `IRTransceiverService`, `IRNecCaptureService`, GPIO and hardware lifetimes, display/clock services and `RemotePresetEditorRenderer`. The renderer receives an editor reference from RemoteControlApp; it does not own editor state.
- A healthy preset runtime is retained across suspension. Suspending Remote discards an unsaved editor draft and cancels an active learning capture; persisted presets and command/result history remain intact.
- `IRNecCaptureService.update()` remains in the platform loop unconditionally so its bounded capture deadline advances even when Remote is not foregrounded or a modal is open. Normal Remote operation stays transmit-only; RMT RX is used only for explicitly user-started learning.

**Validation:** the final strict C++11 workflow passed all ten host-test stages in [GitHub Actions run 46912321451](https://github.com/mdrmx/esp32-gadget/actions/runs/46912321451). The final PR review thread is resolved. The user confirms final physical regression on the Waveshare device: presets are editable and usable, and all Remote UI behaviour works as intended. No new firmware size figures were supplied for this revision.


## Lifecycle semantics

1. `registerApplication()` rejects empty/null ids, duplicate ids and registrations beyond the fixed capacity. Registration does not transfer ownership.
2. `start(id)` calls `begin()` on an app's first activation and `resume()` after that object has previously been started and suspended. Re-requesting the active id is idempotent.
3. `handleInput(event)` dispatches a normalised input sample only to the active application. Platform-owned gestures and overlays are handled before this call.
4. `update()` advances only the active application's `update()`. With no active app it is a no-op.
5. `switchTo(id)` validates the destination before suspending the current app. The destination is started or resumed according to its history. If activation fails, the manager attempts to resume the previous app; if that also fails, no app is active.
6. `stopActive()` calls `suspend()`, leaving platform services and app-owned retained state available for later re-entry.

The default `resume()` delegates to `begin()`, and default `suspend()` delegates to the legacy `end()`, so existing apps retain their previous behaviour until they implement a more specialised policy. An app must leave itself inactive when `begin()` or `resume()` returns false. Registered application objects and platform services must outlive the manager's registrations.

## Launcher visual catalogue — merged PR #66

PR #66 merged into `main` at `069adcbf32fae9141d92bcf32b686a5c8ad0257e`. It keeps the launcher artwork separate from application lifecycle registration:

- The original six-tile, three-column/two-row catalogue showed Weather plus Map, NFC, Plant, Remote and Smart Home. PR #88 subsequently expanded the current catalogue to eight tiles in a 4×2 grid, adding Settings and one spare placeholder position.
- The five supplied 64×64 PNGs remain in `src/ui/icons/` and are also embedded as flash-resident byte arrays in `LauncherPngAssets.h` for firmware use. The Smart Home source is `smart-home.png` (replacing the earlier `smart-home-icon.png`), and the superseded source file has been removed from this branch. At draw time each RGBA source is reduced to a centred 36×36 footprint with bilinear interpolation in RGB565 channel space after alpha blending against the paper background. This avoids depending on a filesystem or SD card.
- Launcher PNGs are decoded with the existing `weatherPngDecoder` instance via `openFLASH()`; no second PNG decoder workspace or application registration is added.
- At the PR #66 merge baseline, Weather was the only registered app. PR #68 subsequently registered Remote Control under stable ID `remote` and validated the integrated launcher → Remote → Weather flow. Maps subsequently became registered under ID `map` in PR #82; NFC, Plant and Smart Home remain artwork-only placeholders.
- The final strict C++11 launcher renderer host test passed on the PR #66 branch (`ApplicationLauncherRenderer tests passed.`). PR #68's user-confirmed integrated physical validation verifies that the Remote tile is selectable and launches the second app; a separate visual regression sign-off for the remaining placeholder artwork is not recorded.

This was the original presentation/catalogue preparation step. PR #68 subsequently registered Remote Control, PR #82 registered Maps and PR #88 added Settings. The current renderer uses an eight-tile 4×2 grid; NFC, Plant and Smart Home remain artwork-only placeholders, with one spare tile position. Only registered applications are selectable.

## Weather integration

- Setup builds the existing `WeatherApp::Hooks`, binds them once with `configure()`, registers Weather and starts it through the manager.
- The device loop continues to update platform connectivity, Wi-Fi settings, location and the shared clock independently of app lifecycle. It calls `ApplicationManager::update()` only while the Wi-Fi settings modal is closed, so foreground-app redraws cannot overwrite that platform-owned screen.
- Touch sampling now runs at platform-loop level. Bottom-edge launcher gestures and Wi-Fi settings/launcher touch remain platform-owned and take priority. Remaining samples are packaged as `ApplicationInputEvent` and dispatched by `ApplicationManager::handleInput()` only to the foreground app.
- Weather retains connection/current-weather/forecast/asset/render sequencing. Its hooks receive a `const LocationSnapshotStore*` pointing to the platform-owned shared snapshot, and `sharedLocationSnapshot()` exposes that read-only interface. The `locationAcquisitionComplete` hook only gates Weather's data HTTP stage until the first provider workflow completes; Weather never triggers a scan or geolocation HTTP request. The configured fallback remains in the snapshot during acquisition and is used if providers fail.
- Weather receives foreground input through `WeatherApp::handleInput()` and its owned `WeatherInputController`. The controller handles Weather-specific hit-testing, drag/gesture arbitration, scrolling, snapping and selector behaviour. Platform touch sampling, coarse gesture recognition, launcher/Wi-Fi priority and physical rendering adapters remain platform-owned. On suspension, Weather becomes inactive and no longer processes Weather input or refresh work. It retains its current state-machine stage, last-refresh timestamp, fetched data and platform hook bindings, so re-entry resumes the same instance without rebuilding shared services. Time synchronisation and shared-header clock redraw are platform-loop responsibilities and continue while no app is active.
- Weather observes the platform-owned connection state; it does not start Wi-Fi association. The launcher starts the saved preferred profile at boot and `ConnectivityManager` advances/retries it from the platform loop, independently of which app is selected. Weather waits for the shared connection when starting and keeps cached data visible during offline resume/refresh paths. `Esp32WeatherApp` owns `WeatherDataService` and its current/forecast models; `WeatherApp` owns `WeatherViewState`, `WeatherAssetCache` and transient `WeatherInputState`. These app-owned objects survive ordinary app suspension because the application instances remain alive.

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
- The launcher presents a fixed six-icon catalogue in a three-column, two-row grid on the 320×240 display. Tiles are 68 px rounded squares with paper-coloured fill and a dark-ink outline, positioned at x=38, 126 and 214 and y=60 and 148. There are no app-id, OPEN, LAST USED or SELECT AN APP labels, and no BACK button. Weather retains its original 32×32 one-bit monochrome PROGMEM bitmap. Map, NFC, Plant, Remote and Smart Home use their supplied 64×64 RGBA PNG source artwork, downsampled to a centred 36×36 footprint with bilinear interpolation after alpha blending against the paper background; the source PNG files remain in `src/ui/icons/`, with flash-resident copies in `LauncherPngAssets.h` decoded via the existing PNGdec instance. The launcher catalogue is separate from `ApplicationManager`: tiles are displayed regardless of registration, but only the tile whose stable ID is registered is selectable. At the PR #66 merge baseline only Weather was registered; the current Remote Control branch registers `remote`, leaving Map, NFC, Plant and Smart Home as inert placeholders. The shared clock and live Wi-Fi signal indicator remain visible and continue updating while the launcher is open.
- Opening the launcher records the previous app id and calls `stopActive()`; platform display, touch, connectivity, location, time and storage services remain alive.
- Selecting a tile starts that registered app through `switchTo()`. To resume the previously active app, select its icon again; the launcher has no separate BACK control. A failed app start leaves the launcher visible with a brief diagnostic message.
- The same central-band bottom-edge gesture is handled at platform level before app/modal touch processing, so the launcher can be opened from any app or platform screen, including Wi-Fi settings. It only claims contacts that begin inside the central band; ordinary metric-card/list gestures outside that band continue to their app.
- At boot, the launcher is opened with no active application, then the platform starts the saved preferred Wi-Fi profile without waiting. The launcher stays drawn while association/retry proceeds; the header signal icon changes from disconnected to connected/strength as the manager reports the link. The launcher presents only app icons and optional failure feedback; it does not show a BACK button or selection prompt.
- The platform loop calls `maybeSyncTimeFromAPI()` independently of `ApplicationManager::update()`, then refreshes the shared header clock at a one-second cadence. This ensures the boot launcher can obtain valid time while no application is active and keeps the shared clock independent of Weather lifecycle.
- The Wi-Fi header target is dispatched before the launcher's catch-all touch handler, including while the launcher itself is open. This keeps network settings reachable from the boot launcher; once open, the modal owns touch interaction and the central-band swipe returns to the launcher.

## Second application — Remote Control (merged PR #68)

**Status:** Merged into `main` in [PR #68](https://github.com/mdrmx/esp32-gadget/pull/68) at `5357f2d9dc4a4dcd8d604d7b4b5c11865644920d`. The user confirms final firmware upload and physical validation on the Waveshare ESP32-S3. The strict C++11 `sh scripts/test-remote-control-app.sh` runner was rerun after all three review fixes and passed: `RemoteControlApp tests passed.`

Remote Control is the second registered application, using the existing launcher tile and stable application ID `remote`. The integration deliberately keeps IR hardware at platform level:

- `RemoteCommandCatalog` (`src/services/RemoteCommandCatalog.h`) defines the user's 15 captured, individually tested NEC commands. All use 32-bit NEC frames and address `0x04`; the command bytes are `08, 56, 5C, 7C, 28, 5B, AA, 40, 41, 07, 06, 44, 09, 02, 03`.
- `IRTransceiverService` is declared in `src/services/IrTransceiverService.h`; Arduino-IRremote is included only by `src/services/IrTransceiverService.cpp`. Keeping the library in its own translation unit prevents its global `MATCH()` helper from colliding with PNGdec's global `MATCH` enum in `weatherDashboard.ino`. This first app slice is transmit-only: it sends the 15 captured NEC commands and deliberately does not start `IrReceiver` or poll IR input in the main loop. The original integrated implementation used GPIO18; the current V2 Rev2.0 reassignment moves IR TX to GPIO17 to reserve GPIO18 for charge-status detection.
- Keep normal Remote operation transmit-only. Arduino-IRremote's receiver start path enables a recurring 50 µs timer interrupt that previously interfered with touch; do not start or poll that sampler as a background service. Phase 5 learning is a separate platform-owned ESP32-S3 RMT RX capture, explicitly started by the per-button LEARN action. The sender uses the IRremote 4.7.x no-feedback macro and one-argument `IrSender.begin(TransmitterPin)`; the second argument in 4.7.x is an LED pin, not the old Boolean feedback flag. Applications receive a send-command hook and do not include IRremote or manipulate GPIO directly.
- `RemoteControlApp` implements the `Application` contract. It borrows service and drawing hooks, owns its touch-down/move/release tracking and command feedback state, and receives samples through the manager without sketch-level app-ID checks.
- `RemoteControlLayout` and `RemoteControlRenderer` define a 3×5 touch remote on the 320×240 panel. A tap sends one command; movement beyond the tap threshold is ignored. The full remote screen is drawn on app entry or explicit display restoration only. Button taps and highlight expiry repaint only the affected button cells; there is no command-status footer. The button highlight remains for 120 ms after release, then clears through the normal app update loop without blocking touch or other platform services. The shared platform header, clock, Wi-Fi indicator, location worker and connectivity services remain platform-owned. The platform Wi-Fi overlay restores the foreground app (Remote) when it closes; a weather refresh requested while Remote or the launcher is foregrounded is retained until Weather resumes.
- The original PR #68 integration started with the fixed captured command set. Merged PRs #72–#73 add persistent user-defined presets, and merged PR #74 adds the SETTINGS-driven preset list/editor with command-label and NEC address/value editing, SAVE, SAVE AS, DISCARD, confirmed DELETE and incremental redraw. Phase 5 / PR #75 implements the remaining minimum Remote MVP capability: bounded decoded NEC learning. Raw timing learning, additional protocol families, combined receive/transmit and repeat/hold transmitter behaviour remain outside this MVP.

**Bounded NEC receive/learning implementation (Phase 5 branch):** `phase5/01-bounded-nec-learning` adds a platform-neutral `NECFrameDecoder` and platform-owned `IRNecCaptureService` using the ESP32-S3 native RMT RX path while retaining the existing IRremote transmitter. The receiver is configured without starting capture; only the per-button LEARN action starts a one-shot asynchronous receive. A session is limited to eight seconds and at most four malformed complete-frame attempts. Empty receive windows and NEC repeat frames do not consume the malformed-frame budget. Standard and extended NEC addresses are decoded, command/inverse bytes are validated, and repeat frames never become new command mappings. The Remote preset editor previews the decoded address/command; USE applies them to the unsaved working copy, and the existing SAVE action is still required to persist the mapping. RETRY and CANCEL are provided; all completion, timeout, error and cancel paths release the RMT channel. The periodic IRremote receive sampler remains disabled in normal operation.

**Phase 5 hardware configuration and validation — original acceptance complete:** the Elegoo demodulating receiver is wired OUT→GPIO6 (Waveshare ESP32-S3-Touch-LCD-2 P1 pin 5 / board pin 26), VCC→3V3 and GND→common ground. `src/hardware/IRHardwareConfig.h` sets `IR_RECEIVER_INPUT_PIN = 6`. The original transmitter validation used GPIO18 with its emitter PCB and 220 Ω series resistor. Following the V2 Rev2.0 hardware audit, current firmware relocates IR TX to GPIO17 (P1 header, the camera PWDN signal). The emitter signal wire must be moved to the header pad labelled `17`; the camera connector must remain unused. Using an Aura A40 U26012, the user completed LEARN, capture, decoded preview, USE and SAVE. The user also confirms DISCARD isolation, the eight-second timeout, RETRY, CANCEL and RMT release, unsupported/malformed signal rejection, NEC repeat-frame handling, touch responsiveness during capture and all 15 existing transmitter commands after capture. The supplied Arduino IDE log records ESP32 core 3.3.12, 1,264,786 bytes program storage (40%), 104,916 bytes global dynamic memory (32%), `Hash of data verified.` and `Hard resetting via RTS pin...`; the user confirms the build/upload was performed on the PR branch. Both final-head strict C++11 CI runs passed on PR head `7428601` (PR run [46869098251](https://github.com/mdrmx/esp32-gadget/actions/runs/46869098251), push run [46869092998](https://github.com/mdrmx/esp32-gadget/actions/runs/46869092998)). PR #75's physical acceptance checklist is complete and the PR is merged into main.

The strict C++11 host runner is `sh scripts/test-remote-control-app.sh`; the user reran it after the PR review changes and reported `RemoteControlApp tests passed.` It covers the IRremote translation-unit boundary, the transmit-only service boundary, all 15 catalogue values, exact command-to-grid coordinates, centred text positioning with non-zero `getTextBounds` offsets, hitbox uniqueness/gaps, app lifecycle and dispatch, momentary highlight feedback including `millis()` rollover, and Weather ↔ Remote selection. The runner also guards the Wi-Fi restoration rule that unknown app IDs must not enter the Weather-specific redraw path. The user confirms final firmware upload and successful physical validation of the completed Remote Control UI, including responsive touch, all 15 IR commands, the 120 ms post-release highlight, footer removal and incremental redraw. The earlier supplied build log (before the final UI-only refinement) reported 1,240,454 bytes program storage and 102,076 bytes global dynamic memory with flash hash verified; those figures are retained as historical measurements and are not attributed to the final firmware. The standalone receiver/transmitter tests and captured command replay also remain confirmed.

## Active-application input and lifecycle refinement — merged PR #69

**Branch:** `phase4/06-active-application-input-dispatch`, based on the PR #68 merged `main` baseline. PR #69 is merged into `main`; all five strict C++11 host suites, firmware compilation/upload and Waveshare physical regression passed.

- Added the bounded, value-type `ApplicationInputEvent` in `src/apps/ApplicationInputEvent.h`. It carries logical coordinates, raw controller coordinates, touch edges, gesture metadata, display dimensions and the sample timestamp.
- Added a default no-op `Application::handleInput()` and `ApplicationManager::handleInput()`; the manager forwards an event only to its foreground application. Launcher swipe recognition, launcher interaction and Wi-Fi settings remain platform-level and are processed first.
- Moved Remote Control's stable-tap tracking from `weatherDashboard.ino` into `RemoteControlApp::handleInput()`. The existing 12 px tap slop, release-triggered send and button feedback are retained.
- Weather receives the event through `WeatherApp::handleInput()`. The adapter still invokes the existing sketch implementation; moving Weather's detailed hit-testing, drag state and gesture policy into an app-owned controller remains follow-up work.
- Added explicit `resume()` and `suspend()` lifecycle hooks. `ApplicationManager` tracks which registered objects have completed their first `begin()`, resumes previously started apps, and suspends rather than treating every launcher transition as a permanent stop. Default hooks preserve compatibility with existing app implementations.
- Moved `WeatherViewState`, `WeatherAssetCache` and `WeatherInputState` into `WeatherApp` as app-owned members. Removed the former global state/cache objects, six tab/scroll aliases and Weather transient gesture-state globals. Existing renderer and gesture calculations access owned state through `weatherApp.viewState()` and `weatherApp.inputState()`.
- Added the ESP32-specific `Esp32WeatherApp` subclass to own `WeatherDataService` without adding Arduino headers to the generic WeatherApp. Removed the sketch-level service object, current/forecast model references and all field aliases; remaining adapters access models through `weatherApp.currentWeather()` and `weatherApp.forecastData()`.
- `WeatherApp::end()` resets transient input/gesture state but retains the selected view, scroll positions, fetched data service and cached icon. New host assertions cover this distinction. The detailed Weather input policy remains in sketch functions and still needs extraction into an app-owned controller.
- Added regression assertions for active-only manager input dispatch, Weather's input hook, Remote tap/drag handling, begin-once/resume-after-suspend lifecycle behaviour, and retention of Weather view/cache state across suspension and resume.
- Pause manager-owned app updates while Wi-Fi settings is open. The Remote host runner guards this exclusion so timed button redraws cannot overwrite the modal.

**Host validation passed:** all five strict C++11 runners passed on the final PR #69 head in GitHub Actions run [46678291919](https://github.com/mdrmx/esp32-gadget/actions/runs/46678291919), including the new manager/Weather/Remote assertions and the Wi-Fi modal regression guard. **Firmware and hardware validation passed:** the Arduino build generated the ESP32-S3 image; upload hash verification succeeded and the board hard-reset via RTS. The user confirms the Waveshare physical regression passed.

## Weather input ownership — merged PR #70

**Merge:** [PR #70 — Extract Weather input and drag ownership into app controller](https://github.com/mdrmx/esp32-gadget/pull/70), merged into `main` on 2026-12-01 at `67902e675f7c23a6b7715679dc37391d043e7ee8`.

- Added the Arduino-independent `WeatherInputController` as an owned member of `WeatherApp`.
- Moved Weather-specific hit-testing and interaction policy for the metrics panel, Forecast List, Forecast Graph and List/Graph selector out of `weatherDashboard.ino`.
- Moved drag intent, interaction ownership, graph hold/quick-swipe handling, vertical-intent cancellation, snapping, redraw throttling and duplicate-gesture suppression into the controller.
- Kept CST816 sampling, raw-to-logical coordinate conversion, coarse platform gesture recognition, launcher/Wi-Fi modal priority and physical drawing/animation adapters platform-owned.
- Added 13 focused strict C++11 controller tests and the WeatherApp integration assertion proving input dispatch uses the owned controller.
- All six strict C++11 Phase 4 host suites passed in [GitHub Actions run 46743436876](https://github.com/mdrmx/esp32-gadget/actions/runs/46743436876), including the Remote Control/Wi-Fi-modal redraw guard.
- The supplied Arduino build/upload log records successful flash hash verification and board reset. The user confirms physical regression passed. The log has no source SHA, so the exact source revision used for the uploaded binary cannot be independently verified.

PR #70 completes the Weather-specific input ownership boundary: the platform supplies normalised foreground input and Weather owns the interpretation and interaction policy.

## Shared platform location — revised Phase 4 priority

On the pre-P1 baseline, `weatherAppResolveLocation()` called synchronous `LocationService::resolve()` from WeatherApp's `ResolvingLocation` state. That path was removed by merged PR #67; the platform worker now owns acquisition and the platform loop publishes the shared snapshot.

The implemented P1 slice changes ownership and scheduling:

- The platform keeps one shared latest-known snapshot containing coordinates, source, optional accuracy, observation time, validity/status, optional display name and revision.
- A snapshot read never starts acquisition. Weather reads the snapshot only.
- The platform starts a one-shot acquisition after Wi-Fi connectivity becomes available, regardless of whether the launcher or an app is visible. An offline boot uses the configured fallback immediately and starts acquisition after reconnection.
- The synchronous provider sequence runs in one platform-owned low-priority worker, not on the UI/main-loop task. The worker posts bounded fixed-size messages; only the platform loop publishes them.
- Coordinate fixes are published before optional reverse geocoding. The worker waits for a main-loop acknowledgement of snapshot publication before it starts the reverse lookup; a later place-name result updates only the display name and snapshot revision.
- The worker and Wi-Fi settings scanner must not perform Wi-Fi scans concurrently. No worker code may draw, mutate Weather state or call application callbacks.
- The Maps consumer merged in PR #82 requests explicit active-tracking sessions through `LocationDemandManager`. The WPI430 / NEO-7M provider publishes GNSS fixes through the shared snapshot; the separate P5 sample stream applies interval/movement filtering. UART draining and shared snapshot publication remain continuous because no receiver power-enable line is wired.

P1 shared snapshot/background one-shot is implemented and validated on `main` through PR #67. PR #68 merged Remote Control as the second managed app. P2 demand management and P3 GNSS provider integration are merged (PRs #78–#79). P4 metadata and source/freshness arbitration are merged in PR #80; host CI passed all 16 strict C++11 stages and the user-confirmed integrated outdoor runtime test matched ground truth to about 2–3 m. Further P4 fix-loss/stale-fallback/reacquisition device regression remains separate. See [GNSS_HARDWARE_VALIDATION.md](GNSS_HARDWARE_VALIDATION.md).

## P1 platform location — global boot-time service (merged PR #67)

Merged PR #67 replaces the old Weather-triggered synchronous resolver with a platform-owned one-shot flow. The location service remains active from boot independently of whether the launcher, Weather or Remote Control is selected.

- `LocationSnapshotStore` is the shared fixed-size snapshot. It distinguishes configured fallback, Google Wi-Fi, IP and GNSS sources; tracks optional accuracy, fix time, place name, status and revision; retains a last-known measured fix after a failed refresh; and carries separately timestamped GGA/GSA metadata on the P4 branch.
- `Esp32LocationLookupWorker` runs the sequential existing provider workflow on a low-priority core-0 FreeRTOS task. Request/result/acknowledgement queues are bounded; results are fixed-size records. The worker sends coordinates to the loop and blocks until the loop acknowledges snapshot publication before optional reverse geocoding.
- The platform loop starts the initial acquisition after connectivity is available, independent of launcher/app selection, and publishes the returned records. Wi-Fi settings scans and the Google location scan are mutually exclusive; ConnectivityManager association retries also defer while the worker owns the interface. The worker waits for a main-loop acknowledgement after coordinate publication before it begins reverse geocoding. TimeAPI defers while the worker owns synchronous HTTPS; later retries or stale-fix refreshes run only while no application is active, avoiding concurrent HTTP use with Weather.
- Weather no longer invokes a location resolver. It receives the read-only snapshot pointer through `WeatherApp::Hooks` and exposes it through `sharedLocationSnapshot()`. `locationAcquisitionComplete` prevents its HTTP stage overlapping the initial location workflow. The data adapters read measured coordinates from the same shared store. Weather input continues to be processed while the platform lookup is pending.
- All 13 P1/adjacent host suites were user-confirmed passing on 2026-11-30. The ApplicationManager fixture was aligned to the shared-snapshot contract before its passing rerun. Arduino IDE Verify passed, the user confirmed the physical hardware regression, and successful-path internal-heap/PSRAM and worker-stack measurements were captured. Provider-failure injection and pre/post worker-allocation heap-delta profiling were explicitly deferred as non-blocking follow-ups. The global boot-time location service remains enabled and unchanged on `main`, including after PR #68.
- The worker reserves a 16 KB stack and reports its minimum unused stack via `uxTaskGetStackHighWaterMark()` in the completion message. The measured successful-path stack/heap/PSRAM results are recorded in `docs/PHASE4_LOCATION_COORDINATION.md`; they are not a gate for the completed Remote Control integration.

The P1 implementation and acceptance record is in [PHASE4_LOCATION_COORDINATION.md](PHASE4_LOCATION_COORDINATION.md). GNSS hardware and provider evidence are in [GNSS_HARDWARE_VALIDATION.md](GNSS_HARDWARE_VALIDATION.md). P2–P5 are merged through PR #81. The Maps consumer, raster basemap and interactive viewport are merged through PRs #82–#84; all host workflows passed and all user-confirmed device acceptance checks are complete. See [MAPS_RASTER_MVP.md](MAPS_RASTER_MVP.md). The earlier handover identified the separate Home Portal / CC1101 boiler integration as a future workstream; Phase 6 was subsequently paused by user direction. The current next Gadget stage is Device UX and Power Management, as recorded in [DEVICE_UX_POWER_MANAGEMENT.md](DEVICE_UX_POWER_MANAGEMENT.md).

## Maps application — completed MVP (merged PRs #82–#84)

Maps is the third registered application after Weather and Remote Control. PR #82 merged the provider-neutral consumer of the shared LocationSnapshotStore and platformLocationTrackingPublisher() at 315ceb5bea7fff7c98b7a31873aaeb162cb1b7c9. It registers stable ID map, starts a Balanced tracking session (1,000 ms interval, 5 m minimum movement) only in response to the user's Start control, and releases its token on Stop or application suspension; resume starts stopped. The shared platform continues to own UART draining, source arbitration and tracking publication.

PR #83 added the first raster basemap tile and background HTTPS worker at merge commit 0cc304594b95e2a698e645468369e8d24aaa7b11. PR #84 completed the interactive viewport and merged into main on 2026-12-19 at 8b300f4723359ba015fc1e049b9a952642c5f8b9. The final viewport is 304 × 128 pixels and uses native 256 × 256 XYZ tiles, a six-entry PSRAM LRU cache, sequential nearest-to-centre tile requests, drag-to-pan, zoom levels 13–19, live follow and recenter. The map is rendered through the existing PNGdec/display path. A review fix limits WGS84/Web-Mercator projection work to first initialisation or changed measured coordinates. The Wi-Fi settings modal dismissal now restores the complete Maps frame; tile arrival still redraws only the map region.

The final PR #84 head passed the strict C++11 host workflow in [run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136). The user confirms device validation passes for Wi-Fi overlay restoration, panning across tile boundaries, zoom and cache behaviour, outdoor follow/recenter, and extended runtime without observed memory pressure, rendering artefacts or stalled requests. The Maps MVP is hardware-validated and closed; see Maps raster-tile MVP for implementation, provider constraints and the full test record.

Persistent offline maps, routing, geocoding, address search and navigation guidance remain explicitly outside the MVP.

## Phase 4 completion and Phase 5 acceptance record

- [x] Complete Weather/Remote suspend-resume behaviour in merged PR #71.
- [x] Add persistent Remote presets and the NVS adapter in merged PR #72; integrate first-boot `Default` creation, active-preset reload and mapped NEC transmission in merged PR #73.
- [x] Complete the user-facing preset list/editor in merged PR #74: SETTINGS entry point, label/NEC mapping edits, SAVE, SAVE AS, DISCARD, confirmed DELETE, final-preset protection, active-preset fallback and incremental redraw.
- [x] Implement bounded, explicitly user-started decoded NEC learning in Phase 5 / PR #75; strict C++11 host CI, Arduino IDE Verify/upload and all nine physical acceptance checks are complete. The user confirmed the Aura A40 U26012 NEC workflow plus DISCARD, timeout, RETRY, CANCEL/RMT release, malformed/unsupported rejection, repeat handling, touch coexistence and all 15 existing transmitter commands.
- Raw timing learning, additional protocols, combined receive/transmit operation and configurable repeat/hold transmission remain future decisions, outside the current MVP.
- Location P2 demand management, P3 GNSS provider software, P4 metadata/source arbitration and P5 demand-filtered tracking publication are merged. The Maps consumer and raster viewport are complete through PRs #82–#84. The user confirms Maps-specific device regressions, including tracking/follow/recenter and extended runtime, pass. Exact quantitative measurement of the P5 1,000 ms / 5 m publication thresholds is not separately recorded as a device measurement; retain that as optional focused instrumentation rather than an outstanding Maps MVP gate.
- The application manager remains synchronous and single-active-app. Shared services remain platform-owned; apps do not create hardware worker tasks or parallelise HTTP requests.

## Host validation

Run the seven strict C++11 Phase 4 host runners:

```sh
sh scripts/test-application-manager.sh
sh scripts/test-application-launcher-renderer.sh
sh scripts/test-bottom-edge-swipe-gesture.sh
sh scripts/test-weather-app-asset-preparation.sh
sh scripts/test-weather-input-controller.sh
sh scripts/test-remote-control-app.sh
sh scripts/test-remote-preset-store.sh
```

**PR #70 result: PASS (6/6).** GitHub Actions [run 46743436876](https://github.com/mdrmx/esp32-gadget/actions/runs/46743436876) executed all six commands with strict C++11 warnings on the final PR #70 head. This covers manager lifecycle/dispatch, launcher and platform gestures, Weather lifecycle/state/assets and controller dispatch, the 13 focused controller cases, and Remote Control including the Wi-Fi-modal redraw guard.

**PR #71 result: PASS (6/6).** GitHub Actions [run 46754956230](https://github.com/mdrmx/esp32-gadget/actions/runs/46754956230) completed all six strict C++11 Phase 4 host suites on the lifecycle-specialisation branch: ApplicationManager, launcher renderer, bottom-edge gesture, Weather state/assets, Weather input controller and Remote Control application.

**PR #72 result: PASS.** The strict C++11 Remote preset runner passed the platform-neutral store and Preferences/NVS adapter tests in [run 46757801525](https://github.com/mdrmx/esp32-gadget/actions/runs/46757801525).

**PR #73 result: PASS (7/7).** Both final-head workflows passed all seven strict C++11 Phase 4 runners: [PR workflow run 46767962793](https://github.com/mdrmx/esp32-gadget/actions/runs/46767962793) and [push workflow run 46767973798](https://github.com/mdrmx/esp32-gadget/actions/runs/46767973798). The Remote preset runner executes three binaries: `RemotePresetStore tests passed.`, `PreferencesRemotePresetStorage tests passed.` and `RemotePresetRuntime tests passed.`. The three inline PR review threads concerning template-dependent `Preset` initialisation were addressed and resolved.



## Phase 4 completion and Phase 5 acceptance complete

Phase 4 Remote Control preset/editor scope is complete through merged PR #74; PR #76 completes the remaining Remote application-ownership boundary. Phase 5 decoded NEC learning acceptance is complete and PR #75 is merged into `main`.

- PR #74 merged into `main` at `4d179d7d97651ef8558f70d10ad104e716b76845`; the user confirmed the settings/preset editor, delete confirmation, persistence, incremental redraw and final physical regression.
- PR #75 has both inline review threads resolved. Both final strict C++11 CI workflows passed on PR head `7428601` ([PR run 46869098251](https://github.com/mdrmx/esp32-gadget/actions/runs/46869098251), [push run 46869092998](https://github.com/mdrmx/esp32-gadget/actions/runs/46869092998)).
- The user supplied the Arduino IDE Verify/upload log: ESP32 core 3.3.12; 1,264,786 bytes program storage (40%); 104,916 bytes global dynamic memory (32%); flash hash verified; hard reset completed. The user confirms the build/upload was performed on the PR branch; the log itself does not encode a Git SHA.
- All nine physical acceptance checks are user-confirmed complete: NEC learning workflow, DISCARD isolation, timeout, RETRY, CANCEL/resource release, malformed/unsupported rejection, repeat-frame handling, touch responsiveness during capture and all 15 existing transmitter commands.
- PR #76's final physical regression is separately user-confirmed: saved presets are editable and usable and all Remote UI behaviour works as intended.

No further Phase 5 implementation or Remote Control ownership-boundary physical validation is outstanding. PRs #75 and #76 are merged into `main`; the NEC MVP and Remote app-domain boundary are closed.

## Firmware and device validation

### PR #69 active-application input and lifecycle — validation complete

- All five strict C++11 host suites passed in GitHub Actions run [46678291919](https://github.com/mdrmx/esp32-gadget/actions/runs/46678291919).
- Arduino ESP32 target: Waveshare ESP32-S3 Touch LCD 2, FQBN `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`; ESP32 core 3.3.12 and esptool 5.3.1.
- Compile/image generation passed. Build footprint: 1,239,198 bytes program storage (39% of 3,145,728 bytes) and 101,996 bytes global dynamic memory (31% of 327,680 bytes), leaving 225,684 bytes for local variables.
- Upload completed over `/dev/cu.usbmodem101`; esptool reports `Hash of data verified` for the application image and ends with `Hard resetting via RTS pin...`.
- The user confirms the complete physical regression tests pass on the Waveshare device, including the Wi-Fi overlay/Remote highlight redraw fix.
- The user confirms all physical regression tests pass; the Wi-Fi modal remains intact when opened immediately after a Remote tap and left open beyond the 120 ms highlight timeout.

### Remote preset runtime — merged PR #73 device validation

- The original validated firmware startup reported `[IR] Transmitter ready (TX GPIO 18; 15 commands).` and `[IR] Active preset 'Default' ready (15 commands).` The current reassignment is GPIO17; this startup message will report the configured constant after the feature branch is built.
- A subsequent reboot again reports the active `Default` preset with all 15 commands, confirming that NVS persistence and reload work across a power cycle.
- The user tested all 15 Remote commands; each successfully triggered the TV.
- The startup log also shows Weather and Remote Control registering and the platform background location worker starting. Location acquisition is separate from the Remote preset path.
- The user-supplied serial log contains no firmware source SHA; record the behavioural validation without claiming exact binary provenance.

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

The lifecycle manager now supports Weather, Remote Control, Maps and Settings as registered applications, with one foreground app active at a time. Weather, Remote, Maps and Settings have distinct application ownership/lifecycle boundaries; the current Settings MVP is merged via PR #88. Further apps remain future work. Runtime heap/largest-block/PSRAM profiling beyond the successful P1 location-path measurements remains outstanding.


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


**2026-12-01 — Incremental Remote Control feedback redraw:** The user confirmed the transmit-only fix restores all touch input and that all 15 on-screen commands successfully control the TV. They reported that each button press still repaints the entire screen. The cause was confirmed in the callback path: `RemoteControlApp::handleTap()` called the same full redraw used on app entry, and `drawRemoteControlScreen()` began with `fillScreen(BG)`. The callback now distinguishes full redraw from state update. Initial entry/explicit refresh retains the complete render; ordinary taps and highlight expiry update only the affected button cells. The shared header and unrelated buttons are untouched, and the sent-command footer has since been removed. The user subsequently confirmed the incremental redraw issue is resolved on hardware. Version 5.42 records the next refinement: a 120 ms post-release highlight and no footer/status line.


## Historical implementation sequence — 2026-12-02 (superseded 2026-12-19)

This section previously recorded the immediate implementation plan following the Remote Control ownership work. It is retained as a dated record, not as the current task list. The Pi Home Portal foundation and household kiosk are now deployed. At the time of this 2026-12-02 plan the CC1101 boiler protocol investigation was active; it was subsequently paused by user direction and remains paused. The Maps raster/viewport MVP is also complete and hardware-validated through PRs #82–#84.

Use the [canonical Platform Refactor Roadmap](../PLATFORM_REFACTOR_ROADMAP.md) and [Personal Gadget / Home Portal architecture](PERSONAL_GADGET_HOME_PORTAL_ARCHITECTURE.md) for the current priorities and acceptance criteria.
