# GNSS hardware validation — Whadda WPI430 / u-blox NEO-7M

> **Current status (2026-12-19):** The GNSS provider, source arbitration and tracking publisher are merged. Maps is now a functional raster-map application, not only a tracking diagnostic screen. PRs #82–#84 are merged and the user confirms the Wi-Fi overlay, tile navigation/cache, outdoor follow/recenter and extended-runtime device checks pass. This supersedes earlier entries below that describe Maps as having no basemap or only an initial tracking smoke test; those entries remain historical records of the state at the time.

**Status (updated 2026-12-18):** WPI430 hardware bring-up and P1–P5 GNSS software integration are complete through merged PRs #77–#81. The integrated outdoor source-arbitration test produced a user-verified position within about 2–3 m of ground truth and exercised fallback → Google Wi-Fi → GNSS → Google Wi-Fi after GNSS became stale. PR #82 has merged the first Maps tracking consumer into `main` at `315ceb5bea7fff7c98b7a31873aaeb162cb1b7c9`. Its latest 18-stage strict C++11 workflow passed ([run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601)). The user confirms the current Maps physical smoke validation passes: the Start Tracking control responds on the Waveshare device, and the in-car test showed stable live coordinates following vehicle movement. No laptop/Serial Monitor log was captured during the drive. The absence of console output when pressing Start is expected: the Maps button handler does not currently emit Serial diagnostics. The merged Maps application's initial physical smoke-test acceptance is complete; detailed cadence/threshold measurement and extended stop, suspend/resume and loss/reacquisition testing remain possible follow-up regression work, not blockers for this PR.
**Validated:** 2026-12-16 to 2026-12-18  
**Target:** Waveshare ESP32-S3 Touch LCD 2  
**Canonical architecture:** [Phase 4 — Platform location coordination](PHASE4_LOCATION_COORDINATION.md)

## 1. Hardware and connection

The receiver is a Whadda WPI430 using a u-blox NEO-7M GNSS receiver. The board includes an integrated ceramic patch antenna and an SMA connector for an external antenna.

The ESP32-S3 serial passthrough test used:

| WPI430 | Waveshare ESP32-S3 | Purpose |
|---|---|---|
| VCC | P2 pin 1 / 3V3 | Supply |
| GND | P2 pin 2 / GND | Common ground |
| TXD | P2 pin 4 / GPIO44 | Receiver UART output → ESP32 UART RX |
| RXD | P2 pin 3 / GPIO43 | ESP32 UART TX → receiver input |
| PPS | Not connected | Not used in this test |

UART configuration:

- ESP32 Serial1: 9600 baud, 8 data bits, no parity, 1 stop bit.
- UART pins passed to Serial1.begin() in RX, TX order: GPIO44, GPIO43.
- USB debug serial: 115200 baud.
- Receiver output: NMEA sentences, including RMC, GGA, GSA and GSV.

The temporary passthrough sketch confirmed continuous NMEA reception by the ESP32-S3. This validates power, wiring, UART pin assignment, baud rate and serial data delivery. It does not constitute firmware integration.

## 2. Antenna observations

The test series included captures with the CC1101 stubby antenna connected to the WPI430 SMA input and a comparison capture with it disconnected. With the stubby attached, many more satellites reported measurable signal-strength values; the outdoor capture included reported values up to approximately 40 dB-Hz.

This is an empirical observation from sequential captures, not a controlled antenna-characterisation test. The antenna was originally used with the CC1101; these tests do not establish that it is correctly matched to GPS L1 or make it a production antenna recommendation. No WPI430 PCB modification or C2 capacitor removal is recorded as part of this validation. The WPI430 manufacturer's manual advises removing capacitor C2 when connecting an external GPS antenna to avoid interference. The manual identifies the SMA connector but does not specify its antenna-bias voltage/current; verify the actual SMA centre-pin bias and antenna current requirement before connecting an active antenna.

The outdoor fix and ground-truth comparison below were obtained with the antenna configuration used in the final capture.

## 3. Outdoor validation

The final outdoor NMEA capture ran from **00:02:23 to 00:05:10 UTC on 17 December 2026**, approximately 2 minutes 47 seconds.

