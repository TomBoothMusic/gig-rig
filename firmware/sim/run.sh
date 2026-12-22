#!/bin/sh
# Builds and runs the simulation of the board build's screens and chips (firmware/sim/sim.cpp) with the
# computer's own C++ compiler: no Teensy, no PlatformIO. Every case must pass. CI's controller job runs it.
set -e
here=$(cd "$(dirname "$0")" && pwd)
fw="$here/.."
out="${TMPDIR:-/tmp}/gigrig-board-sim"
c++ -std=c++17 -O1 -Wall -DGIGRIG_BOARD -I"$here/mock" -I"$fw/shared" -I"$fw/bench-test/src" \
    "$fw/bench-test/src/Screens.cpp" "$fw/bench-test/src/Board.cpp" "$fw/shared/SwitchTile.cpp" "$here/sim.cpp" -o "$out"
for case in powered late nochip; do
    "$out" "$case" quiet
done
