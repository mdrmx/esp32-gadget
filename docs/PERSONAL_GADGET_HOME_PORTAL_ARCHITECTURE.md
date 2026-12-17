# Personal Gadget and Home Portal Architecture

**Decision status:** Agreed architectural direction  
**Recorded:** 2026-12-02  
**Scope:** ESP32 Gadget, Raspberry Pi Home Portal and the connected device ecosystem  
**Implementation status (2026-12-02):** Raspberry Pi 3B+ is running (user-confirmed). The Home Portal software, authoritative home-state service, household interface, device adapters and Gadget client/remote-access path remain to be implemented. Exact Raspberry Pi OS/version and touchscreen validation have not yet been recorded.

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

The Home Portal is a Raspberry Pi 3B+ with the official Raspberry Pi touchscreen attached. The user confirms that the Pi is now running. The exact OS/version and touchscreen validation are not yet recorded; the CC1101 module is already owned.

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

The first real home-device integration is the existing thermostat / boiler radio system using the CC1101.

### Hardware already available

- Raspberry Pi 3B+.
- Official Raspberry Pi touchscreen attached to the Pi.
- CC1101 radio module.
- The last recorded Pi preparation state was writing an operating-system image to an SD card; confirm the current first-boot state and exact OS/version during bring-up.

The exact operating-system image, CC1101 breakout revision, crystal frequency, antenna variant and completed wiring must be recorded during bring-up.

### Investigation and implementation checklist

**Pi and Home Portal foundation**

- [ ] Complete OS imaging and first boot; record the selected OS and version.
- [ ] Validate touchscreen display and touch input.
- [ ] Establish stable home-LAN connectivity and administrative access.
- [ ] Apply basic OS updates and establish service startup / restart behaviour.
- [ ] Create the initial Home Portal application/service structure.
- [ ] Define the home device identity and capability model.
- [ ] Define an authenticated local API for device queries and commands.
- [ ] Define how the Home Portal UI and connected clients receive state changes.
- [ ] Implement a first household touchscreen view.
- [ ] Ensure the Home Portal does not expose personal gadget services or credentials.

**CC1101 and boiler target**

- [ ] Identify the exact thermostat and boiler receiver make/model.
- [ ] Establish the target system's actual radio frequency; do not assume 433 MHz.
- [ ] Establish modulation, data rate, bandwidth, packet timing and protocol structure from evidence.
- [ ] Confirm the CC1101 breakout's frequency variant, crystal, antenna, supply and logic requirements.
- [ ] Enable and validate Pi SPI; confirm chip identity and register access.
- [ ] Connect and validate required chip-select and GDO signals.
- [ ] Assess whether direct Pi control provides adequate timing and receive behaviour. Consider a small helper microcontroller only if measurements demonstrate that it is necessary.
- [ ] Validate receive and protocol-observation paths before enabling transmission.
- [ ] Check applicable UK frequency, power, antenna and duty-cycle limits before transmitting.
- [ ] Implement only the protocol and commands required for the confirmed target system.
- [ ] Retain the original thermostat, boiler receiver and manufacturer safety controls; do not bypass safety circuitry.
- [ ] Report accepted, transmitted, acknowledged and confirmed state distinctly according to what the protocol can actually establish.

**ESP32 Gadget integration**

- [ ] Connect the gadget to the Home Portal over the home LAN.
- [ ] Give the gadget its own authenticated identity and explicitly authorised home capabilities.
- [ ] Add a client for the Home Portal API.
- [ ] Present boiler commands and returned state honestly in the gadget UI.
- [ ] Handle Home Portal unavailability, API timeouts and home-network loss.
- [ ] Keep direct device routes available where appropriate; do not force unrelated device traffic through the Pi.

### First integration acceptance criteria

- The Pi boots reliably and the touchscreen Home Portal is available locally.
- The Home Portal API can be exercised independently of the ESP32 Gadget.
- The Pi can communicate with the CC1101 reliably over SPI.
- The exact boiler/thermostat RF protocol and target frequency are established before control transmission.
- Compatible boiler commands work repeatably through the existing receiver, with the original safety system intact.
- The Home Portal distinguishes successful transmission from actual receiver acknowledgement or state confirmation.
- The ESP32 Gadget can securely request the same home capability over the home LAN.
- Family-facing Home Portal access remains home-scoped; the gadget's wider personal domain remains separate.

