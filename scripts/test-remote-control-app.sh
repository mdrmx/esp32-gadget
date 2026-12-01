#!/usr/bin/env sh
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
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

CXX="${CXX:-g++}"
"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic \
  -DNDEBUG \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/remote_control_app_test.cpp" \
  -o "$BUILD_DIR/remote_control_app_test"

"$BUILD_DIR/remote_control_app_test"
