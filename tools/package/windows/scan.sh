#!/bin/sh
# usage: scan.sh <file or folder>...
#
# Has this Windows's own Defender look at what a player will download, and
# fails if it finds anything. For CI. Clean here is not clean everywhere: a
# player's Defender also asks Microsoft, which may know the file as one that
# nobody has seen before. HLDS_DEFENDER: its program, if it is elsewhere.
set -eu

fail() { echo "scan.sh: $*" >&2; exit 1; }
# (MSYS2 would make folders of its switches.)
export MSYS2_ARG_CONV_EXCL='*'
defender=${HLDS_DEFENDER:-$(cygpath -u "$PROGRAMFILES")/Windows Defender/MpCmdRun.exe}
if [ ! -e "$defender" ]; then
    echo "::warning::scan.sh: no Defender on this Windows, nothing was scanned"
    exit 0
fi

# (Nothing is put away or deleted; and so asked, it leaves out no folder,
# where these machines are set to leave out all of them.)
scan() {
    "$defender" -Scan -ScanType 3 -File "$(cygpath -aw "$1")" -DisableRemediation 2>&1 | tr -d '\r'
}

"$defender" -SignatureUpdate > /dev/null 2>&1 || echo "scan.sh: its list could not be brought up to date"

# That it does find something: the file every scanner takes for a virus, made
# here from two halves so that this script is not one.
probe=$(mktemp -d)
printf '%s%s' 'X5O!P%@AP[4\PZX54(P^)7CC)7}$EICAR-STANDARD-' 'ANTIVIRUS-TEST-FILE!$H+H*' > "$probe/probe.com"
said=$(scan "$probe/probe.com" || true)
rm -rf "$probe"
case $said in
    *EICAR*) ;;
    *) echo "$said"; echo "::warning::scan.sh: Defender does not work on this machine, nothing was scanned"; exit 0 ;;
esac

for what in "$@"; do
    [ -e "$what" ] || fail "no $what"
    said=$(scan "$what" || true)
    case $said in
        *"found no threats"*) echo "scan.sh: nothing found in $(basename "$what")" ;;
        *) echo "$said"; fail "$(basename "$what") was not found clean" ;;
    esac
done
