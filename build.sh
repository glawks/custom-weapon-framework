#!/bin/sh
# Builds, tests and packages the Custom Weapon Framework on Linux or macOS (as build.cmd on Windows):
# dist/custom-weapon-framework-<version>-<platform>.zip. Needs Python 3, CMake 3.20+ and a C++17 compiler.
#   ./build.sh          build, test, package
#   ./build.sh clean    the same from a fresh build folder
set -e
cd "$(dirname "$0")"
[ "$1" = clean ] && rm -rf build
SDK=$(python3 tools/fetch_sdk.py)
echo "SDK: $SDK"
if command -v ninja >/dev/null 2>&1; then
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
else
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
fi
cmake --build build
ctest --test-dir build --output-on-failure
python3 "$SDK/tools/package_mod.py" build/package/orw_weapons -o dist
echo
echo "Done: the archives are in dist/. In the OpenRAC launcher: Mods, Add a mod, and choose it."
