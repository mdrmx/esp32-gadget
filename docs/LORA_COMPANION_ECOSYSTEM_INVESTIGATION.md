# Phase 10 — LoRa companion ecosystem investigation

**Status:** DEFERRED — LOW PRIORITY, USER-TRIGGERED INVESTIGATION ONLY  
**Recorded:** 2026-12-20  
**Implementation status:** No implementation, hardware purchase or network/protocol selection authorised.  
**Architecture proposal:** [Companion Voice Transport Architecture](COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md)  
**Relationship to current roadmap:** Independent future investigation. It does not reopen Maps, Phase 6 or any completed phase.

## 1. Purpose

Explore whether the ESP32 Gadget could be the central interface for a small, private ecosystem of pocket-sized companion devices carried by friends at festivals, outdoor events and similar open environments.

The companions would provide simple text messaging, location sharing, SOS signalling and push-to-talk voice. The main Gadget could show companion locations in its existing Maps application.

The agreed concept is a **tiered voice-bearer architecture with a permanent LoRa data plane**. LoRa always carries text and companion data. Voice automatically selects an available local, wide-area or direct-radio path. The design must consider privacy, busy venue spectrum and reliable fallback, not just nominal range.

This entry records a proposed architecture and an investigation boundary. It is not an active development phase. Begin work only after the user explicitly asks to trigger this investigation.

## 2. User-approved product direction

The following preferences were confirmed on 2026-12-19 and refined on 2026-12-20:

- **Form factor:** pocket-sized companion.
- **Initial group size:** small group, approximately 3–10 people, with future multi-group scalability considered.
- **Data and text:** always carried over LoRa, independent of the selected voice transport.
- **Location:** adaptive reporting, balancing movement, freshness, airtime, group size and battery life.
- **Voice:** half-duplex push-to-talk with automatic voice-transport selection.
- **Voice tier 1 — local:** BLE discovery and session negotiation; Wi-Fi carries encrypted audio between nearby group members without internet.
- **Voice tier 2 — cellular:** 4G/5G IP voice through a group communications service when local Wi-Fi is unavailable or unsuitable.
- **Voice tier 3 — independent radio:** direct encrypted digital half-duplex radio when local and cellular paths are unavailable, but only under a preconfigured and validated UK operating profile.
- **Spectrum and privacy:** avoid uncoordinated transmissions in festival environments. Cryptographic group privacy is required; shared licence-exempt channels are not presumed private or interference-free.

The main ESP32 Gadget remains the richer mapping and coordination interface. Companion devices should be simpler and independently battery-powered.

## 3. Permanent LoRa data plane

LoRa remains the data and text transport in every operating mode:

- Short text messages.
- GNSS location observations and location-sharing state.
- SOS/emergency events and acknowledgements.
- Device presence, battery level and basic diagnostics.
- Group/data-network control messages.
- Delivery acknowledgements, duplicate suppression, sequence numbers and bounded retries.
- Optional relaying of data messages, subject to protocol, airtime and regulatory investigation.

Adaptive location reporting must account for movement, freshness, battery, link quality, group size and legal airtime constraints. SOS and delivery acknowledgements should receive higher priority than routine telemetry.

The LoRa network is a shared radio medium. Encryption protects message contents, but does not prevent interference, collisions, jamming or denial of service. The airtime/capacity model must be measured; a small initial group does not establish scalability to hundreds of users.

**Do not route ordinary text or location traffic over Wi-Fi or cellular as a silent fallback.** Those transports are reserved for voice in this proposed architecture. Loss of LoRa must be presented as a data-network outage rather than hidden by changing the agreed data path.

## 4. Tiered voice transport

Voice is independent of the LoRa data plane. The proposed priority order is:

1. **Local Wi-Fi voice:** BLE discovers and authenticates nearby group members and coordinates session setup. Wi-Fi carries encrypted voice over a local IP network without requiring internet. The network formation model remains open.
2. **Cellular IP voice:** 4G LTE is the initial wide-area candidate; 5G is optional. Encrypted PTT audio is forwarded through a group communications service. An onboard cellular modem and SIM/eSIM per companion are candidates, subject to cost, size, power, antennas and carrier assessment.
3. **Independent digital radio voice:** direct half-duplex digital audio when local Wi-Fi and cellular IP are unsuitable. CC1101 continuous streaming with a low-bitrate codec such as Codec2 is an experimental candidate, not an approved design. A different appropriately authorised digital radio subsystem may be needed.

