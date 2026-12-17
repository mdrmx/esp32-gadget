#pragma once

#include <Arduino.h>
#include "HttpRequestClient.h"
#include "LocationSnapshot.h"
#include "LocationOptions.h"
#include "WiFiGeolocationScanner.h"
#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>

// Owns location-provider orchestration and the resulting fix. It uses the
// existing Wi-Fi connection but never starts, stops or reconfigures Wi-Fi.
class LocationService {
public:
  explicit LocationService(WiFiGeolocationScanner& wifiGeolocationScanner)
      : wifiGeolocationScanner_(wifiGeolocationScanner) {}

  typedef LocationSnapshotStore::Source Source;

  struct LocationFix {
    float latitude;
    float longitude;
    Source source;
    float accuracyRadiusMeters;
    bool hasAccuracyRadius;
    uint32_t observedAtMs;
    bool valid;
  };

  struct Result {
    LocationFix fix;
    String displayName;
  };

  // Compatibility wrapper retaining the original synchronous API. New
  // platform orchestration uses resolveCoordinates() and publishes that fix
  // before optionally calling resolvePlaceName().
  Result resolve(
    bool networkConnected,
    const char* googleGeolocationApiKey,
    const char* openWeatherApiKey,
    float fallbackLatitude,
    float fallbackLongitude
  ) {
    Result result = resolveCoordinates(
      networkConnected,
      googleGeolocationApiKey,
      fallbackLatitude,
      fallbackLongitude);

    if (result.fix.valid &&
        result.fix.source != Source::ConfiguredFallback) {
      String resolvedName;
      if (resolvePlaceName(
            result.fix, openWeatherApiKey, resolvedName)) {
        result.displayName = resolvedName;
      }
    }
    return result;
  }

  // Coordinate lookup deliberately excludes reverse geocoding so a consumer
  // can publish a usable fix immediately, without waiting for place-name HTTP.
  Result resolveCoordinates(
    bool networkConnected,
    const char* googleGeolocationApiKey,
    float fallbackLatitude,
    float fallbackLongitude,
    LocationAccuracyPreference preferredAccuracy =
      LocationAccuracyPreference::Balanced
  ) {
    Result result = {};
    result.fix = configuredFallback(fallbackLatitude, fallbackLongitude);

    if (preferredAccuracy != LocationAccuracyPreference::LowPower &&
        preferredAccuracy != LocationAccuracyPreference::Balanced) {
      // The current Wi-Fi/IP providers cannot honour a high-accuracy request.
      // The demand manager rejects this preference before worker submission;
      // retain this guard for direct provider callers as well.
      Serial.println(
        "[LOCATION] Requested accuracy is not supported by current providers.");
      return result;
    }

    if (!networkConnected) {
      Serial.println(
        "[LOCATION] Network unavailable; using configured coordinates.");
      return result;
    }

    LocationFix resolvedFix = {};
    String resolvedName;
    if (preferredAccuracy == LocationAccuracyPreference::Balanced &&
        resolveFromWiFi(googleGeolocationApiKey, resolvedFix)) {
      result.fix = resolvedFix;
      return result;
    }
    if (preferredAccuracy == LocationAccuracyPreference::LowPower) {
      Serial.println(
        "[LOCATION] Low-power request: skipping Wi-Fi scan and using IP lookup.");
    }

    if (resolveFromIP(resolvedFix, resolvedName)) {
      result.fix = resolvedFix;
      result.displayName = resolvedName;
      return result;
    }

    Serial.println(
      "[LOCATION] All location providers failed; using configured coordinates.");
    return result;
  }

  bool resolvePlaceName(
    const LocationFix& fix,
    const char* openWeatherApiKey,
    String& displayName
  ) {
    if (!fix.valid || openWeatherApiKey == nullptr ||
        openWeatherApiKey[0] == '\0') {
      return false;
    }
    return resolveLocationNameFromCoordinates(
      fix, openWeatherApiKey, displayName);
  }

