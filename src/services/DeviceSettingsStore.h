#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A compact, platform-neutral model for settings that belong to the device,
// rather than to an individual application or service.
struct DeviceSettings {
  enum class BrightnessMode : uint8_t {
    Manual = 0,
    Automatic = 1
  };

  enum class TextScale : uint8_t {
    Small = 0,
    Standard = 1,
    Large = 2
  };

  BrightnessMode brightnessMode;
  uint8_t manualBrightnessPercent;
  uint8_t minimumAutomaticBrightnessPercent;
  uint8_t maximumAutomaticBrightnessPercent;
  uint32_t displayInactivityTimeoutMs;
  TextScale textScale;
};

// Bounded, versioned and integrity-checked settings storage. The backend is
// injected so the record format can be tested without Arduino/NVS. A corrupt
// or unsupported record is left untouched; only resetToDefaults() can
// deliberately replace it.
template <typename Storage>
class DeviceSettingsStore {
 public:
  enum class Status : uint8_t {
    Success = 0,
    NotFound,
    NotReady,
    InvalidArgument,
    StorageError,
    CorruptData,
    UnsupportedVersion
  };

  static const uint32_t StorageMagic = 0x47534445UL;  // "EDSG", little-endian.
  static const uint16_t CurrentSchemaVersion = 1;
  static const size_t EncodedHeaderSize = 8;
  static const size_t EncodedPayloadSize = 12;
  static const size_t EncodedChecksumSize = 4;
  static const size_t MaxEncodedSize =
      EncodedHeaderSize + EncodedPayloadSize + EncodedChecksumSize;

  explicit DeviceSettingsStore(Storage& storage)
      : storage_(storage),
        settings_(defaultSettings()),
        initialized_(false),
        writable_(false),
        status_(Status::NotReady) {}

  static DeviceSettings defaultSettings() {
    DeviceSettings defaults = {};
    defaults.brightnessMode = DeviceSettings::BrightnessMode::Automatic;
    defaults.manualBrightnessPercent = 100;
    defaults.minimumAutomaticBrightnessPercent = 5;
    defaults.maximumAutomaticBrightnessPercent = 95;
    defaults.displayInactivityTimeoutMs = 60000UL;
    defaults.textScale = DeviceSettings::TextScale::Standard;
    return defaults;
  }

  // NotFound is a normal first-boot condition: defaults are available and may
  // be saved. Any non-empty invalid record blocks normal writes until an
  // explicit reset is requested by the user.
  Status begin() {
    if (initialized_) return status_;

    settings_ = defaultSettings();
    writable_ = false;

    uint8_t encoded[MaxEncodedSize] = {};
    size_t encodedLength = 0;
    if (!storage_.read(encoded, sizeof(encoded), encodedLength)) {
      initialized_ = true;
      status_ = Status::StorageError;
      return status_;
    }

    initialized_ = true;
    if (encodedLength == 0) {
      writable_ = true;
      status_ = Status::NotFound;
      return status_;
    }

    if (encodedLength != MaxEncodedSize ||
        readU32(encoded) != StorageMagic) {
      status_ = Status::CorruptData;
      return status_;
    }

    if (readU16(encoded + 4) != CurrentSchemaVersion) {
      status_ = Status::UnsupportedVersion;
      return status_;
    }

    if (readU16(encoded + 6) != MaxEncodedSize) {
      status_ = Status::CorruptData;
      return status_;
    }

    const uint32_t storedChecksum =
        readU32(encoded + MaxEncodedSize - EncodedChecksumSize);
    const uint32_t calculatedChecksum =
        crc32(encoded, MaxEncodedSize - EncodedChecksumSize);
    if (storedChecksum != calculatedChecksum) {
      status_ = Status::CorruptData;
      return status_;
    }

    DeviceSettings decoded = {};
    decoded.brightnessMode =
        static_cast<DeviceSettings::BrightnessMode>(encoded[8]);
    decoded.manualBrightnessPercent = encoded[9];
    decoded.minimumAutomaticBrightnessPercent = encoded[10];
    decoded.maximumAutomaticBrightnessPercent = encoded[11];
    decoded.displayInactivityTimeoutMs = readU32(encoded + 12);
    decoded.textScale = static_cast<DeviceSettings::TextScale>(encoded[16]);

    // Reserved bytes are zeroed in the current schema. Reject unexpected
    // data rather than silently interpreting a future/incompatible record.
    if (encoded[17] != 0 || encoded[18] != 0 || encoded[19] != 0 ||
        !isValid(decoded)) {
      status_ = Status::CorruptData;
      return status_;
    }

    settings_ = decoded;
    writable_ = true;
    status_ = Status::Success;
    return status_;
  }

