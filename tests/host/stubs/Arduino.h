#ifndef PROGMEM
#define PROGMEM
#endif

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <algorithm>
#include <string>

class String {
public:
  String() = default;
  String(const char* value) : value_(value != nullptr ? value : "") {}
  String(int value) : value_(std::to_string(value)) {}
  String(const std::string& value) : value_(value) {}

  unsigned int length() const {
    return static_cast<unsigned int>(value_.length());
  }

  char operator[](unsigned int index) const {
    return value_[index];
  }

  int indexOf(char value, int start = 0) const {
    if (start < 0) start = 0;
    const size_t found = value_.find(value, static_cast<size_t>(start));
    return found == std::string::npos ? -1 : static_cast<int>(found);
  }

  int indexOf(const char* value, int start = 0) const {
    if (value == nullptr) return -1;
    if (start < 0) start = 0;
    const size_t found = value_.find(value, static_cast<size_t>(start));
    return found == std::string::npos ? -1 : static_cast<int>(found);
  }

  int lastIndexOf(char value) const {
    const size_t found = value_.rfind(value);
    return found == std::string::npos ? -1 : static_cast<int>(found);
  }

  String substring(unsigned int start) const {
    if (start >= value_.length()) return String();
    return String(value_.substr(start));
  }

  String substring(unsigned int start, unsigned int end) const {
    if (start >= value_.length() || end <= start) return String();
    return String(value_.substr(start, end - start));
  }

  const char* c_str() const {
    return value_.c_str();
  }

  friend String operator+(const String& left, const String& right) {
    return String(left.value_ + right.value_);
  }

  friend String operator+(const String& left, const char* right) {
    return String(left.value_ + (right != nullptr ? right : ""));
  }

  friend String operator+(const char* left, const String& right) {
    return String((left != nullptr ? left : "") + right.value_);
  }

  bool operator==(const String& other) const {
    return value_ == other.value_;
  }

  bool operator!=(const String& other) const {
    return value_ != other.value_;
  }

  void remove(unsigned int index, unsigned int count = 1) {
    if (index < value_.length()) {
      value_.erase(static_cast<size_t>(index), static_cast<size_t>(count));
    }
  }

  String& operator+=(const char* suffix) {
    if (suffix != nullptr) value_ += suffix;
    return *this;
  }

private:
  std::string value_;
};

#ifndef SERIAL_8N1
#define SERIAL_8N1 0x800001c
#endif

class HardwareSerial {
public:
  HardwareSerial()
      : baudRate_(0),
        config_(0),
        rxPin_(-1),
        txPin_(-1),
        readOffset_(0) {}

  void begin(unsigned long baudRate, uint32_t config, int rxPin, int txPin) {
    baudRate_ = baudRate;
    config_ = config;
    rxPin_ = rxPin;
    txPin_ = txPin;
  }

  int available() const {
    return static_cast<int>(input_.size() - readOffset_);
  }

  int read() {
    if (readOffset_ >= input_.size()) {
      return -1;
    }
    return static_cast<unsigned char>(input_[readOffset_++]);
  }

  void feed(const std::string& bytes) {
    input_.append(bytes);
  }

  unsigned long baudRate() const { return baudRate_; }
  uint32_t config() const { return config_; }
  int rxPin() const { return rxPin_; }
  int txPin() const { return txPin_; }

private:
  unsigned long baudRate_;
  uint32_t config_;
  int rxPin_;
  int txPin_;
  std::string input_;
  size_t readOffset_;
};

#ifndef OUTPUT
#define OUTPUT 1
#endif

#ifndef HIGH
#define HIGH 1
#endif

#ifndef LOW
#define LOW 0
#endif

#ifndef INPUT
#define INPUT 0
#endif

#ifndef ADC_6db
#define ADC_6db 2
#endif

#ifndef ADC_11db
#define ADC_11db 3
#endif

inline unsigned int& hostAnalogReadCalls() {
  static unsigned int calls = 0;
  return calls;
}

inline uint16_t& hostAnalogReadValue() {
  static uint16_t value = 0;
  return value;
}

