#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/apps/remote/RemoteControlApp.h"
#include "../../src/apps/ApplicationManager.h"
#include "../../src/apps/ApplicationLauncherController.h"

static void check(bool condition, const char* expression, int line) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s (line %d)\n", expression, line);
    exit(EXIT_FAILURE);
  }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

struct FakeRemotePlatform {
  bool serviceReady;
  uint32_t nowMs;
  int sendCalls;
  uint8_t lastSentIndex;
  int drawCalls;
  uint8_t lastDrawHighlightedIndex;
  bool lastDrawHighlightActive;
  bool lastDrawFullRedraw;
  uint8_t previousDrawIndex;
  bool previousDrawHadHighlight;
  bool editorOpen;
  int editorOpenCalls;
  int editorTapCalls;
  int editorDrawCalls;
  int editorUpdateCalls;
  int editorDiscardCalls;
  int lastEditorX;
  int lastEditorY;
};

static FakeRemotePlatform platformState;

static bool serviceReady() {
  return platformState.serviceReady;
}

static bool sendCommand(uint8_t commandIndex) {
  ++platformState.sendCalls;
  platformState.lastSentIndex = commandIndex;
  return platformState.serviceReady;
}

static uint32_t millisNow() {
  return platformState.nowMs;
}

static void drawRemote(
    uint8_t highlightedCommandIndex,
    bool highlightActive,
    bool fullRedraw,
    uint8_t previousCommandIndex,
    bool hadPreviousHighlight) {
  ++platformState.drawCalls;
  platformState.lastDrawHighlightedIndex = highlightedCommandIndex;
  platformState.lastDrawHighlightActive = highlightActive;
  platformState.lastDrawFullRedraw = fullRedraw;
  platformState.previousDrawIndex = previousCommandIndex;
  platformState.previousDrawHadHighlight = hadPreviousHighlight;
}

static bool editorIsOpen() {
  return platformState.editorOpen;
}

static bool openEditor() {
  ++platformState.editorOpenCalls;
  platformState.editorOpen = true;
  return true;
}

static bool handleEditorTap(
    int x, int y, int displayWidth, int displayHeight) {
  (void)displayWidth;
  (void)displayHeight;
  ++platformState.editorTapCalls;
  platformState.lastEditorX = x;
  platformState.lastEditorY = y;
  // A deterministic test close gesture.
  if (x >= 280) platformState.editorOpen = false;
  return true;
}

static void drawEditor() {
  ++platformState.editorDrawCalls;
}

static void updateEditor() {
  ++platformState.editorUpdateCalls;
}

static void discardEditor() {
  ++platformState.editorDiscardCalls;
  platformState.editorOpen = false;
}

static RemoteControlApp::Hooks makeHooks() {
  RemoteControlApp::Hooks hooks;
  hooks.serviceReady = serviceReady;
  hooks.sendCommand = sendCommand;
  hooks.millisNow = millisNow;
  hooks.draw = drawRemote;
  hooks.editorIsOpen = editorIsOpen;
  hooks.openEditor = openEditor;
  hooks.handleEditorTap = handleEditorTap;
  hooks.drawEditor = drawEditor;
  hooks.updateEditor = updateEditor;
  hooks.discardEditor = discardEditor;
  return hooks;
}

static bool testCapturedCommandCatalog() {
  CHECK(RemoteCommandCatalog::Count == 15);

  static const uint8_t expectedCommands[RemoteCommandCatalog::Count] = {
    0x08, 0x56, 0x5C, 0x7C, 0x28,
    0x5B, 0xAA, 0x40, 0x41, 0x07,
    0x06, 0x44, 0x09, 0x02, 0x03
  };

  for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
    const RemoteCommand* command = RemoteCommandCatalog::get(i);
    CHECK(command != nullptr);
    CHECK(command->address == 0x04);
    CHECK(command->command == expectedCommands[i]);
    CHECK(command->id != nullptr);
    CHECK(command->label != nullptr);
  }

  CHECK(RemoteCommandCatalog::get(RemoteCommandCatalog::Count) == nullptr);
  return true;
}

