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
  int sendCalls;
  uint8_t lastSentIndex;
  int drawCalls;
  uint8_t lastDrawIndex;
  bool lastDrawHasCommand;
  bool lastDrawSucceeded;
  bool lastDrawServiceReady;
  bool lastDrawFullRedraw;
  uint8_t previousDrawIndex;
  bool previousDrawHadCommand;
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

static void drawRemote(
    uint8_t lastCommandIndex,
    bool hasLastCommand,
    bool lastSendSucceeded,
    bool ready,
    bool fullRedraw,
    uint8_t previousCommandIndex,
    bool hadPreviousCommand) {
  ++platformState.drawCalls;
  platformState.lastDrawIndex = lastCommandIndex;
  platformState.lastDrawHasCommand = hasLastCommand;
  platformState.lastDrawSucceeded = lastSendSucceeded;
  platformState.lastDrawServiceReady = ready;
  platformState.lastDrawFullRedraw = fullRedraw;
  platformState.previousDrawIndex = previousCommandIndex;
  platformState.previousDrawHadCommand = hadPreviousCommand;
}

static RemoteControlApp::Hooks makeHooks() {
  RemoteControlApp::Hooks hooks;
  hooks.serviceReady = serviceReady;
  hooks.sendCommand = sendCommand;
  hooks.draw = drawRemote;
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
  bool seen[RemoteCommandCatalog::Count] = {};
  for (uint8_t i = 0; i < RemoteCommandCatalog::Count; ++i) {
    RemoteControlLayout::Rect bounds;
    CHECK(RemoteControlLayout::buttonBounds(i, 320, 240, bounds));
    CHECK(bounds.width > 0);
    CHECK(bounds.height > 0);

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

static bool testApplicationLifecycleAndCommandDispatch() {
  platformState.serviceReady = true;
  platformState.sendCalls = 0;
  platformState.lastSentIndex = RemoteControlApp::NoCommand;
  platformState.drawCalls = 0;
  platformState.lastDrawIndex = RemoteControlApp::NoCommand;
  platformState.lastDrawHasCommand = false;
  platformState.lastDrawSucceeded = false;
  platformState.lastDrawServiceReady = false;

  RemoteControlApp app;
  CHECK(app.id() != nullptr);
  CHECK(strcmp(app.id(), "remote") == 0);
  CHECK(app.configure(makeHooks()));
  CHECK(app.begin());
  CHECK(app.isActive());
  CHECK(platformState.drawCalls == 1);
  CHECK(platformState.lastDrawFullRedraw);
  CHECK(!platformState.lastDrawHasCommand);
  CHECK(platformState.lastDrawServiceReady);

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
  CHECK(!platformState.previousDrawHadCommand);
  CHECK(platformState.lastDrawHasCommand);
  CHECK(platformState.lastDrawSucceeded);
  CHECK(platformState.lastDrawIndex == 11);

  // A subsequent command must repaint only the old and new selection states.
  RemoteControlLayout::Rect nextBounds;
  CHECK(RemoteControlLayout::buttonBounds(4, 320, 240, nextBounds));
  CHECK(app.handleTap(
      nextBounds.x + nextBounds.width / 2,
      nextBounds.y + nextBounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 2);
  CHECK(platformState.lastSentIndex == 4);
  CHECK(platformState.drawCalls == 3);
  CHECK(!platformState.lastDrawFullRedraw);
  CHECK(platformState.previousDrawHadCommand);
  CHECK(platformState.previousDrawIndex == 11);
  CHECK(platformState.lastDrawIndex == 4);
  CHECK(platformState.lastDrawSucceeded);

  CHECK(!app.handleTap(109, 50, 320, 240));
  CHECK(platformState.sendCalls == 2);

  app.update();
  CHECK(app.isActive());
  app.end();
  CHECK(!app.isActive());
  CHECK(!app.handleTap(
      bounds.x + bounds.width / 2,
      bounds.y + bounds.height / 2,
      320, 240));
  CHECK(platformState.sendCalls == 1);

  CHECK(app.begin());
  CHECK(app.isActive());
  CHECK(platformState.drawCalls == 3);
  CHECK(platformState.lastDrawFullRedraw);
  CHECK(platformState.lastDrawHasCommand);
  CHECK(app.lastCommandIndex() == 11);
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
  CHECK(remote.isActive() == false);
  return true;
}

static bool testUnavailableServiceReportsFailedSendWithoutCallingHardware() {
  platformState.serviceReady = false;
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
  CHECK(!platformState.lastDrawServiceReady);
  CHECK(!platformState.lastDrawSucceeded);
  return true;
}

int main() {
  if (!testCapturedCommandCatalog()) return EXIT_FAILURE;
  if (!testEveryLayoutCellMapsToExactlyOneCommand()) return EXIT_FAILURE;
  if (!testApplicationLifecycleAndCommandDispatch()) return EXIT_FAILURE;
  if (!testLauncherSwitchesBetweenWeatherAndRemote()) return EXIT_FAILURE;
  if (!testUnavailableServiceReportsFailedSendWithoutCallingHardware()) {
    return EXIT_FAILURE;
  }

  printf("RemoteControlApp tests passed.\n");
  return EXIT_SUCCESS;
}
