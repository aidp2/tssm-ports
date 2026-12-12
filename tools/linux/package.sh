#!/bin/sh
# Make the Linux archive: package.sh BUILD-DIR FFMPEG-LIB-DIR NAME   (needs patchelf, strip)
set -eu
if [ "$#" -ne 3 ]; then echo "Usage: $0 build-folder ffmpeg-lib-folder archive-name" >&2; exit 2; fi
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
root=$(CDPATH= cd -- "$here/../.." && pwd -P)
build=$(CDPATH= cd -- "$1" && pwd -P)
ffl=$(CDPATH= cd -- "$2" && pwd -P)
name=$3
out="$build/$name"
rm -rf -- "$out"
mkdir -p -- "$out/lib" "$out/licenses"
# An updater test build (CMake TSSM_DESKTOP_UPDATE_TEST) is never a release: it holds the
# local test server's switches and the test signing key (src/SB/Core/pc/iUpdateSign.cpp).
# TSSM_PACKAGE_UPDATER_TEST=1 packages one for tools/desktop/update_e2e.py alone.
test_key=' 70 51 d8 08 49 b1 f3 68 ee 5c 3f 17 7d 00 9e 4a 57 fd d9 16 a7 25 02 1f e9 3a 05 07 53 b4 f5 64'
if grep -aq -e TSSM_UPDATE_TEST_SERVER -e TSSM_UPDATE_TEST_AUTO "$build/tssm" ||
   od -An -v -tx1 "$build/tssm" | tr -s ' \n' '  ' | grep -q "$test_key"; then
    if [ "${TSSM_PACKAGE_UPDATER_TEST:-}" != 1 ]; then
        echo "$0: tssm is an updater test build (TSSM_DESKTOP_UPDATE_TEST), never a release" >&2
        exit 1
    fi
    echo "note: an updater test build, packaged for update_e2e.py only" >&2
fi
install -m 755 "$build/tssm" "$out/tssm"
strip --strip-unneeded "$out/tssm"
install -m 755 "$here/run.sh" "$out/run.sh"
if [ -x "$build/tssm-update" ]; then
    # The updater compares the package name's version with the program's own: they
    # must be the same (docs/DESKTOP-UPDATES.md).
    version=$(printf '%s\n' "$name" | sed -n 's/^TSSM-Dehydrated-\([0-9][0-9.]*[0-9]\)-Linux-x86_64$/\1/p')
    if [ -z "$version" ]; then
        echo "$0: with the updater the name must be TSSM-Dehydrated-<version>-Linux-x86_64" >&2; exit 1
    fi
    # Its end: the bytes before it can belong to the constant before it.
    if ! tr '\0' '\n' < "$build/tssm" | grep -aq "TSSM desktop update version $(printf '%s' "$version" | sed 's/\./\\./g')\$"; then
        echo "$0: tssm is not version $version, as the name says (configure with -DTSSM_PC_VERSION=$version)" >&2
        exit 1
    fi
    install -m 755 "$build/tssm-update" "$out/tssm-update"
    strip --strip-unneeded "$out/tssm-update"
    install -m 644 "$root/tools/desktop/tssm-update-package" "$out/"
fi
# RecompLauncher reads it beside the program (docs/RECOMPLAUNCHER.md).
install -m 644 "$root/recomplauncher.json" "$out/recomplauncher.json"
for l in libavcodec.so.63 libavformat.so.63 libavutil.so.61 libswresample.so.7 libswscale.so.10; do
    cp -L "$ffl/$l" "$out/lib/$l"
    chmod 755 "$out/lib/$l"
    strip --strip-unneeded "$out/lib/$l"
    patchelf --set-rpath '$ORIGIN' "$out/lib/$l"
done
install -m 644 "$root/docs/LINUX.md" "$out/README.txt"
# the co-op guides, which the Co-op tab names
install -m 644 "$root/docs/HOSTING.txt" "$root/docs/JOINING.txt" "$root/docs/LAN.txt" "$out/"
install -m 644 "$here/LEGAL-NOTICE.md" "$here/THIRD-PARTY-NOTICES.txt" "$out/"
install -m 644 "$here"/licenses/* "$out/licenses/"
# Never a private signing key: tools/update-signing/tssm_sign.cpp starts one with this line
# (split here, so that this file does not hold it).
if grep -rqF "TSSM Dehydrated update signing key (PRIV""ATE" "$out"; then
    echo "$0: a private signing key is among the package's files: it never goes in a package" >&2
    exit 1
fi
# Regular files only: an updater takes no links (docs/DESKTOP-UPDATES.md).
if [ -n "$(find "$out" -type l)" ] || [ -n "$(find "$out" -type f -links +1)" ]; then
    echo "$0: $out holds a link; a package has regular files only" >&2
    exit 1
fi
# fixed order, owner and time: the same input makes the same archive. The file time is
# SOURCE_DATE_EPOCH if set, else the date of the code's last commit.
stamp=${SOURCE_DATE_EPOCH:-$(git -C "$root" log -1 --format=%ct 2>/dev/null || true)}
if [ -z "$stamp" ]; then echo "$0: no git history here; set SOURCE_DATE_EPOCH" >&2; exit 1; fi
cd "$build"
find "$name" -print | LC_ALL=C sort > "$build/$name.list"
tar --no-recursion --owner=0 --group=0 --numeric-owner --mtime="@$stamp" \
    -T "$build/$name.list" -cf - | gzip -9n > "$build/$name.tar.gz"
rm -f "$build/$name.list"
echo "$build/$name.tar.gz"
