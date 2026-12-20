**Status:** Connectivity PRs #52–#58 are merged. PR #58 merged into `main` at `807c850afb1afb1588a874cb2e0acdc25032c3b3`. It replaces the `WiFiClientSecure` alias with ESP32 `NetworkClientSecure` in `HttpRequestClient` and routes Weather icon preparation through `ConnectivityManager.isConnected()`. The source-boundary runner, Arduino IDE Verify and user-confirmed physical regression passed on 2026-11-26. Compile-time footprint: 1,203,415 program bytes, 100,748 global dynamic bytes and 226,932 bytes remaining. Google/IP provider-failure injection remains deliberately deferred/non-blocking. Runtime heap/PSRAM profiling, TLS certificate verification and NVS encryption remain separate limitations. Phase 2 is complete.

**Merged Wi-Fi manager:** PR #55 merged into `main` at `4ba2017a02eb6e614b94c0f3df79e7540ed81e12` after the user confirmed the final UI revision and hardware validation. It adds the saved/scan profile screens, asynchronous scanning, availability tags, password keyboard feedback, live RSSI indicator and shared touch-scroll presentation. The final selected-profile card outline, centred SSID/badge and 8 px badge inset are part of the merged implementation; no PR #55 validation gate remains open.
**Base:** `main` at `32a9e3908b5af96759590c94cd8a3a123a1ac223`  
**Latest merged checkpoint:** PR #58 at `807c850afb1afb1588a874cb2e0acdc25032c3b3`  
**Scope:** establish the shared connectivity boundary and route the existing Wi-Fi association lifecycle through it without redesigning the Weather startup experience.

## 1. Design boundary

The platform owns network-interface lifecycle and connection state. Applications and domain services consume connectivity state; they must not select, start or stop a transport.

The first slice adds three small modules:

- `ConnectivityBackend.h` defines a transport-neutral interface and `NetworkType` (`None`, `WiFi`, `Cellular`).
- `ConnectivityManager.h` owns connection state, start/update/disconnect operations, the bounded connection timeout and the retry/backoff recovery state machine.
- `WiFiBackend.h` implements the interface with the ESP32 Arduino Wi-Fi station APIs.

The manager does not include Arduino or Wi-Fi headers. A future cellular backend can implement the same contract without changing the manager or Weather's use of the manager.

## 2. Connection state

`ConnectivityManager::connect(nowMs)` starts a backend attempt and returns immediately. It rejects a duplicate request while either connecting or waiting for a retry. The caller continues to call `update(nowMs)` from the platform loop.

The current state transitions are:

```text
Disconnected --connect accepted--> Connecting
Connecting --backend connected----> Connected
Connecting --20 s timeout---------> RetryWaiting (if retry budget remains)
Connecting --backend start failed-> RetryWaiting (if retry budget remains)
RetryWaiting --backoff elapsed----> Connecting
RetryWaiting --driver reconnect---> Connected
Connected --link lost-------------> RetryWaiting (if retry budget remains)
RetryWaiting --budget exhausted---> Failed / TimedOut / Disconnected
Connected --explicit disconnect---> Disconnected
Failed / TimedOut --new connect---> Connecting (fresh retry budget)
```

The default association timeout remains 20 seconds. The manager allows **two retries after the initial attempt**, with exponential backoff of **2 seconds then 4 seconds**, capped at 8 seconds. The same bounded sequence is started after link loss. Unsigned elapsed-time arithmetic is used for both timeout and backoff checks, so `millis()` rollover is safe. If the backend/driver restores the link during `RetryWaiting`, the manager accepts that connection immediately, clears the pending timer and resets the retry budget. An explicit `disconnect()` cancels retries; a later explicit `connect()` starts a fresh sequence.

The profile policy is intentionally conservative: the manager retries the **currently configured profile** and does not silently roam through the saved-profile list. At boot, the composition root loads the saved preferred profile from NVS and configures `WiFiBackend` with it. A user-selected candidate profile is tried through the same manager policy; the existing Wi-Fi settings flow records it as preferred only after a successful connection and attempts to restore the previous preferred profile if the candidate exhausts its retries. The manager does not own, copy or persist credentials. `WiFiBackend` borrows the SSID/password strings, so the composition root retains the active profile in device-lifetime RAM.

The backend owns platform-specific profile configuration. For this first slice, `WiFiBackend::configure()` borrows the SSID/password strings. A null or empty password is normalised to `nullptr` and passed directly to `WiFi.begin(ssid, password)`, explicitly supporting open access points. The current sketch supplies static values from the ignored `secrets.h`, whose lifetime is process-wide. When NVS-backed profiles are introduced, the profile store must keep the selected strings alive for as long as the backend may use them or the backend must take explicit ownership.

## 3. Current Weather integration

`weatherDashboard.ino` creates `WiFiBackend` and `ConnectivityManager` at the composition root. This implementation is now part of `main` through merged PR #52 (`bc1948019c31ce466ea97be34f205373d05c7954`).

- The existing `connectWiFi()` helper delegates association start and polling to the manager.
- Time synchronisation receives `connectivityManager.isConnected()` instead of reading `WiFi.status()` in the sketch.
- Location startup receives the manager's connection state.
- `loop()` calls `connectivityManager.update(millis())` so link loss is reflected in shared state during normal operation.

**Important transitional limitation:** the existing `connectWiFi()` call sites are synchronous. The helper currently pumps `ConnectivityManager::update()` and retains the existing 500 ms polling delay so Weather startup and refresh sequencing are not changed in this PR. Therefore, the manager API is non-blocking, but the complete Weather startup/refresh path is not yet non-blocking and can still wait up to 20 seconds during association. This slice must not be reported as having removed the UI freeze on a missing access point.

That next integration slice is now implemented on `phase2/02-nonblocking-weather-startup`; see Section 8. The branch removes this compatibility wait loop and moves startup/refresh sequencing into `WeatherApp.update()` without changing the existing success, stale-data or fallback presentation.

