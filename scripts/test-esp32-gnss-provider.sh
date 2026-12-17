#!/usr/bin/env sh
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/esp32-gnss-provider.XXXXXX")

trap 'rm -rf "$BUILD_DIR"' EXIT
trap 'exit 1' HUP INT TERM

CXX="${CXX:-g++}"
"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic \
  -DNDEBUG \
  -I "$ROOT_DIR/tests/host/stubs" \
  "$ROOT_DIR/tests/host/esp32_gnss_provider_test.cpp" \
  -o "$BUILD_DIR/esp32_gnss_provider_test"

"$BUILD_DIR/esp32_gnss_provider_test"
