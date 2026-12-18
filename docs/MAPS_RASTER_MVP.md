# Maps raster-tile MVP

**Branch:** `phase7/07-raster-map-tile-foundation`  
**Status:** First implementation slice; device validation remains outstanding.

## Scope

The first basemap slice fetches a single 256 × 256 MapTiler Cloud Streets PNG tile for the currently selected location at zoom level 16. It decodes the tile through the existing PNGdec instance and displays a 128 × 128 preview in the Maps screen. A position marker is plotted relative to the coordinate's pixel position inside that tile.

This is deliberately not yet a conventional panning map viewport. Adjacent tiles, pan/zoom controls, persistent offline storage, routing and geocoding are not included.

## Provider and key

The prototype uses the MapTiler Cloud raster XYZ endpoint:

`https://api.maptiler.com/maps/streets-v4/256/{z}/{x}/{y}.png?key=...`

MapTiler Cloud Free is suitable for testing, proof-of-concept, personal or non-commercial use. Its terms restrict Free-plan usage to non-commercial use and research/development for commercial-product applications. It requires an API key and includes MapTiler branding. It also permits a temporary personal cache for a single end-user device; bulk downloading and proxying are restricted.

Create an API key in the user's own MapTiler account, add it to the ignored local `secrets.h` file as `MAPTILER_API_KEY`, and never commit the key. The firmware does not set a custom User-Agent header. Leave the MapTiler key's Allowed User-Agent restriction unset unless a later deployment requirement calls for one. The repository's `secrets.example.h` shows the optional definition. No key is included in this branch.

This provider is a prototype choice, not a decision for commercial deployment. Revisit provider licensing, pricing, attribution and key restrictions before production use.

## Runtime behaviour

- XYZ/Web-Mercator coordinate conversion is host-tested independently of Arduino.
- One compressed 256 × 256 PNG is retained in PSRAM, with a 128 KiB maximum.
- The response is checked for the PNG signature and 256 × 256 IHDR dimensions before entering the cache.
- A dedicated low-priority FreeRTOS worker performs HTTPS I/O. The main loop owns cache mutation and PNG rendering, so the main-loop GNSS UART drain remains active while a tile is fetched.
- The worker reads the response incrementally from currently available TLS stream data until the declared content length is received, with a 15-second no-progress timeout. A short-body failure reports received and expected byte counts.
- Only one tile request is queued/in flight; repeated failed requests for the same tile are delayed by 30 seconds.
- Tile requests are deferred while the location worker or Wi-Fi scan is using network resources.
- The current tile zoom is fixed at 16; this is an initial test value, not the final zoom interaction design.

## Validation

The strict C++11 GitHub Actions host workflow covers tile coordinate conversion, edge/polar handling, tile identity, PNG header validation, cache replacement/ownership, and Maps dirty-region behaviour.

The latest strict host run passed all 18 stages on the current branch head in [run 50291591922](https://github.com/mdrmx/esp32-gadget/actions/runs/50291591922).

Still required on the Waveshare device:
1. Add a personal MapTiler API key to local `secrets.h`.
2. Build and upload the firmware using the project's recorded ESP32-S3/Waveshare configuration.
3. Open Maps with Wi-Fi connected and a measured location; confirm a PNG tile is fetched and displayed with the location marker.
4. Confirm the existing tracking control and coordinate updates continue while the map tile worker is active.
5. Confirm tile failure or a missing key leaves the location/track diagnostics usable.

No firmware compilation, upload or physical map display validation has been claimed yet.