  static LocationFix configuredFallback(
    float latitude,
    float longitude
  ) {
    LocationFix fix = {};
    fix.latitude = latitude;
    fix.longitude = longitude;
    fix.source = Source::ConfiguredFallback;
    fix.accuracyRadiusMeters = 0.0f;
    fix.hasAccuracyRadius = false;
    fix.observedAtMs = millis();
    fix.valid = isValidCoordinates(latitude, longitude);
    return fix;
  }

  static const char* sourceName(Source source) {
    switch (source) {
      case Source::GoogleWifi: return "Google Wi-Fi";
      case Source::IpGeolocation: return "IP geolocation";
      case Source::Gnss: return "GNSS";
      case Source::ConfiguredFallback:
      default: return "configured fallback";
    }
  }

private:
  static bool isValidCoordinates(float latitude, float longitude) {
    return isfinite(latitude) && isfinite(longitude) &&
           latitude >= -90.0f && latitude <= 90.0f &&
           longitude >= -180.0f && longitude <= 180.0f;
  }

  bool resolveLocationNameFromCoordinates(
    const LocationFix& fix,
    const char* openWeatherApiKey,
    String& displayName
  ) {
    Serial.printf(
      "[LOCATION] Reverse geocoding coordinates %.5f, %.5f...\n",
      (double)fix.latitude,
      (double)fix.longitude);

    HttpRequestClient http;

    String url =
      "https://api.openweathermap.org/geo/1.0/reverse?lat=" +
      String(fix.latitude, 5) + "&lon=" + String(fix.longitude, 5) +
      "&limit=1&appid=" +
      String(openWeatherApiKey != nullptr ? openWeatherApiKey : "");

    if (!http.begin(url, 8000, 8000, HttpRequestClient::TlsPolicy::InsecureCompatibility)) {
      Serial.println(
        "[LOCATION] Could not initialise OpenWeather reverse geocoding; "
        "keeping existing location name.");
      return false;
    }

    const int status = http.get();
    if (status != HTTP_CODE_OK) {
      Serial.printf(
        "[LOCATION] Reverse geocoding HTTP status: %d; "
        "keeping existing location name.\n",
        status);
      http.end();
      return false;
    }

    JsonDocument doc;
    const DeserializationError error =
      deserializeJson(doc, http.getStream());
    http.end();

    if (error || !doc.is<JsonArray>() ||
        doc.size() == 0 || doc[0]["name"].isNull()) {
      Serial.printf(
        "[LOCATION] Reverse geocoding response had no place name "
        "(JSON error: %s); keeping existing location name.\n",
        error ? error.c_str() : "none");
      return false;
    }

    String resolvedName = doc[0]["name"] | "";
    resolvedName.trim();
    if (resolvedName.length() == 0) {
      Serial.println(
        "[LOCATION] Reverse geocoding returned an empty place name; "
        "keeping existing location name.");
      return false;
    }

    displayName = resolvedName;
    Serial.printf(
      "[LOCATION] OpenWeather reverse geocoded place: %s\n",
      displayName.c_str());
    return true;
  }

