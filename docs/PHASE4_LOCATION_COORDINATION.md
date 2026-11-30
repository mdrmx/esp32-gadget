# Phase 4 — Platform location coordination

**Status:** P1 implementation is in place. Nine host suites, Arduino Verify, the physical hardware regression and successful-path runtime memory/stack profiling are user-confirmed. Four adjacent Wi-Fi/transport host suites, startup heap-delta snapshots and a dedicated provider-failure responsiveness run remain outstanding.  
**Reviewed:** 2026-11-30  
**Branch:** `phase4/05-platform-location-coordinator`  
**Canonical roadmap:** [`PLATFORM_REFACTOR_ROADMAP.md`](../PLATFORM_REFACTOR_ROADMAP.md)

## 1. Purpose

Location is a platform service shared by every application. It must not be resolved only because Weather starts, and an application must not need to block its own lifecycle while a provider scan or network request runs.

The platform maintains one shared, latest-known location snapshot. Applications can read it without triggering acquisition. Acquisition is platform-owned and independent of the selected app or launcher state.

The model has two different consumer behaviours:

1. **Snapshot consumers** (Weather): read the most recently published fix and its metadata. Reading does not activate a provider or cause a network request.
2. **Tracking consumers** (Maps/navigation): request an active tracking session. The platform activates suitable providers, publishes subsequent fixes into the same snapshot and releases provider demand when the session ends.

The platform schedules a one-shot lookup after startup connectivity and eligible retry/stale conditions. A consumer-triggered `requestOneShot(options)` API is a separate demand operation planned for P2; reading the snapshot never starts acquisition. One-shot demand remains distinct from an active tracking session.

## 2. Ownership boundaries

- The platform owns the provider implementations, Wi-Fi scan coordination, network requests, GNSS power/lifecycle, acquisition cadence, retry/backoff and snapshot publication.
- Applications own their own presentation and domain state. They consume the shared snapshot and must not access a GNSS UART, Wi-Fi scanning API or geolocation HTTP endpoint directly.
- The active application does not own the lifetime of location acquisition. The launcher can remain visible while the initial lookup runs.
- Location acquisition must never draw to the display, mutate Weather data, call application callbacks or touch application-owned state from a worker task.
- The device main loop remains the sole publisher of the shared snapshot. Worker-to-loop communication uses a bounded queue containing fixed-size value records; no cross-task Arduino `String` object or graphics object is shared.

## 3. Shared location snapshot

The shared snapshot represents the latest known fix and carries enough provenance for a consumer to decide whether it is suitable.

Required fields:

- Latitude and longitude.
- Source: configured fallback, Google Wi-Fi positioning, IP geolocation or GNSS.
- Optional accuracy radius (only when the provider actually supplies one).
- Observation time from the device monotonic millisecond clock.
- Fix validity and publication status.
- Optional human-readable display name.
- A monotonically incremented revision so consumers can detect a new fix or place-name update without polling a provider.

Freshness is evaluated by consumers against `observedAtMs` using wrap-safe elapsed-time subtraction. A configured fallback is a valid configured coordinate pair, but it is not a measured device position. IP geolocation is coarse and may identify an ISP/VPN exit; it must not claim an accuracy radius. Google Wi-Fi accuracy is reported only when returned by the API. GNSS reports the receiver's fix quality/accuracy when available.

When a refresh begins, the current good snapshot is retained. A failed refresh must not erase a previous usable fix. The status indicates that a lookup is in progress or that the latest attempt failed; it does not discard known coordinates.

## 4. Acquisition lifecycle

### 4.1 Boot and connectivity

1. Initialise the snapshot with the configured fallback coordinates so offline applications always have a known fallback.
2. Draw the launcher and start platform Wi-Fi association as already implemented.
3. The platform loop observes connectivity. Once the link is connected and the Wi-Fi scan resource is available, it submits one background location request.
4. The location worker performs the existing provider sequence (Google Wi-Fi positioning, then IP geolocation, then configured fallback) away from the UI/main-loop task.
5. As soon as a coordinate fix is resolved, the worker posts that fix to the platform loop. The loop publishes it immediately, before optional reverse geocoding.
6. Reverse geocoding is a separate optional worker stage. A place-name update increments the snapshot revision but does not replace the coordinate fix or its source/accuracy.
7. The launcher, touch sampling, clock, connectivity and active app continue to update throughout the lookup.

