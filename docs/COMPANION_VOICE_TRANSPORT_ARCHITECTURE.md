# Companion voice transport architecture — proposal

**Status:** PROPOSED ARCHITECTURE — NOT IMPLEMENTED  
**Recorded:** 2026-12-20  
**Roadmap:** Deferred Phase 10 — low priority, user-triggered investigation only  
**Decision state:** The tiered concept is agreed for investigation. Hardware, protocols, codecs, server design, frequencies and regulatory configurations are not selected.

## 1. Purpose

Define a proposed communications architecture for pocket-sized companion devices and the main ESP32 Gadget. The system should automatically choose a suitable voice transport while retaining one consistent push-to-talk experience.

The defining separation is:

- **LoRa is the permanent data plane.** All companion text messages, location observations, SOS events, acknowledgements, presence and device-status data use LoRa, regardless of which voice transport is active.
- **Voice uses a selectable bearer.** Voice may use local Wi-Fi, cellular IP or a direct digital radio link. The voice bearer must not change the LoRa data-plane policy.

This is an investigation proposal, not an implementation specification or a claim that the current Gadget has these capabilities.

## 2. User-approved operating concept

The initial product target remains pocket-sized companions used by small groups of approximately 3–10 people. Location reporting should be adaptive. The voice system should be half-duplex push-to-talk.

The proposed voice preference order is:

1. **Local voice:** BLE discovers nearby group members and coordinates setup; Wi-Fi carries the encrypted audio stream directly over a local network. No internet is required.
2. **Cellular voice:** when a suitable local Wi-Fi path is unavailable, 4G/5G mobile data carries encrypted IP push-to-talk through a group communications service.
3. **Independent radio voice:** when neither local Wi-Fi nor usable cellular data is available, devices may use a direct digital half-duplex radio path, but only when a preconfigured operating profile has been validated for the device, location and applicable UK rules.

The manager should select the best viable path using measured quality and policy, not merely the presence of an SSID, BLE advertisement, cellular registration or RF energy.

If no compliant, usable voice path exists, voice must be reported as unavailable. LoRa data and text remain operational independently whenever the LoRa link is available.

## 3. Permanent LoRa data plane

LoRa remains responsible for:

- Text messages.
- Peer location observations and location-sharing status.
- SOS/emergency events and acknowledgements.
- Device presence, battery level and basic status.
- Group membership/control messages needed by the data network.
- Delivery acknowledgement, duplicate suppression, sequence numbers and bounded retries.
- Optional data-message relaying, subject to protocol and airtime investigation.

Adaptive position reporting must consider movement, freshness, battery, link quality, group size and legal airtime constraints. SOS and delivery acknowledgements need prioritisation over routine telemetry.

The LoRa network is a shared radio medium. Encryption protects message contents; it does not prevent interference, collisions, jamming or denial of service. Capacity must be tested rather than inferred from the small initial group size.

## 4. Voice bearer tiers

### 4.1 Tier 1 — BLE discovery and local Wi-Fi audio

BLE is the discovery and negotiation mechanism, not the voice audio transport.

Potential responsibilities for BLE:

- Discover nearby devices.
- Identify whether an advertised device belongs to the same authenticated group.
- Exchange capability and local-network setup information.
- Coordinate local Wi-Fi session establishment and availability.

Wi-Fi carries the voice media stream over a local IP connection. The system must select and validate a local network formation model, such as a device-hosted access point or an existing trusted access point; this topology is not selected yet. It must operate without internet access.

The existing ESP32-S3 Gadget supports 2.4 GHz Wi-Fi. A companion based on ESP32-C5 may support both 2.4 and 5 GHz, but 2.4 GHz is the initial common-band candidate for interoperability with the current Gadget. The 2.4 GHz band is heavily shared at festivals, so the implementation must measure packet loss, latency and jitter and must not assume local Wi-Fi will always be the best bearer.

BLE advertisements are discovery hints, not proof of identity. Group membership and the resulting voice session must be authenticated and encrypted.

Do not assume BLE Audio / LE Audio is available on the selected ESP32 hardware. BLE is proposed for discovery and session coordination; Wi-Fi is the initial local voice bearer.

### 4.2 Tier 2 — cellular IP push-to-talk

When the local Wi-Fi path is not viable, the companions may establish voice sessions over mobile data.

Investigation should initially prioritise 4G LTE. 5G may be supported where a selected modem/network provides it, but higher peak throughput is not a requirement for compressed half-duplex voice.

