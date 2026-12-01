#!/usr/bin/env sh
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/remote-preset-store.XXXXXX")

trap 'rm -rf "$BUILD_DIR"' EXIT
trap 'exit 1' HUP INT TERM

CXX="${CXX:-g++}"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/remote_preset_store_test.cpp" \
  -o "$BUILD_DIR/remote_preset_store_test"
"$BUILD_DIR/remote_preset_store_test"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" -I"$ROOT_DIR/tests/host/stubs" \
  "$ROOT_DIR/tests/host/preferences_remote_preset_storage_test.cpp" \
  -o "$BUILD_DIR/preferences_remote_preset_storage_test"
"$BUILD_DIR/preferences_remote_preset_storage_test"

"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/remote_preset_runtime_test.cpp" \
  -o "$BUILD_DIR/remote_preset_runtime_test"
"$BUILD_DIR/remote_preset_runtime_test"