If the device boots offline, the fallback is available immediately and the platform begins acquisition after connectivity is restored. Failed attempts use a bounded retry cadence; they must not create a tight retry loop.

### 4.2 One-shot refresh

A one-shot request asks the platform for a fresh fix. It is accepted/rejected immediately and does not block the caller. Multiple concurrent requests are coalesced into the current acquisition where appropriate; the platform owns provider priority and serialization.

### 4.3 Active tracking

A tracking consumer acquires a session token and releases it when tracking ends. Options can express the desired update interval, preferred accuracy and minimum movement threshold. The service merges simultaneous demand and chooses the provider cadence/power state; apps do not start independent polling loops.

For Maps, the expected lifecycle is:

- Open map: display the latest snapshot immediately, even if it is coarse or stale.
- Enter live-navigation mode: request an active tracking session.
- While acquiring GNSS: keep the map interactive and mark the current snapshot as awaiting a fresh fix.
- On each provider update: publish a new snapshot revision; Maps redraws only when its own policy requires it.
- Leave live-navigation mode or close Maps: release the session. If no consumer needs live updates, the platform may reduce cadence or power down GNSS.

A GNSS provider is not yet integrated in the current hardware baseline. The session contract and provider lifecycle must be implemented against the selected receiver and its actual interface; do not present Wi-Fi/IP lookup as live tracking.

## 5. Concurrency and resource rules

- The current `LocationService::resolve()` path is synchronous: ESP32 passive Wi-Fi scanning and HTTPS requests can hold the caller for several seconds. Moving the call into `loop()` does not make it asynchronous.
- The first background implementation uses one low-priority, platform-owned worker. It runs the existing synchronous provider sequence off the UI/main-loop task and sends bounded result messages back to the loop. The loop alone mutates the snapshot.
- Do not parallelise Google, IP and reverse-geocoding requests. Preserve the existing fallback order and execute them sequentially.
- Coordinate the worker's passive Wi-Fi scan with the user-facing Wi-Fi network scanner. They must not call the Wi-Fi scan API concurrently. If the scan resource is busy, defer the location request or the user-facing scan using a bounded policy; do not silently overlap them.
- Defer `ConnectivityManager` association retries while the location worker owns the active interface. Allow the current lookup to finish or time out, then resume reconnect attempts on the next platform-loop pass.
- The worker must not call display/touch APIs or application hooks. It must not hold a lock while waiting on HTTP/TLS.
- The current TimeAPI call is also synchronous. The platform defers TimeAPI synchronisation while the location worker is active, then resumes it after the worker's completion message. The initial location lookup is started after the loop's current TimeAPI stage, so the two TLS clients do not run concurrently.
- Use fixed-size request/result records and bounded queues. Copy API-key inputs into task-owned request storage only for the duration of the request. Never log API keys or commit them.
- Use a conservative worker stack/priority and record the resulting heap/largest-block/PSRAM measurements. Build-size figures are not a substitute for runtime memory measurements.
- Existing `HttpRequestClient` insecure-TLS compatibility remains a separately tracked security limitation; this location refactor must not imply certificate verification has been fixed.

## 6. Application contract

The intended public shape is:

```cpp
LocationSnapshotStore::Snapshot snapshot() const;
LocationRequestId requestOneShot(const LocationOptions& options);
LocationSessionId startTracking(const LocationOptions& options);
void stopTracking(LocationSessionId session);
```

P1 exposes the shared snapshot as a read-only reference to apps (Weather receives `const LocationSnapshotStore*` through its hooks and exposes `sharedLocationSnapshot()`) and runs the platform-scheduled startup/retry one-shot. A consumer-callable `requestOneShot()` is not yet exposed; it belongs with the P2 demand API. Do not ship a tracking method that reports success while no provider can honour it. The eventual tracking manager should use fixed-capacity sessions/tokens and provide explicit rejection when capacity or provider support is unavailable.

