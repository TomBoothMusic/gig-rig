#!/bin/sh
# Builds the vocal tuning bench with g++ alone (works on the rig computer, which has no cmake): ./build.sh [out]
set -e
here=$(cd "$(dirname "$0")" && pwd); src="$here/../../src"
g++ -O2 -std=c++20 -I"$src" -I"$here/../take_bench" -o "${1:-$here/vt}" "$here/vt.cpp" "$src/tune/VocalTune.cpp"