static bool testEveryLayoutCellMapsToExactlyOneCommand() {
  static const uint8_t expectedGridPosition[
      RemoteCommandCatalog::Count] = {
    0, 3, 4, 1, 6, 2, 5, 7, 13, 9, 11, 10, 8, 14, 12
  };
  const int usableWidth =
      320 - RemoteControlLayout::SideMargin * 2 -
      RemoteControlLayout::ColumnGap *
          (RemoteControlLayout::ColumnCount - 1);
  const int buttonWidth =
      usableWidth / RemoteControlLayout::ColumnCount;
  bool seen[RemoteCommandCatalog::Count] = {};
  for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
    RemoteControlLayout::Rect bounds;
    CHECK(RemoteControlLayout::buttonBounds(i, 320, 240, bounds));
    CHECK(bounds.width > 0);
    CHECK(bounds.height > 0);

    const uint8_t expectedPosition = expectedGridPosition[i];
    const int expectedRow =
        expectedPosition / RemoteControlLayout::ColumnCount;
    const int expectedColumn =
        expectedPosition % RemoteControlLayout::ColumnCount;
    CHECK(bounds.x == RemoteControlLayout::SideMargin +
        expectedColumn * (buttonWidth + RemoteControlLayout::ColumnGap));
    CHECK(bounds.y == RemoteControlLayout::GridTop +
        expectedRow * (RemoteControlLayout::ButtonHeight +
                       RemoteControlLayout::RowGap));

    uint8_t hitIndex = RemoteControlApp::NoCommand;
    const int centreX = bounds.x + bounds.width / 2;
    const int centreY = bounds.y + bounds.height / 2;
    CHECK(RemoteControlLayout::commandAt(
        centreX, centreY, 320, 240, hitIndex));
    CHECK(hitIndex == i);
    CHECK(!seen[hitIndex]);
    seen[hitIndex] = true;
  }

  for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
    CHECK(seen[i]);
  }

  // The five-pixel column gap and the unused area below the grid are inert.
  uint8_t ignoredIndex = RemoteControlApp::NoCommand;
  CHECK(!RemoteControlLayout::commandAt(109, 50, 320, 240, ignoredIndex));
  CHECK(!RemoteControlLayout::commandAt(10, 230, 320, 240, ignoredIndex));
  return true;
}

static bool testCenteredTextCursorUsesBoundsOffsets() {
  RemoteControlLayout::Rect bounds = {10, 20, 60, 30};
  int cursorX = 0;
  int cursorY = 0;

  RemoteControlLayout::centeredTextCursor(
      bounds, 18, 8, 1, -7, cursorX, cursorY);
  CHECK(cursorX == 30);
  CHECK(cursorY == 38);

  RemoteControlLayout::centeredTextCursor(
      bounds, 18, 8, 0, 0, cursorX, cursorY);
  CHECK(cursorX == 31);
  CHECK(cursorY == 31);
  return true;
}