Weather only reads the snapshot. It does not call `resolve()`, start a one-shot request or own a worker. The configured fallback remains visible in the shared snapshot while acquisition is pending. P1 Weather waits for the initial provider workflow to finish before its own HTTP stage; when providers fail, Weather uses the configured fallback (or retained last-known measured fix) and preserves the source distinction when calling `WeatherDataService`.

Maps receives the same read-only snapshot reference and requests active tracking only for a mode that needs live movement updates. A future app can request a one-shot refresh without owning a provider once the P2 consumer-demand API is implemented.

## 7. Revised Phase 4 priority

| Priority | Slice | Outcome |
|---|---|---|
| P1 | Platform location snapshot and background one-shot acquisition | All apps can read one global fix; lookup starts after connectivity and never blocks touch/launcher/app updates; Weather becomes a snapshot consumer |
| P2 | Provider demand API and active-tracking session manager | Bounded consumer one-shot requests plus tracking-session tokens, option merging, release semantics and host coverage; no GNSS success reported before a provider exists |
| P3 | GNSS provider integration | Hardware-backed location updates, source/accuracy/freshness metadata, power/lifecycle and device tests |
| P4 | Maps application integration | First non-Weather app consumes snapshot and requests tracking; validate app switching and shared services end-to-end |

P1 is the current branch scope. The existing launcher and lifecycle manager remain in place; this work extends the platform-service layer and does not add a Maps application or change the launcher catalogue.

## 8. P1 implementation and acceptance checklist

- [x] Add `LocationSnapshotStore` as a strict-C++11-testable shared snapshot model with coordinates, source, optional accuracy, timestamp, status, place name and revision.
- [x] Preserve configured coordinates as an explicit fallback snapshot, distinct from measured provider fixes.
- [x] Add `Esp32LocationLookupWorker`: one low-priority core-0 task, fixed-size request/result records and bounded FreeRTOS queues. The current worker reserves a 16 KB task stack and reports `uxTaskGetStackHighWaterMark(nullptr)` in its completion message. On ESP32-S3, Espressif documents this result in bytes ([ESP-IDF RAM usage guidance](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/performance/ram-usage.html)); the actual high-water value still requires an on-device run.
- [x] Split `LocationService::resolveCoordinates()` from optional `resolvePlaceName()`; publish coordinates before reverse geocoding.
- [x] Start acquisition from the platform loop after Wi-Fi connects, independently of launcher/app state, including offline-to-online recovery.
- [x] Prevent the background Google Wi-Fi scan from overlapping the user-facing Wi-Fi settings scan.
- [x] Remove provider acquisition from WeatherApp. Weather receives a read-only `const LocationSnapshotStore*`, exposes `sharedLocationSnapshot()`, and waits asynchronously for the initial platform workflow to finish before its own HTTP stage; app input remains serviced.
- [x] Add focused host tests and runners for snapshot semantics and Weather's no-acquisition lifecycle.
- [x] Extract the platform lookup cadence/resource gates into `LocationAcquisitionPolicy`, a strict-C++11 policy with no Arduino, Wi-Fi or FreeRTOS dependencies. The sketch supplies live state and performs the accepted worker request.
- [x] Add `sh scripts/test-location-acquisition-policy.sh` covering initial connectivity gating, first lookup while an app is active/Weather is waiting, scan/worker exclusion, app-active retry/refresh suppression, five-minute failed-attempt backoff, one-hour measured-fix refresh and wrap-safe retry timing.
- [x] User-reported strict C++11 host results (2026-11-30): `test-location-snapshot`, `test-weather-app-asset-preparation`, `test-application-launcher-renderer`, `test-bottom-edge-swipe-gesture` and `test-application-manager` passed. The ApplicationManager fixture was updated to the P1 snapshot contract before its passing rerun.
- [x] User-reported scheduling-policy host suite: `sh scripts/test-location-acquisition-policy.sh` passed (2026-11-30).
- [x] User-reported existing host suites: `sh scripts/test-connectivity-manager.sh`, `sh scripts/test-wifi-availability-refresh-policy.sh` and `sh scripts/test-wifi-availability-snapshot.sh` passed (2026-11-30).
- [x] User-reported adjacent Wi-Fi/transport host suites (2026-11-30): `sh scripts/test-wifi-backend.sh`, `sh scripts/test-wifi-geolocation-scanner.sh`, `sh scripts/test-wifi-network-scanner.sh` and `sh scripts/test-network-transport-boundary.sh` all passed.
- [x] User confirms the physical hardware regression passes on the Waveshare device, including the background location behaviour: acquisition does not freeze the UI, and Weather skips its location-wait stage when a usable snapshot is already available.
- [x] Record normal successful-path runtime heap/PSRAM and worker stack values from the Serial Monitor (2026-11-30; see measurements below).
- [ ] Capture equivalent measurements during slow and failed provider paths if those fault cases are later exercised.
- [ ] Run one dedicated provider-outage/failure case while observing launcher/touch/clock responsiveness and record the worker stack result. The ordinary physical hardware regression is already passed and must not be repeated for this item.

