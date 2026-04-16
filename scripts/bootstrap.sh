#!/usr/bin/env bash
set -euo pipefail

BUILD_TYPE="${1:-Release}"
WITH_WX="${2:-false}"   # true|false
RUN_TESTS="${3:-false}" # true|false

echo "==> Conan profile detect"
conan profile detect --force

echo "==> Conan install (BuildType=${BUILD_TYPE}, with_wx=${WITH_WX})"
conan install . --output-folder=build/conan --build=missing \
  -s "build_type=${BUILD_TYPE}" -o "&:with_wx=${WITH_WX}"

GUI_FLAG="OFF"
if [[ "${WITH_WX}" == "true" ]]; then
  GUI_FLAG="ON"
fi

echo "==> CMake configure"
cmake -S . -B build-conan \
  -D"CMAKE_TOOLCHAIN_FILE=build/conan/conan_toolchain.cmake" \
  -D"CMAKE_BUILD_TYPE=${BUILD_TYPE}" \
  -DTICKET_VENDING_BUILD_TESTS=ON \
  -DBLUEPRINT_AUTO_LAYOUT_BUILD_TESTS=ON \
  -DBLUEPRINT_AUTO_LAYOUT_BUILD_GUI="${GUI_FLAG}" \
  -DLOG_ANALYZER_BUILD_TESTS=ON

echo "==> CMake build"
cmake --build build-conan --config "${BUILD_TYPE}"

if [[ "${RUN_TESTS}" == "true" ]]; then
  echo "==> Running tests"
  ctest --test-dir build-conan --output-on-failure -C "${BUILD_TYPE}"
fi

echo ""
echo "Build completed."
echo "Apps:"
echo "  ./build-conan/task1_ticket_vending/ticket_vending_server"
echo "  ./build-conan/task1_ticket_vending/ticket_vending_client"
echo "  ./build-conan/task2_blueprint_autolayout/blueprint_autolayout_app"
echo "  ./build-conan/task3_log_analyzer/log_analyzer_app"
if [[ "${WITH_WX}" == "true" ]]; then
  echo "  ./build-conan/task2_blueprint_autolayout/blueprint_autolayout_gui"
fi