BLE is for discovery/session coordination, not the voice stream. Do not assume LE Audio support on the selected ESP32 hardware. The current ESP32-S3 Gadget and prospective ESP32-C5 companion both support Wi-Fi; 2.4 GHz is the common initial interoperability candidate, although festival Wi-Fi congestion must be measured.

The cellular group service should coordinate PTT floor control, group membership and media forwarding. Prefer end-to-end encrypted media so the service forwards ciphertext without the group decryption keys.

The proposed `VoiceTransportManager` selects the best viable bearer using authenticated peer reachability and measured packet loss, latency, jitter, radio quality, cellular service health, power policy and group compatibility. Use hysteresis and a minimum hold time to avoid transport flapping. Peer discovery or an RSSI reading alone does not prove a path is good enough for voice.

Start with one common bearer for the active group. Mixed-bearer routing — for example, one participant on Wi-Fi, one on cellular and another on direct radio — is a later capability. Do not claim seamless mid-sentence handover until tested; the initial system may switch at PTT boundaries or experience a short interruption.

If no compliant and usable voice path exists, report voice as unavailable. The LoRa data plane continues independently whenever its link is available.

See [Companion Voice Transport Architecture](COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md) for the proposed tiers, service boundaries, selection policy and security invariants.

## 5. Spectrum coexistence, privacy and security

Festival deployment is a design constraint, not an afterthought.

- Do not treat PMR446 or another shared licence-exempt channel as the default product voice network. Shared spectrum does not provide exclusive access, and conventional privacy/squelch codes are not cryptographic privacy.
- Do not transmit on festival production, security, medical, steward or emergency-service assignments.
- Do not implement autonomous "find a quiet frequency and transmit" behaviour.
- Tier 3 remains disabled unless an explicit UK-compliant regional profile is selected and validated for frequency, power, bandwidth, antenna, duty cycle/channel access, equipment conformity and site-specific coordination.
- Investigate venue spectrum coordination and appropriately licensed digital-radio options for managed deployments.
- Local Wi-Fi is also shared spectrum and may be congested; choose it only when measured voice quality is adequate.
- Cellular uses operator-managed licensed spectrum but can be congested or unavailable at major events.
- Encrypt voice end-to-end before it enters any bearer. Use authenticated group membership, protected key provisioning, per-session/packet nonces or sequence numbers, replay protection, key rotation and device revocation.
- Encrypt and authenticate LoRa messages independently of the voice bearer.
- Location sharing is consent-based; the UI must distinguish current, stale and last-known peer positions.
- Encryption does not hide radio activity or prevent interference. SOS delivery is best-effort and is not a guaranteed rescue service.

## 6. Companion hardware candidates

These are investigation candidates only, not purchase recommendations or approved designs. Confirm exact board revision, radio variant, antenna, pin use, SDK support, power arrangement and UK operating configuration before committing to hardware.

| Candidate | Relevant characteristics | Main trade-off |
|---|---|---|
| **Waveshare ESP32-C5-LCD-1.47-M** (user-proposed, SKU 34960) | ESP32-C5 and 1.47-inch 172 × 320 display, Wi-Fi 6, Bluetooth LE and IEEE 802.15.4. | No onboard LoRa, GNSS or cellular. Needs external data radio, GNSS and audio/radio subsystems. |
| **Heltec WiFi LoRa 32 V4 / V4-R8** | ESP32-S3, SX1262 LoRa, small OLED, battery interface/management and GNSS expansion. R8 version lists 8 MB PSRAM and 16 MB flash. | Useful LoRa/UI prototype; GNSS and all voice tiers need additional design. Verify exact RF variant and UK configuration. |
| **Heltec Wireless Tracker V2** | ESP32-S3, SX1262 and UC6580 multi-constellation GNSS, battery charging/management. | Compact LoRa + GNSS data proof-of-concept; display, PTT, audio, cellular and voice RF remain external. |
| **LILYGO T3-S3 V1.3** | ESP32-S3, selectable LoRa variants including SX1262, 0.96-inch OLED, microSD and expansion connectors. | Display and LoRa integration; GNSS and voice hardware external. Confirm 868 MHz variant and battery circuit. |
| **Waveshare ESP32-S3-LCD-1.47** | ESP32-S3R8 with 1.47-inch 172 × 320 display, 8 MB PSRAM and 16 MB flash. | Familiar controller/display platform but needs LoRa, GNSS, cellular and voice-radio subsystems. |
| **LILYGO T-LoRa Pager** | ESP32-S3, optional SX1262/LR1121 variants, GNSS, 2.33-inch display, keyboard, audio codec, speaker interfaces, battery charger and fuel gauge. | Useful integrated reference platform, but larger than the intended pocket satellite. Audio components are not themselves a separate voice radio. |