  Status save(const DeviceSettings& candidate) {
    if (!initialized_ || !writable_) return Status::NotReady;
    if (!isValid(candidate)) return Status::InvalidArgument;

    uint8_t encoded[MaxEncodedSize] = {};
    encode(candidate, encoded);
    if (!storage_.write(encoded, sizeof(encoded))) {
      status_ = Status::StorageError;
      return status_;
    }

    settings_ = candidate;
    status_ = Status::Success;
    return status_;
  }

  // This is intentionally separate from save(): callers should only invoke it
  // after an explicit user confirmation, including recovery from corrupt data.
  Status resetToDefaults() {
    if (!initialized_) return Status::NotReady;

    const DeviceSettings defaults = defaultSettings();
    uint8_t encoded[MaxEncodedSize] = {};
    encode(defaults, encoded);
    if (!storage_.write(encoded, sizeof(encoded))) {
      status_ = Status::StorageError;
      return status_;
    }

    settings_ = defaults;
    writable_ = true;
    status_ = Status::Success;
    return status_;
  }

  const DeviceSettings& settings() const { return settings_; }
  Status status() const { return status_; }
  bool isInitialized() const { return initialized_; }
  bool isWritable() const { return initialized_ && writable_; }

  static bool isValid(const DeviceSettings& settings) {
    const uint8_t mode = static_cast<uint8_t>(settings.brightnessMode);
    const uint8_t scale = static_cast<uint8_t>(settings.textScale);
    return (mode == static_cast<uint8_t>(
                DeviceSettings::BrightnessMode::Manual) ||
            mode == static_cast<uint8_t>(
                DeviceSettings::BrightnessMode::Automatic)) &&
        settings.manualBrightnessPercent >= 1 &&
        settings.manualBrightnessPercent <= 100 &&
        settings.minimumAutomaticBrightnessPercent >= 1 &&
        settings.maximumAutomaticBrightnessPercent <= 100 &&
        settings.minimumAutomaticBrightnessPercent <=
            settings.maximumAutomaticBrightnessPercent &&
        settings.displayInactivityTimeoutMs <= 3600000UL &&
        scale <= static_cast<uint8_t>(DeviceSettings::TextScale::Large);
  }

 private:
  static uint16_t readU16(const uint8_t* bytes) {
    return static_cast<uint16_t>(
        static_cast<uint16_t>(bytes[0]) |
        (static_cast<uint16_t>(bytes[1]) << 8));
  }

  static uint32_t readU32(const uint8_t* bytes) {
    return static_cast<uint32_t>(bytes[0]) |
        (static_cast<uint32_t>(bytes[1]) << 8) |
        (static_cast<uint32_t>(bytes[2]) << 16) |
        (static_cast<uint32_t>(bytes[3]) << 24);
  }

  static void writeU16(uint8_t* bytes, uint16_t value) {
    bytes[0] = static_cast<uint8_t>(value & 0xFFU);
    bytes[1] = static_cast<uint8_t>((value >> 8) & 0xFFU);
  }

  static void writeU32(uint8_t* bytes, uint32_t value) {
    bytes[0] = static_cast<uint8_t>(value & 0xFFU);
    bytes[1] = static_cast<uint8_t>((value >> 8) & 0xFFU);
    bytes[2] = static_cast<uint8_t>((value >> 16) & 0xFFU);
    bytes[3] = static_cast<uint8_t>((value >> 24) & 0xFFU);
  }

  static uint32_t crc32(const uint8_t* bytes, size_t length) {
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < length; ++i) {
      crc ^= bytes[i];
      for (uint8_t bit = 0; bit < 8; ++bit) {
        crc = (crc & 1UL) != 0
            ? (crc >> 1) ^ 0xEDB88320UL
            : crc >> 1;
      }
    }
    return crc ^ 0xFFFFFFFFUL;
  }

  static void encode(
      const DeviceSettings& settings,
      uint8_t output[MaxEncodedSize]) {
    memset(output, 0, MaxEncodedSize);
    writeU32(output, StorageMagic);
    writeU16(output + 4, CurrentSchemaVersion);
    writeU16(output + 6, static_cast<uint16_t>(MaxEncodedSize));
    output[8] = static_cast<uint8_t>(settings.brightnessMode);
    output[9] = settings.manualBrightnessPercent;
    output[10] = settings.minimumAutomaticBrightnessPercent;
    output[11] = settings.maximumAutomaticBrightnessPercent;
    writeU32(output + 12, settings.displayInactivityTimeoutMs);
    output[16] = static_cast<uint8_t>(settings.textScale);
    writeU32(
        output + MaxEncodedSize - EncodedChecksumSize,
        crc32(output, MaxEncodedSize - EncodedChecksumSize));
  }

  Storage& storage_;
  DeviceSettings settings_;
  bool initialized_;
  bool writable_;
  Status status_;
};
