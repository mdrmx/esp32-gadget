# Phase 10 — LoRa companion ecosystem investigation

**Status:** DEFERRED — LOW PRIORITY, USER-TRIGGERED INVESTIGATION ONLY  
**Recorded:** 2026-12-19  
**Implementation status:** No implementation, hardware purchase or network/protocol selection authorised.  
**Relationship to current roadmap:** Independent future investigation. It does not reopen Maps, Phase 6 or any completed phase.

## 1. Purpose

Explore whether the ESP32 Gadget could be the central interface for a small, private ecosystem of pocket-sized companion devices carried by friends at festivals, outdoor events and similar open environments.

The companions would provide simple text messaging, location sharing, emergency signalling and dedicated push-to-talk voice. The main Gadget could show companion locations in its existing Maps application.

This entry records an idea and an investigation boundary. It is not an active development phase. Begin work only after the user explicitly asks to trigger this investigation.

## 2. User-approved product direction

The following preferences were confirmed on 2026-12-19:

- **Form factor:** pocket-sized companion.
- **Voice:** dedicated push-to-talk voice capability is required; do not assume LoRa itself will carry voice.
- **Network:** hybrid architecture — direct device communication first, with optional relaying.
- **Location:** adaptive location reporting, balancing movement, freshness, radio airtime and battery life. No fixed reporting interval has been selected.
- **Initial group size:** small group, approximately 3–10 people.
- **Data messaging:** simple text messages are an intended capability.

The main ESP32 Gadget remains the richer mapping and coordination interface. Companion devices should be simpler and independently battery-powered.

## 3. Functional scope to investigate

### 3.1 LoRa data plane

Investigate a private sub-GHz LoRa data network for:

- Short text messages.
- GNSS position observations.
- SOS/emergency events and acknowledgements.
- Device presence, battery state and basic diagnostics.
- Delivery acknowledgements, duplicate suppression and bounded retries.
- Optional relay of messages when direct coverage is insufficient.

LoRa is the data bearer, not the proposed voice bearer. Packet size, airtime, adaptive reporting and UK radio restrictions must shape the protocol.

### 3.2 Dedicated voice plane

Investigate a separate, suitable radio system for half-duplex push-to-talk voice. The technology, frequency, channel plan, module, codec and audio path are all undecided.

A microphone, speaker and audio codec alone do not provide a voice radio link. Likewise, an SX1262 LoRa data radio should not be treated as the continuous voice channel.

Review UK licensing, equipment conformity, permitted power, antenna and channel-use requirements before selecting any voice hardware or operating configuration.

### 3.3 Companion device

A future pocket companion may include:

- ESP32-class controller.
- LoRa transceiver and correctly matched regional antenna.
- GNSS receiver and antenna.
- Small display or other status feedback.
- Physical PTT and SOS controls.
- Microphone, speaker and audio interface for the separate voice system.
- Rechargeable battery, charging/protection and battery telemetry.

The final enclosure, display size, buttons, battery capacity and antenna arrangement remain open.

## 4. Proposed network and software boundaries

Start the investigation with direct peer-to-peer communication. Consider relaying as an optional later capability, rather than requiring every companion to participate in a full mesh from the outset.

Do not select Meshtastic, MeshCore, LoRaWAN or a custom protocol without a comparative assessment. The eventual choice must fit the intended group model, peer identity, privacy, message delivery and integration requirements.

The main Gadget may coordinate group setup and provide the principal map view, but the architecture should avoid making a single point of failure out of the Gadget for basic companion-to-companion communication.

Remote location data should remain distinct from the Gadget's own local location:

- The existing platform location coordinator continues to represent the Gadget's own position.
- Remote peers have separate identity and location records.
- Each peer observation carries its own device ID, sequence/revision, GNSS observation time, local receive time, coordinate, available accuracy metadata, battery status and link information.
- Maps consumes the remote-peer collection without replacing or corrupting the local LocationSnapshotStore or GNSS source arbitration.
- Stale or last-known positions must be visibly distinguished from current reports.

Security investigation must cover authenticated group membership, encryption, replay/duplicate protection, device loss/revocation and location-sharing consent. SOS delivery and location display must not be represented as guaranteed rescue or safety services.

## 5. Preliminary hardware candidates

These are investigation candidates only, not purchase recommendations or approved designs. Confirm the exact board revision, frequency variant, antenna, schematic, pin use, SDK support and UK operating configuration before committing to any hardware.

