#!/bin/bash
# release_linux.sh <LLVM folder> [version] [lists folder]: builds the native Linux version and packs it as release.bat packs the Windows
# one, into Gunvalkyrie-XBERecomp-Linux-Native.tar.gz. No game files are needed to build it, and neither they nor the game's code
# are in it: each player's PC builds that from its own copy on the first start.
#
# <LLVM folder> has the bin/clang and bin/lld that build it there, which must run on any distribution: the ones from
# LLVM's own releases (https://github.com/llvm/llvm-project/releases, LLVM-<version>-Linux-X64.tar.xz) do, a
# distribution's need its libraries.
#
# [lists folder] has the shaders.list and pipelines.list to ship (out/build/linux if not given), which play fills in and
# the Windows build shares: with them a first start makes the shaders and pipelines ahead instead of during play.
set -e
cd "$(dirname "$0")"
LLVM=$(realpath "${1:?the LLVM folder}")
VERSION=${2:-$(tr -d '\r\n ' < version.txt)}
LISTS=$(realpath "${3:-out/build/linux}")
NAME=Gunvalkyrie
OUT=out/build/linux
PACK=out/linux-release/$NAME
for f in clang lld; do
    [ -e "$LLVM/bin/$f" ] || { echo "$LLVM/bin/$f is missing"; exit 1; }
    if ldd "$LLVM/bin/$f" | grep -qE 'libLLVM|libclang'; then echo "$LLVM/bin/$f needs its distribution's LLVM libraries"; exit 1; fi
done
[ -e "$LLVM/bin/ld.lld" ] || ln -s lld "$LLVM/bin/ld.lld"

cmake --preset linux -DXBE_LINUX_TOOLCHAIN="$LLVM" > /dev/null
cmake --build --preset linux

rm -rf "$PACK"
mkdir -p "$PACK/assets"
cp "$OUT/$NAME" "$PACK/"
# the debug lines go, the names stay: the game's code finds the runtime by them, and a crash log reads
strip --strip-debug "$PACK/$NAME"
cp -r "$OUT/lib" "$OUT/compiler" fonts art README.md LICENSE sdk/THIRD_PARTY.txt "$PACK/"
rm -rf "$PACK/compiler/work" "$PACK/art/blender"
strip "$PACK/compiler/clang" "$PACK/compiler/ld.lld" "$PACK/compiler/xbe_recomp"
# ld.lld names libxml2.so.2, which it reads Windows manifests with and newer distributions no longer have: an empty one
# with the same names, in the folder it looks in first
if ldd "$LLVM/bin/ld.lld" | grep -q 'libxml2\.so\.2'; then
    stub=$(mktemp -d)
    nm -D "$LLVM/bin/ld.lld" | sed -nE 's/.* U (xml[A-Za-z0-9_]+)(@(LIBXML2_[0-9.]+))?$/\1 \3/p' | sort -u > "$stub/names"
    awk '{print "void* " $1 "[1];"}' "$stub/names" > "$stub/stub.c"
    awk '$2 {v[$2] = v[$2] " " $1 ";"} END {for (k in v) print k " {global:" v[k] "};"}' "$stub/names" > "$stub/versions"
    clang -shared -nostdlib -fPIC -fuse-ld=lld -Wl,-soname,libxml2.so.2 -Wl,--version-script="$stub/versions" "$stub/stub.c" \
        -o "$PACK/lib/libxml2.so.2"
    rm -r "$stub"
    patchelf --set-rpath '$ORIGIN/../lib' "$PACK/compiler/ld.lld"
fi
echo "$VERSION" > "$PACK/version.txt"
for f in shaders.list pipelines.list; do
    if [ -s "$LISTS/$f" ]; then cp "$LISTS/$f" "$PACK/"; chmod 644 "$PACK/$f"
    else echo "warning: no $f in $LISTS: each player's first start makes that during play"; fi
done

# what the oldest distributions it is for have (Ubuntu 22.04, Debian 12): a newer version needed here comes from the
# build machine and goes to runtime/platform/linux/old_glibc.cpp
for f in "$NAME" compiler/clang compiler/ld.lld compiler/xbe_recomp lib/libdxcompiler.so; do
    for most in GLIBC_2.35 GLIBCXX_3.4.30; do
        needs=$(objdump -T "$PACK/$f" | grep -oE "\b${most%%_*}_[0-9.]+" | sort -Vu | tail -1)
        if [ "$(printf '%s\n' "$needs" $most | sort -V | tail -1)" != $most ]; then
            echo "$f needs $needs, newer than $most:"; objdump -T "$PACK/$f" | grep "$needs"; exit 1
        fi
    done
done
if find "$PACK" \( -iname '*.xbe' -o -iname '*.iso' -o -name 'x86_recomp*' -o -name "$NAME.so" \) | grep .; then
    echo "game files in the package"; exit 1
fi
tar -C out/linux-release -czf "$NAME-XBERecomp-Linux-Native.tar.gz" "$NAME"
echo
echo "  $NAME-XBERecomp-Linux-Native.tar.gz is ready ($(du -h "$NAME-XBERecomp-Linux-Native.tar.gz" | cut -f1)): no game files or game code are in it."
