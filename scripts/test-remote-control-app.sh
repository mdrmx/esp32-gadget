#!/usr/bin/env sh
set -eu


ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)

# Remote preset domain state belongs to RemoteControlApp. The platform sketch
# may own the Preferences adapter and physical IR services, but not the app's
# store, active-preset runtime or editor controller.
if grep -Eq 'RemotePreset(Store|Runtime|Editor)<|remotePreset(Store|Runtime|Editor)([[:space:]]|;|\()' \
    "$ROOT_DIR/weatherDashboard.ino"; then
  echo "FAIL: Remote preset state/controllers must be owned by RemoteControlApp"
  exit 1
fi
if ! grep -Fq 'PresetStore presetStore_' \
    "$ROOT_DIR/src/apps/remote/RemoteControlApp.h" || \
    ! grep -Fq 'PresetRuntime presetRuntime_' \
    "$ROOT_DIR/src/apps/remote/RemoteControlApp.h" || \
    ! grep -Fq 'PresetEditor presetEditor_' \
    "$ROOT_DIR/src/apps/remote/RemoteControlApp.h"; then
  echo "FAIL: RemoteControlApp must own its preset store, runtime and editor"
  exit 1
fi
BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/remote-control-app.XXXXXX")

trap 'rm -rf "$BUILD_DIR"' EXIT
trap 'exit 1' HUP INT TERM

# Prevent the PNGdec/IRremote global MATCH collision from being reintroduced:
# the IRremote implementation must stay in its dedicated translation unit.
if grep -Fq '#include <IRremote.hpp>' \
    "$ROOT_DIR/weatherDashboard.ino" \
    "$ROOT_DIR/src/services/IrTransceiverService.h"; then
  echo "FAIL: IRremote.hpp must not be included by the sketch or service header"
  exit 1
fi
if ! grep -Fq '#include <IRremote.hpp>' \
    "$ROOT_DIR/src/services/IrTransceiverService.cpp"; then
  echo "FAIL: IrTransceiverService.cpp must own the IRremote implementation"
  exit 1
fi

# Remote Control uses the fixed captured catalogue and only transmits. Do not
# re-enable continuous receive sampling in the application platform loop.
# Keep the V2 charge-status pin free and centralise the relocated IR TX pin.
if ! grep -Eq 'IR_TRANSMITTER_OUTPUT_PIN[[:space:]]*=[[:space:]]*17' \
    "$ROOT_DIR/src/hardware/IRHardwareConfig.h" || \
    ! grep -Eq 'TransmitterPin[[:space:]]*=[[:space:]]*IRHardwareConfig::IR_TRANSMITTER_OUTPUT_PIN' \
    "$ROOT_DIR/src/services/IrTransceiverService.h"; then
  echo "FAIL: IR TX must use the V2 camera-PWDN GPIO17 assignment"
  exit 1
fi

if grep -Eq '^[[:space:]]*IrReceiver\.begin[[:space:]]*\(' "$ROOT_DIR/src/services/IrTransceiverService.cpp" || \
    grep -Fq 'irTransceiverService.update()' "$ROOT_DIR/weatherDashboard.ino"; then
  echo "FAIL: Remote Control must not start or poll the background IR receiver"
  exit 1
fi
if ! grep -Fq '#define NO_LED_SEND_FEEDBACK_CODE' \
    "$ROOT_DIR/src/services/IrTransceiverService.cpp" || \
    ! grep -Fq 'IrSender.begin(TransmitterPin)' \
    "$ROOT_DIR/src/services/IrTransceiverService.cpp"; then
  echo "FAIL: IRremote 4.7.x sender must use the no-feedback configuration and one-argument begin"
  exit 1
fi

# Keep the renderer's tested cursor-offset calculation in use.
if ! grep -Fq 'RemoteControlLayout::centeredTextCursor(' \
    "$ROOT_DIR/src/ui/RemoteControlRenderer.h"; then
  echo "FAIL: Remote labels must account for getTextBounds cursor offsets"
  exit 1
fi

# Unknown active app IDs must not fall through to Weather-specific redraws
# when the platform Wi-Fi overlay closes.
if ! grep -Fq 'activeId == nullptr || strcmp(activeId, "weather") != 0' \
    "$ROOT_DIR/weatherDashboard.ino"; then
  echo "FAIL: Wi-Fi overlay restoration must guard the Weather-only path"
  exit 1
fi

# A platform Wi-Fi modal owns the display. Do not advance foreground apps while
# it is open, or a timed Remote highlight redraw can paint over the modal.
if ! grep -A2 -F 'if (wifiSettingsScreen == WiFiSettingsScreen::Closed)' \
    "$ROOT_DIR/weatherDashboard.ino" | grep -Fq 'applicationManager.update();'; then
  echo "FAIL: foreground app updates must pause while Wi-Fi settings is open"
  exit 1
fi

# Keep the Remote controls free of the previous sent-command footer.
if grep -Eq 'drawStatus|drawCenteredStatus|drawFastHLine|SENT:|TAP A BUTTON TO SEND|TRANSMIT FAILED|IR SERVICE UNAVAILABLE' \
    "$ROOT_DIR/src/ui/RemoteControlRenderer.h"; then
  echo "FAIL: Remote Control renderer must not draw a command-status footer"
  exit 1
fi

CXX="${CXX:-g++}"
"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic \
  -DNDEBUG \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/remote_control_app_test.cpp" \
  -o "$BUILD_DIR/remote_control_app_test"

"$BUILD_DIR/remote_control_app_test"
