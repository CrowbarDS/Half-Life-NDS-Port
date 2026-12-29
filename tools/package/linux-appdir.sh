#!/bin/sh
# usage: linux-appdir.sh <arch> <qt dir> <gui program> <ptexconv> <AppDir> <AppImage out>
#
# The converter's window with everything it needs beside it (its Qt, the
# system libraries few systems are sure to have, ptexconv), in an AppDir:
# linuxdeploy's, the AppImage is made from. linux-packages.sh then makes the
# other Linux downloads from the same folder. <arch>: x86_64 or aarch64.
set -eu

arch=$1 qt=$2 gui=$3 ptexconv=$4 appdir=$5 appimage=$6
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

base=https://github.com/linuxdeploy
curl -fsSL -o "$work/linuxdeploy" "$base/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-$arch.AppImage"
curl -fsSL -o "$work/linuxdeploy-plugin-qt" \
    "$base/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-$arch.AppImage"
chmod +x "$work/linuxdeploy" "$work/linuxdeploy-plugin-qt"

mkdir -p "$appdir/usr/bin"
cp "$ptexconv" "$appdir/usr/bin/"
cp "$here/hlds-convert-gui.desktop" "$work/"
python3 "$here/icon.py" "$root/Logo.bmp" "$work/hlds-convert-gui.png"
# (The offscreen platform too: what the packages are checked with, no screen.)
export QMAKE="$qt/bin/qmake" LD_LIBRARY_PATH="$qt/lib" PATH="$work:$PATH" EXTRA_PLATFORM_PLUGINS=libqoffscreen.so
"$work/linuxdeploy" --appdir "$appdir" -e "$gui" -d "$work/hlds-convert-gui.desktop" -i "$work/hlds-convert-gui.png" \
    --plugin qt

# (The hub looks for new versions, and at who is online: over HTTPS alone.)
[ -e "$appdir/usr/plugins/tls/libqopensslbackend.so" ] ||
    { echo "linux-appdir.sh: Qt's OpenSSL plugin is not in the AppDir" >&2; exit 1; }

# The licences: ours, and those of each system library it took along. Qt's
# own (from the Qt installer, not a package) are in THIRD_PARTY_LICENSES;
# the ICU that Qt brings is under its own licence, as Ubuntu's ICU package
# gives it. Anything else no package owns is a library nobody has looked at.
cp "$root/THIRD_PARTY_LICENSES" "$root/LICENSE-HALF-LIFE-SDK" "$appdir/"
owners=$work/owners
: > "$owners"
icu=no
for lib in $(find "$appdir/usr/lib" "$appdir/usr/plugins" -name '*.so*' -type f 2>/dev/null); do
    name=$(basename "$lib")
    if owner=$(dpkg -S "$name" 2>/dev/null | head -1 | cut -d: -f1) && [ -n "$owner" ]; then
        echo "$owner" >> "$owners"
        continue
    fi
    case $lib in
        "$appdir"/usr/plugins/*) continue ;; # (Qt's plugins)
    esac
    case $name in
        libQt6*|libQt5*) ;;
        libicu*) icu=yes ;;
        *) echo "linux-appdir.sh: $name is bundled, but no package owns it: whose licence is it?" >&2; exit 1 ;;
    esac
done
sort -u "$owners" | while read -r pkg; do
    printf '\n--- %s, bundled in this package\n\n' "$pkg" >> "$appdir/THIRD_PARTY_LICENSES"
    cat "/usr/share/doc/$pkg/copyright" >> "$appdir/THIRD_PARTY_LICENSES"
done
if [ "$icu" = yes ]; then
    copyright=$(ls /usr/share/doc/libicu*/copyright 2>/dev/null | head -1)
    [ -n "$copyright" ] || { echo "linux-appdir.sh: ICU is bundled, and its licence was not found" >&2; exit 1; }
    printf '\n--- ICU, bundled with Qt (Unicode-3.0)\n\n' >> "$appdir/THIRD_PARTY_LICENSES"
    cat "$copyright" >> "$appdir/THIRD_PARTY_LICENSES"
fi

"$work/linuxdeploy" --appdir "$appdir" --output appimage
mv ./*.AppImage "$appimage"
