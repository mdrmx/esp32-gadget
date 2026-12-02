#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/apps/remote/RemoteControlApp.h"
#include "../../src/apps/ApplicationManager.h"
#include "../../src/apps/ApplicationLauncherController.h"

#define CHECK(expression) do { \
  if (!(expression)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", #expression, __LINE__); \
    exit(EXIT_FAILURE); \
  } \
} while (0)

class MemoryStorage {
 public:
  MemoryStorage()
      : length(0), readCalls(0), writeCalls(0),
        failRead(false), failWrite(false) {
    memset(bytes, 0, sizeof(bytes));
  }
  bool read(uint8_t* destination, size_t capacity, size_t& outputLength) {
    ++readCalls;
    outputLength = length;
    if (failRead || destination == nullptr || length > capacity) return false;
    if (length > 0) memcpy(destination, bytes, length);
    return true;
  }
  bool write(const uint8_t* source, size_t inputLength) {
    ++writeCalls;
    if (failWrite || source == nullptr || inputLength > sizeof(bytes)) return false;
    memset(bytes, 0, sizeof(bytes));
    memcpy(bytes, source, inputLength);
    length = inputLength;
    return true;
  }
  uint8_t bytes[RemotePresetStore<MemoryStorage>::MaxEncodedSize];
  size_t length;
  int readCalls;
  int writeCalls;
  bool failRead;
  bool failWrite;
};

class FakeLearningService {
 public:
  enum class State : uint8_t {
    Unconfigured = 0, Idle, Listening, Captured, TimedOut, NoValidFrame, Error
  };
  explicit FakeLearningService(bool configured = true)
      : configured_(configured),
        state_(configured ? State::Idle : State::Unconfigured),
        startCalls_(0), cancelCalls_(0), address_(0), value_(0) {}
  bool isConfigured() const { return configured_; }
  State state() const { return state_; }
  bool startCapture() {
    ++startCalls_;
    if (!configured_) return false;
    state_ = State::Listening;
    return true;
  }
  bool cancel() {
    ++cancelCalls_;
    if (configured_) state_ = State::Idle;
    return true;
  }
  uint16_t capturedAddress() const { return address_; }
  uint16_t capturedValue() const { return value_; }
  void capture(uint16_t address, uint16_t value) {
    address_ = address;
    value_ = value;
    state_ = State::Captured;
  }
  void timeout() { state_ = State::TimedOut; }
  int startCalls() const { return startCalls_; }
  int cancelCalls() const { return cancelCalls_; }
 private:
  bool configured_;
  State state_;
  int startCalls_;
  int cancelCalls_;
  uint16_t address_;
  uint16_t value_;
};

typedef RemotePresetStore<MemoryStorage> TestStore;
typedef RemotePresetRuntime<TestStore> TestRuntime;
typedef RemotePresetEditor<TestStore, TestRuntime, FakeLearningService> TestEditor;
typedef RemoteControlApp<MemoryStorage, FakeLearningService> TestApp;

struct Platform {
  bool ready;
  uint32_t now;
  int sends;
  uint16_t sentAddress;
  uint16_t sentCommand;
  int draws;
  uint8_t drawHighlight;
  bool drawActive;
  bool fullRedraw;
  uint8_t previous;
  bool previousActive;
  int editorDraws;
  int editorUpdates;
  int statusCalls;
  uint8_t lastStatus;
  bool readyPreset;
  Platform()
      : ready(true), now(0), sends(0), sentAddress(0), sentCommand(0),
        draws(0), drawHighlight(TestApp::NoCommand), drawActive(false),
        fullRedraw(false), previous(TestApp::NoCommand), previousActive(false),
        editorDraws(0), editorUpdates(0), statusCalls(0), lastStatus(0xFF),
        readyPreset(false) {}
};
static Platform state;

static bool transmitterReady() { return state.ready; }
static bool sendNEC(uint16_t address, uint16_t command) {
  ++state.sends;
  state.sentAddress = address;
  state.sentCommand = command;
  return state.ready;
}
static uint32_t millisNow() { return state.now; }
static void drawRemote(
    uint8_t highlighted, bool active, bool full,
    uint8_t previous, bool previousActive) {
  ++state.draws;
  state.drawHighlight = highlighted;
  state.drawActive = active;
  state.fullRedraw = full;
  state.previous = previous;
  state.previousActive = previousActive;
}
static void drawEditor(TestEditor& editor) {
  ++state.editorDraws;
  (void)editor.page();
}
static void updateEditor(TestEditor& editor) {
  ++state.editorUpdates;
  (void)editor.page();
}
static void presetStatus(uint8_t status, const char* activeName) {
  ++state.statusCalls;
  state.lastStatus = status;
  state.readyPreset = activeName != nullptr;
}
static TestApp::Hooks makeHooks() {
  TestApp::Hooks hooks;
  hooks.transmitterReady = transmitterReady;
  hooks.sendNEC = sendNEC;
  hooks.millisNow = millisNow;
  hooks.draw = drawRemote;
  hooks.drawPresetEditor = drawEditor;
  hooks.updatePresetEditor = updateEditor;
  hooks.presetStatusChanged = presetStatus;
  return hooks;
}
static void resetPlatform() { state = Platform(); }
static TestStore::Preset makePreset(const char* name) {
  TestStore::Preset p = {};
  CHECK(TestStore::makeFactoryPreset(name, p));
  return p;
}

static void testCatalogAndLayout() {
  CHECK(RemoteCommandCatalog::Count == 15);
  static const uint8_t expected[15] = {
    0x08,0x56,0x5C,0x7C,0x28,0x5B,0xAA,0x40,0x41,0x07,0x06,0x44,0x09,0x02,0x03
  };
  static const uint8_t positions[15] = {
    0,3,4,1,6,2,5,7,13,9,11,10,8,14,12
  };
  for (uint8_t i=0;i<15;++i) {
    const RemoteCommand* c=RemoteCommandCatalog::get(i);
    CHECK(c && c->address==0x04 && c->command==expected[i]);
    RemoteControlLayout::Rect r;
    CHECK(RemoteControlLayout::buttonBounds(i,320,240,r));
    const int row=positions[i]/3, col=positions[i]%3;
    const int buttonWidth=(320-16-10)/3;
    CHECK(r.x==8+col*(buttonWidth+5));
    CHECK(r.y==43+row*34);
    uint8_t hit=TestApp::NoCommand;
    CHECK(RemoteControlLayout::commandAt(r.x+r.width/2,r.y+r.height/2,320,240,hit));
    CHECK(hit==i);
  }
  RemoteControlLayout::Rect text={10,20,60,30};
  int x=0,y=0;
  RemoteControlLayout::centeredTextCursor(text,18,8,1,-7,x,y);
  CHECK(x==30 && y==38);
}

static void testLazyAppOwnedPresetRuntimeAndRetainedLifecycle() {
  resetPlatform();
  MemoryStorage storage;
  FakeLearningService learning;
  TestApp app(storage,learning);
  CHECK(storage.readCalls==0 && storage.writeCalls==0);
  CHECK(app.configure(makeHooks()));
  CHECK(app.begin());
  CHECK(storage.readCalls==1 && storage.writeCalls==1);
  CHECK(app.presetsReady());
  CHECK(app.presetStatus()==TestStore::Status::Success);
  CHECK(strcmp(app.activePresetName(),"Default")==0);
  CHECK(state.statusCalls==1 && state.readyPreset);

  RemoteControlLayout::Rect r;
  CHECK(RemoteControlLayout::buttonBounds(11,320,240,r));
  CHECK(app.handleTap(r.x+r.width/2,r.y+r.height/2,320,240));
  CHECK(state.sends==1 && state.sentAddress==0x04 && state.sentCommand==0x44);
  CHECK(app.lastSendSucceeded());

  app.suspend();
  CHECK(app.resume());
  CHECK(storage.readCalls==1);
  CHECK(app.lastCommandIndex()==11 && app.lastSendSucceeded());
}

static void testPersistedPresetMappingAndCorruptStoreFailClosed() {
  resetPlatform();
  MemoryStorage storage;
  TestStore seed(storage);
  CHECK(seed.begin()==TestStore::Status::NotFound);
  TestStore::Preset p=makePreset("Projector");
  p.commands[0].address=0x1234;
  p.commands[0].value=0xABCD;
  strcpy(p.commands[0].label,"BEAM");
  CHECK(seed.saveAsNew(p,true)==TestStore::Status::Success);

  FakeLearningService learning;
  TestApp app(storage,learning);
  CHECK(app.configure(makeHooks()) && app.begin());
  CHECK(strcmp(app.activePresetName(),"Projector")==0);
  CHECK(strcmp(app.commandLabel(0),"BEAM")==0);
  RemoteControlLayout::Rect r;
  CHECK(RemoteControlLayout::buttonBounds(0,320,240,r));
  CHECK(app.handleTap(r.x+r.width/2,r.y+r.height/2,320,240));
  CHECK(state.sends==1 && state.sentAddress==0x1234 && state.sentCommand==0xABCD);

  MemoryStorage corrupt;
  TestStore corruptSeed(corrupt);
  CHECK(corruptSeed.begin()==TestStore::Status::NotFound);
  CHECK(corruptSeed.saveAsNew(makePreset("Keep"),true)==TestStore::Status::Success);
  corrupt.bytes[corrupt.length-1]^=0x20;
  const uint8_t tail=corrupt.bytes[corrupt.length-1];
  FakeLearningService secondLearning;
  TestApp broken(corrupt,secondLearning);
  CHECK(broken.configure(makeHooks()) && broken.begin());
  CHECK(!broken.presetsReady());
  CHECK(broken.activePresetName()==nullptr);
  CHECK(broken.presetStatus()==TestStore::Status::CorruptData);
  CHECK(corrupt.bytes[corrupt.length-1]==tail);
  CHECK(!broken.handleTap(20,55,320,240) ? true : !broken.lastSendSucceeded());
}

static void testTouchHighlightAndMillisWrap() {
  resetPlatform();
  MemoryStorage storage;
  FakeLearningService learning;
  TestApp app(storage,learning);
  CHECK(app.configure(makeHooks()) && app.begin());
  RemoteControlLayout::Rect r;
  CHECK(RemoteControlLayout::buttonBounds(4,320,240,r));
  CHECK(app.handleTap(r.x+r.width/2,r.y+r.height/2,320,240));
  CHECK(state.sends==1 && state.sentCommand==0x28 && app.isHighlightActive());
  const uint32_t start=0xFFFFFFC0UL;
  state.now=start;
  CHECK(app.handleTap(r.x+r.width/2,r.y+r.height/2,320,240));
  state.now=start+TestApp::ButtonHighlightDurationMs-1;
  app.update();
  CHECK(app.isHighlightActive());
  state.now=start+TestApp::ButtonHighlightDurationMs;
  app.update();
  CHECK(!app.isHighlightActive());
}

class FakeWeather : public Application {
 public:
  FakeWeather():active_(false),begins_(0){}
  const char* id() const override { return "weather"; }
  bool begin() override { active_=true;++begins_;return true; }
  void update() override {}
  void end() override { active_=false; }
  bool active() const { return active_; }
  int begins() const { return begins_; }
 private:
  bool active_;
  int begins_;
};

static void testAppOwnsEditorAndDiscardsDraftOnSuspend() {
  resetPlatform();
  MemoryStorage storage;
  FakeLearningService learning;
  TestApp app(storage,learning);
  CHECK(app.configure(makeHooks()) && app.begin());
  const RemoteControlLayout::Rect editor={
    RemoteControlLayout::PresetEditorLeft,
    RemoteControlLayout::PresetEditorTop,
    RemoteControlLayout::PresetEditorWidth,
    RemoteControlLayout::PresetEditorHeight
  };
  CHECK(app.handleTap(editor.x+editor.width/2,editor.y+editor.height/2,320,240));
  CHECK(app.presetEditor().isOpen());
  CHECK(app.presetEditor().page()==TestEditor::Page::PresetList);
  CHECK(state.editorDraws==1);

  RemoteControlLayout::Rect command;
  CHECK(RemoteControlLayout::buttonBounds(0,320,240,command));
  CHECK(app.handleTap(command.x+command.width/2,command.y+command.height/2,320,240));
  CHECK(state.sends==0);
  app.update();
  CHECK(state.editorUpdates==1);
  app.refreshDisplay();
  CHECK(state.editorDraws==2);

  // On the preset list, x=277/y=218 is the existing Discard action.
  CHECK(app.handleTap(277,218,320,240));
  CHECK(!app.presetEditor().isOpen());
  CHECK(state.fullRedraw);

  CHECK(app.handleTap(editor.x+editor.width/2,editor.y+editor.height/2,320,240));
  CHECK(app.presetEditor().isOpen());
  app.suspend();
  CHECK(!app.presetEditor().isOpen());
  CHECK(!app.isActive());
  CHECK(learning.cancelCalls()>=2);
}

static void testManagerDispatchAndLauncherSwitching() {
  resetPlatform();
  MemoryStorage storage;
  FakeLearningService learning;
  TestApp remote(storage,learning);
  CHECK(remote.configure(makeHooks()));
  ApplicationManager manager;
  FakeWeather weather;
  CHECK(manager.registerApplication(weather));
  CHECK(manager.registerApplication(remote));
  CHECK(manager.start("weather"));
  ApplicationLauncherController launcher(manager);
  CHECK(launcher.open());
  CHECK(launcher.select(1));
  CHECK(manager.activeApplication()==&remote && remote.presetsReady());
  CHECK(launcher.open());
  CHECK(launcher.select(0));
  CHECK(manager.activeApplication()==&weather && weather.active());
  CHECK(weather.begins()==2);
}

static void testUnavailableTransmitterDoesNotSend() {
  resetPlatform();
  MemoryStorage storage;
  FakeLearningService learning;
  TestApp app(storage,learning);
  state.ready=false;
  CHECK(app.configure(makeHooks()) && app.begin());
  RemoteControlLayout::Rect r;
  CHECK(RemoteControlLayout::buttonBounds(0,320,240,r));
  CHECK(app.handleTap(r.x+r.width/2,r.y+r.height/2,320,240));
  CHECK(state.sends==0 && !app.lastSendSucceeded());
  CHECK(app.isHighlightActive());
}

static void testNormalInputDispatchOwnsTapTracking() {
  resetPlatform();
  MemoryStorage storage;
  FakeLearningService learning;
  TestApp app(storage,learning);
  CHECK(app.configure(makeHooks()) && app.begin());
  RemoteControlLayout::Rect r;
  CHECK(RemoteControlLayout::buttonBounds(4,320,240,r));
  ApplicationInputEvent e;
  e.displayWidth=320; e.displayHeight=240; e.hasPosition=true;
  e.touchStarted=true; e.touchPresent=true;
  e.x=r.x+r.width/2; e.y=r.y+r.height/2;
  app.handleInput(e);
  CHECK(state.sends==0);
  e.touchStarted=false; e.touchPresent=false; e.touchReleased=true;
  app.handleInput(e);
  CHECK(state.sends==1 && state.sentCommand==0x28);
}

int main() {
  testCatalogAndLayout();
  testLazyAppOwnedPresetRuntimeAndRetainedLifecycle();
  testPersistedPresetMappingAndCorruptStoreFailClosed();
  testTouchHighlightAndMillisWrap();
  testAppOwnsEditorAndDiscardsDraftOnSuspend();
  testManagerDispatchAndLauncherSwitching();
  testUnavailableTransmitterDoesNotSend();
  testNormalInputDispatchOwnsTapTracking();
  printf("RemoteControlApp tests passed.\n");
  return EXIT_SUCCESS;
}