The complete log contains 168 RMC, 168 GGA and 168 GSA epochs:

| Measurement | Observed result |
|---|---:|
| RMC status | Active (A) in 168/168 epochs |
| GGA fix quality | Autonomous GPS fix (1) in 168/168 epochs |
| GSA fix mode | 3D (3) in 168/168 epochs |
| Satellites used | 6–8 |
| HDOP | 0.97–2.46; median 1.75 |
| PDOP | 1.63–3.42; median 2.65 |
| VDOP | 1.31–2.60; median 2.00 |

The user confirmed that the final reported coordinate, **53°31.72186'N, 002°16.05690'W** (approximately 53.5286977, -2.267615), was within **2–4 metres** of their actual position.

The first and last coordinates in the full capture differ by approximately 21.5 metres. The user-ground-truth statement applies to the final coordinate; it should not be generalised into a claim that every epoch in the capture was within 2–4 metres. The outdoor log demonstrates a sustained valid 3D solution and materially better DOP/satellite reception than the restricted windowsill tests.

## 4. Windowsill comparison

The earlier indoor/windowsill captures showed that the receiver could acquire fixes indoors, but satellite visibility and geometry were less consistent. Some intervals reported only three or four satellites used and HDOP values above 10; other brief intervals produced a much better solution. The restricted sky view and reflections from nearby building surfaces are plausible contributors.

The outdoor capture is the stronger acceptance evidence. Further indoor antenna optimisation is not a prerequisite for starting the provider implementation.

## 5. Hardware acceptance decision

The following are validated:

- WPI430 powers up and emits NMEA.
- ESP32-S3 receives the NMEA stream over Serial1 using GPIO44 RX / GPIO43 TX at 9600 baud.
- Cold-start reacquisition was observed.
- Valid autonomous 3D fixes were acquired and sustained in the outdoor capture.
- The final outdoor coordinate was user-verified to be within 2–4 metres of the actual position.

**Hardware bring-up and platform-provider integration are complete.** P4's metadata/source policy is host-tested and has passed an integrated outdoor runtime check; the remaining P4 device acceptance checks are listed above.

## 6. Software boundary and implementation work remaining

The GNSS receiver remains a platform provider. Weather, Maps and other applications consume the shared LocationSnapshotStore; no application opens the UART, parses NMEA or manages receiver power directly.

The implementation milestones are:

1. **Platform-neutral NMEA parser and host tests — merged PR #77.** Parses and checksum-validates RMC, GGA, GSA and multi-sentence GSV; converts NMEA degrees/minutes to signed decimal degrees; handles optional/empty fields, CRLF, malformed/checksum-invalid sentences and UTC epoch correlation. Only coherent active RMC / positive-quality GGA pairs produce coordinate fixes.
2. **P2 provider-demand contract — merged PR #78; P5 tracking integration — merged PR #81.** Bounded one-shot requests and tracking-session tokens are available as a strict-C++11 policy/service boundary. The P5 branch configures GNSS tracking capability and connects merged session options to a separate sample publisher. Tracking is accepted when the Serial1 provider is configured, with samples available only after a fresh GNSS fix.
3. **ESP32 adapter/provider — merged PR #79.** Esp32GnssProvider configures Serial1 at 9600 8N1 with GPIO44 RX / GPIO43 TX and drains at most 128 bytes per main-loop pass. It publishes coherent fixes through the platform snapshot. The user confirmed Arduino Verify/upload and two physical runtime sequences: GNSS acquired before Wi-Fi positioning, and GNSS acquired after Wi-Fi/reverse geocoding. Both ended with GNSS as the selected source.
4. **Metadata and source/freshness arbitration — merged PR #80.** Adds typed GGA fix-quality/satellites/HDOP and GSA fix-type/satellite-count/PDOP/HDOP/VDOP metadata, with independent monotonic observation timestamps. GNSS outranks Google Wi-Fi, which outranks IP geolocation and configured fallback; GNSS coordinates expire after five seconds, network coordinates after one hour, and GNSS reacquisition regains priority. Reverse-geocoded names are accepted only when their originating source and observation timestamp still match the selected fix. All 16 strict C++11 host workflow stages pass; further P4 device regression remains.
5. **P5 tracking-demand integration — merged PR #81.** The merged P2 tracking-session options now drive a separate GNSS sample stream with interval and movement filtering. The WPI430 UART and shared location snapshot remain continuously updated. The validated wiring has no power-enable line, so session start/stop does not power-cycle the receiver or change UART draining cadence.
6. **Device regression — P4 source arbitration has an integrated outdoor runtime check; P5 tracking has an initial physical smoke test.** The source-handover sequence and user-verified outdoor coordinate are recorded in §8. The first Maps in-car tracking trial is recorded in §12. No-fix/2D/3D transitions and the formal P5 first-sample, cadence/movement, stop, stale/recovery and suspend/resume checks still need focused device validation.