No candidate is selected. The final companion may need multiple radio interfaces and antennas, so the physical size, coexistence, isolation, battery and antenna layout must be evaluated together rather than as a sum of modules.

## 7. Main Gadget, software and Maps boundaries

- The main ESP32 Gadget remains the richer UI, group coordinator and Maps display.
- Companion devices remain independently useful, pocket-sized and battery-powered.
- LoRa data handling remains independent of voice transport selection.
- Voice-bearer selection belongs in a distinct future voice service, not in Maps or the existing location coordinator.
- The existing Gadget `ConnectivityManager` currently owns the Gadget Wi-Fi connection boundary. It is not automatically the future voice-bearer selector.
- The Gadget's own location continues to use `LocationSnapshotStore` and existing GNSS source arbitration.
- Remote peers have a separate bounded collection of records: device identity, sequence/revision, GNSS observation timestamp, local receive timestamp, coordinate, available accuracy, battery and link status.
- Maps may render peer locations as an additional layer. Remote positions must not overwrite, masquerade as or influence the Gadget's local location fix.
- For the initial group, direct device-to-device paths should be preferred when healthy. Later investigation can add group routing across mixed bearers while keeping end-to-end encryption intact.

## 8. Investigation sequence and deliverables

When explicitly triggered, assess the proposed layers in this order:

1. **10A — Local BLE discovery and Wi-Fi voice:** authenticated peer discovery, local network formation, encrypted PTT audio, 2.4 GHz coexistence, latency/jitter/packet-loss tests and interoperability with the current ESP32-S3 Gadget.
2. **10B — Cellular IP PTT:** 4G modem and SIM/eSIM options, optional 5G, antenna/power/thermal design, carrier costs, PTT group service, end-to-end encryption and realistic congested-network testing.
3. **10C — Independent RF voice:** CC1101 continuous streaming and Codec2 feasibility, actual voice quality/latency/range, bit errors and link budget; UK spectrum/equipment assessment; comparison with appropriately authorised digital-radio alternatives.
4. **10D — Automatic bearer selection:** availability probes, quality thresholds, group compatibility, hysteresis, fallback/recovery, PTT continuity and user-visible status.
5. **10E — Mixed-bearer group routing:** private voice groups spanning local Wi-Fi, cellular and authorised radio without exposing plaintext to relays.
6. **10F — Complete companion integration:** LoRa data-plane airtime, GNSS cadence, multiple antennas, coexistence, battery runtime, enclosure, cost, equipment conformity and venue deployment model.

The deliverable is an evidence-based architecture recommendation, measured prototype proposal and staged acceptance criteria. It does not automatically authorise hardware purchases or implementation.

## 9. Activation and non-goals

**Activation condition:** the user explicitly decides to start the investigation.

Until then:

- Keep Phase 10 deferred and low priority.
- Do not create a feature branch, implement firmware, modify Maps or add transport-selection code.
- Do not purchase LoRa, cellular or voice-radio hardware.
- Do not select a codec, RF frequency, radio module, network protocol or hosted service.
- Do not let Phase 10 displace the user's selected work.
- Keep Phase 6 paused unless separately reopened.

This is a proposed architecture, not a commitment to a production device, guaranteed communications, emergency-service replacement or commercial deployment.