The candidate companion design includes an onboard cellular modem with SIM or eSIM, subject to hardware size, antenna, power, carrier, coverage and recurring-cost assessment. This is not yet a hardware decision.

A group communications service coordinates PTT floor control, group membership and media forwarding between devices. Prefer a relay design in which voice payloads are encrypted end-to-end before leaving the sending device; the service forwards ciphertext and does not need the group decryption keys.

Cellular coverage and capacity are not guaranteed at major events. The system must detect loss of usable data service and continue to the next permitted bearer where possible. The cellular path must not become a dependency for LoRa text, position or SOS messages.

### 4.3 Tier 3 — independent digital radio voice

When local Wi-Fi and cellular IP voice are unavailable, investigate a direct digital half-duplex RF voice link.

Candidate research includes:

- CC1101 continuous digital streaming using a suitable modulation/data rate.
- Low-bitrate speech coding such as Codec2 for a constrained RF link.
- A purpose-selected digital radio subsystem or venue-coordinated/licensed radio arrangement if the CC1101 cannot meet voice quality, range, security or compliance requirements.

The CC1101 plus Codec2 is an experimental candidate only. Its technical ability to transmit digitised audio does not establish that a particular frequency, power, bandwidth, duty cycle, antenna or product configuration is authorised in the UK.

Do not reuse the existing 433.920 MHz thermostat test configuration as a voice design. Do not scan for apparently quiet frequencies and autonomously transmit. Voice RF may operate only under an explicitly selected and validated regional profile, with the correct equipment conformity, frequency, power, bandwidth, antenna and channel-access requirements. If no valid profile is configured, Tier 3 remains disabled.

PMR446 is not the default product solution: its shared, licence-exempt nature does not provide private spectrum or cryptographic privacy, and its equipment conditions constrain custom radio integration. It may be considered only as a separately assessed option. For larger or managed festival deployments, investigate venue coordination and appropriately licensed digital radio rather than introducing uncoordinated transmissions.

## 5. Automatic selection and session management

A proposed platform/companion service named `VoiceTransportManager` would own voice-bearer availability, policy and selection. The name is illustrative; no interface or code is committed.

Possible bearer adapters:

- `LocalWifiVoiceBearer`
- `CellularVoiceBearer`
- `DirectRadioVoiceBearer`

The service should consider:

| Input | Purpose |
|---|---|
| Authenticated peer reachability | Confirm the intended group members can actually be reached |
| Packet loss / retransmissions | Identify unreliable links |
| Latency and jitter | Assess real-time speech quality |
| Wi-Fi signal and channel conditions | Assess local contention, not just association |
| Cellular registration and end-to-end service probe | Distinguish registered modem from usable IP voice |
| Radio link metrics | Assess the direct RF path on an authorised profile |
| Power and data cost policy | Avoid unnecessary battery drain or cellular use |
| Group bearer compatibility | Ensure the required participants share a viable route |

Proposed behaviour:

1. Discover and authenticate peers.
2. Evaluate candidate voice bearers with small, bounded health probes.
3. Select the highest-priority bearer that satisfies measured quality, group reachability and regulatory policy.
4. Keep the current bearer while it remains healthy; use hysteresis and minimum hold times to prevent rapid flapping.
5. Establish and validate a replacement path before switching where possible.
6. Preserve the voice-session identity, group security context and media sequence state across a bearer change.
7. Report the selected transport and any degraded/unavailable state to the user.

The initial implementation should prefer one common bearer for the active group session. Mixed-bearer routing — where some participants use Wi-Fi, others cellular and others direct radio simultaneously — is a later capability requiring a group voice router/gateway model. Do not imply seamless mid-sentence migration until measured. An initial product may switch at PTT boundaries or accept a short interruption while re-establishing the session.

The selection policy must distinguish "peer detected" from "usable for voice". An RSSI or BLE discovery event alone is not enough to choose a transport.

## 6. Media, privacy and security invariants

- Audio capture, codec, session framing and group cryptography sit above the transport adapters.
- Encrypt voice end-to-end before it enters Wi-Fi, cellular or radio transport. Transport security alone is insufficient.
- Use authenticated group membership, protected key provisioning, per-session/packet nonces or sequence numbers, replay protection, key rotation and device revocation.
- A cellular relay should forward encrypted media without access to group voice keys.
- Local BLE discovery must not expose a reusable group secret or treat a device name as authentication.
- LoRa messages and location observations are separately authenticated and encrypted; data security must not depend on the selected voice bearer.
- Location sharing is consent-based and the UI distinguishes fresh, stale and last-known peer locations.
- Encryption does not hide RF activity or prevent interference. Metadata leakage, traffic analysis and denial-of-service risks remain.
- SOS delivery is best-effort radio communications, not a guaranteed rescue service.

