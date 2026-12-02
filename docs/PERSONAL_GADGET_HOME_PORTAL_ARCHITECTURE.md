# Personal Gadget and Home Portal Architecture

**Decision status:** Agreed architectural direction  
**Recorded:** 2026-12-02  
**Scope:** ESP32 Gadget, Raspberry Pi Home Portal and the connected device ecosystem  
**Implementation status:** Architecture agreed; Home Portal implementation not yet started

## 1. Purpose

This document records the product and authority boundary between the portable ESP32 Gadget and the stationary Raspberry Pi Home Portal. It is a foundational architectural decision for future work, not a claim that the proposed Home Portal services or integrations have already been implemented.

The central idea is that the ESP32 Gadget is the user's personal **skeleton key for their life**. It travels with the user and is their primary personal control interface. The Home Portal is a separate, household-facing gateway to the user's home systems. It serves the household; it does not own, supervise or define the limits of the personal gadget.

## 2. The two primary systems

### 2.1 ESP32 Gadget — personal skeleton key

The ESP32 Gadget is the user's portable, personal controller.

Its responsibilities and intended characteristics are:

- It travels with the user and remains the primary personal interface across locations.
- It provides privileged access to the user's personal device and service ecosystem.
- At home, it can access the home's available device capabilities, either directly or through an appropriate home gateway.
- It can communicate directly with networked devices when that is the appropriate route; it is not required to route every command through the Home Portal.
- It can communicate with the Home Portal over the home network to use home-scoped integrations that are hosted there.
- Its personal capabilities and private domain must remain independent of the Home Portal.
- It should remain useful when the Home Portal is offline, rebooting or unavailable, to the extent that the relevant device or service can be reached directly or through another available route.

The gadget is the user's personal controller. The Home Portal is not its parent controller and does not become the authority over the gadget's private services, credentials, applications or wider ecosystem.

### 2.2 Raspberry Pi Home Portal — household-facing home gateway

The Home Portal is a stationary Raspberry Pi 3B+ with the official Raspberry Pi touchscreen attached. The user already owns the Pi and CC1101 radio module. The last recorded preparation state was writing an operating-system image to an SD card; the current first-boot state is not confirmed here.

The Home Portal is the shared, household-facing interface and integration point for the home environment.

Its intended responsibilities include:

- Providing the main touchscreen interface that household members use to interact with home systems.
- Providing home-scoped device integrations and protocol adapters.
- Maintaining a home device registry and the capabilities each registered device exposes.
- Coordinating commands and publishing home-device state and events where the relevant integration supports them.
- Hosting home automations and other shared home services as those needs are established.
- Exposing a documented local interface to authorised clients, including the ESP32 Gadget.
- Continuing to provide the family-facing home interface when the user's personal gadget is elsewhere or switched off.

The Home Portal is a gateway to **the home's systems**, not a gateway to the user's entire personal ecosystem.

### 2.3 Meaning of “public-facing”

In this decision, “public-facing” means the interface intended for ordinary household use by the family, as distinct from the user's privileged personal gadget interface. It does **not** mean that the Home Portal should be exposed directly to the public internet.

Remote access, if introduced later, must be a separately designed and secured capability. The default design is local/home-network operation, with no assumed public internet exposure.

## 3. Authority, identity and permissions

The systems have different scopes rather than a parent/child relationship.

| Principal or system | Scope and authority |
|---|---|
| ESP32 Gadget | The user's personal controller, with elevated personal permissions and access to authorised home capabilities |
| Home Portal | Shared home services, household interface, home device registry and home-scoped integrations |
| Household users | Access to the home capabilities explicitly made available to them |
| Home devices | Expose only the commands, state and events supported by their own integration |

Rules:

1. The Home Portal must not acquire access to the gadget's private domain merely because both are on the same network.
2. The gadget may have broader permissions than the family-facing Home Portal UI, but those permissions should be represented explicitly.
3. Use device identity and capability-level authorisation rather than one universal, unrestricted credential shared by every component.
4. Home API access must be authenticated and authorised even on the local network.
5. Do not expose the Home Portal API to the public internet by default.
6. Preserve an audit trail for consequential home commands where practical.
7. Keep boiler and other safety-critical systems within their existing manufacturer safety arrangements.

The “skeleton key” describes the gadget's role as the user's privileged, portable controller. It is not a reason to remove authentication, authorisation or safety boundaries.

## 4. Device connectivity and command routing

The ecosystem must support more than one communication path.

~~~text
                         PERSONAL DOMAIN
                  ┌──────────────────────────┐
                  │       ESP32 Gadget       │
                  │  Personal skeleton key   │
                  └────────────┬─────────────┘
                               │
                 Direct device │      Home Portal API
                 communication │      over home LAN
                       ┌───────┘          │
                       ▼                  ▼
             ┌────────────────┐  ┌──────────────────────┐
             │ Directly       │  │ Raspberry Pi        │
             │ reachable      │  │ Home Portal         │
             │ devices        │  │                      │
             └────────────────┘  │ Household touchscreen│
                                 │ Home device services │
                                 │ Device registry      │
                                 │ CC1101 adapter       │
                                 └──────────┬───────────┘
                                            │
                                            ▼
                                   ┌──────────────────┐
                                   │ Boiler / heating │
                                   │ RF receiver      │
                                   └──────────────────┘
