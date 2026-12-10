#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-/tmp/soloud-voice-priority-check}"
CXX="${CXX:-g++}"
STD="${STD:-c++11}"

mkdir -p "$BUILD_DIR"

"$CXX" -std="$STD" -O2 -g -Wall -Wextra -pthread -DWITH_NULL -I"$ROOT_DIR/include" \
	"$SCRIPT_DIR/test_voice_priority.cpp" \
	"$ROOT_DIR"/src/core/*.cpp \
	"$ROOT_DIR/src/backend/null/soloud_null.cpp" \
	-lm -o "$BUILD_DIR/voice_priority_test"

"$BUILD_DIR/voice_priority_test"
