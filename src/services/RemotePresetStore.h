#ifndef ESP32_GADGET_REMOTE_PRESET_STORE_H
#define ESP32_GADGET_REMOTE_PRESET_STORE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "RemoteCommandCatalog.h"

// Bounded, versioned Remote preset storage. The storage backend is injected,
// keeping the profile rules and binary format independent of Arduino/NVS.
// The ESP32 composition root supplies PreferencesRemotePresetStorage.
template <typename Storage>
class RemotePresetStore {
 public:
  enum : uint8_t {
    MaxPresets = 4,
    NoActivePreset = 0xFF
  };

  static const size_t MaxNameLength = 16;
  static const size_t MaxLabelLength = 9;
  static const size_t NameBufferSize = MaxNameLength + 1;
  static const size_t LabelBufferSize = MaxLabelLength + 1;

  enum class Protocol : uint8_t {
    NEC = 1
  };

  struct Command {
    Protocol protocol;
    uint16_t address;
    uint16_t value;
    // Empty means use the matching RemoteCommandCatalog label.
    char label[LabelBufferSize];
  };

  struct Preset {
    char name[NameBufferSize];
    Command commands[RemoteCommandCatalog::Count];
  };

  static const uint32_t StorageMagic = 0x54504D52UL; // "RMPT", little-endian.
  static const uint16_t CurrentSchemaVersion = 1;
  static const size_t EncodedHeaderSize = 10;
  static const size_t EncodedCommandSize = 1 + 2 + 2 + LabelBufferSize;
  static const size_t EncodedPresetSize =
      NameBufferSize +
      (RemoteCommandCatalog::Count * EncodedCommandSize);
  static const size_t EncodedChecksumSize = 4;
  static const size_t MaxEncodedSize =
      EncodedHeaderSize +
      (MaxPresets * EncodedPresetSize) +
      EncodedChecksumSize;

  enum class Status : uint8_t {
    Success = 0,
    NotFound,
    NotReady,
    InvalidArgument,
    Full,
    PresetNotFound,
    PresetExists,
    StorageError,
    CorruptData,
    UnsupportedVersion
  };

  explicit RemotePresetStore(Storage& storage)
      : storage_(storage),
        count_(0),
        activeIndex_(NoActivePreset),
        loaded_(false) {
    memset(presets_, 0, sizeof(presets_));
  }

  // NotFound is a normal first-boot state and leaves an empty writable store.
  // Corrupt or unknown-version records are never silently overwritten.
  Status begin() {
    loaded_ = false;
    clearPresets();

    uint8_t encoded[MaxEncodedSize];
    size_t encodedLength = 0;
    if (!storage_.read(encoded, sizeof(encoded), encodedLength)) {
      return Status::StorageError;
    }

    if (encodedLength == 0) {
      loaded_ = true;
      return Status::NotFound;
    }

    if (encodedLength != MaxEncodedSize ||
        readU32(encoded) != StorageMagic) {
      return Status::CorruptData;
    }

    if (readU16(encoded + 4) != CurrentSchemaVersion) {
      return Status::UnsupportedVersion;
    }

    if (readU16(encoded + 6) != MaxEncodedSize) {
      return Status::CorruptData;
    }

    const uint32_t storedChecksum =
        readU32(encoded + MaxEncodedSize - EncodedChecksumSize);
    const uint32_t calculatedChecksum =
        crc32(encoded, MaxEncodedSize - EncodedChecksumSize);
    if (storedChecksum != calculatedChecksum) {
      return Status::CorruptData;
    }

    const uint8_t storedCount = encoded[8];
    const uint8_t storedActiveIndex = encoded[9];
    if (storedCount > MaxPresets ||
        (storedCount == 0 && storedActiveIndex != NoActivePreset) ||
        (storedCount > 0 &&
         (storedActiveIndex == NoActivePreset ||
          storedActiveIndex >= storedCount))) {
      return Status::CorruptData;
    }

    Preset decoded[MaxPresets];
    memset(decoded, 0, sizeof(decoded));
    size_t offset = EncodedHeaderSize;

    for (uint8_t i = 0; i < MaxPresets; ++i) {
      const uint8_t* record = encoded + offset;
      if (i >= storedCount) {
        if (!isZeroRecord(record, EncodedPresetSize)) {
          return Status::CorruptData;
        }
        offset += EncodedPresetSize;
        continue;
      }

      memcpy(decoded[i].name, record, NameBufferSize);
      size_t commandOffset = offset + NameBufferSize;
      for (uint8_t commandIndex = 0;
           commandIndex < RemoteCommandCatalog::Count;
           ++commandIndex) {
        Command& command = decoded[i].commands[commandIndex];
        command.protocol = static_cast<Protocol>(encoded[commandOffset++]);
        command.address = readU16(encoded + commandOffset);
        commandOffset += 2;
        command.value = readU16(encoded + commandOffset);
        commandOffset += 2;
        memcpy(
            command.label,
            encoded + commandOffset,
            LabelBufferSize);
        commandOffset += LabelBufferSize;
      }

      if (!isValidPreset(decoded[i])) {
        return Status::CorruptData;
      }
      for (uint8_t previous = 0; previous < i; ++previous) {
        if (strcmp(decoded[i].name, decoded[previous].name) == 0) {
          return Status::CorruptData;
        }
      }
      offset += EncodedPresetSize;
    }

    memcpy(presets_, decoded, sizeof(presets_));
    count_ = storedCount;
    activeIndex_ = storedActiveIndex;
    loaded_ = true;
    return Status::Success;
  }