  // Resolve the device from nearby stationary Wi-Fi access points using
  // Google's Geolocation API. Scanning is passive; no scanned network is
  // joined. Wi-Fi lifecycle remains the caller's responsibility.
  bool resolveFromWiFi(
    const char* googleGeolocationApiKey,
    LocationFix& fix
  ) {
    if (googleGeolocationApiKey == nullptr ||
        googleGeolocationApiKey[0] == '\0') {
      Serial.println(
        "[LOCATION] GOOGLE_GEOLOCATION_API_KEY is missing from secrets.h; "
        "trying IP geolocation instead.");
      return false;
    }

    Serial.println("[LOCATION] Scanning nearby Wi-Fi access points...");
    WiFiGeolocationAccessPoint candidates[
      WiFiGeolocationScanner::MaxAccessPoints] = {};
    const WiFiGeolocationScanner::Result scanResult =
      wifiGeolocationScanner_.scan(
        candidates,
        WiFiGeolocationScanner::MaxAccessPoints);

    if (!scanResult.succeeded) {
      Serial.printf(
        "[LOCATION] Wi-Fi scan failed with code %d; trying IP geolocation.\n",
        scanResult.networksFound);
      return false;
    }

    const int16_t scanCount = scanResult.networksFound;
    const uint8_t candidateCount = scanResult.accessPointCount;
    Serial.printf(
      "[LOCATION] Wi-Fi scan found %d networks; %u usable BSSIDs.\n",
      scanCount, (unsigned)candidateCount);

    // Google requires at least two distinct stationary access points.
    if (candidateCount < 2) {
      Serial.println(
        "[LOCATION] Fewer than two usable BSSIDs; trying IP geolocation.");
      return false;
    }

    JsonDocument requestDoc;
    requestDoc["considerIp"] = false;
    JsonArray wifiPoints = requestDoc["wifiAccessPoints"].to<JsonArray>();

    // ArduinoJson may retain references to these writable buffers until
    // serializeJson() runs, so their lifetime must extend beyond the loop.
    char macAddresses[WiFiGeolocationScanner::MaxAccessPoints][18] = {};

    for (int i = 0; i < candidateCount; i++) {
      snprintf(
        macAddresses[i], sizeof(macAddresses[i]),
        "%02x:%02x:%02x:%02x:%02x:%02x",
        candidates[i].bssid[0],
        candidates[i].bssid[1],
        candidates[i].bssid[2],
        candidates[i].bssid[3],
        candidates[i].bssid[4],
        candidates[i].bssid[5]);

      JsonObject point = wifiPoints.add<JsonObject>();
      point["macAddress"] = macAddresses[i];
      point["signalStrength"] = candidates[i].signalStrengthDbm;
      point["channel"] = candidates[i].channel;
      point["age"] = 0;
    }

    String requestBody;
    serializeJson(requestDoc, requestBody);

    HttpRequestClient http;
    String url =
      "https://www.googleapis.com/geolocation/v1/geolocate?key=" +
      String(googleGeolocationApiKey);

    if (!http.begin(url, 10000, 12000, HttpRequestClient::TlsPolicy::InsecureCompatibility)) {
      Serial.println(
        "[LOCATION] Could not initialise Google Geolocation request; "
        "trying IP geolocation.");
      return false;
    }

    http.addHeader("Content-Type", "application/json");
    const int status = http.post(requestBody);
    if (status != HTTP_CODE_OK) {
      // Only read a short error preview on failure. Do not buffer an
      // arbitrary captive-portal/server error response on the ESP32 heap.
      char previewBuffer[221];
      size_t previewLength = 0;
      auto* responseStream = http.getStreamPtr();
      while (responseStream != nullptr &&
             previewLength < sizeof(previewBuffer) - 1 &&
             responseStream->available()) {
        const int nextByte = responseStream->read();
        if (nextByte < 0) break;
        previewBuffer[previewLength++] = (char)nextByte;
      }
      previewBuffer[previewLength] = '\0';

      Serial.printf(
        "[LOCATION] Google Geolocation HTTP status %d; trying IP geolocation.\n",
        status);
      if (previewLength > 0) {
        Serial.printf(
          "[LOCATION] Google response (first %u bytes): %s\n",
          (unsigned)previewLength,
          previewBuffer);
      }
      http.end();
      return false;
    }

    // HTTPClient::getStream() exposes the raw network stream and bypasses
    // HTTPClient's transfer-encoding handling. Google may send a chunked
    // response, so use getString() for this small, fixed-schema JSON payload.
    const String responseBody = http.getString();
    http.end();

    JsonDocument responseDoc;
    const DeserializationError error =
      deserializeJson(responseDoc, responseBody);

    if (error ||
        responseDoc["location"]["lat"].isNull() ||
        responseDoc["location"]["lng"].isNull()) {
      Serial.printf(
        "[LOCATION] Google response had no valid coordinates "
        "(JSON error: %s); trying IP geolocation.\n",
        error ? error.c_str() : "missing location");
      return false;
    }

    const double resolvedLat =
      responseDoc["location"]["lat"].as<double>();
    const double resolvedLon =
      responseDoc["location"]["lng"].as<double>();
    const double accuracyMeters = responseDoc["accuracy"] | -1.0;

    if (!isfinite(resolvedLat) || !isfinite(resolvedLon) ||
        resolvedLat < -90.0 || resolvedLat > 90.0 ||
        resolvedLon < -180.0 || resolvedLon > 180.0 ||
        (accuracyMeters >= 0.0 && !isfinite(accuracyMeters))) {
      Serial.println(
        "[LOCATION] Google returned out-of-range coordinates; "
        "trying IP geolocation.");
      return false;
    }

    fix = {};
    fix.latitude = (float)resolvedLat;
    fix.longitude = (float)resolvedLon;
    fix.source = Source::GoogleWifi;
    fix.hasAccuracyRadius =
      isfinite(accuracyMeters) && accuracyMeters >= 0.0;
    fix.accuracyRadiusMeters =
      fix.hasAccuracyRadius ? (float)accuracyMeters : 0.0f;
    fix.observedAtMs = millis();
    fix.valid = true;
    if (fix.hasAccuracyRadius) {
      Serial.printf(
        "[LOCATION] Google Wi-Fi positioning succeeded: "
        "latitude=%.6f, longitude=%.6f, accuracy radius about %.0f m.\n",
        resolvedLat, resolvedLon, accuracyMeters);
    } else {
      Serial.printf(
        "[LOCATION] Google Wi-Fi positioning succeeded: "
        "latitude=%.6f, longitude=%.6f.\n",
        resolvedLat, resolvedLon);
    }

    // Place-name lookup is a separate stage, after this fix is publishable.
    return true;
  }

