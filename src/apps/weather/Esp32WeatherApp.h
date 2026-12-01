#pragma once

// ESP32 composition for the hardware-neutral Weather application. The base
// WeatherApp remains host-testable; this subclass owns the Arduino-backed
// data acquisition service used by the device firmware.
#include "WeatherApp.h"
#include "../../services/WeatherDataService.h"

class Esp32WeatherApp : public WeatherApp {
 public:
  WeatherDataService& dataService() {
    return dataService_;
  }

  const WeatherDataService& dataService() const {
    return dataService_;
  }

  WeatherCurrentData& currentWeather() {
    return dataService_.current();
  }

  const WeatherCurrentData& currentWeather() const {
    return dataService_.current();
  }

  WeatherForecastData& forecastData() {
    return dataService_.forecast();
  }

  const WeatherForecastData& forecastData() const {
    return dataService_.forecast();
  }

 private:
  WeatherDataService dataService_;
};
