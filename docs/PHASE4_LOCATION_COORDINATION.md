# Phase 4 — Platform location coordination

**Status (updated 2026-12-19):** P1 snapshot/background one-shot, P2 demand manager, P3 GNSS UART provider, P4 metadata/source arbitration and P5 tracking-demand integration are merged (PRs #67–#81). The integrated outdoor device test produced a user-verified coordinate within about 2–3 m of ground truth and demonstrated fallback → Google Wi-Fi → GNSS → Google Wi-Fi after GNSS staleness. Maps is the third registered application and the Maps MVP is complete through PRs #82–#84. The final PR #84 strict C++11 workflow passed ([run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136)). The user confirms Wi-Fi settings restoration, tile-boundary panning, zoom/tile/cache behaviour, outdoor follow/recenter and extended runtime all pass on the Waveshare device. See [Maps raster-tile MVP](MAPS_RASTER_MVP.md). Tracking changes publication demand only; the WPI430 remains continuously powered/read because no enable line is wired.
**Reviewed:** 2026-12-17  
**Merged baseline:** `6b3b04dd5a1dbbac8cf9c299a709a7d449a38ccc`  
**Canonical roadmap:** [`PLATFORM_REFACTOR_ROADMAP.md`](../PLATFORM_REFACTOR_ROADMAP.md)

## 1. Purpose

Location is a platform service shared by every application. It must not be resolved only because Weather starts, and an application must not need to block its own lifecycle while a provider scan or network request runs.

The platform maintains one shared, latest-known location snapshot. Applications can read it without triggering acquisition. Acquisition is platform-owned and independent of the selected app or launcher state.

The model has two different consumer behaviours:

1. **Snapshot consumers** (Weather): read the most recently published fix and its metadata. Reading does not activate a provider or cause a network request.
2. **Tracking consumers** (Maps/navigation): request an active tracking session. The platform activates suitable providers, publishes subsequent fixes into the same snapshot and releases provider demand when the session ends.

The platform schedules a one-shot lookup after startup connectivity and eligible retry/stale conditions. The P2 `requestOneShot(options)` API is implemented; reading the snapshot never starts acquisition. One-shot demand remains distinct from an active tracking session.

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

Freshness uses wrap-safe elapsed-time subtraction against the monotonic `observedAtMs`. The current source-arbitration policy treats a GNSS coordinate as fresh for 5 seconds and network-derived coordinates for one hour; a stale measured coordinate is retained until a newer acceptable provider result replaces it. A configured fallback is valid but not measured. IP geolocation is coarse and must not claim an accuracy radius. Google Wi-Fi accuracy is reported only when returned by the API. GNSS metadata is typed separately: GGA supplies fix quality, satellites used and optional HDOP; GSA supplies fix type, satellites in the solution and optional PDOP/HDOP/VDOP. GGA and GSA have separate monotonic observation times because GSA has no UTC epoch. DOP is not converted into a metre-based accuracy radius.

When a refresh begins, the current good snapshot is retained. A failed refresh must not erase a previous usable fix. The status indicates that a lookup is in progress or that the latest attempt failed; it does not discard known coordinates.

## 4. Acquisition lifecycle

### 4.1 Boot and connectivity

1. Initialise the snapshot with the configured fallback coordinates so offline applications always have a known fallback.
2. Draw the launcher and start platform Wi-Fi association as already implemented.
3. The platform loop observes connectivity. Once the link is connected and the Wi-Fi scan resource is available, it submits one background location request.
4. In parallel with the network lookup, the platform continuously drains the WPI430 Serial1 provider in bounded main-loop slices. A coherent active RMC / positive-quality GGA pair can publish a GNSS coordinate.
5. The background network worker performs its own candidate sequence (Google Wi-Fi positioning, then IP geolocation, then configured fallback) away from the UI/main-loop task. Overall source arbitration ranks a fresh GNSS fix above Google Wi-Fi, IP geolocation and configured fallback.
6. As soon as a network candidate is resolved, the worker posts it to the platform loop. The loop applies source/freshness arbitration before publishing; a rejected candidate does not replace the selected snapshot.
7. Reverse geocoding is a separate optional worker stage. A place-name update is accepted only when its originating source and observation timestamp still match the selected coordinate fix; it never changes the coordinate source or accuracy.
8. The launcher, touch sampling, clock, connectivity and active app continue to update throughout network lookup.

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
- Leave live-navigation mode or close Maps: release the session. Provider cadence or power changes are hardware-specific; the current WPI430 wiring does not permit receiver power control or UART duty cycling.

The WPI430 / NEO-7M hardware and ESP32 Serial1 provider are integrated (PR #79). The UART remains continuously read outside deterministic demo mode because the validated wiring has no power-enable line. P5 connects P2 session demand to a separate tracking sample stream. The first fresh GNSS fix in each tracking lifetime is published immediately; subsequent samples require both the merged minimum interval and movement threshold. A newly observed fix just before the interval expires remains eligible and is reconsidered on later platform-loop passes. After GNSS loss, availability becomes false and the first fresh reacquired fix is published immediately, even when the normal interval or movement gate would otherwise suppress it. Releasing the final session deactivates and clears the stream. This is demand-managed sample publication, not receiver power management or UART cadence control.

## 5. Concurrency and resource rules

- The provider operations remain synchronous within the dedicated location worker: ESP32 passive Wi-Fi scanning and HTTPS requests can take several seconds. Running them in the platform-owned worker rather than on the main-loop task is what keeps the UI and touch processing responsive.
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

P1 exposes the shared snapshot as a read-only reference to apps (Weather receives `const LocationSnapshotStore*` through its hooks and exposes `sharedLocationSnapshot()`) and runs the platform-scheduled startup/retry one-shot.

**P2 implementation (merged through PR #78):** `LocationDemandManager` provides a bounded consumer one-shot queue (four outstanding request IDs) and bounded tracking-session tokens (four sessions). A platform provider batch coalesces pending one-shot requests using the strongest requested accuracy. Active tracking sessions merge to the shortest update interval, smallest movement threshold and strongest accuracy; stopping a token recomputes demand from the remaining sessions. All options are validated and all operations are strict-C++11 host-testable.

Provider capabilities are configured independently: the background network worker advertises one-shot demand up to `Balanced` when it starts successfully; the Serial1 GNSS provider advertises tracking up to `Balanced` when its UART adapter is configured. This means a tracking session can be accepted while the service waits for its first valid GNSS fix; it does not guarantee satellite lock. `LocationTrackingPublisher` reads the merged active-session options and maintains a separate GNSS sample stream. The first fresh GNSS fix in each tracking lifetime is emitted immediately; subsequent samples require both the requested minimum interval and minimum displacement from the last emitted sample. A fix encountered before the interval gate opens is not consumed and may be reconsidered on a later loop pass. After stale/lost GNSS, a fresh reacquired fix is published immediately to resume the stream. `hasFreshSample(nowMs)` uses the latest current GNSS input timestamp, not the timestamp of the last filtered/emitted sample, so a stationary device remains available while fresh GNSS input continues. The demand manager increments a tracking-lifetime generation on each zero-to-one session transition, allowing stop/restart to reset the publisher even when no inactive poll occurred. `HighAccuracy` remains unsupported. UART remains continuous because no power-enable line is wired, and the shared latest-known snapshot continues to receive every valid GNSS fix.

Accepted one-shot requests survive the requesting app's suspension/closure and remain queued while offline, while a Wi-Fi scan or lookup is active, or while an app owns foreground network work. The platform submits them when connectivity and shared resources permit. A worker submission rejection requeues the batch; provider completion releases its request IDs, while success/failure is reflected through the shared snapshot. Do not ship a tracking method that reports success while no provider can honour it.

Weather currently only reads the snapshot. It does not call `resolve()`, start a one-shot request or own a worker. Its platform hooks expose the demand manager for a future explicit refresh control, but normal Weather startup/update remains passive. The configured fallback remains visible in the shared snapshot while acquisition is pending. P1 Weather waits for the initial provider workflow to finish before its own HTTP stage; when providers fail, Weather uses the configured fallback (or retained last-known measured fix) and preserves the source distinction when calling `WeatherDataService`.

Maps should receive the read-only latest-known location snapshot, the platform-owned demand manager and the read-only `LocationTrackingPublisher` sample stream. It should request a session only for modes that need live movement updates, then release its token when leaving that mode. The publisher exposes whether a session is active, the latest tracking sample and whether that sample remains supported by a fresh current GNSS input; sample freshness is not inferred from the age of the last filtered publication. A one-shot refresh remains distinct from active tracking.

## 7. Revised Phase 4 priority

| Priority | Slice | Outcome |
|---|---|---|
| P1 | Platform location snapshot and background one-shot acquisition | All apps can read one global fix; lookup starts after connectivity and never blocks touch/launcher/app updates; Weather becomes a snapshot consumer |
| P2 | Provider demand API and active-tracking session manager | Bounded consumer one-shot requests plus tracking-session tokens, option merging, release semantics and host coverage — merged PR #78 |
| P3 | GNSS provider integration | Hardware validation, NMEA parser, Serial1 provider and shared-snapshot publication — merged PRs #77–#79 |
| P4 | GNSS quality and source policy | Typed receiver metadata, source priority, freshness, stale-fix fallback, exact-fix place-name protection and GNSS reacquisition — merged PR #80 |
| P5 | Tracking-demand integration | Connect P2 tracking sessions to a separate GNSS sample stream with merged interval/movement filtering, while preserving continuous UART draining and shared snapshot freshness |

P1–P4 are merged (PRs #67–#80). P4 host CI passed all 16 strict C++11 stages, and the user-confirmed integrated outdoor test reports 53.528735, -2.267590 within about 2–3 m of ground truth. P5 is merged through PR #81; all 17 strict C++11 host workflow stages pass on the review-fixed head ([run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268)). The first Maps application is now merged in PR #82; the physical smoke validation is recorded above and in §13. More extensive P4 fix-loss/stale-fallback/reacquisition checks remain a separate device regression. The receiver remains continuously read because no power-enable line is wired. The Map launcher tile is no longer a placeholder.

## 8. P1 implementation and acceptance checklist

- [x] Add `LocationSnapshotStore` as a strict-C++11-testable shared snapshot model with coordinates, source, optional accuracy, timestamp, status, place name and revision.
- [x] Preserve configured coordinates as an explicit fallback snapshot, distinct from measured provider fixes.
- [x] Add `Esp32LocationLookupWorker`: one low-priority core-0 task, fixed-size request/result records and bounded FreeRTOS queues. The worker reserves a 16 KB task stack and reports `uxTaskGetStackHighWaterMark(nullptr)` in its completion message. On ESP32-S3 this is reported in bytes; the user measured 10,204 bytes minimum free from the 16,384-byte allocation on the successful provider path ([ESP-IDF RAM usage guidance](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-guides/performance/ram-usage.html)).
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
**Deferred, non-blocking P1 follow-ups:** capture worker heap/stack measurements during deliberately slow or failed provider requests, isolate the worker's incremental heap cost using pre-worker/post-create checkpoints, and add provider-failure fault injection when that becomes a priority. These are not required to close the accepted P1 scope. The ordinary physical hardware regression is already passed and does not need to be repeated.

**Memory-profile instrumentation:** the live-data build compiles out `DEBUG_PRINTF`, so the worker's stack line was already visible but the old heap summary was not. The branch now prints sparse `[MEMORY]` diagnostics directly through `Serial.printf`. Successful-path measurements have been collected and recorded below. The same output includes before-worker and after-worker-creation checkpoints, which can be retained during a future routine startup capture if the incremental allocation delta becomes useful; this comparison is not a current P1 blocker. The worker stack line reports minimum unused stack during the lookup; larger is better.



**User-supplied runtime memory capture (2026-11-30):** Two successful Google Wi-Fi lookup/reverse-geocoding runs reported worker stack minimum-free values of 10,284 and 10,204 bytes from the 16,384-byte allocation. The lowest observed unused stack is therefore 10,204 bytes (about 62.3% unused; approximately 6,180 bytes reached the high-water usage point). The accompanying post-lookup heap snapshot reports 191,236 bytes current internal free heap, 98,292 bytes largest free internal block, 135,224 bytes internal minimum-ever-free heap, 8,388,608 bytes total PSRAM and 8,085,360 bytes current free PSRAM (8,076,048 bytes PSRAM minimum-ever-free). These are healthy-looking successful-path headroom figures and do not indicate immediate heap or stack pressure. Only the post-lookup [MEMORY] snapshot was included in the supplied excerpt, so the worker's incremental heap cost cannot yet be isolated against the pre-worker and post-create checkpoints. Capturing that delta is optional follow-up profiling, not a P1 acceptance blocker. No slow/failing-provider stack measurement is claimed. Stack high-water values are in bytes on ESP32-S3, as documented by Espressif.

### Deferred follow-up: provider-failure injection

Provider-failure and deliberately slow-response fault injection are intentionally deferred and are not part of the current P1 close-out. No WAN blocking, router changes or repeat of the physical regression are requested. The normal successful-provider path, physical responsiveness regression, 13 host suites, firmware Verify and runtime heap/stack observations are complete for the current scope. Revisit provider-failure injection when testing retry/fallback hardening or before introducing additional providers.

### P1 implementation notes (2026-11-30)

The P1 implementation was developed on `phase4/05-platform-location-coordinator` and merged into `main` through PR #67:

- `src/services/LocationSnapshot.h` defines the shared fixed-size snapshot and revision/provenance rules.
- `src/services/Esp32LocationLookupWorker.h` owns a single background task and bounded FreeRTOS request/result queues. Provider work remains sequential and synchronous inside that task; only the main loop publishes messages into the snapshot.
- `LocationService::resolveCoordinates()` returns a fix without reverse geocoding. The worker posts that coordinate fix first and blocks on a bounded acknowledgement queue until the loop publishes it; only then does it optionally post a place-name update.
- `src/services/LocationAcquisitionPolicy.h` owns the testable scheduling decisions: worker/connectivity/scan gates, first lookup independent of app selection, retry backoff, measured-fix staleness and the rule that repeat acquisition waits for the launcher. `weatherDashboard.ino` supplies current state, performs the worker request and delegates connectivity-retry arbitration to the same policy.
- The worker and Wi-Fi settings scanner are mutually exclusive. Connectivity association retries are deferred while the worker owns the interface. A failed provider refresh does not replace an existing measured fix.
- `WeatherApp` now has a `WaitingForLocation` state, receives `const LocationSnapshotStore*` in its hooks and exposes a read-only `sharedLocationSnapshot()` accessor. It no longer calls a geolocation provider. Weather's data adapters obtain measured coordinates from the shared snapshot; station coordinates returned by Weather remain Weather-local fallback query state.
- The coordinate snapshot becomes readable before reverse geocoding completes. Weather waits until the worker releases its network work before starting its own HTTP stages, avoiding simultaneous location and Weather TLS requests. Other future apps can read the snapshot as soon as the coordinate message is published.

The user reported all 13 P1/adjacent host suites passing on 2026-11-30. The first ApplicationManager run exposed a stale fixture using the removed `Hooks::resolveLocation` field and `State::ResolvingLocation`; the fixture was updated to supply a configured-fallback `LocationSnapshotStore`, a platform acquisition-complete callback and the current `WaitingForLocation` state, then `sh scripts/test-application-manager.sh` passed. The user also confirmed the physical hardware regression: acquisition proceeds in the background without freezing the interface, and Weather bypasses its location-wait stage once a usable shared snapshot is available. Successful-path runtime internal-heap/PSRAM and worker-stack measurements are recorded above. Remaining P1 evidence is optional additional profiling (the pre-worker/post-create heap delta and deliberately slow/failing provider measurements) plus the deliberately deferred provider-outage/failure injection; do not repeat the general physical regression.

## 9. Follow-up decisions

- The WPI430 interface is confirmed: 9600-baud UART, GPIO44 RX and GPIO43 TX. Hardware/power bring-up is complete; implement the parser and platform provider without blocking the main loop.
- Choose stale-fix thresholds per consumer rather than imposing one global expiry that could make offline Weather unusable.
- Decide whether Wi-Fi positioning should run on every network reconnect or only when the snapshot exceeds its age threshold.
- Review TLS trust-anchor configuration for Google, IP and reverse-geocoding endpoints.

## 10. GNSS hardware validation and P2/P3 handover (2026-12-17)

The Whadda WPI430 / u-blox NEO-7M is physically validated on the Waveshare ESP32-S3 Touch LCD 2. The temporary serial passthrough confirmed continuous NMEA reception on Serial1 at 9600 baud, using GPIO44 RX and GPIO43 TX. The final outdoor capture ran for 2 minutes 47 seconds and contains 168 RMC, GGA and GSA epochs. All 168 RMC records were active, all 168 GGA records reported autonomous fix quality 1, and all 168 GSA records reported 3D mode. Six to eight satellites were used; HDOP was 0.97–2.46 (median 1.75), PDOP 1.63–3.42 (median 2.65), and VDOP 1.31–2.60 (median 2.00). The user confirmed the final reported coordinate was within 2–4 metres of their actual position.

The evidence, wiring table, antenna observations and capture caveats are recorded in [GNSS_HARDWARE_VALIDATION.md](GNSS_HARDWARE_VALIDATION.md). The platform-neutral NMEA parser, P2 demand manager and ESP32 Serial1 provider are merged through PRs #77–#79; PR #80 adds typed metadata and source/freshness arbitration, including the exact-fix place-name guard. The integrated outdoor runtime result is recorded in §11 and [GNSS_HARDWARE_VALIDATION.md](GNSS_HARDWARE_VALIDATION.md).

### Current implementation boundary

- P1 remains complete and unchanged. Applications continue to read the shared snapshot only.
- P2's bounded one-shot request and tracking-session manager merged through PR #78. PR #80 added GNSS metadata and source arbitration; P5 now connects the session tokens to a GNSS sample publisher. Tracking sessions do not switch receiver power or stop UART draining.
- P3's platform-neutral parser, bounded Serial1 adapter and live provider were merged through PRs #77 and #79. The provider publishes coherent RMC/GGA fixes through the main-loop snapshot publisher; user-confirmed device tests previously exercised both GNSS-first and Wi-Fi-first startup orders.
- PR #80 adds typed GGA/GSA metadata and source/freshness arbitration. GGA and GSA observations have independent monotonic timestamps; DOP is not converted into `accuracyRadiusMeters`.
- GNSS provider arbitration must protect a fresh GNSS fix from a late lower-priority Google Wi-Fi/IP result. Fix loss, stale GNSS data and reacquisition must preserve the existing last-known-good snapshot policy.
- The parser should be platform-neutral and strict-C++11-testable. The ESP32 adapter should drain UART data non-blockingly with bounded per-loop work; applications must never access Serial1 or parse NMEA themselves.

### Next development sequence

1. **Merged in PR #77:** add and test the platform-neutral NMEA parser; see the implementation details below.
2. **Merged in PR #78 — P2 one-shot request and tracking-session contract:** fixed-capacity tokens, merged options, provider-capability rejection and host tests.
3. **Merged through PR #79 — ESP32 Serial1 adapter/provider:** bounded UART draining, NMEA sentence framing and coherent RMC/GGA fix publication through the main-loop snapshot publisher.
4. **Implemented on PR #80:** add typed GNSS quality metadata and source-priority/freshness arbitration, including no-fix, stale-candidate and reacquisition policy.
5. **P5 implemented on `phase7/05-gnss-tracking-demand-integration`:** configure GNSS tracking capability and publish a separate session-scoped sample stream using merged interval/movement demand. All 17 strict C++11 host workflow stages pass. Arduino Verify and physical tracking start/stop/cadence/movement tests remain. The receiver remains continuously read because no power-enable pin is wired. P4 fix-loss/stale-fallback/reacquisition device regression is still outstanding.

Maps is now implemented as the first tracking consumer in merged PR #82; see §13. This application-level slice is separate from raw GNSS hardware acceptance.

### Step 1 implementation — platform-neutral NMEA parser

**Branch:** `phase7/01-platform-neutral-nmea-parser` (merged to `main` through PR #77)  
**Files:** `src/services/Nmea0183Parser.h`, `tests/host/gnss_nmea_parser_test.cpp`, `scripts/test-gnss-nmea-parser.sh`.

The parser slice contains three hardware-neutral pieces:

- `Nmea0183Parser` validates NMEA framing and mandatory XOR checksums, accepts GP/GN talker IDs, and decodes RMC, GGA, GSA and GSV into fixed-size value records. Other correctly checksummed sentence types (for example VTG/GLL) are reported as unsupported so a later receiver adapter can ignore them safely.
- `NmeaFixAssembler` pairs timestamped RMC and GGA records only when their talker IDs and UTC time-of-day match exactly. It emits a coordinate fix only when RMC status is active, both sentences contain valid coordinates and GGA fix quality is positive. Duplicate epochs, void RMC, no-fix GGA and mismatched timestamps do not emit a fix. GGA altitude and geoid-separation values are accepted only when their corresponding unit fields explicitly specify metres (`M`).
- `NmeaGsvAccumulator` assembles contiguous multi-sentence GSV fragments for one talker and publishes only a complete bounded satellite-view snapshot. Missing SNR fields remain explicitly unavailable rather than becoming zero.

The value records preserve date/time, signed decimal-degree coordinates, fix quality, satellites used, optional HDOP/PDOP/VDOP, altitude/geoid separation, speed/course, satellite identifiers and optional per-satellite signal strength. UTC fractions are represented to millisecond precision. The NMEA two-digit RMC date uses the conventional 80-year pivot (80–99 → 1980–1999; 00–79 → 2000–2079).

Standard GSA and GSV sentences do not carry UTC epoch timestamps. Their parsed values are therefore separate receiver-status observations; this slice does not falsely claim they are synchronised with a particular RMC/GGA coordinate epoch. The integrated provider now retains and timestamps those observations independently.

**Application boundary:** this parser is a platform service implementation detail. Weather, Maps and future applications must not instantiate it, read UART data or depend on NMEA sentence types. They continue to consume the shared location snapshot. The parser is not connected to `LocationSnapshotStore`, the sketch, Weather or Maps in this step.

**Validation on the development branch:** `sh scripts/test-gnss-nmea-parser.sh` passed with GCC and Clang under strict C++11 warnings. The same host test binary passed AddressSanitizer and UndefinedBehaviorSanitizer. The parser has fixed sentence/field/satellite bounds and no Arduino headers, `String`, dynamic allocation, UART or FreeRTOS dependency. The Phase 4 host workflow now invokes the new runner on pull requests.

**Explicitly not part of Step 1:** UART line buffering, Serial1 initialisation, receiver power control, GNSS provider scheduling, P2 tracking sessions, location-source priority, snapshot metadata extension and Maps integration. Those remain later slices in the sequence above.


### Step 3 implementation — ESP32 Serial1 adapter and GNSS provider

**Branch:** `phase7/03-esp32-gnss-provider` (merged through PR #79)
**Hardware:** Whadda WPI430 / u-blox NEO-7M on Waveshare ESP32-S3 Touch LCD 2.  
**UART:** Serial1, 9600 baud, 8N1, GPIO44 RX and GPIO43 TX (receiver TXD -> ESP32 RX; receiver RXD -> ESP32 TX).

The slice adds:

- `Nmea0183StreamBuffer`, a fixed-capacity, platform-neutral byte-to-sentence framer. It accepts CR, LF and CRLF endings, ignores boot/noise bytes before '$', bounds sentence length, drops non-printable input, and resynchronises on a new '$'. Its strict C++11 host runner covers CRLF/LF, leading noise, back-to-back sentences, resynchronisation, overflow recovery and parser hand-off.
- `Esp32GnssProvider`, the thin ESP32 adapter/provider. It owns the injected `HardwareSerial`, configures the confirmed UART pins/baud and drains at most 128 bytes per platform-loop pass. It does not wait for a sentence terminator or a fix. Parsed RMC/GGA pairs are passed to the existing `NmeaFixAssembler`; only coherent active RMC plus positive-quality GGA pairs become provider fixes. Invalid, unsupported, framing and overlong counters are exposed for diagnostics.
- `weatherDashboard.ino` initialises Serial1 outside deterministic demo mode and advances the provider on every main-loop pass, whether the launcher or an application is active. The provider never draws, accesses Weather state or mutates the snapshot directly. The main loop publishes coordinates with source `Gnss`, the monotonic receive time and no metre-based accuracy radius.
- PR #79 included an initial guard against delayed lower-priority messages. PR #80 extends this to full source/freshness arbitration and exact originating-fix checks for reverse-geocoded place names.

The receiver has no separately wired power-enable control in the validated hardware setup. The P3 implementation therefore left it powered and continuously drained the UART stream in live mode; demo mode leaves Serial1 uninitialised. At that stage the P2 manager advertised only network one-shot capability. P5 subsequently adds a separate session-scoped sample stream; it still does not control receiver power or UART read cadence.

**Validation:** strict C++11 stream-buffer/provider tests are included in the Phase 4 host workflow. The user confirmed P3 Arduino Verify/upload and physical runtime acquisition-order tests in both GNSS-first and Wi-Fi-first sequences. P4 Arduino Verify and physical fix-loss/stale-fallback/reacquisition tests remain outstanding.

## 11. Integrated P4 runtime validation — 2026-12-17

The user tested the integrated provider outdoors. GNSS published **53.528735, -2.267590**, which the user independently matched to their actual position to approximately **2–3 metres**. The initial GGA status reported quality 1 and six satellites; a later GSA observation reported a 3D fix with six satellites and PDOP 3.30 / HDOP 2.00 / VDOP 2.62.

The background Google Wi-Fi lookup then returned **53.528716, -2.267614** with an API-reported accuracy radius of about 20 m. This candidate was rejected while the fresh GNSS snapshot remained selected. The Google candidate's reverse-geocoded name (`Bury`) was also ignored because its originating fix did not match the selected snapshot. The two coordinates are approximately 2.6 m apart; this is a consistency check, not a guarantee of 2.6 m accuracy.

The same integrated build was previously observed indoors with intermittent GGA quality 0/1, GSA fix-type changes and only 3–4 satellites; DOP values varied widely. The user reported a more specific Weather place name indoors than with Google-only positioning, but the supplied log does not independently establish which selected coordinate produced that display name. Do not treat indoor place-name specificity as positional accuracy.

P4 host CI passed all 16 strict C++11 stages and PR #80 is merged. Remaining device validation: P4 Arduino Verify; sustained runtime; valid-fix loss and five-second stale transition; network fallback taking over; and GNSS reacquisition regaining priority. P5 adds host-tested tracking sample cadence and movement filtering. Device verification must confirm session start emits the next fresh GNSS fix, merged interval/movement thresholds are honoured, and stopping the final session deactivates the tracking sample stream. The WPI430 has no wired power-enable line, so UART acquisition must remain continuous.

## 12. P5 — tracking-demand integration (merged PR #81)

**Merged:** [PR #81 — Connect GNSS tracking sessions to filtered sample stream](https://github.com/mdrmx/esp32-gadget/pull/81), merge commit `564b74cc7ea387b3ae802ff6383a2e2c6454fe59`. The final review-fixed head passed all 17 strict C++11 workflow stages in [run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268).

- The platform configures network one-shot capability only when the location worker starts, and GNSS tracking capability when the WPI430 Serial1 adapter is configured. Both advertise a maximum accuracy preference of `Balanced`; no metre-based accuracy guarantee is added.
- `LocationTrackingPublisher` produces a separate, read-only sample snapshot for active tracking consumers. It accepts only fresh GNSS fixes; the network fallback remains useful for ordinary location/weather snapshots but is not treated as a live tracking sample.
- The first fresh GNSS fix after a session becomes active is emitted immediately. Later samples require both the aggregate `updateIntervalMs` and `minimumMovementMeters`; movement is measured from the last emitted sample so small displacements accumulate. A fix blocked by the interval or movement filter is not consumed, so the platform may reconsider it on a later loop pass when time advances or merged session options change.
- The platform loop updates this publisher after GNSS and network source arbitration. `platformLocationTrackingPublisher()` exposes a const view consumed by the Maps application merged in PR #82.
- Releasing the final tracking session deactivates the stream and clears its sample. If GNSS is unavailable or stale, the session can remain active while the stream reports no fresh sample. A fresh reacquired fix publishes immediately, bypassing interval/movement filtering once availability returns; this also detects a stale observation gap when the publisher was not polled during the gap. While GNSS input remains fresh, a stationary device may retain the last emitted sample without that sample being incorrectly marked stale; `hasFreshSample(nowMs)` is based on the latest GNSS input timestamp. Movement-rejected fixes remain eligible for reconsideration when active sessions change the merged threshold.
- The shared `LocationSnapshotStore` continues to receive every coherent GNSS fix to preserve source freshness and global latest-known location. Tracking options do not throttle UART draining or global snapshot updates.
- The WPI430 has no wired power-enable line. P5 therefore implements demand-aware sample publication only; it does not claim provider power management or receiver duty cycling.
- Distance filtering stays in single precision. Coordinate differences are calculated in degrees before conversion to radians, and longitude deltas are wrapped to the shortest signed difference so antimeridian crossings retain the correct short displacement.

The strict C++11 runners are `sh scripts/test-location-tracking-publisher.sh` and `sh scripts/test-location-demand-manager.sh`. Coverage includes early-fix reconsideration and duplicate suppression at the interval boundary, stationary sessions with continuing fresh GNSS input, recovery after a missed polling interval, stale availability, immediate nearby-fix recovery, cached-fix reconsideration after a movement-threshold change, short latitude displacement, antimeridian crossing, stop/restart with and without an intervening publisher update, generation transitions, movement accumulation, timestamp wrap, session aggregation/relaxation and final-session release. The final 17-stage P5 workflow passed in [run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268). The first Maps app consumer merged in PR #82; its final 18-stage strict C++11 workflow passed before merge in [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601). The user confirms the initial physical Maps smoke validation passes; extended measured cadence/movement, final-session release, stale/recovery and suspend/resume checks are optional follow-up.


## 13. Maps consumer and raster viewport — merged PRs #82–#84

Maps is the first consumer of the merged P5 tracking stream and the third registered application. MapsApp receives the shared location store, demand manager and publisher as platform-owned references. It starts a Balanced tracking session (1 s interval, 5 m minimum movement) only after an explicit Start action and releases the token on Stop or application suspension; resume starts stopped. The platform continues to drain Serial1 and advance source arbitration/publication before application updates. The UI retains source, coordinates, provider accuracy where supplied, GGA/GSA metadata and tracking freshness.

PR #83 added the raster basemap; PR #84 completed the tiled viewport and interaction model. The 304 × 128 viewport displays native 256 × 256 XYZ tiles using a six-entry PSRAM LRU cache and the shared background HTTP worker. Panning suspends follow mode; zoom levels 13–19 preserve the geographic centre; recenter restores follow mode. The live location marker and tile viewport remain separate from the shared location acquisition lifecycle. Wi-Fi settings close now redraws the full Maps frame, while tile arrival uses a map-region refresh. See Maps raster-tile MVP for the full implementation and provider record.

The PR #82 strict C++11 workflow passed all 18 stages (run 50282742601). The PR #84 final strict C++11 workflow passed (run 50390541136). The user confirms all Maps-specific device tests pass: preferences overlay restoration, tile-boundary panning, zoom/tile/cache behaviour, outdoor follow and recentering, and extended runtime without observed memory pressure, rendering artefacts or stalled tile requests. Maps MVP validation is complete.

The platform continues to acquire GNSS continuously because the WPI430 has no wired power-enable line. A tracking session changes publication demand; it does not power-cycle the receiver or throttle UART ingestion.

## 14. Future remote peer locations — deferred Phase 10

The proposed [LoRa companion ecosystem](LORA_COMPANION_ECOSYSTEM_INVESTIGATION.md) may eventually add positions from other people's companion devices to Maps. This is future scope only; no remote-peer location service or radio integration is implemented by the completed Phase 4/7 work.

Preserve the current location ownership contract:

- `LocationSnapshotStore` and the existing GNSS/network source arbitration continue to represent the Gadget's own local position only.
- A remote companion's position must never be published as a local GNSS/network fix or influence local source priority, freshness or tracking-session state.
- A future platform-owned peer-location service should maintain a separate bounded collection keyed by authenticated device identity. Each record should include sequence/revision, GNSS observation time, local receive time, coordinate, provider-supplied accuracy where available, battery and link status.
- Maps may consume that collection as a separate overlay and must visibly distinguish fresh, stale and last-known remote observations from the Gadget's own marker.
- LoRa remains the permanent data transport for peer locations and text regardless of the currently selected voice bearer.

See [Companion Voice Transport Architecture](COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md) for the proposed data/voice separation and future service boundaries. This section does not reopen the completed Maps MVP or authorise Phase 10 implementation.
