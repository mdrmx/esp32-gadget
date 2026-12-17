#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <stdint.h>
#include <string.h>

#include "LocationService.h"

// Runs the existing synchronous location provider sequence on a dedicated,
// low-priority ESP32 task. Only fixed-size records cross the task boundary;
// the platform loop receives results and publishes the shared snapshot.
class Esp32LocationLookupWorker {
public:
  enum class MessageType : uint8_t {
    CoordinatesReady = 0,
    PlaceNameReady,
    Finished
  };

  static const size_t ApiKeyCapacity = 128;
  static const size_t DisplayNameCapacity =
    LocationSnapshotStore::DisplayNameCapacity;
  static const uint8_t ResultQueueCapacity = 4;
  static const uint32_t TaskStackSizeBytes = 16384;
  static const UBaseType_t TaskPriority = 1;
  static const BaseType_t TaskCore = 0;

  struct Message {
    MessageType type;
    LocationService::LocationFix fix;
    char displayName[DisplayNameCapacity];
    bool succeeded;
    uint32_t stackHighWaterMarkBytes;
  };

  Esp32LocationLookupWorker()
      : service_(nullptr),
        requestQueue_(nullptr),
        resultQueue_(nullptr),
        coordinateAckQueue_(nullptr),
        taskHandle_(nullptr) {}

  Esp32LocationLookupWorker(const Esp32LocationLookupWorker&) = delete;
  Esp32LocationLookupWorker& operator=(const Esp32LocationLookupWorker&) = delete;

  // Create bounded queues and a single long-lived worker. Call once during
  // platform setup, before connectivity is started.
  bool begin(LocationService& service) {
    if (taskHandle_ != nullptr || requestQueue_ != nullptr ||
        resultQueue_ != nullptr) {
      return false;
    }

    service_ = &service;
    requestQueue_ = xQueueCreate(1, sizeof(Request));
    resultQueue_ = xQueueCreate(
      ResultQueueCapacity, sizeof(Message));
    coordinateAckQueue_ = xQueueCreate(1, sizeof(uint8_t));

    if (requestQueue_ == nullptr || resultQueue_ == nullptr ||
        coordinateAckQueue_ == nullptr) {
      releaseQueues();
      service_ = nullptr;
      return false;
    }

    const BaseType_t created = xTaskCreatePinnedToCore(
      taskEntry,
      "locationLookup",
      TaskStackSizeBytes,
      this,
      TaskPriority,
      &taskHandle_,
      TaskCore);

    if (created != pdPASS) {
      taskHandle_ = nullptr;
      releaseQueues();
      service_ = nullptr;
      return false;
    }

    return true;
  }

  bool isReady() const {
    return taskHandle_ != nullptr &&
           requestQueue_ != nullptr &&
           resultQueue_ != nullptr &&
           coordinateAckQueue_ != nullptr;
  }

  // Accept one lookup without waiting. The caller serialises requests using
  // its platform-owned in-progress flag and only submits after Wi-Fi is up.
  bool request(
    float fallbackLatitude,
    float fallbackLongitude,
    const char* googleGeolocationApiKey,
    const char* openWeatherApiKey,
    const LocationOptions& options = LocationOptions()
  ) {
    if (!isReady() || !LocationOptions::isValid(options)) {
      return false;
    }

    Request requestRecord = {};
    requestRecord.fallbackLatitude = fallbackLatitude;
    requestRecord.fallbackLongitude = fallbackLongitude;
    requestRecord.preferredAccuracy = options.preferredAccuracy;
    copyText(
      requestRecord.googleGeolocationApiKey,
      sizeof(requestRecord.googleGeolocationApiKey),
      googleGeolocationApiKey);
    copyText(
      requestRecord.openWeatherApiKey,
      sizeof(requestRecord.openWeatherApiKey),
      openWeatherApiKey);

    return xQueueSend(requestQueue_, &requestRecord, 0) == pdTRUE;
  }

  // Acknowledge only after the platform loop has published CoordinatesReady
  // into LocationSnapshotStore. The worker will not start reverse geocoding
  // before this acknowledgement is received.
  bool acknowledgeCoordinates() {
    if (coordinateAckQueue_ == nullptr) {
      return false;
    }
    const uint8_t acknowledged = 1;
    return xQueueSend(coordinateAckQueue_, &acknowledged, 0) == pdTRUE;
  }