## 8. Hardware-dependent work kept separate

Hardware readiness as of 2026-12-17:

- **GNSS:** the Whadda WPI430 / u-blox NEO-7M is integrated with the Waveshare ESP32-S3 over Serial1 (9600 baud, GPIO44 RX / GPIO43 TX). PRs #77–#80 deliver the NMEA parser, P2 demand contract, ESP32 provider and metadata/source arbitration. The user-confirmed integrated outdoor position 53.528735, -2.267590 matched ground truth to approximately 2–3 metres. P5 connects tracking-session options to a separate GNSS sample stream with interval/movement filtering; early or movement-rejected fixes remain eligible when interval or merged options change, current GNSS freshness is independent of filtered publication age, and recovery after a stale gap publishes immediately. Its single-precision distance filter handles short latitude deltas and antimeridian crossings. The global location snapshot and UART reads remain continuous. The receiver has no wired power-enable line, so sessions do not power-cycle it. The latest 17-stage strict C++11 workflow passes in [run 50178427268](https://github.com/mdrmx/esp32-gadget/actions/runs/50178427268). See [GNSS Hardware Validation](GNSS_HARDWARE_VALIDATION.md).
- **NFC:** the user reports that an NFC module has arrived, but its exact model and revision are not yet recorded. The Seeed Grove PN532 was the preferred purchase candidate discussed for broader protocol support than the Velleman MFRC522-based VMA405; confirm the actual module before choosing the interface and library.
- **IR upgrade:** the Adafruit ADA5990 integrated IR transceiver is the preferred simple assembled-board candidate. It is an upgrade to the existing NEC MVP, not a reopening of the completed NEC-learning scope.

Maps can consume the shared GNSS snapshot and the P5 session-scoped GNSS sample stream. Validate the stream on-device and complete P4 fix-loss/fallback/reacquisition checks before live Maps work, alongside the later map-data/routing decision. Cellular remains deferred pending a separate modem, network-mode and power decision.

Broader RF exploration — additional devices, sensor networking, generic sub-GHz experimentation or digital voice — is not part of the first boiler-control integration. Revisit those capabilities separately after the Home Portal and target boiler integration are understood.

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
10. **Incremental delivery:** the ESP32 Remote Control application-ownership boundary is complete and validated. The WPI430 GNSS hardware is now validated and its platform provider is the current Gadget software workstream; the Home Portal foundation and first boiler/thermostat device integration remain a separate home-domain workstream.

## 10. Current agreed implementation order

1. Implement the Home Portal as the authoritative home control plane and shared state service; use the existing Pi touchscreen as the household interface.
2. Integrate the existing boiler/thermostat system through the Pi's CC1101 adapter as the first device capability.
3. Implement the Gadget Smart Home client behind the existing launcher tile, using the Home API over the home LAN.
4. Add secure away-from-home Gadget access to that same Home API. Initially the Gadget needs a Wi-Fi uplink (such as a phone hotspot); cellular remains deferred.
5. Complete P4 GNSS device validation and P5 tracking-stream device validation (Arduino Verify, fix-loss/fallback/reacquisition, session start/stop, cadence and movement filtering) before live Maps work. Confirm the received NFC module's exact identity before NFC implementation; keep the integrated IR upgrade separate.

This sequencing does not make the Pi the authority over the Gadget's personal domain. It makes the Pi the authority for registered home devices and shared home state.


1. Build the Raspberry Pi Home Portal and integrate the CC1101 boiler gateway as its first real device integration. The ESP32 Remote Control application-ownership boundary is complete; Phase 1 remains in progress for broader module-structure and memory follow-ups.
2. Close the remaining P4 and P5 GNSS device validation using the integrated WPI430 provider and tracking sample stream. Confirm the received NFC module's exact model/revision before selecting its implementation. Keep the integrated IR upgrade as a separate hardware decision.
3. Resume Maps only after GNSS integration and map-data decisions.
4. Keep cellular and broader RF / audio expansion as separate future decisions.

This order does not start a generic RF test phase ahead of the boiler integration. The first radio work is specifically scoped to the existing boiler/thermostat system and is part of the Home Portal workstream.
