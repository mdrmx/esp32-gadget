#!/usr/bin/env sh
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/device-settings.XXXXXX")

trap 'rm -rf "$BUILD_DIR"' EXIT
trap 'exit 1' HUP INT TERM

CXX="${CXX:-g++}"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/device_settings_store_test.cpp" \
  -o "$BUILD_DIR/device_settings_store_test"
"$BUILD_DIR/device_settings_store_test"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" -I"$ROOT_DIR/tests/host/stubs" \
  "$ROOT_DIR/tests/host/preferences_device_settings_storage_test.cpp" \
  -o "$BUILD_DIR/preferences_device_settings_storage_test"
"$BUILD_DIR/preferences_device_settings_storage_test"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/settings_app_test.cpp" \
  -o "$BUILD_DIR/settings_app_test"
"$BUILD_DIR/settings_app_test"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" -I"$ROOT_DIR/tests/host/stubs" \
  "$ROOT_DIR/src/ui/Typography.cpp" \
  "$ROOT_DIR/tests/host/settings_renderer_test.cpp" \
  -o "$BUILD_DIR/settings_renderer_test"
"$BUILD_DIR/settings_renderer_test"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" -I"$ROOT_DIR/tests/host/stubs" \
  "$ROOT_DIR/src/ui/Typography.cpp" \
  "$ROOT_DIR/tests/host/typography_test.cpp" \
  -o "$BUILD_DIR/typography_test"
"$BUILD_DIR/typography_test"