static bool testTemporaryReleaseHighlightAndCommandDispatch() {
  platformState.serviceReady = true;
  platformState.nowMs = 1000;
  platformState.sendCalls = 0;
  platformState.lastSentIndex = RemoteControlApp::NoCommand;
  platformState.drawCalls = 0;
  platformState.lastDrawHighlightedIndex = RemoteControlApp::NoCommand;
  platformState.lastDrawHighlightActive = false;

  RemoteControlApp app;
  CHECK(app.id() != nullptr);
  CHECK(strcmp(app.id(), "remote") == 0);
  CHECK(app.configure(makeHooks()));
  CHECK(!app.resume());
  CHECK(app.begin());
  CHECK(app.isActive());
  CHECK(platformState.drawCalls == 1);
  CHECK(platformState.lastDrawFullRedraw);
  CHECK(!platformState.lastDrawHighlightActive);

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(11, 320, 240, bounds));
  CHECK(app.handleTap(
      bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 1);
  CHECK(platformState.lastSentIndex == 11);
  CHECK(app.lastCommandIndex() == 11);
  CHECK(app.lastSendSucceeded());
  CHECK(platformState.drawCalls == 2);
  CHECK(!platformState.lastDrawFullRedraw);
  CHECK(!platformState.previousDrawHadHighlight);
  CHECK(platformState.lastDrawHighlightActive);
  CHECK(platformState.lastDrawHighlightedIndex == 11);
  CHECK(app.isHighlightActive());

  // The colour remains briefly after release, then only that button is reset.
  platformState.nowMs = 1000 + RemoteControlApp::ButtonHighlightDurationMs - 1;
  app.update();
  CHECK(platformState.drawCalls == 2);
  CHECK(app.isHighlightActive());

  platformState.nowMs = 1000 + RemoteControlApp::ButtonHighlightDurationMs;
  app.update();
  CHECK(platformState.drawCalls == 3);
  CHECK(!platformState.lastDrawFullRedraw);
  CHECK(platformState.previousDrawIndex == 11);
  CHECK(platformState.previousDrawHadHighlight);
  CHECK(platformState.previousDrawIndex == 11);
  CHECK(!platformState.lastDrawHighlightActive);
  CHECK(!app.isHighlightActive());
  CHECK(app.hasLastCommand());
  CHECK(app.lastCommandIndex() == 11);

  // A new tap while another button is highlighted restores the old button and
  // highlights only the newly pressed one.
  platformState.nowMs = 2000;
  RemoteControlLayout::Rect nextBounds;
  CHECK(RemoteControlLayout::buttonBounds(4, 320, 240, nextBounds));
  CHECK(app.handleTap(
      nextBounds.x + nextBounds.width / 2,
      nextBounds.y + nextBounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 2);
  CHECK(platformState.lastSentIndex == 4);
  CHECK(platformState.drawCalls == 4);
  CHECK(!platformState.lastDrawFullRedraw);
  CHECK(!platformState.previousDrawHadHighlight);
  CHECK(platformState.lastDrawHighlightActive);
  CHECK(platformState.lastDrawHighlightedIndex == 4);

  platformState.nowMs = 2050;
  CHECK(app.handleTap(
      bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 3);
  CHECK(platformState.drawCalls == 5);
  CHECK(platformState.previousDrawHadHighlight);
  CHECK(platformState.previousDrawIndex == 4);
  CHECK(platformState.lastDrawHighlightActive);
  CHECK(platformState.lastDrawHighlightedIndex == 11);

  CHECK(!app.handleTap(109, 50, 320, 240));
  CHECK(platformState.sendCalls == 3);

  // A contact held when the launcher takes ownership must be discarded.
  RemoteControlLayout::Rect inFlightBounds;
  CHECK(RemoteControlLayout::buttonBounds(2, 320, 240, inFlightBounds));
  ApplicationInputEvent held;
  held.displayWidth = 320;
  held.displayHeight = 240;
  held.hasPosition = true;
  held.touchStarted = true;
  held.touchPresent = true;
  held.x = static_cast<int16_t>(inFlightBounds.x + inFlightBounds.width / 2);
  held.y = static_cast<int16_t>(inFlightBounds.y + inFlightBounds.height / 2);
  app.handleInput(held);
  CHECK(platformState.sendCalls == 3);

  app.suspend();
  CHECK(!app.isActive());
  CHECK(!app.isHighlightActive());
  CHECK(!app.handleTap(
      bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 3);
  CHECK(!app.begin());

  CHECK(app.resume());
  CHECK(app.isActive());
  CHECK(platformState.drawCalls == 6);
  CHECK(platformState.lastDrawFullRedraw);
  CHECK(!platformState.lastDrawHighlightActive);
  CHECK(app.hasLastCommand());
  CHECK(app.lastCommandIndex() == 11);
  CHECK(app.lastSendSucceeded());

  // The old contact's release after resume is ignored; it cannot send.
  held.touchStarted = false;
  held.touchPresent = false;
  held.touchReleased = true;
  app.handleInput(held);
  CHECK(platformState.sendCalls == 3);
  return true;
}

static bool testHighlightDeadlineAcrossMillisRollover() {
  platformState.serviceReady = true;
  platformState.nowMs = 0xFFFFFFC0UL;
  platformState.sendCalls = 0;
  platformState.drawCalls = 0;

  RemoteControlApp app;
  CHECK(app.configure(makeHooks()));
  CHECK(app.begin());

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(2, 320, 240, bounds));
  CHECK(app.handleTap(
      bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2,
      320, 240));
  CHECK(app.isHighlightActive());
  const int drawsAfterTap = platformState.drawCalls;

  const uint32_t highlightStartMs =
      static_cast<uint32_t>(0xFFFFFFC0UL);
  platformState.nowMs =
      highlightStartMs + RemoteControlApp::ButtonHighlightDurationMs - 1U;
  app.update();
  CHECK(platformState.drawCalls == drawsAfterTap);
  CHECK(app.isHighlightActive());

  platformState.nowMs =
      highlightStartMs + RemoteControlApp::ButtonHighlightDurationMs;
  app.update();
  CHECK(platformState.drawCalls == drawsAfterTap + 1);
  CHECK(!app.isHighlightActive());
  CHECK(platformState.previousDrawHadHighlight);
  return true;
}

class FakeWeatherApplication : public Application {
 public:
  FakeWeatherApplication()
      : active_(false), beginCalls_(0), endCalls_(0), updateCalls_(0) {}

  const char* id() const override { return "weather"; }

  bool begin() override {
    active_ = true;
    ++beginCalls_;
    return true;
  }

  void update() override {
    if (active_) ++updateCalls_;
  }

  void end() override {
    active_ = false;
    ++endCalls_;
  }

  bool isActive() const { return active_; }
  int beginCalls() const { return beginCalls_; }
  int endCalls() const { return endCalls_; }
  int updateCalls() const { return updateCalls_; }

 private:
  bool active_;
  int beginCalls_;
  int endCalls_;
  int updateCalls_;
};

static bool testLauncherSwitchesBetweenWeatherAndRemote() {
  platformState.serviceReady = true;
  platformState.nowMs = 3000;
  platformState.sendCalls = 0;
  platformState.drawCalls = 0;

  ApplicationManager manager;
  FakeWeatherApplication weather;
  RemoteControlApp remote;
  CHECK(remote.configure(makeHooks()));
  CHECK(manager.registerApplication(weather));
  CHECK(manager.registerApplication(remote));
  CHECK(manager.registeredCount() == 2);
  CHECK(manager.hasApplication("remote"));
  CHECK(manager.start("weather"));
  CHECK(weather.isActive());

  ApplicationLauncherController launcher(manager);
  CHECK(launcher.open());
  CHECK(launcher.isOpen());
  CHECK(manager.activeApplication() == nullptr);
  CHECK(!weather.isActive());
  CHECK(weather.endCalls() == 1);

  // Selecting the existing Remote tile (catalogue ID "remote") starts the
  // second registered application through the normal manager lifecycle.
  CHECK(launcher.select(1));
  CHECK(!launcher.isOpen());
  CHECK(manager.activeApplication() == &remote);
  CHECK(strcmp(manager.activeId(), "remote") == 0);
  CHECK(remote.isActive());

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(1, 320, 240, bounds));
  CHECK(remote.handleTap(
      bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 1);
  CHECK(platformState.lastSentIndex == 1);

  // Opening the launcher suspends Remote; selecting Weather ends Remote and
  // resumes the original Weather instance rather than reconstructing it.
  CHECK(launcher.open());
  CHECK(!remote.isActive());
  CHECK(manager.activeApplication() == nullptr);
  CHECK(launcher.select(0));
  CHECK(manager.activeApplication() == &weather);
  CHECK(weather.isActive());
  CHECK(weather.beginCalls() == 2);
  CHECK(!remote.isActive());
  return true;
}

static bool testUnavailableServiceStillGivesTemporaryPressFeedback() {
  platformState.serviceReady = false;
  platformState.nowMs = 4000;
  platformState.sendCalls = 0;
  platformState.drawCalls = 0;

  RemoteControlApp app;
  CHECK(app.configure(makeHooks()));
  CHECK(app.begin());

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, bounds));
  CHECK(app.handleTap(
      bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 0);
  CHECK(app.hasLastCommand());
  CHECK(!app.lastSendSucceeded());
  CHECK(platformState.lastDrawHighlightActive);
  CHECK(app.isHighlightActive());
  return true;
}

static bool testApplicationInputDispatchOwnsRemoteTapTracking() {
  platformState.serviceReady = true;
  platformState.nowMs = 5000;
  platformState.sendCalls = 0;
  platformState.drawCalls = 0;

  RemoteControlApp app;
  CHECK(app.configure(makeHooks()));
  CHECK(app.begin());

  RemoteControlLayout::Rect bounds;
  CHECK(RemoteControlLayout::buttonBounds(4, 320, 240, bounds));
  const int centreX = bounds.x + bounds.width / 2;
  const int centreY = bounds.y + bounds.height / 2;

  ApplicationInputEvent event;
  event.displayWidth = 320;
  event.displayHeight = 240;
  event.hasPosition = true;
  event.touchStarted = true;
  event.touchPresent = true;
  event.x = centreX;
  event.y = centreY;
  app.handleInput(event);
  CHECK(platformState.sendCalls == 0);

  event.touchStarted = false;
  event.x = static_cast<int16_t>(centreX + 4);
  app.handleInput(event);
  CHECK(platformState.sendCalls == 0);

  event.touchPresent = false;
  event.touchReleased = true;
  app.handleInput(event);
  CHECK(platformState.sendCalls == 1);
  CHECK(platformState.lastSentIndex == 4);

  // A movement outside the tap slop cancels the contact; release must not
  // dispatch a second IR command.
  event = ApplicationInputEvent();
  event.displayWidth = 320;
  event.displayHeight = 240;
  event.hasPosition = true;
  event.touchStarted = true;
  event.touchPresent = true;
  event.x = centreX;
  event.y = centreY;
  app.handleInput(event);

  event.touchStarted = false;
  event.x = static_cast<int16_t>(centreX + 20);
  app.handleInput(event);

  event.touchPresent = false;
  event.touchReleased = true;
  app.handleInput(event);
  CHECK(platformState.sendCalls == 1);
  app.end();
  return true;
}

static bool testPresetEditorTakesTouchAndDisplayOwnership() {
  platformState.serviceReady = true;
  platformState.nowMs = 6000;
  platformState.sendCalls = 0;
  platformState.drawCalls = 0;
  platformState.editorOpen = false;
  platformState.editorOpenCalls = 0;
  platformState.editorTapCalls = 0;
  platformState.editorDrawCalls = 0;
  platformState.editorUpdateCalls = 0;
  platformState.editorDiscardCalls = 0;

  RemoteControlApp app;
  CHECK(app.configure(makeHooks()));
  CHECK(app.begin());

  // The bottom-right preset affordance opens the editor, not an IR button.
  RemoteControlLayout::Rect editorBounds = {
    RemoteControlLayout::PresetEditorLeft,
    RemoteControlLayout::PresetEditorTop,
    RemoteControlLayout::PresetEditorWidth,
    RemoteControlLayout::PresetEditorHeight
  };
  CHECK(RemoteControlLayout::presetEditorHit(
      editorBounds.x + editorBounds.width / 2,
      editorBounds.y + editorBounds.height / 2,
      320, 240));
  CHECK(app.handleTap(
      editorBounds.x + editorBounds.width / 2,
      editorBounds.y + editorBounds.height / 2,
      320, 240));
  CHECK(platformState.editorOpen);
  CHECK(platformState.editorOpenCalls == 1);
  CHECK(platformState.editorDrawCalls == 1);
  CHECK(platformState.sendCalls == 0);

  // While open, taps are delegated to the editor, never interpreted as IR.
  RemoteControlLayout::Rect commandBounds;
  CHECK(RemoteControlLayout::buttonBounds(0, 320, 240, commandBounds));
  CHECK(app.handleTap(
      commandBounds.x + commandBounds.width / 2,
      commandBounds.y + commandBounds.height / 2,
      320, 240));
  CHECK(platformState.editorTapCalls == 1);
  CHECK(platformState.editorDrawCalls == 1);
  CHECK(platformState.editorUpdateCalls == 1);
  CHECK(platformState.sendCalls == 0);

  // The editor continues to own display refreshes and blocks highlight expiry.
  app.refreshDisplay();
  CHECK(platformState.editorDrawCalls == 2);
  const int drawsBeforeUpdate = platformState.drawCalls;
  app.update();
  CHECK(platformState.drawCalls == drawsBeforeUpdate);
  CHECK(platformState.editorUpdateCalls == 2);

  // An explicit editor close returns to the full Remote rendering path.
  CHECK(app.handleTap(290, 225, 320, 240));
  CHECK(!platformState.editorOpen);
  CHECK(platformState.editorTapCalls == 2);
  CHECK(platformState.editorUpdateCalls == 2);
  CHECK(platformState.lastDrawFullRedraw);
  CHECK(platformState.sendCalls == 0);

  // Opening it again and suspending the app discards the unsaved editor draft.
  CHECK(app.handleTap(
      editorBounds.x + editorBounds.width / 2,
      editorBounds.y + editorBounds.height / 2,
      320, 240));
  CHECK(platformState.editorOpen);
  app.suspend();
  CHECK(!platformState.editorOpen);
  CHECK(platformState.editorDiscardCalls == 1);
  CHECK(!app.isActive());
  return true;
}

int main() {
  if (!testCapturedCommandCatalog()) return EXIT_FAILURE;
  if (!testEveryLayoutCellMapsToExactlyOneCommand()) return EXIT_FAILURE;
  if (!testCenteredTextCursorUsesBoundsOffsets()) return EXIT_FAILURE;
  if (!testTemporaryReleaseHighlightAndCommandDispatch()) return EXIT_FAILURE;
  if (!testHighlightDeadlineAcrossMillisRollover()) return EXIT_FAILURE;
  if (!testApplicationInputDispatchOwnsRemoteTapTracking()) return EXIT_FAILURE;
  if (!testPresetEditorTakesTouchAndDisplayOwnership()) return EXIT_FAILURE;
  if (!testLauncherSwitchesBetweenWeatherAndRemote()) return EXIT_FAILURE;
  if (!testUnavailableServiceStillGivesTemporaryPressFeedback()) {
    return EXIT_FAILURE;
  }

  printf("RemoteControlApp tests passed.\n");
  return EXIT_SUCCESS;
}