P1 is not complete until host, firmware and device gates are recorded separately. The worker's successful compilation alone does not prove the display remains responsive under provider timeouts.

**Memory-profile capture instructions:** the live-data build compiles out `DEBUG_PRINTF`, so the worker's stack line was already visible but the old heap summary was not. The branch now prints sparse `[MEMORY]` diagnostics directly through `Serial.printf`; no debug-mode change is needed. Open Arduino IDE Serial Monitor at **115200 baud**, reset the board, and copy the three `[MEMORY]` lines: after display-buffer allocation (before worker creation), after location-worker creation, and after the first lookup finishes. Also copy `[LOCATION] Worker stack minimum free: ... bytes of 16384 bytes.` The heap line reports current internal free heap, largest internal free block, internal minimum-ever-free heap, PSRAM total/free/minimum-ever-free. The stack line reports the worker's minimum unused stack observed during that lookup; larger is better. The initial pass gives a normal-path measurement. Capture a further pair of lines after any deliberately slow or failed lookup that is already part of the planned provider-fault validation; do not repeat the general physical regression merely to collect these measurements.



**User-supplied runtime memory capture (2026-11-30):** Two successful Google Wi-Fi lookup/reverse-geocoding runs reported worker stack minimum-free values of 10,284 and 10,204 bytes from the 16,384-byte allocation. The lowest observed unused stack is therefore 10,204 bytes (about 62.3% unused; approximately 6,180 bytes reached the high-water usage point). The accompanying post-lookup heap snapshot reports 191,236 bytes current internal free heap, 98,292 bytes largest free internal block, 135,224 bytes internal minimum-ever-free heap, 8,388,608 bytes total PSRAM and 8,085,360 bytes current free PSRAM (8,076,048 bytes PSRAM minimum-ever-free). These are healthy-looking successful-path headroom figures and do not indicate immediate heap or stack pressure. Only the post-lookup [MEMORY] snapshot was included in the supplied excerpt, so the worker's incremental heap cost cannot yet be isolated against the pre-worker and post-create checkpoints. On the next normal reset, retain the two startup [MEMORY] lines before and after worker creation; this does not require repeating the UI regression. No slow/failing-provider stack measurement is claimed. Stack high-water values are in bytes on ESP32-S3, as documented by Espressif.

### Remaining P1 device check: provider outage

The normal physical regression is already user-confirmed passed. Do not repeat that full regression. One additional, targeted failure-path check remains because the provider calls have not yet been observed failing while the worker is active.