  // Build the original 15-command preset without changing the fixed catalogue.
  // The labels remain empty so the renderer can use the catalogue defaults.
  static bool makeFactoryPreset(const char* name, Preset& output) {
    const size_t nameLength = boundedLength(name, MaxNameLength);
    if (nameLength == 0 || nameLength > MaxNameLength) {
      return false;
    }

    memset(&output, 0, sizeof(output));
    memcpy(output.name, name, nameLength);

    for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
      const RemoteCommand* source = RemoteCommandCatalog::get(i);
      if (source == nullptr) {
        memset(&output, 0, sizeof(output));
        return false;
      }
      output.commands[i].protocol = Protocol::NEC;
      output.commands[i].address = source->address;
      output.commands[i].value = source->command;
    }
    return true;
  }

  // Save by name: replaces an existing preset or appends a new one. The
  // in-memory state changes only after the complete encoded record is stored.
  Status save(const Preset& preset, bool makeActive = false) {
    return saveInternal(preset, makeActive, true);
  }

  // Save-as-new never overwrites an existing preset with the same name.
  Status saveAsNew(const Preset& preset, bool makeActive = false) {
    return saveInternal(preset, makeActive, false);
  }

  Status setActive(const char* name) {
    if (!loaded_) {
      return Status::NotReady;
    }
    if (name == nullptr || name[0] == '\0') {
      return Status::InvalidArgument;
    }

    const int8_t found = findPresetIndex(name);
    if (found < 0) {
      return Status::PresetNotFound;
    }
    if (static_cast<uint8_t>(found) == activeIndex_) {
      return Status::Success;
    }
    return commit(presets_, count_, static_cast<uint8_t>(found));
  }

  Status remove(const char* name) {
    if (!loaded_) {
      return Status::NotReady;
    }
    if (name == nullptr || name[0] == '\0') {
      return Status::InvalidArgument;
    }

    const int8_t found = findPresetIndex(name);
    if (found < 0) {
      return Status::PresetNotFound;
    }

    const uint8_t removeIndex = static_cast<uint8_t>(found);
    Preset candidatePresets[MaxPresets];
    memset(candidatePresets, 0, sizeof(candidatePresets));

    uint8_t destination = 0;
    for (uint8_t source = 0; source < count_; ++source) {
      if (source != removeIndex) {
        candidatePresets[destination++] = presets_[source];
      }
    }

    const uint8_t candidateCount = destination;
    uint8_t candidateActive = NoActivePreset;
    if (candidateCount > 0) {
      if (activeIndex_ == removeIndex) {
        candidateActive = 0;
      } else if (activeIndex_ != NoActivePreset) {
        candidateActive = activeIndex_ > removeIndex
            ? static_cast<uint8_t>(activeIndex_ - 1)
            : activeIndex_;
      }
    }

    return commit(candidatePresets, candidateCount, candidateActive);
  }

  bool getActive(Preset& output) const {
    if (!loaded_ || activeIndex_ == NoActivePreset ||
        activeIndex_ >= count_) {
      return false;
    }
    output = presets_[activeIndex_];
    return true;
  }

  bool getAt(uint8_t index, Preset& output) const {
    if (!loaded_ || index >= count_) {
      return false;
    }
    output = presets_[index];
    return true;
  }

  bool getByName(const char* name, Preset& output) const {
    if (!loaded_ || name == nullptr || name[0] == '\0') {
      return false;
    }
    const int8_t found = findPresetIndex(name);
    if (found < 0) {
      return false;
    }
    output = presets_[static_cast<uint8_t>(found)];
    return true;
  }

  uint8_t count() const {
    return loaded_ ? count_ : 0;
  }

  uint8_t activeIndex() const {
    return loaded_ ? activeIndex_ : static_cast<uint8_t>(NoActivePreset);
  }

  bool isLoaded() const {
    return loaded_;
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
    bytes[0] = static_cast<uint8_t>(value & 0xFF);
    bytes[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
  }

  static void writeU32(uint8_t* bytes, uint32_t value) {
    bytes[0] = static_cast<uint8_t>(value & 0xFF);
    bytes[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
    bytes[2] = static_cast<uint8_t>((value >> 16) & 0xFF);
    bytes[3] = static_cast<uint8_t>((value >> 24) & 0xFF);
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

  static size_t boundedLength(const char* value, size_t maximum) {
    if (value == nullptr) {
      return maximum + 1;
    }
    size_t length = 0;
    while (length <= maximum && value[length] != '\0') {
      ++length;
    }
    return length;
  }

  static bool hasTerminator(const char* value, size_t capacity) {
    return memchr(value, '\0', capacity) != nullptr;
  }

  static bool isZeroTail(const char* value, size_t capacity) {
    bool foundTerminator = false;
    for (size_t i = 0; i < capacity; ++i) {
      if (!foundTerminator && value[i] == '\0') {
        foundTerminator = true;
      } else if (foundTerminator && value[i] != '\0') {
        return false;
      }
    }
    return foundTerminator;
  }

  static bool isZeroRecord(const uint8_t* bytes, size_t length) {
    for (size_t i = 0; i < length; ++i) {
      if (bytes[i] != 0) {
        return false;
      }
    }
    return true;
  }

  static bool isValidPreset(const Preset& preset) {
    if (!hasTerminator(preset.name, sizeof(preset.name)) ||
        !isZeroTail(preset.name, sizeof(preset.name))) {
      return false;
    }
    const size_t nameLength = strlen(preset.name);
    if (nameLength == 0 || nameLength > MaxNameLength) {
      return false;
    }

    for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
      const Command& command = preset.commands[i];
      if (command.protocol != Protocol::NEC ||
          !hasTerminator(command.label, sizeof(command.label)) ||
          !isZeroTail(command.label, sizeof(command.label)) ||
          strlen(command.label) > MaxLabelLength) {
        return false;
      }
    }
    return true;
  }

  int8_t findPresetIndex(const char* name) const {
    if (name == nullptr) {
      return -1;
    }
    for (uint8_t i = 0; i < count_; ++i) {
      if (strcmp(presets_[i].name, name) == 0) {
        return static_cast<int8_t>(i);
      }
    }
    return -1;
  }

  Status saveInternal(
      const Preset& preset,
      bool makeActive,
      bool replaceExisting) {
    if (!loaded_) {
      return Status::NotReady;
    }
    if (!isValidPreset(preset)) {
      return Status::InvalidArgument;
    }

    Preset candidatePresets[MaxPresets];
    memcpy(candidatePresets, presets_, sizeof(candidatePresets));
    uint8_t candidateCount = count_;
    uint8_t targetIndex = 0;

    const int8_t existing = findPresetIndex(preset.name);
    if (existing >= 0) {
      if (!replaceExisting) {
        return Status::PresetExists;
      }
      targetIndex = static_cast<uint8_t>(existing);
    } else {
      if (candidateCount >= MaxPresets) {
        return Status::Full;
      }
      targetIndex = candidateCount++;
    }

    candidatePresets[targetIndex] = preset;
    uint8_t candidateActive = activeIndex_;
    if (makeActive || candidateActive == NoActivePreset) {
      candidateActive = targetIndex;
    }
    return commit(candidatePresets, candidateCount, candidateActive);
  }

  void clearPresets() {
    memset(presets_, 0, sizeof(presets_));
    count_ = 0;
    activeIndex_ = NoActivePreset;
  }

  Status commit(
      const Preset candidatePresets[MaxPresets],
      uint8_t candidateCount,
      uint8_t candidateActive) {
    uint8_t encoded[MaxEncodedSize];
    encode(candidatePresets, candidateCount, candidateActive, encoded);
    if (!storage_.write(encoded, sizeof(encoded))) {
      return Status::StorageError;
    }

    memcpy(presets_, candidatePresets, sizeof(presets_));
    count_ = candidateCount;
    activeIndex_ = candidateActive;
    return Status::Success;
  }

  static void encode(
      const Preset* presets,
      uint8_t count,
      uint8_t activeIndex,
      uint8_t output[MaxEncodedSize]) {
    memset(output, 0, MaxEncodedSize);
    writeU32(output, StorageMagic);
    writeU16(output + 4, CurrentSchemaVersion);
    writeU16(output + 6, static_cast<uint16_t>(MaxEncodedSize));
    output[8] = count;
    output[9] = activeIndex;

    size_t offset = EncodedHeaderSize;
    for (uint8_t presetIndex = 0; presetIndex < MaxPresets; ++presetIndex) {
      if (presetIndex < count) {
        memcpy(
            output + offset,
            presets[presetIndex].name,
            NameBufferSize);
        offset += NameBufferSize;

        for (uint8_t commandIndex = 0;
             commandIndex < RemoteCommandCatalog::Count;
             ++commandIndex) {
          const Command& command =
              presets[presetIndex].commands[commandIndex];
          output[offset++] = static_cast<uint8_t>(command.protocol);
          writeU16(output + offset, command.address);
          offset += 2;
          writeU16(output + offset, command.value);
          offset += 2;
          memcpy(output + offset, command.label, LabelBufferSize);
          offset += LabelBufferSize;
        }
      } else {
        offset += EncodedPresetSize;
      }
    }

    writeU32(
        output + MaxEncodedSize - EncodedChecksumSize,
        crc32(output, MaxEncodedSize - EncodedChecksumSize));
  }

  Storage& storage_;
  Preset presets_[MaxPresets];
  uint8_t count_;
  uint8_t activeIndex_;
  bool loaded_;
};

#endif  // ESP32_GADGET_REMOTE_PRESET_STORE_H