  // IP geolocation is a coarse fallback and can identify an ISP/VPN exit point
  // rather than the device itself. It never reports an accuracy radius.
  bool resolveFromIP(
    LocationFix& fix,
    String& displayName
  ) {
    Serial.println("[LOCATION] Starting IP geolocation request...");
    // resolveCoordinates() has already gated provider attempts using the
    // caller's connectivity state. The service does not inspect a Wi-Fi driver here.
    HttpRequestClient http;
    if (!http.begin("https://ipwho.is/", 8000, 8000, HttpRequestClient::TlsPolicy::InsecureCompatibility)) {
      Serial.println(
        "[LOCATION] Could not initialise ipwho.is; using configured fallback.");
      return false;
    }

    const int status = http.get();
    if (status != HTTP_CODE_OK) {
      Serial.printf(
        "[LOCATION] IP geolocation HTTP status: %d; "
        "using configured fallback.\n",
        status);
      http.end();
      return false;
    }

    JsonDocument doc;
    const DeserializationError error =
      deserializeJson(doc, http.getStream());
    http.end();

    if (error || !(doc["success"] | false) ||
        doc["latitude"].isNull() || doc["longitude"].isNull()) {
      Serial.printf(
        "[LOCATION] ipwho.is response invalid (JSON error: %s, success: %d); "
        "using configured fallback.\n",
        error ? error.c_str() : "none",
        doc["success"] | false);
      return false;
    }

    const float resolvedLat = doc["latitude"].as<float>();
    const float resolvedLon = doc["longitude"].as<float>();
    if (!isValidCoordinates(resolvedLat, resolvedLon)) {
      Serial.printf(
        "[LOCATION] ipwho.is coordinates out of range: %.5f, %.5f; "
        "using configured fallback.\n",
        (double)resolvedLat, (double)resolvedLon);
      return false;
    }

    fix = {};
    fix.latitude = resolvedLat;
    fix.longitude = resolvedLon;
    fix.source = Source::IpGeolocation;
    fix.accuracyRadiusMeters = 0.0f;
    fix.hasAccuracyRadius = false;
    fix.observedAtMs = millis();
    fix.valid = true;
    displayName = doc["city"] | "";
    displayName.trim();

    Serial.printf(
      "[LOCATION] IP lookup succeeded: city='%s', latitude=%.5f, longitude=%.5f\n",
      displayName.length() > 0 ? displayName.c_str() : "city unavailable",
      (double)fix.latitude,
      (double)fix.longitude);

    // Keep the provider-supplied city immediately available. A separate
    // reverse-geocoding stage may improve it without changing this fix.
    return true;
  }

  WiFiGeolocationScanner& wifiGeolocationScanner_;
};
