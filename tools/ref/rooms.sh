#!/usr/bin/env bash
# usage: rooms.sh [<out.raw>]
#
# The real game's rooms, recorded: one short sound of the game's played in
# each room in turn (room_type 0 to 28, then 0 again), with the room's echo
# and reverb, written to a file -- raw 16-bit stereo at 22050 Hz, SDL's disk
# driver (play.sh's REF_AUDIO). tools/ref/roomfit.py measures it.
#
# The map is bare (REF_BARE: the world and the start, so no env_sound sets
# the room back and nothing else is heard), and the player has nothing
# (REF_UNARMED: no suit, so it says nothing). One key steps through the
# rooms: each step stops every sound, sets the room and plays the sound.
#
# ROOMS: the rooms, in order ("0 1 ... 28 0"; roomfit.py --rooms, the same).
# ROOMS_RESET=1: room 0 for a second before each (a room's own numbers, not
#   what it may keep of the one before).
# ROOMS_SOUND: the sound (buttons/lightswitch2.wav, a 75 ms click).
# ROOMS_GAP: seconds between rooms (8: the longest rooms ring that long).
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$(realpath -m "${1:-$ROOT/build/ref/rooms.raw}")" # (the game is started from its own folder)
SOUND="${ROOMS_SOUND:-buttons/lightswitch2.wav}"
GAP="${ROOMS_GAP:-8}"
LIST="${ROOMS:-$(seq -s ' ' 0 28) 0}"
mkdir -p "$(dirname "$OUT")"

CFG="bind k next"
SCRIPT="sleep 2"
i=0
for room in $LIST; do
    if [ -n "${ROOMS_RESET:-}" ]; then
        CFG="$CFG
alias r$i \"stopsound; room_type 0; alias next s$i\"
alias s$i \"room_type $room; play $SOUND; alias next r$((i + 1))\""
        SCRIPT="$SCRIPT; key k 0.1; sleep 1; key k 0.1; sleep $GAP"
    else
        CFG="$CFG
alias r$i \"stopsound; room_type $room; play $SOUND; alias next r$((i + 1))\""
        SCRIPT="$SCRIPT; key k 0.1; sleep $GAP"
    fi
    i=$((i + 1))
done
CFG="$CFG
alias r$i \"echo ROOMS-DONE\"
alias next r0"
SCRIPT="$SCRIPT; key k 0.1"

REF_BARE=1 REF_UNARMED=1 REF_AUDIO="$OUT" REF_CFG="$CFG" REF_UNTIL=ROOMS-DONE REF_UNTIL_TIMEOUT=60 \
    "$ROOT/tools/ref/play.sh" c1a0 "-768 104 -180 0" "$SCRIPT"
ls -l "$OUT"