Maps is implemented as the first P5 consumer in merged PR #82. Its basemap remains deliberately unconfigured; map-tile, routing and geocoding providers are separate future decisions.

## 7. Software provider integration status

PR #79 merged the Nmea0183StreamBuffer and Esp32GnssProvider. The provider uses Serial1 at 9600 8N1 with GPIO44 RX / GPIO43 TX and drains a maximum of 128 bytes per platform-loop pass. The platform-neutral framer has strict C++11 tests in the Phase 4 host workflow. The main loop publishes only coherent active RMC / positive-quality GGA pairs through LocationSnapshotStore::Source::Gnss, with no fabricated metre-based accuracy radius.

The user's P3 runtime tests confirmed both startup orders. In the GNSS-first run, the GNSS snapshot was retained when Google Wi-Fi positioning later completed. In the Wi-Fi-first run, the Google Wi-Fi snapshot and reverse-geocoded place name were replaced when a valid GNSS fix arrived. Both logs reported an autonomous fix (GGA quality 1) with four satellites at the moment of acquisition. These tests establish source handover in both orders; they are not an accuracy benchmark.

PR #80 merged the separately timestamped GGA/GSA receiver metadata, source priority and freshness arbitration, exact-fix place-name guard and source-transition-only Serial Monitor diagnostics. All 16 strict C++11 host workflow stages passed. The integrated-firmware outdoor log demonstrates GNSS publication and network-candidate rejection on the Waveshare device; the exact outdoor position check and fallback handover are recorded in §8. The formal receiver-state transition matrix remains incomplete.

## 8. Integrated firmware outdoor validation — 2026-12-17

This is a separate test from the raw-NMEA capture in §3. It used the integrated GNSS provider and P4 location-source policy on the Waveshare ESP32-S3 Touch LCD 2.

| Measurement | Observed result |
|---|---:|
| Selected GNSS coordinate | **53.528735, -2.267590** |
| Ground-truth comparison | User-confirmed agreement of approximately **2–3 metres** |
| Initial GGA status | Quality 1 (autonomous fix), 6 satellites |
| Subsequent GSA status | Fix type 3 (3D), 6 satellites |
| DOP with 3D status | PDOP 3.30, HDOP 2.00, VDOP 2.62 |
| Google Wi-Fi candidate | 53.528716, -2.267614 |
| Google-reported accuracy radius | Approximately 20 m |
| GNSS / Google coordinate separation | Approximately 2.6 m |

The first receiver-status message reported GGA quality 1 and six satellites while GSA still reported its initial fix type 0 / zero satellites. A later independent GSA observation reported a 3D fix with six satellites. This is consistent with GGA and GSA being separate status observations; they must not be described as one synchronised epoch. The DOP values are dimensionless geometry indicators and are not metre-based accuracy estimates.

GNSS became the selected source before the Google Wi-Fi lookup completed. The Google candidate was correctly rejected because the fresh GNSS snapshot had higher priority. Reverse geocoding returned the place name `Bury` for the Google candidate, but that name was ignored because the candidate was no longer selected. This is useful on-device evidence that the exact-source/timestamp place-name guard prevents a rejected network result from relabelling the selected GNSS position.

The 2–3 m result is one user-verified outdoor position check, not a statistical accuracy specification for all conditions or epochs. The close agreement between GNSS and Google Wi-Fi is an independent consistency check, not proof that either source is accurate to 2.6 m.

### 8.1 Indoor receiver behaviour and place-name observation

