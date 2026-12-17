# GNSS hardware validation — Whadda WPI430 / u-blox NEO-7M

**Status:** Hardware bring-up, NMEA parser, P2 demand manager and P3 ESP32 Serial1 provider are merged (PRs #77–#79); P3 Arduino Verify/upload and both physical acquisition-order tests are user-confirmed. P4 metadata and source/freshness arbitration are implemented on PR #80; its 16-stage strict C++11 host workflow passes and all three review threads are resolved. The integrated outdoor P4 runtime test on 2026-12-17 produced a user-verified coordinate within about 2–3 m of ground truth. P4 Arduino Verify and further fix-loss/fallback/reacquisition tests remain outstanding.
**Validated:** 2026-12-16 to 2026-12-17  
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

This is an empirical observation from sequential captures, not a controlled antenna-characterisation test. The antenna was originally used with the CC1101; these tests do not establish that it is correctly matched to GPS L1 or make it a production antenna recommendation. No WPI430 PCB modification or C2 capacitor removal is recorded as part of this validation.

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
2. **P2 provider-demand contract — merged PR #78.** Bounded one-shot requests and tracking-session tokens are available as a strict-C++11 policy/service boundary. The live firmware still rejects tracking until the continuous provider lifecycle is connected.
3. **ESP32 adapter/provider — merged PR #79.** Esp32GnssProvider configures Serial1 at 9600 8N1 with GPIO44 RX / GPIO43 TX and drains at most 128 bytes per main-loop pass. It publishes coherent fixes through the platform snapshot. The user confirmed Arduino Verify/upload and two physical runtime sequences: GNSS acquired before Wi-Fi positioning, and GNSS acquired after Wi-Fi/reverse geocoding. Both ended with GNSS as the selected source.
4. **Metadata and source/freshness arbitration — PR #80, implemented and under review.** Adds typed GGA fix-quality/satellites/HDOP and GSA fix-type/satellite-count/PDOP/HDOP/VDOP metadata, with independent monotonic observation timestamps. GNSS outranks Google Wi-Fi, which outranks IP geolocation and configured fallback; GNSS coordinates expire after five seconds, network coordinates after one hour, and GNSS reacquisition regains priority. Reverse-geocoded names are accepted only when their originating source and observation timestamp still match the selected fix. All 16 strict C++11 host workflow stages pass; further P4 device regression remains.
5. **Demand and power lifecycle — remaining.** Connect the merged P2 tracking-session contract to an explicit provider lifecycle/power policy. The validated hardware wiring has no power-enable line, so the current provider remains powered and continuously read; do not claim session-controlled power or advertise active tracking.
6. **Device regression — partially remaining for P4.** All 16 strict C++11 host workflow stages pass, and the integrated outdoor GNSS-priority/coordinate test is user-confirmed. Still required: P4-head Arduino Verify/upload, no-fix and 2D/3D transitions, fix loss/stale fallback and GNSS reacquisition.

Maps remains a separate later slice, dependent on provider lifecycle and a map-data/routing decision.

## 7. Software provider integration status

PR #79 merged the Nmea0183StreamBuffer and Esp32GnssProvider. The provider uses Serial1 at 9600 8N1 with GPIO44 RX / GPIO43 TX and drains a maximum of 128 bytes per platform-loop pass. The platform-neutral framer has strict C++11 tests in the Phase 4 host workflow. The main loop publishes only coherent active RMC / positive-quality GGA pairs through LocationSnapshotStore::Source::Gnss, with no fabricated metre-based accuracy radius.

The user's P3 runtime tests confirmed both startup orders. In the GNSS-first run, the GNSS snapshot was retained when Google Wi-Fi positioning later completed. In the Wi-Fi-first run, the Google Wi-Fi snapshot and reverse-geocoded place name were replaced when a valid GNSS fix arrived. Both logs reported an autonomous fix (GGA quality 1) with four satellites at the moment of acquisition. These tests establish source handover in both orders; they are not an accuracy benchmark.

The PR #80 branch adds separately timestamped GGA/GSA receiver metadata, source priority and freshness arbitration, and source-transition-only Serial Monitor diagnostics. All 16 strict C++11 host workflow stages passed and all three review threads are resolved. The supplied integrated-firmware outdoor log also demonstrates GNSS publication and network-candidate rejection on the Waveshare device; the exact outdoor position check is recorded in §8. Arduino Verify for the P4 head, fix-loss/stale fallback, 2D/3D transitions and GNSS reacquisition remain to be validated.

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
