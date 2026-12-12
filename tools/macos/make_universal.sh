#!/bin/sh
# Join the arm64 and x86_64 builds into one universal program and FFmpeg set:
#   make_universal.sh ARM64-BUILD X86_64-BUILD ARM64-FFMPEG-LIB X86_64-FFMPEG-LIB OUT
# OUT/tssm and OUT/lib/*.dylib are then what tools/macos/package.sh takes.
set -eu
if [ "$#" -ne 5 ]; then
    echo "Usage: $0 arm64-build x86_64-build arm64-ffmpeg-lib x86_64-ffmpeg-lib out" >&2
    exit 2
fi
mkdir -p "$5/lib"
lipo -create "$1/tssm" "$2/tssm" -output "$5/tssm"
if [ -x "$1/tssm-update" ] || [ -x "$2/tssm-update" ]; then
    lipo -create "$1/tssm-update" "$2/tssm-update" -output "$5/tssm-update"
fi
for l in libavcodec.63 libavformat.63 libavutil.61 libswresample.7 libswscale.10; do
    lipo -create "$3/$l.dylib" "$4/$l.dylib" -output "$5/lib/$l.dylib"
done
lipo -info "$5/tssm"