inline unsigned int& hostAnalogReadMilliVoltsCalls() {
  static unsigned int calls = 0;
  return calls;
}
inline int32_t& hostAnalogReadMilliVoltsValue() {
  static int32_t value = 0;
  return value;
}
inline int32_t (&hostAnalogReadMilliVoltsSequence())[64] {
  static int32_t values[64] = {};
  return values;
}
inline unsigned int& hostAnalogReadMilliVoltsSequenceLength() {
  static unsigned int length = 0;
  return length;
}
inline unsigned int& hostAnalogReadMilliVoltsSequenceIndex() {
  static unsigned int index = 0;
  return index;
}
inline void hostSetAnalogReadMilliVoltsValue(int32_t value) {
  hostAnalogReadMilliVoltsValue() = value;
  hostAnalogReadMilliVoltsSequenceLength() = 0;
  hostAnalogReadMilliVoltsSequenceIndex() = 0;
}
inline void hostSetAnalogReadMilliVoltsSequence(
    const int32_t* values, unsigned int count) {
  if (count > 64U) count = 64U;
  for (unsigned int i = 0; i < count; ++i) {
    hostAnalogReadMilliVoltsSequence()[i] = values[i];
  }
  hostAnalogReadMilliVoltsSequenceLength() = count;
  hostAnalogReadMilliVoltsSequenceIndex() = 0;
}

inline uint16_t (&hostAnalogReadSequence())[64] {
  static uint16_t values[64] = {};
  return values;
}

inline unsigned int& hostAnalogReadSequenceLength() {
  static unsigned int length = 0;
  return length;
}

inline unsigned int& hostAnalogReadSequenceIndex() {
  static unsigned int index = 0;
  return index;
}

inline uint32_t& hostDelayMicrosecondsTotal() {
  static uint32_t total = 0;
  return total;
}

inline void hostSetAnalogReadValue(uint16_t value) {
  hostAnalogReadValue() = value;
  hostAnalogReadSequenceLength() = 0;
  hostAnalogReadSequenceIndex() = 0;
}

inline void hostSetAnalogReadSequence(
    const uint16_t* values,
    unsigned int count) {
  if (count > 64U) count = 64U;
  for (unsigned int i = 0; i < count; ++i) {
    hostAnalogReadSequence()[i] = values[i];
  }
  hostAnalogReadSequenceLength() = count;
  hostAnalogReadSequenceIndex() = 0;
}

inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline void analogReadResolution(uint8_t) {}
inline void analogSetPinAttenuation(uint8_t, int) {}
inline uint16_t analogRead(uint8_t) {
  ++hostAnalogReadCalls();
  if (hostAnalogReadSequenceIndex() < hostAnalogReadSequenceLength()) {
    return hostAnalogReadSequence()[
        hostAnalogReadSequenceIndex()++];
  }
  return hostAnalogReadValue();
}

inline uint32_t analogReadMilliVolts(uint8_t) {
  ++hostAnalogReadMilliVoltsCalls();
  if (hostAnalogReadMilliVoltsSequenceIndex() <
      hostAnalogReadMilliVoltsSequenceLength()) {
    const int32_t value = hostAnalogReadMilliVoltsSequence()[
        hostAnalogReadMilliVoltsSequenceIndex()++];
    return value < 0 ? 0U : static_cast<uint32_t>(value);
  }
  const int32_t value = hostAnalogReadMilliVoltsValue();
  return value < 0 ? 0U : static_cast<uint32_t>(value);
}
inline void delayMicroseconds(uint32_t microseconds) {
  hostDelayMicrosecondsTotal() += microseconds;
}

// Arduino-ESP32 3.x LEDC surface used by DisplayManager. Host tests supply
// no-op implementations so renderer tests continue compiling without hardware.
inline bool ledcAttach(uint8_t, uint32_t, uint8_t) { return true; }
inline bool ledcWrite(uint8_t, uint32_t) { return true; }
inline bool ledcDetach(uint8_t) { return true; }
