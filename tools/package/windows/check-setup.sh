#!/bin/sh
# usage: check-setup.sh <setup.exe> <version>
#
# Puts the hub on this Windows with its setup, again over itself, and takes it
# off; nobody is asked anything. For CI: it refuses where the hub already is.
# <version>: what the program must say it is. HLDS_RUN: what runs a Windows
# program here, if something must (wine); HLDS_LOCAL and HLDS_MENU: the
# user's local AppData and Start menu's programs, where cygpath cannot say.
set -eu

setup=$1 version=$2 run=${HLDS_RUN:-}
local=${HLDS_LOCAL:-$(cygpath -u "$LOCALAPPDATA")}
programs=${HLDS_MENU:-$(cygpath -u "$APPDATA")/Microsoft/Windows/Start Menu/Programs}
app="$local/Programs/Half-Life DS"
menu="$programs/Half-Life DS Hub.lnk"
made="$local/hlds/hlds-convert"
# (MSYS2 would make folders of the setup's /SWITCHES.)
export MSYS2_ARG_CONV_EXCL='*'

fail() { echo "check-setup.sh: $*" >&2; exit 1; }
[ ! -e "$app" ] && [ ! -e "$made" ] || fail "the hub, or what it made, is already on this computer"
quiet="/VERYSILENT /SUPPRESSMSGBOXES /NORESTART"

works() {
    for file in hlds-convert-gui.exe hlds-convert.exe ptexconv.exe unins000.exe THIRD_PARTY_LICENSES; do
        [ -e "$app/$file" ] || fail "$1: no $file"
    done
    [ -e "$menu" ] || fail "$1: not in the Start menu"
    said=$($run "$app/hlds-convert-gui.exe" --version | tr -d '\r')
    echo "$said"
    case $said in
        "hlds-convert-gui $version"*) ;;
        *) fail "$1: it is not $version" ;;
    esac
    case $said in
        *"TLS: none"*) fail "$1: it can make no secure connection" ;;
        *"TLS: "*) ;;
        *) fail "$1: it does not say whether it can make a secure connection" ;;
    esac
}

$run "$setup" $quiet || fail "the setup failed ($?)"
works "installed"
# Over itself, as an update is: what only the version before had is gone, and
# what the player made is not.
mkdir -p "$made/cache"
echo made > "$made/cache/made"
echo old > "$app/old.dll"
$run "$setup" $quiet || fail "the setup failed over itself ($?)"
works "installed again"
[ ! -e "$app/old.dll" ] || fail "the version before left a library"
[ -e "$made/cache/made" ] || fail "an update deleted what was converted"

$run "$app/unins000.exe" $quiet || fail "the uninstaller failed ($?)"
# (It goes on from a copy of itself, to delete itself.)
n=0
while [ -e "$app" ] || [ -e "$menu" ]; do
    n=$((n + 1))
    [ $n -lt 60 ] || fail "still there after it was uninstalled: $(ls "$app" 2>/dev/null | tr '\n' ' ')"
    sleep 1
done
[ -e "$made/cache/made" ] || fail "uninstalled with nobody asked, it deleted what was converted"
rm -r "$made"
rmdir "$local/hlds" 2>/dev/null || true
echo "check-setup.sh: ok"
