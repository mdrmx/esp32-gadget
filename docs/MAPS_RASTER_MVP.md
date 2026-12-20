# Maps raster-tile MVP

**Status:** Complete, merged into main and hardware-validated (2026-12-19).  
**Implementation:** PRs [#82](https://github.com/mdrmx/esp32-gadget/pull/82), [#83](https://github.com/mdrmx/esp32-gadget/pull/83) and [#84](https://github.com/mdrmx/esp32-gadget/pull/84).  
**PR #84 merge commit:** 8b300f4723359ba015fc1e049b9a952642c5f8b9.

## Scope delivered

Maps is the third registered application, after Weather and Remote Control. It consumes the platform-owned LocationSnapshotStore and read-only LocationTrackingPublisher; it does not own GNSS UART acquisition, NMEA parsing, Wi-Fi scanning or location HTTP requests.

The map uses MapTiler Cloud Streets raster XYZ PNG tiles (256 × 256) rendered at native resolution into a 304 × 128 viewport on the 320 × 240 landscape display. The viewport is centred on the current location at zoom 16 by default.

The interaction model is intentionally small:

- Drag within the map to pan. Panning suspends follow mode.
- The + and - controls change zoom from level 13 through 19 while retaining the geographic centre.
- The R control recentres on the latest measured location and resumes follow mode.
- While following, new location snapshots keep the viewport centred on the live position. The marker is drawn at the corresponding map coordinate.
- Live tracking starts only after an explicit Start action. Stop and application suspension release the tracking-demand token; resume starts stopped.
- The Wi-Fi preferences overlay shares a full-screen staging canvas with Maps. Closing preferences restores the complete Maps frame, including the tracking-control region.

This is an MVP, not a navigation system. It does not provide routing, geocoding, address search, offline regional downloads or persistent tile storage.

## Provider and key

The prototype uses the MapTiler Cloud raster XYZ endpoint:

    https://api.maptiler.com/maps/streets-v4/256/{z}/{x}/{y}.png?key=...

MapTiler Cloud Free is suitable for testing, proof-of-concept, personal or non-commercial use. Its terms restrict Free-plan usage to non-commercial use and research/development for commercial-product applications. It requires an API key and attribution. Its temporary personal cache allowance is for a single end-user device; bulk downloading and proxying are restricted.

Create an API key in the user's own MapTiler account, add it to the ignored local secrets.h file as MAPTILER_API_KEY, and never commit the key. The firmware does not set a custom User-Agent header. Leave the MapTiler key's Allowed User-Agent restriction unset unless a later deployment requirement calls for one. The repository's secrets.example.h shows the optional definition. No key is included in the repository.

This provider is a prototype choice, not a decision for commercial deployment. Revisit provider licensing, pricing, attribution and key restrictions before production use.

## Runtime behaviour

- MapTileCoordinates converts WGS84 coordinates to XYZ/Web-Mercator tile coordinates and pixel offsets.
- MapViewport stores the world-pixel centre and zoom, computes the visible tile set, wraps the horizontal world edge and clamps the polar limits.
- The viewport covers at most six tiles at once. The six-entry LRU cache owns compressed PNG buffers in PSRAM, with a 128 KiB maximum per tile. Cache access updates recency; replacement and eviction free owned buffers.
- The low-priority tile worker remains single-flight. The main loop requests the nearest missing visible tile first, then requests the remaining visible tiles sequentially after the network resource is available. Failed tile keys are throttled for 30 seconds.
- HTTPS I/O remains on the background worker. Cache ownership, PNG decoding and display writes remain on the main loop, so GNSS UART servicing is not moved into the network task.
- Tile responses are incrementally read until the declared content length arrives or the 15-second no-progress timeout expires. The response is checked for PNG signature and 256 × 256 IHDR dimensions before entering the cache.
- Normal location or viewport changes redraw the map region. A newly received tile also redraws only the map region.
- Wi-Fi preferences restoration redraws the complete Maps frame; tile completion continues to redraw only the map region.
- The Maps touch controls are above the reserved bottom-edge launcher gesture area.
- The view retains location/source/freshness information from the shared location service and draws the current location marker independently of tile loading.

## Validation

### Host validation

The strict C++11 host suite covers:

- XYZ coordinate conversion, world-edge and polar handling, and tile identity.
- PNG header validation, six-entry LRU cache ownership/replacement/eviction.
- Viewport tile coverage, nearest-first ordering, pan, follow/recenter, zoom limits and world wrapping.
- Maps app touch handling, tracking lifecycle, dirty regions, and the distinct full-screen restoration versus map-only refresh paths.
- Avoiding repeated WGS84-to-Web-Mercator projection when coordinates have not changed, including the case where the first measured fix matches the configured fallback coordinates.

The final PR #84 head passed the strict C++11 workflow in [run 50390541136](https://github.com/mdrmx/esp32-gadget/actions/runs/50390541136).

### Waveshare device validation

The user confirms all of the following pass on the Waveshare ESP32-S3 Touch LCD 2:

1. The Wi-Fi settings page opens and closes without leaving stale UI over the Maps tracking control.
2. Panning across tile boundaries loads the required adjacent tiles.
3. Zoom changes work through the supported range, and tile requests/cache behaviour remain correct.
4. Follow mode and recentering behave correctly during an outdoor walk.
5. Extended runtime shows no observed memory pressure, rendering artefacts or stalled tile requests.

**Maps MVP acceptance is complete.** No additional Maps hardware-validation work is currently outstanding.

The runtime test is a practical stability check; no numeric peak heap/largest-block/PSRAM time-series profile is recorded here. Broader memory/performance profiling can be revisited once the remaining Gadget features are integrated.

## Deliberate future scope

- Persistent/offline regional tile storage.
- Routing, route geometry and turn-by-turn guidance.
- Address/place search and geocoding.
- Provider replacement or commercial licensing review.
- Broader memory/performance re-profiling with the complete Gadget feature set.
- Future multi-device companion positions may be displayed as a separate remote-peer overlay using the platform-owned peer-location collection described in [Phase 4 Location Coordination](PHASE4_LOCATION_COORDINATION.md). This is not part of the accepted Maps MVP and must not alter the Gadget's local location marker or acquisition lifecycle.
- Companion voice transport and LoRa data networking are deferred Phase 10 investigations; Maps remains a consumer of location data, not a radio or voice-session owner. See [Companion Voice Transport Architecture](COMPANION_VOICE_TRANSPORT_ARCHITECTURE.md).