  // Drain one result at a time from the platform loop. This never waits.
  bool receive(Message& output) {
    if (resultQueue_ == nullptr) {
      return false;
    }
    return xQueueReceive(resultQueue_, &output, 0) == pdTRUE;
  }

private:
  struct Request {
    float fallbackLatitude;
    float fallbackLongitude;
    LocationAccuracyPreference preferredAccuracy;
    char googleGeolocationApiKey[ApiKeyCapacity];
    char openWeatherApiKey[ApiKeyCapacity];
  };

  LocationService* service_;
  QueueHandle_t requestQueue_;
  QueueHandle_t resultQueue_;
  QueueHandle_t coordinateAckQueue_;
  TaskHandle_t taskHandle_;

  static void copyText(char* target, size_t capacity, const char* source) {
    if (target == nullptr || capacity == 0) {
      return;
    }
    target[0] = '\0';
    if (source == nullptr) {
      return;
    }
    strncpy(target, source, capacity - 1);
    target[capacity - 1] = '\0';
  }

  void post(const Message& message) {
    // The main loop drains this queue on every pass. Blocking here applies
    // back-pressure to the background worker, never to input/UI processing.
    xQueueSend(resultQueue_, &message, portMAX_DELAY);
  }

  void run() {
    for (;;) {
      Request requestRecord = {};
      if (xQueueReceive(
            requestQueue_, &requestRecord, portMAX_DELAY) != pdTRUE) {
        continue;
      }

      const char* googleKey =
        requestRecord.googleGeolocationApiKey[0] != '\0'
          ? requestRecord.googleGeolocationApiKey
          : nullptr;
      const char* openWeatherKey =
        requestRecord.openWeatherApiKey[0] != '\0'
          ? requestRecord.openWeatherApiKey
          : nullptr;

      // Coordinate acquisition is the critical first stage. No reverse
      // geocoding is allowed to delay publication of the actual fix.
      const LocationService::Result result =
        service_->resolveCoordinates(
          true,
          googleKey,
          requestRecord.fallbackLatitude,
          requestRecord.fallbackLongitude,
          requestRecord.preferredAccuracy);

      Message coordinateMessage = {};
      coordinateMessage.type = MessageType::CoordinatesReady;
      coordinateMessage.fix = result.fix;
      copyText(
        coordinateMessage.displayName,
        sizeof(coordinateMessage.displayName),
        result.displayName.c_str());
      post(coordinateMessage);

      // The loop publishes the coordinate snapshot before allowing optional
      // reverse geocoding to begin. The wait is confined to this worker task.
      uint8_t acknowledged = 0;
      xQueueReceive(
        coordinateAckQueue_, &acknowledged, portMAX_DELAY);

      const bool succeeded =
        result.fix.valid &&
        result.fix.source !=
          LocationService::Source::ConfiguredFallback;

      if (succeeded && openWeatherKey != nullptr) {
        String resolvedName;
        if (service_->resolvePlaceName(
              result.fix, openWeatherKey, resolvedName) &&
            resolvedName.length() > 0) {
          Message nameMessage = {};
          nameMessage.type = MessageType::PlaceNameReady;
          // Keep reverse-geocoded text tied to the exact coordinate result
          // that produced it; the platform may reject that result meanwhile.
          nameMessage.fix = result.fix;
          copyText(
            nameMessage.displayName,
            sizeof(nameMessage.displayName),
            resolvedName.c_str());
          post(nameMessage);
        }
      }

      Message finishedMessage = {};
      finishedMessage.type = MessageType::Finished;
      finishedMessage.succeeded = succeeded;
      // ESP-IDF on ESP32-S3 reports the minimum unused stack in bytes.
      finishedMessage.stackHighWaterMarkBytes =
        static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
      post(finishedMessage);
    }
  }

  static void taskEntry(void* argument) {
    Esp32LocationLookupWorker* worker =
      static_cast<Esp32LocationLookupWorker*>(argument);
    if (worker != nullptr) {
      worker->run();
    }
    vTaskDelete(nullptr);
  }

  void releaseQueues() {
    if (requestQueue_ != nullptr) {
      vQueueDelete(requestQueue_);
      requestQueue_ = nullptr;
    }
    if (resultQueue_ != nullptr) {
      vQueueDelete(resultQueue_);
      resultQueue_ = nullptr;
    }
    if (coordinateAckQueue_ != nullptr) {
      vQueueDelete(coordinateAckQueue_);
      coordinateAckQueue_ = nullptr;
    }
  }
};
