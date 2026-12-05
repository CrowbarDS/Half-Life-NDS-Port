#!/usr/bin/env bash
# Builds the probe's DSP program and the simulator, and runs one against the
# other (sim.cpp). Needs teakra built, as tools/dspsim/run.sh does.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
TEAKSIM="${TEAKSIM:-$ROOT/../libteak/tools/teaksim}"
TEAKRA_DIR="${TEAKRA_DIR:-$ROOT/../teak-llvm-1/helpSrc/teakra-master}"
LIB="$TEAKSIM/build/teakra/src/libteakra.a"
[ -f "$LIB" ] || { echo "sim: teakra is not built ($LIB): run make in $TEAKSIM"; exit 2; }
cd "$HERE"
make -s -f Makefile.teak >/dev/null
mkdir -p build/sim
g++ -O2 -std=c++20 -I"$TEAKRA_DIR/include" -Iteak -I"$ROOT/shared" -Wall -Wno-unused-function \
    -o build/sim/sim sim/sim.cpp "$LIB"
build/sim/sim build/teak.elf