Codec choice remains open. Investigate a speech codec suitable for local Wi-Fi and cellular quality, and a low-bitrate mode suitable for direct radio. Codec2 is a candidate for the constrained RF tier, not a selected system-wide codec. If different codecs are required, define whether endpoints can negotiate a common mode or whether a trusted media gateway would be needed; avoid server-side decryption/transcoding unless specifically justified.

## 7. Main Gadget, companion and Maps boundaries

- The main ESP32 Gadget remains the richer user interface, group coordinator and Maps display.
- Companions remain independently useful, pocket-sized and battery-powered.
- The LoRa data service is independent of voice transport selection.
- Voice bearer selection must not be embedded in the Maps application or the existing platform location coordinator.
- The main Gadget's own location continues to use the existing `LocationSnapshotStore` and GNSS source arbitration.
- Remote peers use a separate, bounded collection of peer-location records with device identity, sequence/revision, GNSS observation timestamp, local receive timestamp, coordinate, available accuracy metadata, battery and link status.
- Maps may render this peer collection as an additional layer; remote positions must not overwrite, masquerade as or affect the Gadget's local fix.
- The existing Gadget ConnectivityManager is not automatically the future voice selector. It currently owns the Gadget's Wi-Fi connection boundary. Any future voice transport service should have its own responsibilities and explicit adapters.

## 8. Spectrum coexistence and deployment policy

Festival deployment is a design constraint, not an afterthought.

- Do not make PMR446 or another shared channel the assumed default solely because it is licence-exempt.
- Do not transmit on festival production, security, medical, steward or emergency-service assignments.
- Do not implement autonomous "find a quiet frequency and transmit" behaviour.
- For any direct-radio tier, establish the applicable UK Ofcom IR 2030 conditions, licensing route, equipment standard/conformity, permitted power, bandwidth, antenna, duty cycle/channel access and site-specific coordination before enabling transmissions.
- Prefer local Wi-Fi only when measured performance supports voice; venue Wi-Fi may be congested and must not be assumed private.
- Cellular uses operator-managed licensed spectrum but may be congested or unavailable at high-density events. Test it under realistic event-like loading.
- For a large commercial deployment, coordinate the product and any local RF infrastructure with the venue's spectrum manager and relevant Ofcom requirements.
- Encrypt voice and LoRa group data independently of spectrum choice.

## 9. Investigation sequence and deliverables

When the user explicitly activates Phase 10, assess the proposed layers in this order:

1. **10A — Local discovery and Wi-Fi voice:** BLE discovery/authentication, local network formation, encrypted PTT audio, latency/jitter/packet-loss tests and 2.4 GHz coexistence with the existing ESP32-S3 Gadget.
2. **10B — Cellular IP PTT:** 4G modem/module and SIM/eSIM options, power and antenna design, server/group architecture, end-to-end encryption, carrier costs and congested-network tests. Treat 5G as optional.
3. **10C — Independent RF voice:** CC1101 continuous streaming, Codec2 modes, actual voice quality/latency/range, link budget, packet/bit errors, UK spectrum/compliance assessment and comparison with suitable authorised digital-radio alternatives.
4. **10D — Automatic voice bearer selection:** quality probes, group compatibility, hysteresis, fallback/recovery, user-visible state and interruption measurement.
5. **10E — Mixed-bearer group routing:** design for one group to span local Wi-Fi, cellular and authorised radio paths without exposing plaintext to relays.
6. **10F — Integrated companion product:** enclosure, antennas, battery life, thermal/power constraints, manufacturing cost, certification and venue deployment model.

The overall deliverable is an evidence-based architecture and prototype proposal with measured acceptance criteria. It does not automatically authorise hardware purchases or implementation.

## 10. Activation and non-goals

**Activation condition:** the user explicitly decides to start the investigation.

Until then:

- Keep Phase 10 deferred and low priority.
- Do not create a feature branch, implement firmware, alter Maps or add transport-selection code.
- Do not purchase cellular, voice-radio or companion hardware.
- Do not select a codec, RF frequency, radio module, network protocol or hosted service.
- Do not let Phase 10 displace the user's chosen work.
- Keep Phase 6 paused unless separately reopened.

This document records a proposed architecture, not a commitment to a production device, guaranteed communications, emergency-service replacement or commercial deployment.