1. Keep the Wi-Fi access point running, but temporarily block WAN/internet access for the Waveshare device (ideally with a per-device router rule). Do not turn off the access point or disconnect the device from Wi-Fi: `ConnectivityManager` checks link association, and the worker must still be allowed to start.
2. Open Serial Monitor at 115200 baud and reset the device. Wait for `[LOCATION] Background lookup started.`
3. While the lookup is pending, make a brief check that launcher/touch/clock input still responds. This is only a focused interaction check during the forced provider failure, not a repeat of the ordinary regression.
4. Wait for Google Wi-Fi positioning and IP geolocation to fail, followed by the configured-fallback message and `[LOCATION] Background lookup finished (success=0)`. Capture the `[LOCATION] Worker stack minimum free` line and the post-lookup `[MEMORY]` line.
5. Restore internet access. A failed attempt uses the existing five-minute backoff, so do not interpret the absence of an immediate retry as a fault.

A router rule that drops outbound traffic may exercise the HTTP connect/read timeout; a rule that actively rejects traffic may fail faster. Record which behaviour occurred. This validates provider-failure handling and UI responsiveness during that attempt. It does not claim a deliberately delayed successful HTTP response test.

### P1 implementation notes (2026-11-30)

The first implementation slice is present on `phase4/05-platform-location-coordinator`:

- `src/services/LocationSnapshot.h` defines the shared fixed-size snapshot and revision/provenance rules.
- `src/services/Esp32LocationLookupWorker.h` owns a single background task and bounded FreeRTOS request/result queues. Provider work remains sequential and synchronous inside that task; only the main loop publishes messages into the snapshot.
- `LocationService::resolveCoordinates()` returns a fix without reverse geocoding. The worker posts that coordinate fix first and blocks on a bounded acknowledgement queue until the loop publishes it; only then does it optionally post a place-name update.
- `src/services/LocationAcquisitionPolicy.h` owns the testable scheduling decisions: worker/connectivity/scan gates, first lookup independent of app selection, retry backoff, measured-fix staleness and the rule that repeat acquisition waits for the launcher. `weatherDashboard.ino` supplies current state, performs the worker request and delegates connectivity-retry arbitration to the same policy.
- The worker and Wi-Fi settings scanner are mutually exclusive. Connectivity association retries are deferred while the worker owns the interface. A failed provider refresh does not replace an existing measured fix.
- `WeatherApp` now has a `WaitingForLocation` state, receives `const LocationSnapshotStore*` in its hooks and exposes a read-only `sharedLocationSnapshot()` accessor. It no longer calls a geolocation provider. Weather's data adapters obtain measured coordinates from the shared snapshot; station coordinates returned by Weather remain Weather-local fallback query state.
- The coordinate snapshot becomes readable before reverse geocoding completes. Weather waits until the worker releases its network work before starting its own HTTP stages, avoiding simultaneous location and Weather TLS requests. Other future apps can read the snapshot as soon as the coordinate message is published.

The new focused test commands are `sh scripts/test-location-snapshot.sh` and `sh scripts/test-weather-app-asset-preparation.sh`. The user reported both passing on 2026-11-30, along with the launcher-renderer and bottom-edge-swipe suites. The first pass exposed a compile-time mismatch in `tests/host/application_manager_test.cpp`: its fixture still used the removed `Hooks::resolveLocation` field and `State::ResolvingLocation`. The fixture was changed to supply a configured-fallback `LocationSnapshotStore`, a platform acquisition-complete callback and the current `WaitingForLocation` state; the user reran `sh scripts/test-application-manager.sh` and confirmed `ApplicationManager tests passed.` on 2026-11-30. The user also confirmed device hardware validation passes: acquisition proceeds in the background without freezing the interface, and Weather bypasses its location-wait stage once a usable shared snapshot is already available. Connectivity/scanner results and detailed runtime heap/PSRAM/worker-stack measurements have not been reported. Explicit slow/failure-provider interaction coverage remains an additional device-validation gate. In particular, 16 KB of task stack is a design allocation, not a measured memory result.

## 9. Follow-up decisions

- Confirm the GNSS receiver, serial interface, update cadence, antenna placement and power control before implementing P2/P3 provider code.
- Choose stale-fix thresholds per consumer rather than imposing one global expiry that could make offline Weather unusable.
- Decide whether Wi-Fi positioning should run on every network reconnect or only when the snapshot exceeds its age threshold.
- Review TLS trust-anchor configuration for Google, IP and reverse-geocoding endpoints.
