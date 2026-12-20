# Personal Gadget and Home Portal Architecture

**Decision status:** Agreed architectural direction  
**Recorded:** 2026-12-02  
**Scope:** ESP32 Gadget, Raspberry Pi Home Portal and the connected device ecosystem  
**Implementation status (updated 2026-12-20):** The separate [Home Portal repository](https://github.com/mdrmx/home-portal) has its Express/SQLite service, device/capability registry, desired/observed state, authenticated clients, persistent command queue, unified event journal/SSE stream and household kiosk deployed on the Raspberry Pi. The Pi is running Debian GNU/Linux 13.8 (Trixie, ARM64) with Node.js 26.14.0; the official 800 × 480 DSI touchscreen and touch input are validated, and the systemd service/kiosk autostart work. The API deliberately remains bound to 127.0.0.1:8787; authenticated LAN exposure, secure remote ingress and the ESP32 Gadget client are not yet implemented. **Phase 6 is paused by explicit user direction.** The CC1101 receive-side investigation has an observed 433.920 MHz OOK capture baseline and provisional candidate analysis, but no verified protocol or command semantics; no further investigation or guessed transmission is authorised until Phase 6 is explicitly reopened. The next Gadget work is the separately documented Device UX and Power Management stage.

## 1. Purpose

This document records the product and authority boundary between the portable ESP32 Gadget and the stationary Raspberry Pi Home Portal. It is a foundational architectural decision for future work, not a claim that the proposed Home Portal services or integrations have already been implemented.

The central idea is that the ESP32 Gadget is the user's personal **skeleton key for their life**. It travels with the user and is their primary personal control interface. The Home Portal is a separate, household-facing gateway to the user's home systems. It serves the household; it does not own, supervise or define the limits of the personal gadget.

## 2. The two primary systems

### 2.1 ESP32 Gadget — personal skeleton key

The ESP32 Gadget is the user's portable personal controller and privileged interface to their wider personal ecosystem.

- It travels with the user and remains the primary personal interface across locations.
- For **home-scoped devices registered with the Home Portal**, it is a client of the Pi: it sends home commands to the Pi and reads the Pi's authoritative home state. It does not bypass the Pi with a parallel direct command path to a registered home device.
- The same Home Portal API is used whether the Gadget reaches the Pi over the home LAN or through the approved secure remote-access path while away.
- Its personal capabilities, services, credentials and private domain remain independent of the Home Portal.
- It remains useful for personal functions when the Home Portal is offline or unreachable; home control is unavailable through the central route until the Pi can be reached again.

The Gadget is the user's personal controller. The Home Portal is authoritative for the home domain, not for the Gadget's private services or wider personal ecosystem.

### 2.2 Raspberry Pi Home Portal — the brain of the home

The Home Portal is running on a Raspberry Pi 3 Model B Rev 1.2 with Debian GNU/Linux 13.8 (Trixie, ARM64), Node.js 26.14.0 and the official 800 × 480 DSI touchscreen. Display and FT5x06 touch input are validated. Its Express/SQLite service and Chromium household kiosk are deployed under systemd/autostart. The production API remains loopback-bound at 127.0.0.1:8787; the Gadget's secured LAN client path and remote ingress are not yet implemented. The CC1101 is connected for receive-side boiler/thermostat protocol investigation.

The Home Portal is the shared, household-facing interface and **authoritative control plane for all home-scoped devices registered with it**.

Its responsibilities are:

- Providing the definitive household touchscreen interface used by the family, including when the ESP32 Gadget is absent.
- Maintaining the canonical home-device registry, device identities, locations and exposed capabilities.
- Owning the command path for registered home devices: validate, authorise, dispatch and track commands through the appropriate device adapters.
- Maintaining the authoritative digital record of home state and distributing changes to all connected interfaces.
- Ingesting device-originated events, telemetry, polling results and observed changes so that manual/device-side changes are reflected in the same home state where the device integration exposes them.
- Separating requested/desired state from device-reported/observed state, including freshness and confirmation status. A one-way device protocol must not be presented as confirmed state merely because a command was transmitted.
- Hosting home automations and shared home services as those needs are established.
- Exposing one documented, authenticated Home API to the household UI and authorised clients such as the ESP32 Gadget.
- Continuing to coordinate the home when the user's personal gadget is elsewhere or switched off.

The Home Portal is the authority for the **home domain**, not for the user's entire personal ecosystem.

### 2.3 Meaning of “public-facing”

“Public-facing” means the interface intended for ordinary household use by the family, not an internet-public service. The Home Portal touchscreen is the household's primary interface. The ESP32 Gadget is a second, privileged client interface.

Remote Gadget access is an explicit requirement: when away from home, the Gadget must reach the same Home API through a separately secured remote-access path. The Pi's Home API must not be exposed directly to the public internet by default; remote access must use authenticated, encrypted ingress with device/user identity and capability-level authorisation. The remote transport technology is deliberately not selected yet.

## 3. Authority, identity and permissions

The systems have distinct scopes. The Home Portal is the authority for the home domain; the Gadget remains independently authoritative for its own personal domain.

| Principal or system | Scope and authority |
|---|---|
| ESP32 Gadget | Privileged personal controller and authenticated client of the Home Portal for home-scoped capabilities; may issue authorised commands locally or remotely |
| Home Portal | Authoritative home control plane and system of record for registered home devices, capabilities, commands and shared home state |
| Household users | Use the Home Portal touchscreen and receive the home capabilities explicitly assigned to them |
| Home devices | Physical endpoints; report commands, state, telemetry and events only to the extent supported by their own integration |

Rules:

1. The Home Portal is authoritative for the home domain only; it must not acquire access to the Gadget's private domain merely because both are on the same network.
2. Every command to a home-scoped device registered with the Pi must pass through the Home Portal command service. The Gadget must not maintain an alternative direct-control path to those registered home devices.
3. The household touchscreen and the Gadget are clients of the same Home API and shared home-state service; neither interface has its own competing copy of home truth.
4. Use separate user/device identities and capability-level authorisation rather than one universal, unrestricted credential. The household UI must support ordinary household access; the Gadget may receive the user's explicitly granted privileged permissions.
5. Authenticate and authorise Home API access on the local network as well as over remote access.
6. Do not expose the Home API directly to the public internet or rely on unauthenticated port forwarding. Select a secure remote ingress/tunnel design before enabling away-from-home control.
7. Preserve an audit trail for consequential home commands where practical.
8. Keep boiler and other safety-critical systems within their existing manufacturer safety arrangements.

The “skeleton key” describes the Gadget's role as the user's privileged, portable controller. It is not a reason to remove authentication, authorisation or safety boundaries.

## 4. Device connectivity and command routing

The Home Portal is the single command and state coordination point for the home domain. There are two network paths from the Gadget to the same Home API, but not two competing control planes.

~~~text
                 ESP32 GADGET — PERSONAL DOMAIN
                 ┌──────────────────────────────┐
                 │ Personal apps and services   │
                 │ Smart Home client (planned)  │
                 └──────────────┬───────────────┘
                                │
                  ┌─────────────┴──────────────┐
                  │                           │
             At home                     Away from home
             Home LAN                    Secure remote ingress
                  │                     (encrypted + authenticated)
                  └─────────────┬─────────────┘
                                │
                         Same Home API
                                │
             ┌──────────────────▼──────────────────┐
             │       RASPBERRY PI HOME PORTAL      │
             │                                    │
             │  Command service + permissions    │
             │  Device registry + capability map  │
             │  Authoritative home-state manager  │
             │  Event/state distribution          │
             │  Home automations                  │
             │                                    │
             │  Household touchscreen UI          │
             └──────────────────┬──────────────────┘
                                │
                    Home device adapters
                     ┌─────────┴─────────┐
                     │                   │
               CC1101 / heating     Lights / future
               adapter              home integrations

       Device observations/events ──► Home-state manager
       Home-state changes ───────────► Household UI + Gadget client
~~~

The Smart Home tile already appears in the ESP32 launcher artwork, but current firmware documentation records it as a visual placeholder rather than a registered working application. The intended next client is the Home/Smart Home app behind that existing tile.

### 4.1 Direct communication

Direct Gadget-to-device communication remains valid for the user's personal devices and services that are **not registered as home-scoped assets**. Once a device is registered as part of the home domain and managed by the Home Portal, all Gadget control of that device goes through the Pi. This keeps household controls, automation, permissions and displayed state coherent.

### 4.2 Home API routing: local and remote

The Home Portal exposes one logical Home API. The Gadget uses the same authentication, command semantics, state model and event contract through either route:

- **At home:** the Gadget reaches the Pi directly over the home LAN.
- **Away from home:** the Gadget reaches the Pi through a secure remote ingress/tunnel. The transport must be encrypted, authenticated and restricted to authorised Gadget/user identities and home capabilities. It must not create a second command or state implementation.

The remote-access technology remains an open implementation decision. Do not expose the Home API directly to the public internet or treat a successful tunnel connection as authorisation by itself.

The current ESP32 Gadget network implementation is Wi-Fi-based; cellular support remains deferred. The first away-from-home implementation therefore needs an available Wi-Fi uplink (for example, a phone hotspot) unless a later cellular transport is implemented.

### 4.3 Gateway-mediated device communication

Some devices require hardware or protocol adapters that are better hosted by a stationary system. The initial boiler integration is this type:

- The CC1101 is attached to the Raspberry Pi 3B+.
- The Pi is located near the thermostat / heating receiver.
- The Pi owns the CC1101 hardware interface and the relevant RF protocol adapter.
- The ESP32 Gadget sends an authenticated home-control request to the Home Portal over the home network or its secure remote path.
- The Pi validates the request and carries out the relevant radio operation.
- The Pi reports the strongest truthful result available from the underlying protocol.

The Gadget does not need a CC1101 for this initial boiler-control path.

### 4.4 Command result semantics

Do not treat a successful API response or radio transmission as proof that a boiler receiver accepted a command.

Where the underlying protocol permits, distinguish:

1. **Accepted:** the Home Portal validated and accepted the requested operation.
2. **Transmitted:** the radio adapter sent the RF message.
3. **Acknowledged:** the receiving device returned a protocol-level acknowledgement.
4. **Confirmed / observed:** a subsequent response or reliable state observation supports that the requested state was applied.

Some RF protocols are one-way and cannot provide acknowledgement. In that case, report transmission as transmission; do not invent a confirmed boiler state.

### 4.5 Home-state authority and consistency

The Pi is the authoritative **digital record** for the home, rather than a claim that every physical device can always be observed perfectly.

- The Home Portal stores the canonical state for each registered device/capability, together with its source, last observation/update time, freshness and confidence/confirmation status.
- A command changes the requested/desired state first. The adapter then reports whether it was accepted, transmitted, acknowledged or confirmed/observed. Requested state and reported physical state must remain separate until evidence supports reconciliation.
- Device-originated events, telemetry, polling results and changes made through local device controls feed back into the same Home-state manager whenever the device exposes a way to observe them.
- The Home Portal touchscreen and the Gadget subscribe to the same state changes. A command or observation arriving from either side updates one shared model and is distributed to all connected clients.
- When a device cannot report state (for example, a one-way RF receiver), show the last requested/commanded value as unconfirmed or stale. Do not silently promote it to confirmed physical state.
- On reconnect, clients obtain a fresh snapshot/version from the Pi and then resume event updates; they do not treat an old cached Gadget state as authoritative.

## 5. Availability and resilience

Neither system should unnecessarily become a single point of failure for the other.

- The Home Portal must continue to provide household home controls when the ESP32 Gadget is absent.
- The ESP32 Gadget must continue to provide personal functions when the Home Portal is unavailable. Home-scoped commands and the authoritative home-state service are unavailable until the Pi can be reached again.
- A Pi reboot must not disable devices that can operate independently through their own controls. Those manual controls remain possible, but changes can only be reflected by the Home Portal when its adapter can observe them after recovery.
- A home device that genuinely depends on the Pi-hosted adapter, such as the initial CC1101 boiler path, may be unavailable through that route when the Pi or adapter is down. The original thermostat and boiler safety arrangements remain in place.
- The user interface should distinguish unavailable, stale, requested and confirmed state rather than presenting an assumed state as fact.
- Prefer local-first operation for home controls. Cloud access is not a prerequisite for local household operation.

## 6. Home Portal software responsibilities

The Home Portal should be organised as a set of small services with clear boundaries, rather than one large touchscreen application.

Candidate responsibilities:

- **Device Registry:** stable device identity, type, location and exposed capabilities.
- **Device Adapters:** implementation of each device's protocol or transport, including CC1101.
- **Command Service:** authentication, authorisation, validation, dispatch and result reporting.
- **Authoritative Home State Manager:** canonical home state, desired vs reported values, source/provenance, revision, freshness and confirmation quality.
- **Event Service:** device-originated events and state changes distributed to the household UI and Gadget clients from one shared model.
- **Automation Service:** household-defined rules and coordinated actions.
- **User / Permission Service:** household users and privileged personal-gadget access.
- **Home API:** documented authenticated command, query and subscription interfaces used by the touchscreen and Gadget clients locally or remotely.
- **Remote Access Gateway:** secure ingress/tunnel to the same Home API; no parallel API or publicly exposed unauthenticated listener.
- **Home Portal UI:** the definitive household-facing touchscreen interface, usable without the Gadget.
- **Gadget Smart Home client:** a planned application behind the existing launcher tile; it is not implemented just because the icon artwork is present.

HTTP-style request/response APIs are a candidate for commands. MQTT, WebSocket or another event mechanism may be suitable for state changes and events. These remain options to evaluate; the key constraint is that the household UI and Gadget consume one authoritative Pi-owned home-state model.

## 7. First Home Portal integration — boiler control

The first real home-device integration remains the existing thermostat / boiler radio system using the CC1101. The Home Portal platform and household kiosk are already deployed; the target-specific CC1101 adapter and Gadget client are not.

### Hardware and deployed Home Portal baseline

- Raspberry Pi 3 Model B Rev 1.2.
- Debian GNU/Linux 13.8 (Trixie), ARM64; Node.js 26.14.0 and npm 11.21.3.
- Official DSI touchscreen at 800 × 480; display and touch input are verified.
- Home Portal runs as the home-portal systemd service. The Chromium household kiosk launches through Labwc autostart.
- Production Home Portal API listener: 127.0.0.1:8787. It has not been opened to the LAN or public internet.
- CC1101 radio module was attached to the Pi and used for the initial receive-side investigation. Phase 6 is currently paused; no further capture/protocol work or transmission is authorised unless the user explicitly reopens it.

See the separate [Home Portal repository](https://github.com/mdrmx/home-portal) and its [Home Portal Roadmap](https://github.com/mdrmx/home-portal/blob/main/docs/HOME_PORTAL_ROADMAP.md) for detailed service, kiosk and RF investigation records.

### Investigation and implementation checklist

**Pi and Home Portal foundation — implemented and deployed**

- [x] Complete OS imaging and first boot; record Debian 13.8 (Trixie), ARM64.
- [x] Validate touchscreen display and touch input at 800 × 480.
- [x] Establish the Pi's administrative/network access and operational runtime.
- [x] Establish service startup, restart and logging through systemd.
- [x] Create the modular Node.js/Express Home Portal service with SQLite persistence.
- [x] Define device identities, capabilities and distinct desired/observed state.
- [x] Implement authenticated API clients, scoped bearer tokens, expiry/revocation and rate limiting.
- [x] Implement persistent command lifecycle, idempotency and conservative handling of uncertain outcomes.
- [x] Implement the unified persistent home-event journal and authenticated SSE replay/live stream.
- [x] Implement and deploy the household Chromium kiosk, same-origin server-side state/event bridge, stale-observation display and reboot autostart.
- [x] Keep the API loopback-only and the household UI credential server-side; no browser bearer token or public API exposure.
- [ ] Provide a deliberately secured LAN-access path for the Gadget; the current API listener remains loopback-only.
- [ ] Implement secure remote ingress to the same Home API.

**CC1101 and boiler target — PAUSED BY USER DIRECTION**

- [ ] Identify the exact thermostat and boiler receiver make/model.
- [x] Establish an observed target transmission frequency of approximately 433.920 MHz.
- [x] Establish an OOK receive/capture baseline and verify CC1101 identity (PARTNUM 0x00, VERSION 0x14).
- [x] Acquire multiple direction-labelled heat-demand ON/OFF captures; the current investigation records 11 captures.
- [ ] Complete the agreed continuous capture across several labelled DAY/NIGHT transitions.
- [ ] Confirm frame boundary, bit order, payload structure, checksum/parity and command semantics. Candidate A/B words are provisional; bit 32 correlates with demand direction in the current capture set but may still be a state field or parity/checksum effect.
- [ ] Confirm the final CC1101 breakout revision, crystal/frequency variant, antenna, supply/logic requirements and complete wiring record.
- [ ] Validate the full receive path and timing before considering transmission.
- [ ] Check applicable UK frequency, output-power, antenna and duty-cycle conditions before any transmission.
- [ ] Only after evidence is sufficient, implement the minimum target-specific protocol adapter.
- [ ] Retain the original thermostat, boiler receiver and manufacturer safety controls; do not bypass safety circuitry.

The latest merged Home Portal investigation record consolidates 11 direction-labelled captures. Candidate A/B words are complementary and alternate within each transition train; they are not separate ON/OFF labels. Candidate bit 32 tracks demand direction in the current sample set, but could still be a state field or a parity/checksum effect. No protocol family, frame boundary, bit order or checksum is confirmed. Do not transmit candidate values. **When Phase 6 is explicitly reopened**, the previously agreed next experiment is one continuous simultaneous-channel recording across several explicitly marked DAY → NIGHT → DAY → NIGHT changes, with physical action times and thermostat demand-symbol state recorded before and after each switch.

**ESP32 Gadget integration — not yet implemented**

- [ ] Connect the Gadget to the Home Portal over a secured home-LAN path.
- [ ] Give the Gadget its own authenticated identity and explicitly authorised home capabilities.
- [ ] Add a client for the existing Home Portal API.
- [ ] Present boiler commands and returned state honestly in the Gadget UI.
- [ ] Handle Home Portal unavailability, API timeouts and home-network loss.
- [ ] Add secure away-from-home access to the same API, not a separate remote-only command/state path.
- [ ] Keep direct device routes available where appropriate; do not force unrelated personal-device traffic through the Pi.

### First integration acceptance criteria

The Home Portal platform, state/command/event foundation and household touchscreen are deployed and validated independently of the Gadget. Remaining acceptance requires a repeatably decoded target protocol, a safe target-specific adapter, truthful command/observation status, a secured Gadget-to-Pi path on the home LAN and (later) secure remote access to the same API. The original thermostat and boiler safety arrangements must remain intact.

## 8. Hardware-dependent work kept separate

Hardware readiness as of 2026-12-19:

- **GNSS and Maps:** the Whadda WPI430 / u-blox NEO-7M is integrated with the Waveshare ESP32-S3 over Serial1 (9600 baud, GPIO44 RX / GPIO43 TX). PRs #77–#80 deliver the NMEA parser, P2 demand contract, ESP32 provider and metadata/source arbitration; PR #81 adds demand-filtered tracking publication. The user-confirmed integrated outdoor position 53.528735, -2.267590 matched ground truth to approximately 2–3 metres. Maps is now a fully implemented and hardware-validated raster MVP through PRs #82–#84: panning, zoom, tile/cache behaviour, live follow/recenter, Wi-Fi modal restoration and extended-runtime checks all pass on the device. See GNSS Hardware Validation and Maps raster-tile MVP. The WPI430 has no wired power-enable line, so GNSS UART acquisition remains continuous.
- **Home Portal / CC1101:** the Pi-hosted Home Portal foundation and household kiosk are deployed. Phase 6 is paused by user direction. The existing 433.920 MHz OOK observations and eleven direction-labelled captures support provisional candidate words, not a decoded or verified protocol. Do not continue the investigation or transmit candidate values unless Phase 6 is explicitly reopened. See the separate [Home Portal roadmap](https://github.com/mdrmx/home-portal/blob/main/docs/HOME_PORTAL_ROADMAP.md).
- **NFC:** an NFC module has been reported as received, but its exact model and revision remain unconfirmed in the project record. Confirm the actual module before selecting the interface and library.
- **IR upgrade:** the Adafruit ADA5990 integrated IR transceiver remains a candidate upgrade to the completed NEC MVP, not a reopening of Phase 5.
- **Cellular:** deferred pending a separate modem, network-mode and power decision.

Broader RF exploration — additional devices, sensor networking, generic sub-GHz experimentation or digital voice — remains outside the first target-specific boiler integration.

## 9. Architectural principles

1. **Personal-first controller:** the ESP32 Gadget is the user's portable personal skeleton key.
2. **Home-scoped portal:** the Raspberry Pi Home Portal is the family-facing gateway to home systems only.
3. **No authority inversion:** the Home Portal does not own or govern the gadget's private domain.
4. **Multiple valid routes:** devices may be reached directly or through an appropriate gateway.
5. **Local-first home control:** the initial household system should work on the home network without requiring cloud services.
6. **Independent operation:** the gadget, Home Portal and home devices should retain as much independent functionality as their interfaces allow.
7. **Explicit capability permissions:** household and personal access are separate and intentional.
8. **Truthful state:** accepted, transmitted, acknowledged and confirmed are distinct outcomes.
9. **Safety preservation:** integrating controls must not bypass manufacturer safety arrangements.
10. **Incremental delivery:** the ESP32 Remote Control application-ownership boundary, GNSS provider and Maps MVP are complete and validated. The next Gadget software stage is Device UX and Power Management; the Home Portal boiler integration remains a separate, paused home-domain workstream.

## 10. Current agreed implementation order

1. **Complete Device UX and Power Management on the existing ESP32-S3 Touch LCD 2.** The agreed design covers manual brightness, inactivity blackout, tap-to-wake, photoresistor-driven adaptive brightness, a launcher-accessible Settings application, persistent device preferences, global font scales and battery status in the shared header. The design is documented in [Device UX and Power Management](DEVICE_UX_POWER_MANAGEMENT.md); implementation has not started. This stage does not replace the current hardware or add NFC/boiler features.
2. **After that stage, agree the next hardware-focused workstream explicitly.** NFC remains deferred until the exact module model/revision and interface are confirmed. The integrated IR transceiver remains a separate candidate upgrade to the completed NEC MVP.
3. **Keep Phase 6 paused.** Do not continue CC1101 investigation, implement the boiler adapter, open the Home API to the LAN, or build the Gadget Home client unless the user explicitly reopens Phase 6. The Pi Home Portal platform/kiosk remain deployed, and its API remains loopback-bound.
4. **Keep completed GNSS and Maps stable.** The WPI430 provider, tracking integration and Maps MVP are merged and hardware-validated. Offline maps, routing, geocoding and production map-provider review are separate future decisions.
5. **Keep Phase 1 structural/memory follow-ups and Phase 2 hardening separate.** They remain recorded follow-ups and are not automatically promoted ahead of the agreed Device UX stage.
6. **Keep Phase 10 parked and user-triggered.** The LoRa companion/voice proposal does not displace the selected Gadget work.

The Home Portal remains authoritative for home-scoped devices if Phase 6 is resumed; this sequencing does not make the Pi the authority over the Gadget's personal domain.

The preceding implementation order supersedes the dated 2026-12-02 handover below. That earlier handover placed the CC1101 boiler investigation next; Phase 6 was subsequently paused by explicit user direction. It is retained as historical context only and does not represent current priority. See the canonical [Platform Refactor Roadmap](../PLATFORM_REFACTOR_ROADMAP.md) for the current Gadget workstream.