| Candidate | Relevant characteristics | Main trade-off |
|---|---|---|
| **Waveshare ESP32-C5-LCD-1.47-M** (user-proposed, SKU 34960) | ESP32-C5, 1.47-inch 172 × 320 display, Wi-Fi 6, Bluetooth LE and IEEE 802.15.4. | No onboard LoRa or GNSS. A LoRa radio, GNSS, audio hardware and controls would all be additional components. Useful as a display/controller experiment, but expansion may undermine the compact-device goal. |
| **Heltec WiFi LoRa 32 V4 / V4-R8** | ESP32-S3 and SX1262 LoRa, small OLED, battery interface/management, external GNSS interface. The R8 version lists 8 MB PSRAM and 16 MB flash; the R2 variant has less PSRAM. Board dimensions are approximately 51.7 × 25.4 × 10.7 mm. | Strong all-round LoRa/UI prototype. GNSS is an additional module. Check the exact RF variant: product specifications list different frequency/power options, and advertised maximum power must not be assumed legal for UK operation. |
| **Heltec Wireless Tracker V2** | ESP32-S3, SX1262 and UC6580 multi-constellation GNSS integrated; battery charging/management; approximately 52 × 25.4 × 10.26 mm. | Strongest compact starting point for location and LoRa data experiments. The published feature list does not specify an integrated user display, PTT controls or audio system, so those would need separate design work. |
| **LILYGO T3-S3 V1.3** | ESP32-S3, selectable LoRa module variants including SX1262, 0.96-inch OLED, microSD and expansion connectors; approximately 66 × 36 × 14 mm. | Display and LoRa are integrated, but GNSS and audio are not. Order the appropriate 868 MHz SX1262 variant for UK investigation; validate battery charging/power circuitry before selecting it as a battery-powered companion. |
| **Waveshare ESP32-S3-LCD-1.47** | ESP32-S3R8 with 1.47-inch 172 × 320 display, 8 MB PSRAM and 16 MB flash. | More memory and the familiar ESP32-S3 platform compared with the C5 board, but still requires external LoRa, GNSS, audio and battery circuitry. Useful for a modular UI-led prototype. |
| **LILYGO T-LoRa Pager** | ESP32-S3, optional SX1262/LR1121 radio variants, GNSS, 2.33-inch display, keyboard, audio codec, speaker/audio interfaces, battery charger and fuel gauge. | The most integrated reference platform, but approximately 106 × 89 × 23 mm, so it is considerably larger than the intended pocket satellite. Its audio components do not themselves provide a separate voice radio link; verify microphone implementation and exact radio variant. Better as a bench/reference platform than an assumed final enclosure. |

### Preliminary assessment

- For a compact LoRa + GNSS data proof-of-concept, the **Heltec Wireless Tracker V2** is a useful candidate.
- For a display-equipped LoRa prototype, the **Heltec WiFi LoRa 32 V4** or **LILYGO T3-S3** are worth comparing.
- For a UI-led design using the same display size as the proposed C5 board, the **Waveshare ESP32-S3-LCD-1.47** is an alternative controller platform, but it still needs a LoRa module.
- The **T-LoRa Pager** is useful to study for its combined GNSS, screen and audio subsystem, despite its size.
- The proposed **ESP32-C5-LCD-1.47-M** remains a viable UI experiment, but is not an integrated LoRa satellite.

No candidate is selected. No hardware should be purchased solely on the basis of this preliminary list.

## 6. Investigation questions and deliverables

When explicitly triggered, produce a short technical feasibility assessment covering:

1. UK 863–870 MHz rules, relevant sub-band restrictions, duty-cycle or channel-access requirements, permitted power/ERP, antenna constraints and suitable certified modules.
2. Direct-link and optional relay topology for 3–10 people; practical range and reliability tests with devices body-worn and in pockets.
3. Existing LoRa stacks versus a minimal custom group protocol, including identity, provisioning, encryption, acknowledgements, retries and replay protection.
4. Adaptive location policy: movement thresholds, update cadence, stale handling, SOS priority, airtime budget and battery-life estimates.
5. Dedicated PTT voice options, their UK regulatory position, audio codec/interface, channel access, range and coexistence with LoRa.
6. Candidate-board comparison, exact revisions, GPIO/peripheral conflicts, GNSS/antenna placement, power and charging, size, enclosure and realistic bill of materials.
7. A clear integration boundary for remote peers in the existing Maps application, keeping local GNSS ownership unchanged.
8. A staged prototype plan and measurable acceptance criteria.

The deliverable is an evidence-based architecture recommendation and prototype proposal. It does not automatically authorise hardware purchases or implementation.

## 7. Activation and non-goals

**Activation condition:** the user explicitly decides to start the investigation.

Until then:

- Keep this workstream deferred and low priority.
- Do not create a feature branch, implement firmware, modify Maps or add radio protocol code.
- Do not purchase hardware or commit to a radio/network stack.
- Do not let this entry displace the user's selected active work.
- Keep Phase 6 paused unless the user separately reopens it.

The initial investigation is not a commitment to a production device, a public mesh network, emergency-service replacement, or a commercial product.
