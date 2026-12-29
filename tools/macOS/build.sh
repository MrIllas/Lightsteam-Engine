#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
cache="$PWD/.mac-build"
export PATH="$cache/tools/cmake/data/bin:$cache/tools/bin:$cache/dotnet:$PATH"
export DOTNET_ROOT="$cache/dotnet" DOTNET_CLI_TELEMETRY_OPTOUT=1
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-3}"
export LC_ALL=en_US.UTF-8
config="${1:-Debug}"
case "$config" in
  Debug) output="$cache/build";;
  Release) output="$cache/release";;
  *) echo "Usage: $0 [Debug|Release]" >&2; exit 2;;
esac
python3 tools/macOS/bootstrap.py
cmake -S . -B "$output" -G Ninja -DCMAKE_BUILD_TYPE="$config" -DCMAKE_CXX_FLAGS_DEBUG=-gline-tables-only
cmake --build "$output"
echo "Editor: $output/bin/LightsteamEngine"