~~~

### 4.1 Direct communication

Where a device offers an appropriate network or local interface, the gadget may communicate with it directly. The Home Portal may also integrate with the same device so that the shared household interface can observe or control it.

The choice of route should be based on device capability, reliability, security and the role of each interface. Direct communication must not be prohibited simply to make every interaction pass through the Pi.

### 4.2 Gateway-mediated communication

Some devices require hardware or protocol adapters that are better hosted by a stationary system. The initial boiler integration is this type:

- The CC1101 is attached to the Raspberry Pi 3B+.
- The Pi is located near the thermostat / heating receiver.
- The Pi owns the CC1101 hardware interface and the relevant RF protocol adapter.
- The ESP32 Gadget sends an authenticated home-control request to the Home Portal over the home network.
- The Pi validates the request and carries out the relevant radio operation.
- The Pi reports the strongest truthful result available from the underlying protocol.

The gadget does not need a CC1101 for this initial boiler-control path.

### 4.3 Command result semantics

Do not treat a successful API response or radio transmission as proof that a boiler receiver accepted a command.

Where the underlying protocol permits, distinguish:

1. **Accepted:** the Home Portal validated and accepted the requested operation.
2. **Transmitted:** the radio adapter sent the RF message.
3. **Acknowledged:** the receiving device returned a protocol-level acknowledgement.
4. **Confirmed / observed:** a subsequent response or reliable state observation supports that the requested state was applied.

Some RF protocols are one-way and cannot provide acknowledgement. In that case, report transmission as transmission; do not invent a confirmed boiler state.

## 5. Availability and resilience

Neither system should unnecessarily become a single point of failure for the other.

- The Home Portal must continue to provide household home controls when the ESP32 Gadget is absent.
- The ESP32 Gadget must continue to provide personal and direct-device functions when the Home Portal is unavailable.
- A Pi reboot must not disable devices that can operate independently through their own controls or direct network interfaces.
- A home device that genuinely depends on the Pi-hosted adapter, such as the initial CC1101 boiler path, may be unavailable through that route when the Pi or adapter is down. The original thermostat and boiler safety arrangements remain in place.
- The user interface should distinguish unavailable, stale, requested and confirmed state rather than presenting an assumed state as fact.
- Prefer local-first operation for home controls. Cloud access is not a prerequisite for the initial Home Portal.

## 6. Home Portal software responsibilities

The Home Portal should be organised as a set of small services with clear boundaries, rather than one large touchscreen application.

Candidate responsibilities:

- **Device Registry:** stable device identity, type, location and exposed capabilities.
- **Device Adapters:** implementation of each device's protocol or transport, including CC1101.
- **Command Service:** authentication, authorisation, validation, dispatch and result reporting.
- **State Manager:** latest known state, provenance, freshness and revision.
- **Event Service:** state changes, device events and notifications to connected clients.
- **Automation Service:** household-defined rules and coordinated actions.
- **User / Permission Service:** household users and privileged personal-gadget access.
- **Local API:** documented command, query and subscription interfaces.
- **Home Portal UI:** the family-facing touchscreen interface.

HTTP-style request/response APIs are a candidate for commands. MQTT, WebSocket or another event mechanism may be suitable for state changes and events. These are options to evaluate, not technology choices made by this document.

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

The following gadget hardware purchases and branches remain deferred until the relevant hardware is acquired:

- **GNSS:** proposed Whadda WPI430 with its integrated ceramic patch antenna. The intended antenna installation is inside the gadget enclosure beneath a suitable non-metallic surface; a separate external antenna is not currently wanted.
- **NFC:** the Seeed Grove PN532 is the preferred purchase candidate discussed for broader protocol support than the Velleman MFRC522-based VMA405. Confirm the exact purchased module and revision before implementation.
- **IR upgrade:** the Adafruit ADA5990 integrated IR transceiver is the preferred simple assembled-board candidate. It is an upgrade to the existing NEC MVP, not a reopening of the completed NEC-learning scope.

Maps depends on the GNSS provider and a later map-data/routing decision. Cellular remains deferred pending a separate modem, network-mode and power decision.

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
10. **Incremental delivery:** the ESP32 Remote Control application-ownership boundary is complete and validated. The next implementation workstream is the Home Portal foundation and its first boiler/thermostat device integration.

## 10. Current agreed implementation order

1. Build the Raspberry Pi Home Portal and integrate the CC1101 boiler gateway as its first real device integration. The ESP32 Remote Control application-ownership boundary is complete; Phase 1 remains in progress for broader module-structure and memory follow-ups.
2. Resume GNSS, NFC and integrated IR hardware work as the selected modules are purchased and available. Their exact implementation order can be adjusted to hardware availability.
3. Resume Maps only after GNSS integration and map-data decisions.
4. Keep cellular and broader RF / audio expansion as separate future decisions.

This order does not start a generic RF test phase ahead of the boiler integration. The first radio work is specifically scoped to the existing boiler/thermostat system and is part of the Home Portal workstream.
