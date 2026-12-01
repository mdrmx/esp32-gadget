#ifndef ESP32_GADGET_REMOTE_PRESET_RUNTIME_H
#define ESP32_GADGET_REMOTE_PRESET_RUNTIME_H

#include <stdint.h>
#include <string.h>

#include "RemoteCommandCatalog.h"
#include "RemotePresetStore.h"

// Resolves the persisted active preset into the logical commands consumed by
// the Remote app. This layer owns first-boot factory initialisation and keeps
// storage failure/corruption fail-closed without resetting existing records.
template <typename Store>
class RemotePresetRuntime {
 public:
  typedef typename Store::Status Status;
  typedef typename Store::Preset Preset;
  typedef typename Store::Command StoredCommand;
  typedef typename Store::Protocol Protocol;

  explicit RemotePresetRuntime(Store& store)
      : store_(store),
        activePreset_(),
        ready_(false) {
    memset(&activePreset_, 0, sizeof(activePreset_));
  }

  // Empty NVS is a normal first-boot state: persist the original catalogue as
  // the active "Default" preset. Corrupt/unsupported records are never replaced.
  Status begin() {
    ready_ = false;
    memset(&activePreset_, 0, sizeof(activePreset_));

    Status status = store_.begin();
    if (status == Status::NotFound) {
      Preset factory = {};
      if (!Store::makeFactoryPreset("Default", factory)) {
        return Status::InvalidArgument;
      }
      status = store_.saveAsNew(factory, true);
    }

    if (status != Status::Success) {
      return status;
    }

    if (!store_.getActive(activePreset_)) {
      return Status::PresetNotFound;
    }

    ready_ = true;
    return Status::Success;
  }

  bool isReady() const {
    return ready_;
  }

  const char* activeName() const {
    return ready_ ? activePreset_.name : nullptr;
  }

  // The returned label pointer refers either to the stable runtime snapshot or
  // the static catalogue, so it remains valid until the active preset refreshes.
  bool getCommand(uint8_t index, RemoteCommand& output) const {
    if (!ready_ || index >= RemoteCommandCatalog::Count) {
      return false;
    }

    const RemoteCommand* catalogueCommand =
        RemoteCommandCatalog::get(index);
    if (catalogueCommand == nullptr) {
      return false;
    }

    const StoredCommand& stored = activePreset_.commands[index];
    if (stored.protocol != Protocol::NEC) {
      return false;
    }

    output.id = catalogueCommand->id;
    output.label = stored.label[0] != '\0'
        ? stored.label
        : catalogueCommand->label;
    output.address = stored.address;
    output.command = stored.value;
    return true;
  }

  const char* labelAt(uint8_t index) const {
    RemoteCommand command = {};
    return getCommand(index, command) ? command.label : nullptr;
  }

  // Call after a future editor/selection action changes the store's active item.
  bool refreshActivePreset() {
    if (!ready_) {
      return false;
    }

    Preset candidate = {};
    if (!store_.getActive(candidate)) {
      ready_ = false;
      memset(&activePreset_, 0, sizeof(activePreset_));
      return false;
    }

    activePreset_ = candidate;
    return true;
  }

 private:
  Store& store_;
  Preset activePreset_;
  bool ready_;
};

#endif  // ESP32_GADGET_REMOTE_PRESET_RUNTIME_H
