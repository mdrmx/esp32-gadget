#pragma once

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#include "HttpRequestClient.h"
#include "../apps/maps/MapRasterTileCache.h"

// Fetches one MapTiler Cloud XYZ PNG on a low-priority background task. Only
// a bounded pointer/length record crosses back to the main loop; display and
// cache mutation remain on the main loop, which continues draining GNSS UART.
class Esp32MapTileWorker {
public:
  static const uint32_t TaskStackSizeBytes = 16384;
  static const UBaseType_t TaskPriority = 1;
  static const BaseType_t TaskCore = 0;

  enum class Result : uint8_t {
    Success = 0,
    RequestFailed,
    HttpError,
    InvalidLength,
    AllocationFailed,
    ReadFailed
  };

  static const size_t ApiKeyCapacity = 128;

  struct TileKey {
    uint8_t zoom;
    uint32_t x;
    uint32_t y;
    char apiKey[ApiKeyCapacity];
  };

  struct Message {
    Result result;
    TileKey tile;
    uint8_t* pngData;
    size_t length;
    size_t expectedLength;
    int httpStatus;
  };

  Esp32MapTileWorker()
      : requestQueue_(nullptr),
        resultQueue_(nullptr),
        taskHandle_(nullptr) {}

  Esp32MapTileWorker(const Esp32MapTileWorker&) = delete;
  Esp32MapTileWorker& operator=(const Esp32MapTileWorker&) = delete;

  bool begin() {
    if (taskHandle_ != nullptr || requestQueue_ != nullptr ||
        resultQueue_ != nullptr) {
      return false;
    }

    requestQueue_ = xQueueCreate(1, sizeof(TileKey));
    resultQueue_ = xQueueCreate(1, sizeof(Message));
    if (requestQueue_ == nullptr || resultQueue_ == nullptr) {
      releaseQueues();
      return false;
    }

    const BaseType_t created = xTaskCreatePinnedToCore(
      taskEntry,
      "mapTileLookup",
      TaskStackSizeBytes,
      this,
      TaskPriority,
      &taskHandle_,
      TaskCore);
    if (created != pdPASS) {
      taskHandle_ = nullptr;
      releaseQueues();
      return false;
    }
    return true;
  }

  bool isReady() const {
    return taskHandle_ != nullptr &&
      requestQueue_ != nullptr && resultQueue_ != nullptr;
  }

  bool request(
      const MapTileCoordinates::Tile& tile,
      const char* apiKey) {
    if (!isReady() || !tile.valid ||
        apiKey == nullptr || apiKey[0] == '\0') {
      return false;
    }

    TileKey key = {};
    key.zoom = tile.zoom;
    key.x = tile.x;
    key.y = tile.y;
    strncpy(key.apiKey, apiKey, sizeof(key.apiKey) - 1);
    key.apiKey[sizeof(key.apiKey) - 1] = '\0';
    if (strlen(apiKey) >= sizeof(key.apiKey)) return false;
    return xQueueSend(requestQueue_, &key, 0) == pdTRUE;
  }

  bool receive(Message& output) {
    if (resultQueue_ == nullptr) return false;
    return xQueueReceive(resultQueue_, &output, 0) == pdTRUE;
  }

private:
  QueueHandle_t requestQueue_;
  QueueHandle_t resultQueue_;
  TaskHandle_t taskHandle_;

  void post(Message& message) {
    if (xQueueSend(resultQueue_, &message, portMAX_DELAY) != pdTRUE &&
        message.pngData != nullptr) {
      free(message.pngData);
      message.pngData = nullptr;
    }
  }

  void fetch(const TileKey& tile) {
    Message message = {};
    message.result = Result::RequestFailed;
    message.tile = tile;

    const String url =
      "https://api.maptiler.com/maps/streets-v4/256/" +
      String(static_cast<unsigned>(tile.zoom)) + "/" +
      String(static_cast<unsigned long>(tile.x)) + "/" +
      String(static_cast<unsigned long>(tile.y)) + ".png?key=" +
      String(tile.apiKey);

    HttpRequestClient http;
    if (!http.begin(
          url, 5000, 7000,
          HttpRequestClient::TlsPolicy::InsecureCompatibility)) {
      post(message);
      return;
    }

    http.addHeader("Accept", "image/png");
    http.addHeader("Accept-Encoding", "identity");

    const int status = http.get();
    message.httpStatus = status;
    if (status != 200) {
      message.result = status < 0 ? Result::RequestFailed : Result::HttpError;
      http.end();
      post(message);
      return;
    }

    const int responseLength = http.getSize();
    if (responseLength < static_cast<int>(MapRasterTileCache::MinPngBytes) ||
        responseLength > static_cast<int>(MapRasterTileCache::MaxPngBytes)) {
      message.result = Result::InvalidLength;
      http.end();
      post(message);
      return;
    }

    uint8_t* data = static_cast<uint8_t*>(
        heap_caps_malloc(
            static_cast<size_t>(responseLength),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (data == nullptr) {
      message.result = Result::AllocationFailed;
      http.end();
      post(message);
      return;
    }

    NetworkClient* stream = http.getStreamPtr();
    const size_t expectedLength = static_cast<size_t>(responseLength);
    size_t received = 0;
    uint32_t lastDataAt = millis();

    // NetworkClient::readBytes() can return early when a TLS stream pauses
    // between packets. Read only the bytes currently available, then continue
    // until Content-Length has arrived or the body makes no progress.
    while (stream != nullptr && received < expectedLength) {
      const int available = stream->available();
      if (available > 0) {
        const size_t remaining = expectedLength - received;
        const size_t requested =
          static_cast<size_t>(available) < remaining
            ? static_cast<size_t>(available)
            : remaining;
        const int count = stream->read(data + received, requested);
        if (count > 0) {
          received += static_cast<size_t>(count);
          lastDataAt = millis();
          continue;
        }
      }

      if (!http.connected() && stream->available() <= 0) {
        break;
      }
      if (static_cast<uint32_t>(millis() - lastDataAt) >= 15000UL) {
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(1));
    }
    http.end();

    message.length = received;
    message.expectedLength = expectedLength;
    if (received != expectedLength) {
      free(data);
      message.result = Result::ReadFailed;
      post(message);
      return;
    }

    message.result = Result::Success;
    message.pngData = data;
    post(message);
  }

  void run() {
    for (;;) {
      TileKey tile = {};
      if (xQueueReceive(
            requestQueue_, &tile, portMAX_DELAY) != pdTRUE) {
        continue;
      }
      fetch(tile);
    }
  }

  static void taskEntry(void* argument) {
    Esp32MapTileWorker* worker =
      static_cast<Esp32MapTileWorker*>(argument);
    if (worker != nullptr) worker->run();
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
  }
};