## 4. Deliberately deferred

This first slice does not yet implement:

- Preferences / NVS storage or multiple saved Wi-Fi profiles.
- Network scanning, selection, password-entry UI, preferred-network ordering or forget.
- Migration from compile-time credentials.
- Manager-initiated automatic retry/backoff policy and preferred-network selection/recovery. Driver-managed background reconnect is observed and reflected in manager state, but the manager does not itself initiate another attempt.
- Moving all Weather connection-dependent work to an asynchronous application state machine.
- Moving Wi-Fi scanning/BSSID collection out of `LocationService` was deferred from this original connectivity slice and is now addressed by PR #57 through `WiFiGeolocationScanner` plus `Esp32WiFiGeolocationScanBackend`.
- Replacing the Wi-Fi-specific `HttpRequestClient` transport or changing the existing TLS compatibility policy.
- Cellular modem support.

These are separate reviewable follow-up slices. Do not introduce FreeRTOS tasks, concurrent HTTP requests or a modem-specific network path as part of this boundary extraction.

## 5. Validation record after merge

Run:

```sh
sh scripts/test-connectivity-manager.sh
sh scripts/test-wifi-backend.sh
```

The two focused strict C++11 host test suites passed. They cover accepted and duplicate starts, backend failure, connected/disconnected transitions, driver-managed background reconnection without a second `connect()` call, timeout, rollover, manager reconnect after disconnect, network-type reporting, secured and open Wi-Fi profile configuration, explicit null-passphrase forwarding and RSSI reporting.

Arduino IDE Verify passed using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN, ESP32 core 3.3.12 and esptool 5.3.1. The build generated the ESP32-S3 application image and merged 16 MB flash image. Reported footprint: 1,168,551 bytes program storage (37% of 3,145,728 bytes); 97,476 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,204 bytes. These are compile-time footprint figures, not runtime heap/PSRAM measurements.

Firmware was uploaded to the Waveshare ESP32-S3 Touch LCD 2. The upload log records successful writes and `Hash of data verified` for the bootloader, partition table, boot-app image and 1,168,704-byte application image, followed by hard reset via RTS. The user confirmed the physical tests passed after upload (2026-11-25).

Follow-up validation status:
- [x] Controlled unavailable-AP fallback and app responsiveness while association is pending were confirmed in the state-driven Weather lifecycle and subsequent user-confirmed physical regression.
- [x] Physical retry/recovery behaviour and saved-profile badge refresh passed in the user-confirmed PR #56 hardware regression. The manager continues to observe driver-managed background reconnects while also applying its own bounded retry policy.
- [ ] Runtime internal free-heap/largest-block and PSRAM measurements; these are not represented by compile-time program/global-memory figures and remain outstanding.

## 6. Remaining implementation sequence

