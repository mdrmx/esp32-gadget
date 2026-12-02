#!/usr/bin/env sh
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/ir-nec-capture-service.XXXXXX")

trap 'rm -rf "$BUILD_DIR"' EXIT
trap 'exit 1' HUP INT TERM

CXX="${CXX:-g++}"
"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR/tests/host/ir_capture_stubs" \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/ir_nec_capture_service_test.cpp" \
  "$ROOT_DIR/src/services/IRNecCaptureService.cpp" \
  -o "$BUILD_DIR/ir_nec_capture_service_test"

"$BUILD_DIR/ir_nec_capture_service_test"
