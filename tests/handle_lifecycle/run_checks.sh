#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-/tmp/soloud-handle-lifecycle-check}"
CXX="${CXX:-g++}"
STD="${STD:-c++17}"

mkdir -p "$BUILD_DIR"

COMMON_FLAGS=(-std="$STD" -O2 -g -Wall -Wextra -Wpedantic -pthread -I"$ROOT_DIR/include")

echo "== functional tests =="
"$CXX" "${COMMON_FLAGS[@]}" "$SCRIPT_DIR/test_handle_lifecycle.cpp" -o "$BUILD_DIR/handle_lifecycle_test"
"$BUILD_DIR/handle_lifecycle_test"

echo "== performance comparison =="
"$CXX" "${COMMON_FLAGS[@]}" "$SCRIPT_DIR/bench_handle_lifecycle.cpp" -o "$BUILD_DIR/handle_lifecycle_bench"
"$BUILD_DIR/handle_lifecycle_bench"

echo "== example =="
"$CXX" "${COMMON_FLAGS[@]}" "$SCRIPT_DIR/example_audio_layer.cpp" -o "$BUILD_DIR/handle_lifecycle_example"
"$BUILD_DIR/handle_lifecycle_example"

echo "== SoLoud core handle boundary smoke =="
"$CXX" -std="$STD" -O1 -g -pthread -DWITH_NULL -I"$ROOT_DIR/include" \
	"$SCRIPT_DIR/soloud_core_safety_test.cpp" \
	"$ROOT_DIR"/src/core/*.cpp \
	"$ROOT_DIR/src/backend/null/soloud_null.cpp" \
	-lm -o "$BUILD_DIR/soloud_core_safety"
"$BUILD_DIR/soloud_core_safety"

echo "== ThreadSanitizer =="
"$CXX" -std="$STD" -O1 -g -Wall -Wextra -pthread -fsanitize=thread -fno-omit-frame-pointer \
	-I"$ROOT_DIR/include" "$SCRIPT_DIR/test_handle_lifecycle.cpp" -o "$BUILD_DIR/handle_lifecycle_test_tsan"
TSAN_OPTIONS='halt_on_error=1 second_deadlock_stack=1' "$BUILD_DIR/handle_lifecycle_test_tsan"

echo "== AddressSanitizer + UndefinedBehaviorSanitizer =="
"$CXX" -std="$STD" -O1 -g -Wall -Wextra -pthread -fsanitize=address,undefined -fno-omit-frame-pointer \
	-I"$ROOT_DIR/include" "$SCRIPT_DIR/test_handle_lifecycle.cpp" -o "$BUILD_DIR/handle_lifecycle_test_asan"
ASAN_OPTIONS='detect_leaks=1:halt_on_error=1' UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1' \
	"$BUILD_DIR/handle_lifecycle_test_asan"

echo "All handle lifecycle checks passed."