1. **On-device network management:** merged and user-validated in PR #55 at `4ba2017a02eb6e614b94c0f3df79e7540ed81e12` (see Section 10).
2. **Manager-owned reconnect policy:** merged in PR #56 at `32a9e3908b5af96759590c94cd8a3a123a1ac223`; all three strict C++11 connectivity/availability suites, final Arduino Verify/upload and full physical regression are confirmed complete.
3. **Google Wi-Fi geolocation capability:** implemented on [PR #57](https://github.com/mdrmx/esp32-gadget/pull/57) on `phase2/06-wifi-geolocation-scan-capability`; the user reran the strict C++11 scanner suite after the final workspace-buffer refinement and it passed. Arduino Verify/upload and general physical regression also passed on 2026-11-26. Google/IP API-failure fault injection is deliberately deferred by user decision and is non-blocking; the failure branches remain unverified.
4. **HTTP/TLS boundary and runtime memory profiling:** review `HttpRequestClient` separately from connectivity lifecycle, then capture internal free heap/largest block and PSRAM under representative operation. These remain outstanding.

Keep each slice behaviour-preserving and independently testable. Keep passwords out of logs, serial diagnostics and tracked files.

## 7. Merge and device validation record

PR #52 was merged into `main` on 2026-11-25 at `bc1948019c31ce466ea97be34f205373d05c7954`.

- Both strict C++11 host suites passed.
- Arduino IDE Verify passed with ESP32 core 3.3.12 and esptool 5.3.1 using the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN.
- Build footprint: 1,168,551 bytes program storage (37% of the 3,145,728-byte application partition); 97,476 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,204 bytes.
- Upload wrote the bootloader, partition table, boot-app image and 1,168,704-byte application image. Each write reported `Hash of data verified`; upload ended with hard reset via RTS.
- The user confirmed the physical tests passed after upload.

No new runtime free-heap, largest-block or PSRAM snapshot was supplied at the PR #52 checkpoint. Do not infer one from its program/global-memory build report. The controlled unavailable-AP and driver-managed reconnect tests are recorded as passed for the PR #53 follow-up below; runtime memory sampling remains outstanding.


## 8. Follow-up slice 2 — state-driven Weather startup and refresh

**Branch:** `phase2/02-nonblocking-weather-startup`  
**Status:** Merged in PR #53 at `7650072bc0ab4e778f97e05519ec475e8f33fba4`; firmware and physical-device validation passed (user-confirmed 2026-11-25).

The Weather application no longer calls a synchronous connection helper. `WeatherApp::begin()` binds its hooks, draws the connection status and requests a connection start, then returns. `WeatherApp::update()` advances the lifecycle through explicit states:

```text
Connecting
  -> ResolvingLocation
  -> FetchingCurrentWeather
  -> FetchingForecast
  -> PreparingStartupAssets
  -> Ready
```

The update path checks the platform connection state. While the manager remains in `Connecting`, Weather continues to run its input, time-sync and clock hooks on subsequent loop passes. Once connected or the manager reports that the attempt has ended (failure/timeout), the app advances. A failed association uses configured fallback coordinates and does not start another IP-geolocation request without a network.

Periodic refresh uses a corresponding `RefreshConnecting`, `RefreshingCurrentWeather`, `RefreshingForecast` and `PreparingRefreshAssets` sequence. It starts at most one association attempt for the refresh; current and forecast adapters only read the manager's current connection state. Driver-managed reconnection is still observed by the manager. If a refresh connection attempt fails, current Weather retains the stale-data/error path and Forecast retains its unavailable state.

The sketch no longer contains `connectWiFi()` or a synchronous loop that polls `ConnectivityManager::update()`. The device `loop()` remains responsible for polling the manager before calling `weatherApp.update()`.

### Host validation

The strict C++11 WeatherApp state/asset-preparation harness passed with `-Wall -Wextra -Werror -pedantic`. Coverage includes:

- startup returns while connection is pending and keeps input/time hooks advancing;
- successful connection, location, current weather, forecast, asset preparation and first render order;
- failed/offline connection progresses to configured-location fallback and a stable Weather-unavailable state;
- periodic refresh waits for connection before current/forecast fetches;
- Forecast refresh skips Weather-only asset preparation;
- failed current-weather refresh can keep stale-but-available Weather visible.

### Scope limitation — not fully asynchronous networking

This slice removes the up-to-20-second Wi-Fi association wait from the application call stack. It does **not** make every subsequent operation non-blocking. The following work still runs synchronously inside its individual WeatherApp hook or update stage:

- a due TimeService / TimeAPI synchronisation request;
- Google Wi-Fi scan / geolocation and IP/reverse-geocoding work in `LocationService`;
- current-weather and hourly-forecast HTTP/TLS requests in `WeatherDataService` / `HttpRequestClient`;
- Weather icon download and asset preparation.

During one of those operations, the loop cannot process touch input until that call returns. A later request-execution slice must define bounded request ownership, completion/error delivery, cancellation and response lifetimes before attempting to make these services asynchronous or concurrent. The connection manager itself remains platform-owned; Weather does not start/stop Wi-Fi directly.

### Device validation — passed (2026-11-25)

- [x] Arduino IDE Verify passed with ESP32 core 3.3.12 / esptool 5.3.1 and the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN: `esp32:esp32:esp32s3:CDCOnBoot=cdc,UploadMode=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`.
- [x] Build output: 1,169,075 bytes program storage (37% of 3,145,728 bytes); 97,492 bytes global dynamic memory (29% of 327,680 bytes), leaving 230,188 bytes.
- [x] ESP32-S3 firmware image and merged 16 MB flash image generated. The 1,171,456-byte application image was written; bootloader, partition table, boot-app and application writes were verified, with the boot-app/application writes reporting `Hash of data verified`; upload ended with a hard reset via RTS.
- [x] User confirmed all physical tests passed on the Waveshare ESP32-S3 Touch LCD 2, including pending-association responsiveness, controlled unavailable-AP fallback, location/current-weather/forecast loading, periodic reconnect behaviour and Weather/Forecast/List/Graph/touch/scroll/gesture/tab-transition regression.

### Separate runtime-memory measurement

- [ ] Capture runtime free internal heap, largest free block and PSRAM separately. The global dynamic-memory build figure above is not a runtime heap/PSRAM snapshot; this measurement remains a separate profiling task and is not a failed firmware-validation gate.


## 9. Follow-up slice 3 — versioned Wi-Fi profile storage (merged PR #54)

**Branch:** `phase2/03-persistent-wifi-profiles`  
**Merge:** `4ebd4a5469f20677ee8759fc1bc3f2dae531be2b` into `main`  
**Status:** Implemented, host-tested and physically validated; all review threads resolved.

### Storage contract

- `WiFiProfileStore` is independent of Arduino/ESP32 APIs and receives a small storage adapter. It supports a fixed maximum of five saved profiles.
- Each profile stores a 1–32 byte SSID and either an empty passphrase for an open network or an 8–63 byte passphrase. The store identifies a profile by SSID; saving an existing SSID replaces its credentials rather than creating a duplicate.
- One versioned binary record stores the profile set and preferred-profile index. The record has an explicit little-endian header, schema version 1, fixed-size slots and CRC32 validation.
- Corrupt or unsupported records fail closed: the store remains unavailable for writes instead of silently clearing or replacing the record. Forgetting the preferred profile selects the first remaining profile; forgetting the last profile persists an intentionally empty set.
- `PreferencesWiFiProfileStorage` uses the ESP32 Preferences API and a single NVS blob key. The store changes its in-memory profile set only after the storage adapter confirms the full write.
- At boot, a missing NVS record triggers one-time import of `WIFI_SSID` / `WIFI_PASSWORD` from the ignored `secrets.h`. Existing corrupt/unsupported records are preserved and use the compile-time fallback. A valid empty store does not repopulate the fallback.
- The selected profile is copied into a device-lifetime RAM object before `WiFiBackend::configure()`, because the backend borrows the credential pointers.

### Host coverage added

`sh scripts/test-wifi-profile-store.sh` compiles two strict C++11 suites with `-Wall -Wextra -Werror -pedantic`:
- Profile-store lifecycle, first-run state, persistence across instances, credential replacement, open networks, validation bounds, profile cap, preferred-index updates, forget, failed-write behaviour, corrupt checksum and unsupported schema.
- Preferences adapter missing-key/oversized-key handling, failed begin/read/write, key/namespace selection and a profile-store round trip through the adapter.

**Validation record (2026-11-25):** the user ran `sh scripts/test-wifi-profile-store.sh`; both strict C++11 suites passed. Arduino IDE Verify passed on the Waveshare ESP32-S3 16 MB / OPI PSRAM target using ESP32 core 3.3.12. Build: 1,172,523 bytes program storage (37%), 98,092 bytes global dynamic memory (29%) and 229,588 bytes remaining. Firmware upload completed, all flashed image hashes were verified and the board hard-reset. Physical checks confirmed normal boot and connection using the one network/password previously held in `secrets.h`, reset-button reconnect after a few seconds, and preservation of all existing Weather/Forecast interactions.

**NVS source-isolation proof:** the user temporarily changed the compiled Wi-Fi SSID/password in `secrets.h` to deliberately invalid values, uploaded without erasing flash and observed `[WIFI] Loaded the saved preferred network profile.` followed by successful Google Wi-Fi positioning and OpenWeather reverse geocoding. This proves the working network connection came from the saved NVS profile rather than the compiled fallback. The original `secrets.h` was restored and the normal firmware uploaded again.

**Automated review follow-up:** all five inline review threads were answered and resolved. The adapter opens Preferences read-only for reads and returns failure if stored bytes exceed the destination capacity. Both `getBytes()` and `putBytes()` in the host Preferences stub reject overlong key names before copying. The user reran `sh scripts/test-wifi-profile-store.sh` after these fixes; both suites passed. The latest uploaded firmware also reported `[WIFI] Loaded the saved preferred network profile.`

**Security limitation:** this implementation does not enable NVS encryption or ESP32 flash encryption. It stores Wi-Fi passphrases in the device's NVS partition; confidentiality at rest depends on the board's flash-encryption configuration. No credentials are printed to serial or included in tracked configuration files.

**Scope at the PR #54 profile-store milestone (historical):** Wi-Fi scan/selection/password-entry UI, manager-owned retry/backoff, profile roaming policy and a cellular backend were not part of that slice. The first two were subsequently delivered in merged PRs #55–#56; profile roaming and a cellular backend remain outside the current implementation.

## 10. Follow-up slice 4 — on-device Wi-Fi network management

**Branch:** `phase2/04-wifi-network-management`  
**Base:** `main` at `f4ae999e3f37eb893dee777f9ec404997856b091`  
**Historical pre-merge implementation snapshot — superseded by PRs #55–#56:** This paragraph describes the feature branch before final merge validation. PR #55 subsequently merged the Wi-Fi profile/scan interface and the user confirmed final Arduino Verify/upload and physical regression. PR #56 then added retained availability snapshots; the current implementation keeps last-known AVAILABLE/UNAVAILABLE badges during background scans and after scan failures rather than switching to CHECKING. The final retry/recovery and availability-refresh tests are recorded in Follow-up slice 5 below and were user-confirmed passing.

### User-facing flow

- A Wi-Fi symbol is drawn in the existing header on the Weather and Forecast screens. It preserves the former WIFI button's touch target. When connected it shows zero to four levels based on a rolling average of the last five one-second RSSI samples; while disconnected it shows the full symbol crossed out. Tapping the same header region opens the modal settings flow from Weather/Forecast; when the modal is open, tapping that same indicator closes the settings and restores the underlying Weather/Forecast view.
- The saved-network screen lists up to the five profiles supported by NVS and marks the preferred and currently selected profile. It shares the scan screen's 43 px row slots (41 px cards plus a 2 px gap), size-2 SSID type, three-row viewport and vertical touch scrolling; a fourth or fifth saved profile is reached by scrolling. The SSID and availability badge share one line and are each vertically centred within the card. The 98 px badge is inset 8 px from the card's right edge. The preferred or active profile is identified by an accent outline; no PREFERRED/CURRENT text label is shown in the row. Saved and scan rows use the same touch-following movement, bounded elasticity, clipping and six-frame settle behaviour, so switching between the screens does not change row height or density. In this pre-PR56 implementation snapshot, the menu-open scan marked saved SSIDs as Available or Unavailable based on the visible scan and temporarily displayed Checking while it ran. PR #56 superseded that transient status: current rows retain the last successful AVAILABLE/UNAVAILABLE snapshot during background scans and after failures, and show UNKNOWN only if no successful scan has ever completed. A currently connected saved profile is marked available. Selecting a saved profile is deferred until the initial scan finishes so scan and connection operations do not overlap. Each profile opens a detail screen with Connect and Forget actions. Forget requires a second explicit confirmation.
- Scan runs asynchronously through `WiFi.scanNetworks(true, false, false, 120)`; the cooperative device loop continues to process clock, connectivity and touch updates while the driver scans. The scanner copies at most 24 visible results into fixed storage, sorts strongest RSSI first, deduplicates repeated SSIDs and releases the driver scan buffer after copying.
- The scan result list is a vertically touch-scrollable, row-snapping list with three larger networks visible at a time (up to 24 discovered SSIDs total). It uses the same 43 px row slots and 41 px cards as the saved-profile list, with a consistent 2 px gap; larger size-2 SSID text and its optional secured-network lock are vertically centred together within each row card, alongside four ascending signal bars whose full group is also vertically centred. Open networks have no security icon. The lock is drawn immediately after the measured SSID width so it remains adjacent without overlapping the signal bars; unsupported security modes retain an explicit warning on the second line. The bars use the same -55 / -67 / -75 / -85 dBm thresholds as the header indicator. Vertical drag input comes from the extracted CST816 touch-sample path and uses the shared `ScrollController` drag, clamp and snap calculations. It follows the finger continuously, applies the same 20 px capped / divisor-3 resisted edge elasticity used by the Weather cards, and eases back to the nearest row over six 8 ms frames on release using the same smoothstep curve as the metric-card settle animation. The user has confirmed the physical scroll, elasticity and settle animation work correctly. Rows are rendered at fractional pixel positions and clipped to the list viewport, keeping the title, status and footer fixed. The footer contains only Saved and Rescan. Selecting a row opens/saves the corresponding network. Open networks can be saved and selected directly. Supported WPA personal networks use a touchscreen password keyboard (masked by default, with a Show / Hide toggle; letters, digits and symbols) and are saved before association. The pressed key is illuminated while touched and for 180 ms after release as visual typing feedback. WPA-Enterprise, WEP, WAPI and other unrecognised security modes are shown as unsupported rather than attempting a connection. Hidden SSIDs are not listed.
- A successful connection makes the selected profile preferred. A failed attempt to change away from a currently preferred network triggers a reconnect attempt to the previous preferred profile. A newly added first profile that cannot connect is removed so it does not become the boot-time preferred network.
- Weather's staged fetch/render workflow is paused while the settings surface is open, but Weather input, time synchronisation, header-clock updates and the platform connectivity/scanner state machines continue. After a successful network change, closing settings requests a Weather refresh through `WeatherApp` rather than calling Weather services from the UI.

### Boundaries and limitations

- `WiFiNetworkScanner.h` owns bounded result ordering and duplicate handling behind a platform-neutral scan interface. `Esp32WiFiScanBackend.h` contains the Arduino/ESP32 Wi-Fi API calls. `WiFiSettingsRenderer.h` owns the settings-screen drawing; profile persistence, touch hit-testing and connection lifecycle remain at the sketch composition boundary for this first UI slice.
- The existing `WiFiProfileStore` still caps storage at five profiles. The saved-profile UI displays three of those rows at a time and scrolls to expose the fourth/fifth; the scan UI can display up to 24 discovered SSIDs in the same three-row geometry.
- The new scanner path is asynchronous. If the settings screen closes mid-scan, the scan is allowed to complete in the background because the Arduino API does not expose cancellation; the result buffer is copied and released before another scan begins. The existing Google Wi-Fi geolocation scan in `LocationService` is unchanged and remains a separate synchronous operation; moving Wi-Fi scan/BSSID/RSSI behind a shared platform capability is still follow-up work.
- Manager-owned retry/backoff and roaming between preferred/saved profiles are not introduced here. Driver-managed reconnect observation remains as before.
- Passwords are masked by default; the on-screen Show control temporarily reveals the entered text. Passwords are never written to serial diagnostics. The existing NVS encryption limitation remains: this code does not enable NVS or ESP32 flash encryption.
- A saved profile is marked Available only when its SSID was found in the most recent visible scan or it is the currently connected profile. This is a scan-presence indicator, not proof that credentials will authenticate. Hidden SSIDs are omitted from scan results and therefore cannot be marked available from discovery.
- Networks requiring enterprise authentication, certificates, WEP/WAPI or hidden SSIDs cannot be added through this UI.

### Validation

- `WiFiNetworkScanner` has a strict C++11 host runner at `sh scripts/test-wifi-network-scanner.sh` (`-Wall -Wextra -Werror -pedantic`). Coverage includes asynchronous scan state, retry after failures, strongest-signal sorting, same-SSID deduplication, the 24-result cap and clearing results.
- `WiFiSignalMeter` has a strict C++11 host runner at `sh scripts/test-wifi-signal-meter.sh` (`-Wall -Wextra -Werror -pedantic`). It covers the five-sample rolling average, invalid sample rejection, reset behaviour and the four RSSI strength thresholds.
- The scanner implementation and corresponding test cases passed a strict C++11 compile/run (`-Wall -Wextra -Werror -pedantic`) after correcting the expected ordering to match strongest-first RSSI sorting. The checked-in shell runner provides the same repeatable command for a full repository checkout.
- Automated review follow-up: all five inline review threads were answered and resolved. The settings enums/state and scanner/renderer instances are declared with their required includes; all public settings draw methods guard a null display target; the selected SSID buffer is explicitly null-terminated after copying.
- **Arduino IDE Verify and upload (user-supplied build log, 2026-11-25):** passed with ESP32 core 3.3.12 / esptool 5.3.1 and the recorded Waveshare ESP32-S3 16 MB / OPI PSRAM FQBN. Build reported 1,195,063 bytes program storage (37% of the 3,145,728-byte application partition), 99,844 bytes global dynamic memory (30%), leaving 227,836 bytes. The ESP32-S3 image and merged 16 MB flash image were generated; the application write completed with `Hash of data verified`, followed by a hard reset via RTS.
- **Physical validation of the available-networks layout (user-confirmed 2026-11-25):** the user confirmed the three-row layout, larger text and signal bars pass hardware regression, in addition to the previously confirmed scan discovery/joining, finger-following scroll, bounded elasticity, six-frame settle animation and preserved dashboard interactions. The subsequent removal of the routine status line, security-icon treatment and the latest spacing/icon alignment revisions have not yet been revalidated on hardware.
- **Redraw follow-up (2026-11-25):** Wi-Fi modal drawing now targets the existing full-screen `tabTransitionCanvas`, then returns the display target to the physical panel and calls `flush()` once. This follows the same off-screen composition pattern used by the Forecast viewport/graph to avoid multiple small panel writes. `WiFiSettingsRenderer::beginPage()` no longer performs an unnecessary second body `fillRect` after the full `fillScreen()` clear. The user subsequently confirmed the physical regression passed on that revision, including scan navigation; the latest refinement replaces button paging with touch scrolling, which must be rechecked.
- **Initial availability-badge refinement (2026-11-25, superseded by draft PR #56 follow-up):** Added scan-derived profile availability on menu entry, alongside password Show / Hide, 180 ms key feedback and the five-sample RSSI header icon. At that point the badges displayed Checking during scans and Unknown on failed/incomplete scans. The later retained-snapshot change in Section 11 removes the transient CHECKING badge, keeps last-known AVAILABLE/UNAVAILABLE values during background scans and preserves the last successful snapshot after a failed scan. The earlier password and header-icon behaviours remain unchanged.
- **Touch-scroll and modal-close follow-up (2026-11-25):** Removed PREV/NEXT from the available-network footer and made the scan viewport vertically scrollable with CST816 coordinate tracking and the extracted `ScrollController` calculations. Rows follow the finger at fractional-pixel positions, use 20 px maximum overscroll with divisor-3 resistance, and settle to the nearest row over six 8 ms smoothstep frames. Partial rows are clipped while keeping status and the Saved/Rescan footer fixed, and hit-testing accounts for the fractional offset. Rescan returns the list to the top. A tap on the header Wi-Fi indicator closes the modal from any settings screen, while the same hit area still opens settings from Weather/Forecast. The user confirmed this scroll, elasticity, animation and modal interaction all passed physical regression.
- **Three-row scan presentation follow-up (2026-11-25):** Changed the scan viewport to three evenly distributed 43 px row slots (41 px cards plus consistent 2 px gaps). Increased SSID and security text to size 2 and replaced the dBm value with four ascending bars that map to the established -55 / -67 / -75 / -85 dBm signal thresholds. The common `ScanRowHeight` / `ScanRowsVisible` geometry keeps clipping, tap selection, maximum-scroll calculation and row snap steps aligned. The user confirmed this revision passed hardware regression, including the three-row layout and signal-bar presentation.
- **Security-icon and scan-header refinement (2026-11-25):** Removed the routine result-count/swipe hint from the Available Networks header while retaining scanning, empty-result, failure and explicit-message states. Replaced OPEN / SECURE labels with simple Arduino_GFX security glyphs; unsupported security modes retain their warning. This intermediate visual treatment was superseded by the alignment refinement below.
- **Lock alignment and scan-layout spacing (2026-11-25):** The lock now appears on the SSID line immediately after the network name and only when a password is required; open networks omit it. The SSID is measured and shortened as necessary to reserve room before the lock and signal bars. Moved the Available Networks heading down from y=43 to y=46, raised the row viewport from y=76 to y=72, and positioned scanning/error status at y=63 between the heading and rows. `ScanRowsTop` remains the single source of truth for drawing, clipping, scrolling and touch hit-testing. The latest update vertically centres the SSID/lock and signal-bar groups within each 41 px card. The row-overflow mask now covers the full possible row travel from `ScanRowsTop - ScanRowHeight + 1` and redraws the fixed header after masking, preserving the blue divider when a row passes over it during an upward drag. This was the pre-merge validation gate for the intermediate spacing/lock alignment revision. The subsequent PR #55 final revision was merged and its final hardware layout regression was user-confirmed; see the PR #55 validation record below.

- Existing Wi-Fi UI scope remains limited to open and supported WPA personal networks; WPA-Enterprise, WEP, WAPI, hidden SSIDs and unknown security modes remain unsupported. The NVS encryption limitation is unchanged.


- **Saved-profile row parity (2026-11-25):** Replaced the compact 24 px saved-profile rows and size-1 SSID labels with the same 43 px row slots / 41 px cards and size-2 SSID text used by Available Networks. Both list screens now share a three-row viewport at y=72, the same clipping mask, fractional finger-following scroll, bounded edge resistance and six-frame / 8 ms snap animation. All five saved profiles remain accessible by scrolling; Preferred/Current and the availability tag occupy a lower line beneath the SSID. Profile hit-testing adds the active scroll offset, and switching between Saved and Scan resets to the top. This earlier saved-profile row-parity revision was later superseded by the selected-row styling and validated as part of merged PR #55.

- **Selected saved-profile row treatment (2026-11-25):** Removed the PREFERRED/CURRENT text labels from saved-profile rows. The preferred or active profile now receives an accent outline around its card. The size-2 SSID and Available/Unavailable badge share one line and are vertically centred within the 41 px card; long SSIDs are shortened to reserve the badge area. This earlier selected-row styling revision was later included in merged PR #55 and validated by the user.

- **Saved-profile availability-tag inset (2026-11-25):** Moved the 98 px availability tag 8 px inward from the saved card's right edge, keeping its vertical centring while giving it clear right-side padding inside the outlined row. SSID shortening uses the badge's updated x position. The user later confirmed this final inset revision during PR #55's hardware validation; PR #55 is merged.


## 11. Follow-up slice 5 — manager-owned connection recovery

**Branch:** `phase2/05-connectivity-retry-policy`  
**Status:** Merged in PR #56 at `32a9e3908b5af96759590c94cd8a3a123a1ac223`. The user confirmed the three strict C++11 runners, final Arduino Verify/upload and full physical retry/recovery plus saved-profile availability-refresh regression. Final build: 1,202,271 bytes program storage; 100,740 bytes global dynamic memory; 226,940 bytes remaining. The application image hash was verified and the board hard-reset via RTS.

### Recovery policy

- `ConnectivityManager` adds `RetryWaiting` to its state machine. The state is considered pending by `isConnecting()`, so WeatherApp and the Wi-Fi settings flow continue to wait without blocking.
- The default policy allows two retries after the initial association attempt. The existing 20-second connection timeout remains per attempt. Backoff is exponential: 2 seconds, then 4 seconds, capped at 8 seconds.
- Immediate backend start failures and per-attempt timeouts both consume the same retry budget.
- Loss of an established link starts a fresh bounded recovery sequence for the currently configured profile.
- If the ESP32 driver restores the link while the manager is waiting, the manager accepts the connection, clears the timer and resets the retry budget.
- An explicit `disconnect()` cancels pending retries. A later explicit `connect()` starts a fresh budget.
- The device loop defers manager-initiated retries while the asynchronous user-facing Wi-Fi scan is active. Driver-managed recovery can still be observed during this pause.
- The manager does not own credentials and does not roam through the saved-profile list. At boot the composition root configures the saved preferred profile. A user-selected candidate is only persisted as preferred after successful association; the existing settings flow restores the previous preferred profile if the candidate fails.

### Saved-profile availability freshness

The saved-profile badges are based on the most recent successfully completed visible-network scan. The composition root starts a scan immediately when Profiles opens and refreshes every 30 seconds while that screen remains visible. A connected/disconnected edge triggers an immediate scan when Profiles is open. If the edge occurs on another settings screen, a pending refresh is retained and starts when Profiles becomes visible; if a scan is already active at the time of the edge, a follow-up scan is scheduled after it completes. If a scan start or completion fails, the next attempt is scheduled after 5 seconds. The scan remains asynchronous; the policy does not start a second scan while one is active. Moving to another settings screen pauses the periodic refresh, and returning to Profiles starts/resumes scanning when due.

`WiFiAvailabilitySnapshot.h` retains the SSID set from the last completed scan independently of the active scanner. Starting a scan clears the live scanner's working buffer, but not the snapshot used by the saved-profile rows. Failed scans also leave the snapshot untouched. The badges therefore keep their last known `AVAILABLE` / `UNAVAILABLE` values during background checks, and no `CHECKING` badge is displayed. A successful completion replaces the snapshot and redraws the screen; if no successful scan has ever completed, rows display `UNKNOWN`.

`WiFiAvailabilityRefreshPolicy.h` isolates the cadence and uses unsigned elapsed-time arithmetic so it remains safe across `millis()` rollover. Both automatic refresh and the manual scan action record their attempt time. The connectivity loop continues to defer manager-owned association retries only for the duration of an active scan. The settings update path observes connected/disconnected edges, redraws the connection-status line in place, and records a pending immediate availability scan. The request is retained if Profiles is not visible or another scan is already active, then dispatched once Profiles is visible and the scanner is idle.

### Host coverage added

`sh scripts/test-connectivity-manager.sh` covers successful association, immediate backend start failures, exponential/capped backoff, per-attempt timeouts, retry-budget exhaustion, link-loss recovery, driver reconnect during backoff, timer rollover, explicit disconnect cancellation and deferral while Wi-Fi scanning is active. The saved-profile refresh cadence has a separate strict C++11 runner, `sh scripts/test-wifi-availability-refresh-policy.sh`, covering immediate scan, 30-second refresh, visibility/overlap guards, 5-second failed-scan retry, connection-edge requests and timer rollover. `sh scripts/test-wifi-availability-snapshot.sh` covers unknown-before-first-scan, stable last-known badges during scanning and scan failure, replacing the snapshot after a successful scan, empty successful results and reset.

**Final validation record (merged PR #56):** the user confirmed all three strict C++11 connectivity/availability suites passed, including `sh scripts/test-wifi-availability-snapshot.sh`, and confirmed final Arduino Verify/upload plus the physical retry/recovery and saved-profile availability-refresh regression. The application image hash was verified and the board hard-reset via RTS. This supersedes the earlier pre-merge note that the snapshot runner still needed to be run from the device checkout.

**Firmware build/upload validation for the periodic-refresh revision before the retained-snapshot fix (user-supplied log, 2026-11-25):** Arduino IDE Verify passed using the recorded ESP32-S3 16 MB / OPI PSRAM FQBN, ESP32 core 3.3.12 and esptool 5.3.1. Build footprint: 1,201,603 bytes program storage (38% of the 3,145,728-byte application partition); 99,940 bytes global dynamic memory (30% of 327,680 bytes), leaving 227,740 bytes. The 1,201,744-byte application image was written and `Hash of data verified`; the upload ended with a hard reset via RTS. This is compile-time/global-memory footprint, not a runtime heap/PSRAM measurement. The retained-snapshot and connection-edge implementation was added afterward and requires a fresh Verify/upload. The supplied log does not include a serial boot confirmation or validation of the corrected in-place row refresh.

**Final validation (merged PR #56):** the user confirmed the final Arduino Verify/upload and full physical retry/recovery and saved-profile availability-refresh regression, including the retained last-successful scan snapshot and in-place status refresh while Profiles remained open. All three strict C++11 connectivity/availability suites passed. The validation is recorded in the PR #56 close-out above; no new runtime free-heap/largest-block/PSRAM sample is claimed.

## 12. Follow-up slice 6 — Google Wi-Fi geolocation scan capability

**Branch:** `phase2/06-wifi-geolocation-scan-capability`  
**PR:** [#57 — Extract Google Wi-Fi geolocation scan capability](https://github.com/mdrmx/esp32-gadget/pull/57)  
**Status:** Implemented and validated for the intended scan-extraction path. The user reran `sh scripts/test-wifi-geolocation-scanner.sh` after the final workspace-buffer refinement and confirmed `WiFiGeolocationScanner tests passed.` Arduino IDE Verify/upload and general physical regression passed on 2026-11-26. Google → IP → configured-coordinate API-failure fault injection is deliberately deferred by user decision; these branches remain unverified and are non-blocking for PR #57.

### Ownership boundary

- `WiFiGeolocationScanner.h` defines the platform-neutral `WiFiGeolocationAccessPoint` observation and injected `WiFiGeolocationScanBackend` contract.
- `WiFiGeolocationScanner` owns Google-positioning candidate policy: globally administered unicast MAC eligibility, the reserved `00:00:5E` exclusion, zero-BSSID rejection, RSSI bounds, BSSID deduplication, descending RSSI order and the strongest-15 bound.
- `Esp32WiFiGeolocationScanBackend.h` is the ESP32 adapter. It performs the existing passive synchronous scan using `WiFi.scanNetworks(false, false, true, 120)`, copies BSSID/RSSI/channel data and releases scan results with `WiFi.scanDelete()`.
- `LocationService` receives a `WiFiGeolocationScanner&` from the sketch composition root. It no longer includes `WiFi.h` or calls `WiFi.status()`, `WiFi.scanNetworks()`, `WiFi.BSSID()`, `WiFi.RSSI()`, `WiFi.channel()` or `WiFi.scanDelete()`. Its provider orchestration is gated by the caller-supplied connection state.
- Google request construction and the existing Google Wi-Fi → IP geolocation → configured-coordinate fallback order remain unchanged. Google still requires at least two eligible APs. This extraction does not make scanning or HTTP/TLS asynchronous.

### Host validation

`sh scripts/test-wifi-geolocation-scanner.sh` compiles with strict C++11, `-Wall -Wextra -Werror -pedantic`. The user reran it after the final optimisation to reuse the caller-provided output buffer as the selection workspace on 2026-11-26; result: `WiFiGeolocationScanner tests passed.` Coverage includes MAC filtering, reserved/zero addresses, RSSI bounds, BSSID deduplication, strongest-15 ordering, unreadable scan entries, output capacity, empty/failed scans and platform result cleanup.

### Device validation record

- [x] Arduino IDE Verify on the Waveshare ESP32-S3 16 MB / OPI PSRAM target using ESP32 core 3.3.12 / esptool 5.3.1.
- [x] Build: 1,203,379 bytes program storage (38% of 3,145,728 bytes); 100,748 bytes global dynamic memory (30% of 327,680 bytes); 226,932 bytes remaining.
- [x] Upload: bootloader, partition table, boot-app and 1,203,520-byte application image writes all reported `Hash of data verified`; the board hard-reset via RTS.
- [x] General physical regression: user confirmed the physical regression tests passed on 2026-11-26.
- [x] Scanner host suite, Arduino Verify/upload and general physical regression are complete for the intended extraction path.
- [ ] **Deferred — non-blocking by user decision:** fault-inject insufficient/failed Google scans and verify fall-through to IP geolocation, then fault-inject IP failure and verify configured coordinates. The user has no device mechanism to force these provider failures. These branches remain unverified and are explicitly not a merge gate.

**Validation boundary:** the scanner behaviour, firmware build/upload and general physical regression are complete. Google/IP API-failure fault injection is deliberately deferred by user decision, remains unverified and is non-blocking for PR #57. The existing Google → IP → configured-coordinate order is preserved by the extraction. A deterministic provider-result test seam may be considered in a separate future task, but is not required for this PR.


 
## 13. Follow-up slice 7 — network HTTP transport boundary

**Branch:** `phase2/07-network-http-transport-boundary`  
**Base:** merged PR #57 at `8185eff26c955e5d24f425a2bb34856b1b87fc77`  
**Status:** Merged in PR #58 at `807c850afb1afb1588a874cb2e0acdc25032c3b3`. The structural test and Arduino IDE Verify passed; the user confirmed all physical regression tests passed on 2026-11-26. Runtime heap/largest-block/PSRAM profiling remains outstanding.

### Changes

- `HttpRequestClient.h` now includes `NetworkClientSecure.h` and owns `NetworkClientSecure` rather than `WiFiClientSecure`. In the pinned ESP32 Arduino core 3.3.12, `WiFiClientSecure` is an alias of `NetworkClientSecure`; `HTTPClient` accepts a `NetworkClient&`. This removes the direct Wi-Fi client-type dependency without changing request ownership, methods, timeouts, response handling or call-site behaviour.
- The existing explicit `TlsPolicy::InsecureCompatibility` remains unchanged. No certificate trust anchor was added and TLS certificate validation is still not enforced by the current call sites. Treat certificate validation as a separate security change.
- Weather icon preparation now checks `connectivityManager.isConnected()` instead of `WiFi.status()`. Wi-Fi-specific UI/status and driver operations (RSSI, scanning, profile association and settings) remain in the platform composition root and ESP32 Wi-Fi adapters; they are not app-level generic connectivity checks.
- `scripts/test-network-transport-boundary.sh` statically checks these source boundaries and the existing LocationService Wi-Fi isolation. It does not compile firmware or prove behaviour on hardware.

### Portability and limitations

This change targets the ESP32 core's `NetworkClient` / `NetworkClientSecure` TCP/IP stack. It does **not** provide generic arbitrary-modem support or implement PPP. A future modem using ESP32's IP network interface may be able to use the same socket path, but this must be checked against the selected modem/library. A modem exposing only AT-command HTTP/TLS will need a separate request transport adapter. All request calls remain synchronous and retain the existing timeout and TLS policy.

### Validation record

- [x] User ran `sh scripts/test-network-transport-boundary.sh`; output: `Network transport boundary checks passed.`
- [x] Arduino IDE Verify passed on Waveshare ESP32-S3 using ESP32 core 3.3.12 / esptool 5.3.1, 16 MB flash, `app3M_fat9M_16MB` partition and OPI PSRAM.
- [x] User confirmed all physical regression tests passed on 2026-11-26.
- [x] Compile-time footprint: 1,203,415 bytes sketch (38% of 3,145,728-byte app partition); 100,748 bytes global variables (30% of 327,680-byte dynamic-memory region); 226,932 bytes reported remaining.
- [ ] Runtime heap / largest-block / PSRAM measurements remain a separate follow-up; they must not be inferred from compile-time figures.

**Phase 2 close-out:** PR #58 is merged. The separate TLS certificate-validation review, runtime heap/largest-block/PSRAM profile, NVS encryption configuration and any cellular-specific transport adapter remain follow-up decisions; none is implied by the HTTP client boundary extraction.

## 2026-12-17 update — Google positioning within the current location hierarchy

The PR #57 section above records the Google Wi-Fi scanner as a Phase 2 capability and correctly describes its internal network fallback order: Google Wi-Fi → IP geolocation → configured coordinates. That remains the order within the network lookup worker. It is no longer the complete platform-wide source hierarchy: the WPI430 / NEO-7M Serial1 provider is integrated (PR #79), and PR #80 gives a fresh GNSS fix higher priority than Google Wi-Fi, IP geolocation and configured fallback.

The network lookup may still complete after GNSS has published a fix. Its candidate can be rejected by platform arbitration, and a reverse-geocoded place name is accepted only if it still belongs to the exact selected fix. See [Phase 4 Location Coordination](PHASE4_LOCATION_COORDINATION.md) and [GNSS Hardware Validation](GNSS_HARDWARE_VALIDATION.md).

## Future companion voice transport boundary — deferred Phase 10

The proposed [Companion Voice Transport Architecture](COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md) is separate from this completed Phase 2 Wi-Fi connectivity work. The existing Gadget `ConnectivityManager` owns the current device's network-interface lifecycle and Wi-Fi association boundary; it is not a future multi-bearer voice-session selector.

The deferred companion proposal keeps LoRa as the permanent transport for text, location, SOS and device data, while voice may select among BLE-discovered/local Wi-Fi, cellular IP PTT and an independently assessed direct-radio bearer. A future `VoiceTransportManager` and bearer adapters would need their own explicit design. Do not extend Phase 2 or modify the existing ConnectivityManager for this concept before Phase 10 is explicitly activated and the boundaries are reviewed.
