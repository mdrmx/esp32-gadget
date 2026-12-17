# GNSS hardware validation — Whadda WPI430 / u-blox NEO-7M

**Status:** Hardware bring-up complete; NMEA parser and P2 demand manager merged; ESP32 Serial1 provider integration is in progress on `phase7/03-esp32-gnss-provider`.  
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

**Hardware bring-up is complete.** The receiver is ready for platform-service integration.

## 6. Software boundary and implementation work remaining

The GNSS receiver must remain a platform provider. Weather, Maps and other applications consume the shared LocationSnapshotStore; no application may open the UART, parse NMEA or manage receiver power directly.

The existing LocationSnapshotStore::Source::Gnss enum value is already present. However, the current snapshot carries no GNSS-specific satellite count, fix type or DOP fields, and the current LocationService orchestration only implements the Wi-Fi/IP/fallback lookup sequence. No NMEA parser, ESP32 GNSS UART adapter or GNSS provider is implemented yet.

Recommended implementation order:

1. **Platform-neutral NMEA parser and host tests.** Parse and checksum-validate RMC, GGA, GSA and multi-sentence GSV; convert NMEA degrees/minutes to signed decimal degrees; handle optional/empty fields, CRLF, malformed/checksum-invalid sentences and UTC epoch correlation. Require coherent active RMC and positive GGA fix quality before publishing coordinates; preserve 2D/3D mode and receiver metadata.
2. **P2 provider-demand contract.** Implement the planned consumer one-shot request and bounded tracking-session/token manager as a strict-C++11 policy/service boundary. Snapshot reads remain passive. A request must be rejected explicitly when no provider can honour it.
3. **ESP32 GNSS adapter and provider (current PR):** add bounded Serial1 sentence framing and parsing, then publish coherent RMC/GGA fixes through the main-loop snapshot publisher. This is being implemented on `phase7/03-esp32-gnss-provider`.
4. **Location metadata and arbitration (next slice):** add typed GNSS quality metadata; define source priority/freshness, stale-fix, fix-loss and reacquisition behaviour. A minimal GNSS-over-Wi-Fi/IP guard is included in the provider-integration slice.
5. **Demand and power lifecycle:** connect the merged P2 tracking-session contract to a real provider lifecycle/power policy. Until then, do not advertise tracking as active or claim that the session manager controls GNSS power/cadence.
6. **Regression and device validation:** add tests for no-fix startup, 2D/3D transitions, invalid RMC, zero GGA quality, stale/mismatched epochs, checksum failure, satellite metadata, fix loss/recovery and source arbitration. Run the existing location/application host suites, Arduino Verify and physical UI/location regression.

Maps remains a separate later slice, dependent on the integrated provider and a map-data/routing decision. This document records hardware validation only; it does not claim any of the software steps above are complete.


## 7. Software provider integration status

The current provider-integration branch adds `Nmea0183StreamBuffer` and `Esp32GnssProvider`. The latter configures Serial1 at 9600 8N1 with GPIO44 RX / GPIO43 TX and drains a maximum of 128 bytes per platform-loop pass. The platform-neutral framer and its strict C++11 tests are included in the Phase 4 host workflow. The main loop publishes only coherent active RMC / positive-quality GGA pairs through `LocationSnapshotStore::Source::Gnss`, with no fabricated metre-based accuracy radius.

The integration deliberately does not yet publish fix type, satellite/DOP metadata or define complete source/freshness arbitration. A narrow guard prevents a delayed lower-priority Wi-Fi/IP result from replacing an already-published GNSS snapshot. Full stale-fix, signal-loss and reacquisition rules, and connecting tracking sessions to provider power/cadence, remain separate work. Arduino Verify and physical firmware regression are pending.
