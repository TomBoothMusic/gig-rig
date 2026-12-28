#!/bin/sh
# Builds the take bench with g++ alone (works on the rig computer, which has no cmake): ./build.sh [out]
set -e
here=$(cd "$(dirname "$0")" && pwd); src="$here/../../src"
g++ -O2 -std=c++20 -ffunction-sections -Wl,--gc-sections -I"$src" -o "${1:-$here/bench}" "$here/bench.cpp" "$src/effects/Effect.cpp" \
  "$src/effects/noisesnare/NoiseSnare.cpp" "$src/effects/chordbass/ChordBass.cpp" "$src/effects/chordbass/LowestNote.cpp" \
  "$src/effects/bass9/BassMachine.cpp" "$src/effects/classicverb/ClassicReverb.cpp" "$src/effects/hall/HallReverb.cpp" \
  "$src/effects/plate/PlateReverb.cpp" "$src/effects/steelplate/SteelPlate.cpp" "$src/effects/room/RoomReverb.cpp" \
  "$src/effects/sat/Saturator.cpp" "$src/effects/dyndelay/DynDelay.cpp" "$src/effects/tapeecho/TapeEcho.cpp" "$src/effects/delayproc/DelayProcessor.cpp" "$src/effects/drumecho/DrumEcho.cpp" "$src/effects/tubedelay/TubeDelay.cpp" "$src/effects/deluxedelay/DeluxeDelay.cpp" "$src/effects/spatialchorus/SpatialChorus.cpp"
