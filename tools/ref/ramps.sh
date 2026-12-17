#!/usr/bin/env bash
# usage: ramps.sh [ambient|fan] [<out.raw>]
#
# The real game's sounds that change as they play, recorded (play.sh's
# REF_AUDIO: raw 16-bit stereo at 22050 Hz) for tools/ref/rampfit.py.
#
# ambient: a bare c1a0 (REF_BARE) with ambient_generics added and set off by
#   a multi_manager at set times, each after a short blip to find it by:
#   a fade in and out, a pitch spin up and down, preset 25 (a spin and both
#   wobbles) on a steady drone, then lines said by an ambient -- !NA8 with
#   preset 25 (c1a0c's broken airlock), !NA8 plain, and lines whose words
#   the game squeezes (C1A3_warn, TR_B, HG_ALERT3). RAMPS_AT lists the times.
# fan: c1a1c's industrial fan (model *31: spins up, slowing to a stop and up
#   again as it is used), the player dropped beside it with nothing else of
#   the map's kept but its turning things (most of which make no sound).
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WHAT="${1:-ambient}"
OUT="$(realpath -m "${2:-$ROOT/build/ref/ramps_$WHAT.raw}")" # (the game runs from its own folder)
mkdir -p "$(dirname "$OUT")"
DRONE=ambience/dronemachine1.wav # (595 Hz, steady: its pitch and loudness are easy to follow)
BLIP=buttons/blip1.wav

ambient() {
    # name, keys: a looped one, heard everywhere, silent until used.
    printf '{\n"classname" "ambient_generic"\n"targetname" "%s"\n"message" "%s"\n"spawnflags" "%s"\n%s\n"origin" "-768 104 -150"\n}\n' "$@"
}

if [ "$WHAT" = fan ]; then
    ADD='{
"classname" "multi_manager"
"targetname" "mm"
"fanx" "12"
"fanx#1" "22"
}
{
"classname" "trigger_auto"
"target" "mm"
"spawnflags" "1"
}'
    REF_BARE=1 REF_KEEP='func_rotating' REF_SET='*31 targetname fanx' REF_ADD="$ADD" REF_UNARMED=1 \
        REF_AUDIO="$OUT" REF_SETTLE=1 "$ROOT/tools/ref/play.sh" c1a1c "-1232 700 -3600 270" "sleep 40; shot $ROOT/build/ref/ramps_fan.png"
    ls -l "$OUT"
    exit 0
fi

ADD="$(
    ambient mark "$BLIP" 49 '"health" "10"'
    ambient fade "$DRONE" 17 '"health" "10" "pitch" "100" "volstart" "2" "fadein" "50" "fadeout" "50"'
    ambient spin "$DRONE" 17 '"health" "8" "pitch" "200" "pitchstart" "50" "spinup" "50" "spindown" "50"'
    ambient wobble "$DRONE" 17 '"health" "10" "preset" "25"'
    ambient na8ramp '!NA8' 49 '"health" "10" "preset" "25"'
    ambient na8 '!NA8' 49 '"health" "10"'
    ambient warn '!C1A3_warn' 49 '"health" "10"'
    ambient trb '!TR_B' 49 '"health" "10"'
    ambient alert '!HG_ALERT3' 49 '"health" "10"'
)"
# (multi_manager: "name#n" fires the same thing again.)
AT='mark 9|fade 10|fade#1 16|mark#1 20|spin 21|spin#1 28|mark#2 33|wobble 34|wobble#1 46|mark#3 50|na8ramp 51|mark#4 58|na8 59|mark#5 64|warn 65|mark#6 76|trb 77|mark#7 82|alert 83'
MM='{
"classname" "multi_manager"
"targetname" "mm"'
IFS='|'
for item in $AT; do
    MM="$MM
\"${item% *}\" \"${item##* }\""
done
unset IFS
ADD="$ADD
$MM
}
{
\"classname\" \"trigger_auto\"
\"target\" \"mm\"
\"spawnflags\" \"1\"
}"
echo "RAMPS_AT: $AT"
REF_BARE=1 REF_UNARMED=1 REF_AUDIO="$OUT" REF_ADD="$ADD" REF_SETTLE=1 \
    "$ROOT/tools/ref/play.sh" c1a0 "-768 104 -180 0" "sleep 100"
ls -l "$OUT"