Subsequent indoor captures showed intermittent rather than sustained navigation quality: GGA quality alternated between 0 and 1; GSA fix type included 1, 2 and 3; satellite counts were generally 3–4; PDOP ranged approximately 4.45–50.45, HDOP 2.91–50.44 and VDOP 1.00–3.97. The receiver sometimes reported a nominal GGA fix while the independently observed GSA status reported no 3D solution. The restricted indoor sky view is consistent with the unstable satellite geometry. These readings do not support an indoor positional-accuracy claim.

The user reported that the Weather app displayed a more specific place name indoors than it had when using Google positioning alone. Record this as a useful application-level observation, but do not attribute the improvement to a verified GNSS reverse-geocoding result without a log showing that the accepted place-name message originated from the selected GNSS fix.

### 8.2 Worker memory observations from the same integrated run

- Location worker minimum unused stack: **10,180 bytes of 16,384 bytes**.
- After lookup: internal free heap **185,124 bytes**, largest free block **90,100 bytes**, minimum-ever free **129,124 bytes**.
- After lookup: PSRAM total **8,388,608 bytes**, free **8,083,424 bytes**, minimum-ever free **8,073,744 bytes**.

These are single-run diagnostic snapshots. The `minimum-ever` values are low-water marks since boot, not per-operation allocation measurements. They do not establish a leak or long-run stability; repeat lookups and longer-duration monitoring remain useful follow-up checks.

## 9. Tracking-session integration — merged PR #81

Merged PR #81 connects the P2 demand manager to a separate GNSS tracking sample stream. The Serial1 provider still drains at most 128 bytes per platform-loop pass and the shared `LocationSnapshotStore` continues to receive every coherent GNSS fix. This separation is required: reducing shared-snapshot publication to a slower tracking interval would make a continuously operating receiver look stale to P4 source arbitration.

When a tracking session is active, the platform merges its options and publishes:
- The first fresh GNSS fix immediately.
- Later samples only after the merged minimum update interval has elapsed and the displacement from the last emitted sample reaches the merged minimum movement threshold. An early-arriving fix is retained for reconsideration once the interval opens. Movement-rejected fixes also remain eligible for reconsideration when a new session changes the merged movement threshold.
- No sample for Google Wi-Fi/IP candidates, stale GNSS coordinates or while no tracking session is active.

The last session release deactivates and clears the tracking sample stream. The demand manager increments a generation on each zero-to-one session transition, so a stop/restart boundary is detected even if the publisher is not polled while demand is inactive. The publisher also compares the previous current-GNSS observation age before replacing it, so a newly received fix after more than five seconds without a publisher update is treated as recovery. If GNSS is lost, `hasFreshSample(nowMs)` becomes false based on current GNSS-input freshness, not sample-publication age. A nearby reacquired fix is immediately published to resume the stream, bypassing normal interval/movement filtering. During a stationary session, continuing fresh GNSS input keeps the existing emitted sample available even if no new sample passes the movement threshold. A session can be accepted before satellite lock; its publisher remains active with no sample until a fresh GNSS fix arrives. `platformLocationTrackingPublisher()` exposes a const view for future Maps/application composition.

This is not receiver power management. No power-enable line is wired to the WPI430, so GNSS UART acquisition and ordinary location snapshots remain continuous regardless of tracking-session demand. The merged P5 implementation passed all 17 strict C++11 stages in [run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268). The first Maps consumer merged in PR #82; its final 18-stage strict C++11 workflow passed before merge in [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601). The first physical in-car smoke test is recorded in §12; formal first-sample timing, interval/movement filtering, final-session release, freshness/loss/recovery and suspension cleanup still require focused verification on the Waveshare device.

## 10. P5 tracking-demand integration — merged PR #81

Merged PR #81 connects the P2 tracking-session contract to `LocationTrackingPublisher`.

The implementation separates two responsibilities:
- **Global location snapshot:** the platform continues draining Serial1 and publishing every coherent GNSS fix. This keeps source freshness and the latest-known location correct for Weather and other snapshot consumers.
- **Tracking sample stream:** while one or more tracking sessions are active, a separate read-only snapshot emits fresh GNSS samples using the merged session options. The first sample is immediate; later samples require both the minimum update interval and minimum movement from the last emitted sample. Network positioning is not treated as a live tracking sample.

