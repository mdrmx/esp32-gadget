#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/apps/settings/SettingsApp.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

typedef DeviceSettingsStore<class MemoryStorage> Store;
typedef SettingsApp<MemoryStorage> App;

class MemoryStorage {
 public:
  MemoryStorage() : length(0), failRead(false), failWrite(false) {
    memset(bytes, 0, sizeof(bytes));
  }
  bool read(uint8_t* destination, size_t capacity, size_t& outputLength) {
    outputLength = length;
    if (failRead || destination == nullptr || length > capacity) return false;
    if (length > 0) memcpy(destination, bytes, length);
    return true;
  }
  bool write(const uint8_t* source, size_t inputLength) {
    if (failWrite || source == nullptr || inputLength > sizeof(bytes)) {
      return false;
    }
    memcpy(bytes, source, inputLength);
    length = inputLength;
    return true;
  }
  uint8_t bytes[Store::MaxEncodedSize];
  size_t length;
  bool failRead;
  bool failWrite;
};

namespace {
int drawCalls = 0;
int applyCalls = 0;
int networkCalls = 0;
int updateCalls = 0;
SettingsLayout::Action lastUpdatedAction = SettingsLayout::Action::None;
bool lastUpdateWasPageChange = false;
bool failApply = false;
SettingsLayout::Page drawnPage = SettingsLayout::Page::Display;
DeviceSettings drawnSettings = {};
Store::Status drawnStatus = Store::Status::NotReady;
char drawnMessage[48] = {};
bool drawnConfirmation = false;

void drawSettings(
    SettingsLayout::Page page,
    const DeviceSettings& settings,
    Store::Status status,
    const char* message,
    bool confirmation) {
  ++drawCalls;
  drawnPage = page;
  drawnSettings = settings;
  drawnStatus = status;
  drawnConfirmation = confirmation;
  snprintf(drawnMessage, sizeof(drawnMessage), "%s",
           message != nullptr ? message : "");
}
bool applySettings(const DeviceSettings&) {
  ++applyCalls;
  return !failApply;
}
bool openNetworkSettings() {
  ++networkCalls;
  return true;
}

void updateSettings(
    SettingsLayout::Page page,
    const DeviceSettings& settings,
    Store::Status status,
    const char* message,
    bool confirmation,
    SettingsLayout::Action action,
    bool pageChanged) {
  ++updateCalls;
  lastUpdatedAction = action;
  lastUpdateWasPageChange = pageChanged;
  drawnPage = page;
  drawnSettings = settings;
  drawnStatus = status;
  drawnConfirmation = confirmation;
  snprintf(drawnMessage, sizeof(drawnMessage), "%s",
           message != nullptr ? message : "");
}

App::Hooks hooks() {
  App::Hooks value;
  value.draw = drawSettings;
  value.apply = applySettings;
  value.openNetworkSettings = openNetworkSettings;
  value.drawUpdate = updateSettings;
  return value;
}
void resetObservations() {
  drawCalls = 0;
  applyCalls = 0;
  networkCalls = 0;
  updateCalls = 0;
  lastUpdatedAction = SettingsLayout::Action::None;
  lastUpdateWasPageChange = false;
  failApply = false;
  drawnPage = SettingsLayout::Page::Display;
  drawnSettings = {};
  drawnStatus = Store::Status::NotReady;
  drawnMessage[0] = '\0';
  drawnConfirmation = false;
}
}

static void lifecycleRetainsSelectedPageAndRestoresPersistedSettings() {
  resetObservations();
  MemoryStorage storage;
  Store store(storage);
  App app(store);
  CHECK(app.configure(hooks()));
  CHECK(app.begin());
  CHECK(app.isActive());
  CHECK(drawCalls == 1);
  CHECK(drawnStatus == Store::Status::NotFound);

  CHECK(app.handleTap(130, 52)); // Text tab.
  CHECK(app.page() == SettingsLayout::Page::Text);
  CHECK(updateCalls == 1);
  CHECK(drawCalls == 1); // Tab change must not invoke a full-screen draw.
  CHECK(lastUpdateWasPageChange);
  CHECK(app.handleTap(44, 120)); // Small text scale.
  CHECK(store.settings().textScale == DeviceSettings::TextScale::Small);
  CHECK(updateCalls == 2);
  CHECK(lastUpdatedAction == SettingsLayout::Action::TextSmall);
  CHECK(!lastUpdateWasPageChange);
  CHECK(drawCalls == 1); // Preference tap is an incremental update too.
  CHECK(app.message()[0] != '\0');

  app.suspend();
  CHECK(!app.isActive());
  CHECK(app.resume());
  CHECK(app.page() == SettingsLayout::Page::Text);
  CHECK(drawnSettings.textScale == DeviceSettings::TextScale::Small);
  CHECK(drawCalls == 2); // Resume is allowed to compose the full screen.
}

