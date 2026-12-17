# Google Wi-Fi Geolocation setup

The platform has two complementary location paths. The Whadda WPI430 / u-blox NEO-7M GNSS provider is read continuously by the platform and has highest source priority while its fix is valid and fresh. The background network lookup can still use Google Wi-Fi positioning, followed by IP geolocation and configured coordinates. Google scans nearby Wi-Fi beacons; it does not connect to the scanned networks. A Google result is a candidate and does not replace a fresh GNSS fix.

## Configure the API key

The local `secrets.h` file is ignored by Git so credentials are not committed. Add this line to your existing `secrets.h`, alongside the Wi-Fi and OpenWeather credentials:

```cpp
#define GOOGLE_GEOLOCATION_API_KEY "YOUR_GOOGLE_GEOLOCATION_API_KEY"
```

Replace the placeholder with the API key from your Google Cloud project. Do not commit `secrets.h`, paste the key into an issue/PR, or hard-code it in `weatherDashboard.ino`.

The Google Maps Platform **Geolocation API** must be enabled and billing configured for the project. Restrict the key to the Geolocation API and set an appropriate quota/budget alert. Because the key is used by firmware on the device, do not assume it can be kept secret from someone with physical access to the device.

If the key is missing, the sketch still compiles and skips Google positioning, then tries IP geolocation for the network candidate. GNSS acquisition remains independent; if GNSS is unavailable or stale and network positioning also fails, the configured fallback remains available.

## What happens at startup

1. The platform independently reads NMEA from the WPI430 over Serial1 and publishes coherent GNSS fixes. A valid, fresh GNSS fix has the highest source priority.
2. The background network lookup scans nearby Wi-Fi access points without connecting to them.
3. It filters non-universally-administered / multicast BSSIDs and Google's documented reserved MAC range, then keeps up to 15 strongest unique candidates.
4. If at least two candidates remain, it POSTs their BSSIDs, RSSI values and channels to Google with `considerIp: false`. This prevents a successful response from silently using IP geolocation instead.
5. A valid Google response becomes a network location candidate. It is selected only when source arbitration permits it (for example, when no fresh GNSS fix has priority). Google's returned accuracy radius is logged when supplied.
6. If scanning, filtering, the request or response validation fails, the network lookup falls back to IP geolocation. If that also fails, it retains configured fallback coordinates. These network fallbacks do not displace a fresh higher-priority GNSS fix.

The BSSID list, signal strengths and channels are sent to Google to perform the location lookup. No SSIDs, Wi-Fi passwords or handshakes are sent.

## Testing

Open Serial Monitor at **115200 baud** and restart the board. Look for messages beginning with `[LOCATION]`, particularly:

- `Scanning nearby Wi-Fi access points`
- the number of detected networks and usable BSSIDs
- `Google Wi-Fi positioning succeeded` and its accuracy radius
- a fallback reason if Google positioning could not be used

The location lookup runs at startup. Restart the board to trigger another Wi-Fi positioning attempt.