When the final session is released, the tracking stream becomes inactive and clears its sample. If no fresh GNSS fix is available, the session can remain active while the stream has no fresh sample; it resumes after a new valid fix.

The distance filter uses single-precision arithmetic, subtracts latitude/longitude coordinates before radians conversion, and wraps longitude across the antimeridian. The WPI430 has no wired power-enable line, so session demand does not power-cycle the module or pause UART ingestion. This merged slice implements demand-aware sample publication, not hardware power management. The updated 17-stage strict C++11 P5 workflow passed in [run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268). The first Maps consumer merged in PR #82; its final 18-stage host workflow passed before merge in [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601). A first physical in-car smoke test has since shown live coordinate updates following vehicle movement, but no logs were captured. Formal session start/stop, first-sample, cadence/movement, stationary, stale/recovery and suspend/resume checks remain outstanding.


## 11. Maps tracking consumer — merged PR #82

The Maps app is the first application wired to P5. It starts a Balanced tracking session (1 s interval, 5 m minimum movement) only after an explicit button tap and releases it on Stop or application suspension. While active, its screen distinguishes no sample yet, a stale last sample and a fresh published coordinate. The ordinary latest-known location remains independently available when tracking is stopped. The first UI slice is provider-neutral and explicitly shows that basemap data is not configured.

All 18 strict C++11 host workflow stages passed before merge in [run 50282742601](https://github.com/mdrmx/esp32-gadget/actions/runs/50282742601). The first physical live-tracking smoke test has now been completed in a car; see §12. This is encouraging behaviour evidence, but not yet a measured test of the publisher's timing/filtering contract.


## 12. Initial in-car live-tracking smoke test — 2026-12-18

The user took the gadget in a car and observed the Maps tracking display during movement. The displayed GPS coordinates updated in real time, appeared stable, and changed in a way that corresponded to the vehicle's motion. The user subsequently confirmed that the Maps Start Tracking control responds correctly on the physical device.

This is accepted as a successful physical smoke test of the current Maps PR scope: the real-world moving test demonstrates live coordinate updates, and the on-screen control successfully starts the tracking session. The test confirms the GNSS provider, shared location state, tracking publisher and Maps consumer work together in a real moving scenario.

**Console output:** no Serial Monitor message is expected when pressing Start. The Maps input handler calls the tracking demand manager and updates the UI, but does not currently emit a diagnostic Serial line. The absence of console output is not evidence that the button failed.

**Evidence limitation:** the laptop was not connected during the drive, so no Serial Monitor or diagnostic log was captured. The observation does not independently measure the exact 1,000 ms sample interval, 5 m movement threshold, positional error or first-sample latency. The user confirms the current physical smoke-test acceptance passes; detailed stationary, stop/release, suspend/resume and GNSS loss/reacquisition scenarios can be added as an extended regression later, but are not blockers for PR #82.


## 13. Maps raster MVP — hardware validation complete (2026-12-19)

The Maps consumer introduced in PR #82 has been extended by PR #83 (raster tile foundation) and PR #84 (interactive tiled viewport). All three PRs are merged into main. The Maps application now displays MapTiler Streets raster tiles, supports panning across tile boundaries, zoom levels 13–19, live follow and recentering, and retains the shared GNSS tracking/location ownership boundaries.

The user confirms the following Waveshare ESP32-S3 Touch LCD 2 checks pass:

- Opening and closing Wi-Fi settings restores the complete Maps frame; no stale settings UI remains over the tracking control.
- Panning across tile boundaries loads the needed tiles.
- Zoom changes, tile fetching and cache behaviour work correctly.
- Follow mode and recentering work during an outdoor walk.
- Extended map runtime shows no observed memory pressure, rendering artefacts or stalled tile requests.

The final PR #84 strict C++11 host workflow also passed in [run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136).

This closes Maps MVP hardware acceptance. The tests are practical on-device checks rather than a numeric heap/largest-block/PSRAM profile; detailed quantitative memory profiling remains a wider platform follow-up. Routing, geocoding, offline tile storage and production map-provider selection are not part of this MVP.
