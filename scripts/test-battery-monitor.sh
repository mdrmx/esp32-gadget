#!/usr/bin/env sh
set -eu
ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/battery-monitor.XXXXXX")
trap 'rm -rf "$BUILD_DIR"' EXIT
trap 'exit 1' HUP INT TERM
CXX="${CXX:-g++}"
"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR/tests/host/stubs" -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/battery_voltage_reader_test.cpp" \
  -o "$BUILD_DIR/battery_voltage_reader_test"
"$BUILD_DIR/battery_voltage_reader_test"
"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic -DNDEBUG \
  -I"$ROOT_DIR" \
  "$ROOT_DIR/tests/host/battery_monitor_policy_test.cpp" \
  -o "$BUILD_DIR/battery_monitor_policy_test"
"$BUILD_DIR/battery_monitor_policy_test"
sh "$ROOT_DIR/scripts/test-header-renderer.sh"
