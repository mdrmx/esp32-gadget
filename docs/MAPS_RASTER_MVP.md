# Maps raster-tile MVP

**Current branch:** `phase7/08-maps-tiled-viewport`  
**Status:** Full raster viewport, pan and discrete zoom implemented. The user reports the viewport interactions work on the Waveshare device. The Wi-Fi-overlay restoration fix has passed the strict host workflow; its device regression remains to be checked.

## Scope

Maps uses MapTiler Cloud Streets raster XYZ PNG tiles (256 × 256) rendered at native resolution into a 304 × 128 viewport on the 320 × 240 landscape display. The viewport is centred on the current location at zoom 16 by default.

The current interaction model is intentionally small:
- Drag within the map to pan. Panning suspends follow mode.
- The `+` and `-` controls change zoom from level 13 through 19, retaining the geographic centre.
- The `R` control recentres on the latest measured location and resumes follow mode.
- While following, new location snapshots keep the viewport centred on the live position. The marker is drawn at the corresponding map coordinate.
- The existing live-tracking session control remains below the map.

This is still an MVP. There is no routing, geocoding, address search, offline regional download or persistent tile storage.

## Provider and key

The prototype uses the MapTiler Cloud raster XYZ endpoint:

`https://api.maptiler.com/maps/streets-v4/256/{z}/{x}/{y}.png?key=...`

MapTiler Cloud Free is suitable for testing, proof-of-concept, personal or non-commercial use. Its terms restrict Free-plan usage to non-commercial use and research/development for commercial-product applications. It requires an API key and attribution. Its temporary personal cache allowance is for a single end-user device; bulk downloading and proxying are restricted.

Create an API key in the user's own MapTiler account, add it to the ignored local `secrets.h` file as `MAPTILER_API_KEY`, and never commit the key. The firmware does not set a custom User-Agent header. Leave the MapTiler key's Allowed User-Agent restriction unset unless a later deployment requirement calls for one. The repository's `secrets.example.h` shows the optional definition. No key is included in this branch.

This provider is a prototype choice, not a decision for commercial deployment. Revisit provider licensing, pricing, attribution and key restrictions before production use.

## Runtime behaviour

- `MapTileCoordinates` converts WGS84 coordinates to XYZ/Web-Mercator tile coordinates and pixel offsets.
- `MapViewport` stores the world-pixel centre and zoom, computes the visible tile set, wraps the horizontal world edge and clamps the polar limits.
- The viewport covers at most six tiles at once. The six-entry LRU cache owns compressed PNG buffers in PSRAM, with a 128 KiB maximum per tile. Cache access updates recency; replacement and eviction free owned buffers.
- The low-priority tile worker remains single-flight. The main loop requests the nearest missing visible tile first, then requests the remaining visible tiles sequentially after the network resource is available. Failed tile keys are throttled for 30 seconds.
- HTTPS I/O remains on the background worker. Cache ownership, PNG decoding and display writes remain on the main loop, so GNSS UART servicing is not moved into the network task.
- Tile responses are incrementally read until the declared content length arrives or the 15-second no-progress timeout expires. The response is checked for PNG signature and 256 × 256 IHDR dimensions before entering the cache.
- Normal location or viewport changes redraw the map region. A newly received tile also redraws only the map region.
- Wi-Fi preferences use the same full-screen staging canvas as Maps. Closing that modal now forces a full Maps-frame redraw, including the lower tracking-control region, rather than refreshing only the map viewport.
- The Maps touch controls are above the reserved bottom-edge launcher gesture area.

## Validation

The strict C++11 workflow covers:
- XYZ coordinate conversion, world-edge and polar handling, and tile identity.
- PNG header validation, six-entry LRU cache ownership/replacement/eviction.
- Viewport tile coverage, nearest-first ordering, pan, follow/recenter, zoom limits and world wrapping.
- Maps app touch handling, tracking lifecycle, dirty regions, and the distinct full-screen restoration versus map-only refresh paths.

The full strict C++11 workflow passed all stages on this branch, including the new Maps viewport tests and the new restoration-path test (run #390).

The user has confirmed that the raster basemap and the new pan/zoom viewport work on the Waveshare device. After the Wi-Fi-overlay restoration change, perform a focused device regression:
1. Open Maps and confirm the viewport and tracking control render normally.
2. Open Wi-Fi preferences from the header, navigate through the settings screens, then close the menu.
3. Confirm the full Maps frame is restored and no Wi-Fi UI remains over the live-tracking control.
4. Repeat after changing to a different saved Wi-Fi profile; confirm normal GNSS/location updates continue.
5. Confirm tile fetch and map interaction still work after the modal closes.

Do not treat host tests as a substitute for Arduino firmware compilation or physical display validation of this final restoration fix.