static void displayControlsPersistAndMaintainValidRanges() {
  resetObservations();
  MemoryStorage storage;
  Store store(storage);
  App app(store);
  CHECK(app.configure(hooks()));
  CHECK(app.begin());

  // Select Manual and reduce the manual level by five points.
  CHECK(app.handleTap(270, 89));
  CHECK(store.settings().brightnessMode == DeviceSettings::BrightnessMode::Manual);
  CHECK(app.handleTap(248, 112));
  CHECK(store.settings().manualBrightnessPercent == 95);

  // Minimum and maximum remain ordered when adjusted through their steppers.
  CHECK(app.handleTap(278, 139)); // min +5
  CHECK(store.settings().minimumAutomaticBrightnessPercent == 10);
  CHECK(app.handleTap(278, 166)); // max +5
  CHECK(store.settings().maximumAutomaticBrightnessPercent == 100);
  CHECK(store.settings().minimumAutomaticBrightnessPercent <=
        store.settings().maximumAutomaticBrightnessPercent);

  // Timeout decrements from 60s to 30s.
  CHECK(app.handleTap(248, 193));
  CHECK(store.settings().displayInactivityTimeoutMs == 30000UL);

  Store reloaded(storage);
  CHECK(reloaded.begin() == Store::Status::Success);
  CHECK(reloaded.settings().manualBrightnessPercent == 95);
  CHECK(reloaded.settings().displayInactivityTimeoutMs == 30000UL);
}

static void networkPageInvokesTheExistingPlatformFlow() {
  resetObservations();
  MemoryStorage storage;
  Store store(storage);
  App app(store);
  CHECK(app.configure(hooks()));
  CHECK(app.begin());
  const int fullDrawsBeforeNetwork = drawCalls;
  CHECK(app.handleTap(230, 52)); // Network tab opens Wi-Fi directly.
  CHECK(app.page() == SettingsLayout::Page::Network);
  CHECK(networkCalls == 1);
  CHECK(drawCalls == fullDrawsBeforeNetwork);
  CHECK(app.isActive());

  // Returning to Settings and tapping the selected Network tab reopens Wi-Fi;
  // there is no intermediate page button.
  app.refreshDisplay();
  CHECK(drawCalls == fullDrawsBeforeNetwork + 1);
  CHECK(app.handleTap(230, 52));
  CHECK(networkCalls == 2);
}

static void invalidRecordsRequireExplicitResetAndFailedApplyRollsBack() {
  resetObservations();
  MemoryStorage corrupt;
  Store initial(corrupt);
  CHECK(initial.begin() == Store::Status::NotFound);
  DeviceSettings candidate = initial.settings();
  candidate.manualBrightnessPercent = 64;
  CHECK(initial.save(candidate) == Store::Status::Success);
  corrupt.bytes[corrupt.length - 1] ^= 0x20;

  Store store(corrupt);
  App app(store);
  CHECK(app.configure(hooks()));
  CHECK(app.begin());
  CHECK(store.status() == Store::Status::CorruptData);
  CHECK(app.handleTap(248, 112));
  CHECK(!store.isWritable());
  CHECK(strcmp(app.message(), "Restore defaults to unlock edits") == 0);

  // Two deliberate taps confirm restore and replace the bad record.
  CHECK(app.handleTap(40, 222));
  CHECK(app.resetConfirmationPending());
  CHECK(app.handleTap(40, 222));
  CHECK(store.status() == Store::Status::Success);
  CHECK(store.isWritable());
  CHECK(store.settings().manualBrightnessPercent == 100);

  // If live application rejects a saved value, the previous persisted value is
  // restored instead of leaving the UI and runtime in different states.
  failApply = true;
  CHECK(app.handleTap(130, 52));
  CHECK(app.handleTap(44, 120));
  CHECK(store.settings().textScale == DeviceSettings::TextScale::Standard);
  Store reloaded(corrupt);
  CHECK(reloaded.begin() == Store::Status::Success);
  CHECK(reloaded.settings().textScale == DeviceSettings::TextScale::Standard);
}
int main() {
  lifecycleRetainsSelectedPageAndRestoresPersistedSettings();
  displayControlsPersistAndMaintainValidRanges();
  networkPageInvokesTheExistingPlatformFlow();
  invalidRecordsRequireExplicitResetAndFailedApplyRollsBack();
  printf("SettingsApp tests passed.\n");
  return EXIT_SUCCESS;
}
