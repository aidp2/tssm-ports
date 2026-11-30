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
install -m 755 "$build/tssm" "$out/tssm"
strip --strip-unneeded "$out/tssm"
install -m 755 "$here/run.sh" "$out/run.sh"
for l in libavcodec.so.63 libavformat.so.63 libavutil.so.61 libswresample.so.7 libswscale.so.10; do
    cp -L "$ffl/$l" "$out/lib/$l"
    chmod 755 "$out/lib/$l"
    strip --strip-unneeded "$out/lib/$l"
    patchelf --set-rpath '$ORIGIN' "$out/lib/$l"
done
install -m 644 "$root/docs/LINUX.md" "$out/README.txt"
install -m 644 "$here/LEGAL-NOTICE.md" "$here/THIRD-PARTY-NOTICES.txt" "$out/"
install -m 644 "$here"/licenses/* "$out/licenses/"
# fixed order, owner and time: the same input makes the same archive
cd "$build"
find "$name" -print | LC_ALL=C sort > "$build/$name.list"
tar --no-recursion --owner=0 --group=0 --numeric-owner --mtime='2026-11-30 00:00:00 UTC' \
    -T "$build/$name.list" -cf - | gzip -9n > "$build/$name.tar.gz"
rm -f "$build/$name.list"
echo "$build/$name.tar.gz"
