#!/bin/sh
# fetch.sh <repository> <commit> <folder> [<folder of submodules>...]: that
# commit and nothing else, and its submodules in those folders, theirs alone
# too: a server may give up on packing a long history (HTTP 504). One that
# fails is asked again, later each time.
set -eu
again() {
    wait=20
    until "$@"; do
        [ "$wait" -le 160 ] || return 1
        echo "fetch.sh: failed, again in $wait s: $*" >&2
        sleep "$wait"
        wait=$((wait * 2))
    done
}
git init -q "$3"
cd "$3"
git remote add origin "$1"
again git fetch -q --depth 1 origin "$2"
git checkout -q FETCH_HEAD
shift 3
if [ $# -gt 0 ]; then
    again git submodule update --init --recursive --depth 1 -q -- "$@"
fi
