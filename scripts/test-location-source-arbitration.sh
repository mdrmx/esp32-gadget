#!/usr/bin/env sh
set -eu

ROOT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=$(mktemp -d "${TMPDIR:-/tmp}/location-source-arbitration.XXXXXX")

trap 'rm -rf "$BUILD_DIR"' EXIT
trap 'exit 1' HUP INT TERM

CXX="${CXX:-g++}"
"$CXX" -std=c++11 -Wall -Wextra -Werror -pedantic \
  -DNDEBUG \
  "$ROOT_DIR/tests/host/location_source_arbitration_test.cpp" \
  -o "$BUILD_DIR/location_source_arbitration_test"

"$BUILD_DIR/location_source_arbitration_test"
