# Phase 4 — Platform location coordination

**Status:** P1 snapshot/background one-shot, P2 demand manager and P3 GNSS UART provider are merged into `main` (PRs #67–#79). P4 GNSS metadata and time-aware source arbitration are implemented on `phase7/04-gnss-metadata-freshness-arbitration` for review. Maps remains a later application slice. See [GNSS Hardware Validation](GNSS_HARDWARE_VALIDATION.md).  
**Reviewed:** 2026-12-17  
**Merged baseline:** `6b3b04dd5a1dbbac8cf9c299a709a7d449a38ccc`  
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

Freshness uses wrap-safe elapsed-time subtraction against the monotonic `observedAtMs`. The current source-arbitration policy treats a GNSS coordinate as fresh for 5 seconds and network-derived coordinates for one hour; a stale measured coordinate is retained until a newer acceptable provider result replaces it. A configured fallback is valid but not measured. IP geolocation is coarse and must not claim an accuracy radius. Google Wi-Fi accuracy is reported only when returned by the API. GNSS metadata is typed separately: GGA supplies fix quality, satellites used and optional HDOP; GSA supplies fix type, satellites in the solution and optional PDOP/HDOP/VDOP. GGA and GSA have separate monotonic observation times because GSA has no UTC epoch. DOP is not converted into a metre-based accuracy radius.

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
8. The platform also continuously drains the WPI430 Serial1 UART in bounded main-loop slices. A coherent active RMC / positive-quality GGA pair publishes a GNSS coordinate; GGA/GSA quality records update snapshot metadata independently of whether a coordinate fix is currently available.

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

The WPI430 / NEO-7M hardware is now validated, but its software provider is not yet integrated. The session contract and provider lifecycle must be implemented against the confirmed UART interface; do not present Wi-Fi/IP lookup as live tracking.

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

After the background lookup worker initialises successfully, the current platform advertises one-shot capability up to `Balanced`: `LowPower` skips the Wi-Fi scan and uses coarse IP geolocation, while `Balanced` uses Google Wi-Fi positioning with IP fallback. `HighAccuracy` is rejected because no GNSS provider is integrated yet. If the worker fails to initialise (or demo mode is enabled), no provider capability is advertised and requests are rejected. Tracking capability is deliberately disabled in the live composition root, so `startTracking()` returns `ProviderUnavailable` rather than reporting a session that cannot receive updates. The tracking token and option-merging behaviour is tested with a simulated capable provider; that does not claim a live tracking provider exists.

Accepted one-shot requests survive the requesting app's suspension/closure and remain queued while offline, while a Wi-Fi scan or lookup is active, or while an app owns foreground network work. The platform submits them when connectivity and shared resources permit. A worker submission rejection requeues the batch; provider completion releases its request IDs, while success/failure is reflected through the shared snapshot. Do not ship a tracking method that reports success while no provider can honour it.

Weather currently only reads the snapshot. It does not call `resolve()`, start a one-shot request or own a worker. Its platform hooks expose the demand manager for a future explicit refresh control, but normal Weather startup/update remains passive. The configured fallback remains visible in the shared snapshot while acquisition is pending. P1 Weather waits for the initial provider workflow to finish before its own HTTP stage; when providers fail, Weather uses the configured fallback (or retained last-known measured fix) and preserves the source distinction when calling `WeatherDataService`.

Maps receives the same read-only snapshot reference and will receive the demand manager as a platform-owned service. It should request active tracking only for a mode that needs live movement updates; the current runtime correctly rejects that request until a continuous provider exists. A future app can request a one-shot refresh without owning a provider through the same bounded API.

## 7. Revised Phase 4 priority

| Priority | Slice | Outcome |
|---|---|---|
| P1 | Platform location snapshot and background one-shot acquisition | All apps can read one global fix; lookup starts after connectivity and never blocks touch/launcher/app updates; Weather becomes a snapshot consumer |
| P2 | Provider demand API and active-tracking session manager | Bounded consumer one-shot requests plus tracking-session tokens, option merging, release semantics and host coverage; no GNSS success reported before a provider exists |
| P3 | GNSS provider integration | Hardware validation, NMEA parser, Serial1 provider and shared-snapshot publication |
| P4 | GNSS quality and source policy | Typed receiver metadata, source priority, freshness, stale-fix fallback and GNSS reacquisition |

P1 and P2 are merged. P3 provider integration is merged through PR #79 and has passed user-reported device runtime checks. P4 quality metadata and source/freshness arbitration are the current implementation slice. The Map launcher tile remains a placeholder; Maps follows completion of the provider lifecycle and a map-data/routing decision.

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

The evidence, wiring table, antenna observations and capture caveats are recorded in [GNSS_HARDWARE_VALIDATION.md](GNSS_HARDWARE_VALIDATION.md). Hardware bring-up is closed. The platform-neutral NMEA parsing slice is now implemented on branch `phase7/01-platform-neutral-nmea-parser`; no ESP32 UART adapter or live GNSS provider has been integrated into firmware.

### Current implementation boundary

- P1 remains complete and unchanged. Applications continue to read the shared snapshot only.
- P2's bounded one-shot request and tracking-session manager merged through PR #78. The live provider configuration supports one-shot requests only; tracking remains explicitly unavailable.
- P3's platform-neutral NMEA parser was merged to `main` in PR #77. No ESP32 UART adapter, live GNSS provider orchestration or snapshot publisher integration exists yet.
- LocationSnapshotStore::Source::Gnss is already defined, but Snapshot does not contain satellites-used, fix type or DOP fields. Introduce a fixed-size typed GNSS metadata value without treating DOP as metres or populating accuracyRadiusMeters from HDOP.
- GNSS provider arbitration must protect a fresh GNSS fix from a late lower-priority Google Wi-Fi/IP result. Fix loss, stale GNSS data and reacquisition must preserve the existing last-known-good snapshot policy.
- The parser should be platform-neutral and strict-C++11-testable. The ESP32 adapter should drain UART data non-blockingly with bounded per-loop work; applications must never access Serial1 or parse NMEA themselves.

### Next development sequence

1. **Merged in PR #77:** add and test the platform-neutral NMEA parser; see the implementation details below.
2. **Implemented on branch `phase7/02-location-demand-manager` (pending review):** add the P2 one-shot request and tracking-session contract with fixed-capacity tokens, merged options, provider-capability rejection and host tests.
3. **Current slice — ESP32 Serial1 adapter/provider:** add bounded UART draining, NMEA sentence framing and coherent RMC/GGA fix publication through the main-loop snapshot publisher.
4. Add typed GNSS quality metadata and complete source-priority/freshness arbitration, including no-fix, fix-loss and reacquisition behaviour. A narrow GNSS-over-Wi-Fi/IP guard is included to prevent a late network result replacing a GNSS fix.
5. Connect tracking demand to a provider lifecycle/power policy, then run the focused location/application host suites, Arduino Verify and physical regression before considering P3 complete.

Maps remains P4 and is not part of this GNSS hardware acceptance.

### Step 1 implementation — platform-neutral NMEA parser

**Branch:** `phase7/01-platform-neutral-nmea-parser` (merged to `main` through PR #77)  
**Files:** `src/services/Nmea0183Parser.h`, `tests/host/gnss_nmea_parser_test.cpp`, `scripts/test-gnss-nmea-parser.sh`.

The parser slice contains three hardware-neutral pieces:

- `Nmea0183Parser` validates NMEA framing and mandatory XOR checksums, accepts GP/GN talker IDs, and decodes RMC, GGA, GSA and GSV into fixed-size value records. Other correctly checksummed sentence types (for example VTG/GLL) are reported as unsupported so a later receiver adapter can ignore them safely.
- `NmeaFixAssembler` pairs timestamped RMC and GGA records only when their talker IDs and UTC time-of-day match exactly. It emits a coordinate fix only when RMC status is active, both sentences contain valid coordinates and GGA fix quality is positive. Duplicate epochs, void RMC, no-fix GGA and mismatched timestamps do not emit a fix. GGA altitude and geoid-separation values are accepted only when their corresponding unit fields explicitly specify metres (`M`).
- `NmeaGsvAccumulator` assembles contiguous multi-sentence GSV fragments for one talker and publishes only a complete bounded satellite-view snapshot. Missing SNR fields remain explicitly unavailable rather than becoming zero.

The value records preserve date/time, signed decimal-degree coordinates, fix quality, satellites used, optional HDOP/PDOP/VDOP, altitude/geoid separation, speed/course, satellite identifiers and optional per-satellite signal strength. UTC fractions are represented to millisecond precision. The NMEA two-digit RMC date uses the conventional 80-year pivot (80–99 → 1980–1999; 00–79 → 2000–2079).

Standard GSA and GSV sentences do not carry UTC epoch timestamps. Their parsed values are therefore separate receiver-status observations; this slice does not falsely claim they are synchronised with a particular RMC/GGA coordinate epoch. The provider will own their freshness when it is implemented.

**Application boundary:** this parser is a platform service implementation detail. Weather, Maps and future applications must not instantiate it, read UART data or depend on NMEA sentence types. They continue to consume the shared location snapshot. The parser is not connected to `LocationSnapshotStore`, the sketch, Weather or Maps in this step.

**Validation on the development branch:** `sh scripts/test-gnss-nmea-parser.sh` passed with GCC and Clang under strict C++11 warnings. The same host test binary passed AddressSanitizer and UndefinedBehaviorSanitizer. The parser has fixed sentence/field/satellite bounds and no Arduino headers, `String`, dynamic allocation, UART or FreeRTOS dependency. The Phase 4 host workflow now invokes the new runner on pull requests.

**Explicitly not part of Step 1:** UART line buffering, Serial1 initialisation, receiver power control, GNSS provider scheduling, P2 tracking sessions, location-source priority, snapshot metadata extension and Maps integration. Those remain later slices in the sequence above.


### Step 3 implementation — ESP32 Serial1 adapter and GNSS provider

**Branch:** `phase7/03-esp32-gnss-provider` (under review)  
**Hardware:** Whadda WPI430 / u-blox NEO-7M on Waveshare ESP32-S3 Touch LCD 2.  
**UART:** Serial1, 9600 baud, 8N1, GPIO44 RX and GPIO43 TX (receiver TXD -> ESP32 RX; receiver RXD -> ESP32 TX).

The slice adds:

- `Nmea0183StreamBuffer`, a fixed-capacity, platform-neutral byte-to-sentence framer. It accepts CR, LF and CRLF endings, ignores boot/noise bytes before '$', bounds sentence length, drops non-printable input, and resynchronises on a new '$'. Its strict C++11 host runner covers CRLF/LF, leading noise, back-to-back sentences, resynchronisation, overflow recovery and parser hand-off.
- `Esp32GnssProvider`, the thin ESP32 adapter/provider. It owns the injected `HardwareSerial`, configures the confirmed UART pins/baud and drains at most 128 bytes per platform-loop pass. It does not wait for a sentence terminator or a fix. Parsed RMC/GGA pairs are passed to the existing `NmeaFixAssembler`; only coherent active RMC plus positive-quality GGA pairs become provider fixes. Invalid, unsupported, framing and overlong counters are exposed for diagnostics.
- `weatherDashboard.ino` initialises Serial1 outside deterministic demo mode and advances the provider on every main-loop pass, whether the launcher or an application is active. The provider never draws, accesses Weather state or mutates the snapshot directly. The main loop publishes coordinates with source `Gnss`, the monotonic receive time and no metre-based accuracy radius.
- A minimal precedence guard prevents an already-published GNSS fix or its cleared display name from being overwritten by delayed Wi-Fi/IP coordinate or reverse-geocoding messages. Full source-priority/freshness policy, stale-fix expiry, fix-loss/reacquisition and GNSS quality metadata remain the next implementation slice.

The receiver has no separately wired power-enable control in the validated hardware setup. This initial slice therefore leaves it powered and continuously drains the UART stream in live mode; demo mode leaves Serial1 uninitialised. The P2 manager continues to advertise only the current Wi-Fi/IP one-shot capability and no live tracking capability. This PR does not claim that tracking tokens control GNSS power or provider cadence.

**Validation in this slice:** the new stream-buffer runner is added to the Phase 4 strict C++11 GitHub Actions workflow. Device-side Arduino Verify, upload and physical GNSS/UI regression remain pending.
