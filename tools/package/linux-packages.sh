#!/bin/sh
# usage: linux-packages.sh <arch> <AppDir> <command line program> <dist folder>
#
# The Linux downloads besides the AppImage, all from linux-appdir.sh's
# AppDir (Qt and the rest beside the program, nothing taken from the system
# but what every desktop has: linux-depends.txt):
#   hlds-convert-linux-<arch>.tar.gz       a folder to unpack and run from
#   hlds-convert-linux-<arch>.deb          Debian, Ubuntu, Mint...: /opt/hlds-convert
#   hlds-convert-linux-<arch>.pkg.tar.zst  Arch, Manjaro...: the same (arch/PKGBUILD)
# <arch>: x86_64 or aarch64. HLDS_MAINTAINER names who made the packages.
set -eu

arch=$1 appdir=$2 cli=$3 dist=$4
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
case $arch in
    x86_64) debarch=amd64 name=linux-x86_64 ;;
    aarch64) debarch=arm64 name=linux-arm64 ;;
    *) echo "linux-packages.sh: no such arch: $arch" >&2; exit 2 ;;
esac
version=$("$cli" --version | cut -d' ' -f2)
maintainer=${HLDS_MAINTAINER:-CrowbarDS <https://github.com/CrowbarDS/Half-Life-NDS-Port>}
mkdir -p "$dist"
dist=$(cd "$dist" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# --- the folder: the AppDir, the command line beside the window, and a link
# to each at the top (the libraries are found from the program's own place,
# so they run from wherever the folder is unpacked).
tree=$work/hlds-convert-$name
cp -a "$appdir" "$tree"
cp "$cli" "$tree/usr/bin/hlds-convert"
cp "$root/LICENSE" "$tree/"
ln -s usr/bin/hlds-convert-gui "$tree/hlds-convert-gui"
ln -s usr/bin/hlds-convert "$tree/hlds-convert"
tar -C "$work" -czf "$dist/hlds-convert-$name.tar.gz" "hlds-convert-$name"

# --- what it needs of the system: every library its programs ask for that it
# does not carry, as each system's packages name it.
needed=$work/needed
: > "$needed"
for file in $(find "$tree" -type f); do
    if objdump -p "$file" > "$work/one" 2>/dev/null; then
        sed -n 's/^ *NEEDED *//p' "$work/one" >> "$needed"
    fi
done
deb_depends="" arch_depends="" unknown=""
for soname in $(sort -u "$needed"); do
    [ -n "$(find "$tree" -name "$soname" | head -1)" ] && continue
    line=$(awk -F'\t' -v s="$soname" '$1 == s' "$here/linux-depends.txt")
    if [ -z "$line" ]; then
        unknown="$unknown $soname"
        continue
    fi
    deb=$(printf '%s' "$line" | cut -f2) pkg=$(printf '%s' "$line" | cut -f3)
    [ "$deb" = "-" ] || deb_depends="$deb_depends
$deb"
    [ "$pkg" = "-" ] || arch_depends="$arch_depends
$pkg"
done
# (Qt opens OpenSSL when it first needs it, and no program asks for it by
# name. It is the system's, not carried: it gets the system's fixes. And the
# certificates it goes by.)
[ -z "$(find "$tree" -name 'libssl*' -o -name 'libcrypto*')" ] ||
    { echo "linux-packages.sh: OpenSSL is bundled: it must be the system's" >&2; exit 1; }
deb_depends="$deb_depends
libssl3t64 | libssl3
ca-certificates"
arch_depends="$arch_depends
openssl
ca-certificates"
# (The newest C library version any of its programs asks for. "|| true": not
# every file is a program, and set -e would end the loop at the first.)
if [ -n "$unknown" ]; then
    echo "linux-packages.sh: asked for and not carried:$unknown; say which packages have them in linux-depends.txt" >&2
    exit 1
fi
glibc=$(for file in $(find "$tree" -type f); do objdump -T "$file" 2>/dev/null || true; done |
    sed -n 's/.*GLIBC_\([0-9][0-9.]*\).*/\1/p' | sort -t. -k1,1n -k2,2n -k3,3n | tail -1)
[ -n "$glibc" ] || { echo "linux-packages.sh: no C library version found in the programs" >&2; exit 1; }
deb_depends=$(printf '%s\n' "libc6 (>= $glibc)" "$deb_depends" | sed '/^$/d' | sort -u | paste -sd, - | sed 's/,/, /g')
arch_depends=$(printf '%s\n' "glibc" "$arch_depends" | sed '/^$/d' | sort -u | paste -sd' ' -)

# --- the Debian package: the folder in /opt, the programs on the PATH, the
# window among the system's applications.
pkg=$work/deb
mkdir -p "$pkg/DEBIAN" "$pkg/opt" "$pkg/usr/bin" "$pkg/usr/share/applications" "$pkg/usr/share/doc/hlds-convert"
cp -a "$tree" "$pkg/opt/hlds-convert"
rm "$pkg/opt/hlds-convert/hlds-convert-gui" "$pkg/opt/hlds-convert/hlds-convert"
ln -s /opt/hlds-convert/usr/bin/hlds-convert-gui "$pkg/usr/bin/hlds-convert-gui"
ln -s /opt/hlds-convert/usr/bin/hlds-convert "$pkg/usr/bin/hlds-convert"
cp "$here/hlds-convert-gui.desktop" "$pkg/usr/share/applications/"
cp -r "$appdir/usr/share/icons" "$pkg/usr/share/"
cat "$root/LICENSE" "$appdir/THIRD_PARTY_LICENSES" "$root/LICENSE-HALF-LIFE-SDK" > "$pkg/usr/share/doc/hlds-convert/copyright"
cat > "$pkg/DEBIAN/control" <<EOF
Package: hlds-convert
Version: $(python3 "$here/pkgversion.py" "$version" deb)
Architecture: $debarch
Maintainer: $maintainer
Installed-Size: $(du -sk "$pkg" | cut -f1)
Depends: $deb_depends
Section: utils
Priority: optional
Homepage: https://github.com/CrowbarDS/Half-Life-NDS-Port
Description: Half-Life DS installer
 Puts the player's own copy of Half-Life on a Nintendo DS or DSi SD card,
 converted for the Half-Life DS port. Comes with its own Qt; the window is
 hlds-convert-gui, the command line hlds-convert.
EOF
dpkg-deb --root-owner-group -Zxz --build "$pkg" "$dist/hlds-convert-$name.deb" >/dev/null

# --- the Arch package: makepkg on arch/PKGBUILD, given the folder made above
# (the name its source line says), depending on what the folder does not carry.
apkg=$work/arch
mkdir -p "$apkg/home"
cp "$here/arch/PKGBUILD" "$apkg/"
cp "$dist/hlds-convert-$name.tar.gz" "$apkg/hlds-convert-$name.tar.gz"
{ cat /etc/makepkg.conf 2>/dev/null || true; } > "$apkg/makepkg.conf"
cat >> "$apkg/makepkg.conf" <<EOF
CARCH=$arch
PACKAGER="$maintainer"
PKGEXT=.pkg.tar.zst
PKGDEST=$apkg/out
SRCDEST=$apkg
BUILDDIR=$apkg/build
OPTIONS=(!strip !debug !lto)
EOF
mkdir -p "$apkg/out"
(
    cd "$apkg"
    HLDS_PKGVER=$(python3 "$here/pkgversion.py" "$version" arch) HLDS_DEPENDS="$arch_depends" \
        makepkg --config "$apkg/makepkg.conf" -d --skipinteg --noconfirm --nocheck >/dev/null
)
mv "$apkg"/out/*.pkg.tar.zst "$dist/hlds-convert-$name.pkg.tar.zst"
echo "linux-packages.sh: $name done (deb depends: $deb_depends; arch depends: $arch_depends)"
