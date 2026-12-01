#!/bin/sh
# Build the shared, LGPL movie and mod-audio decoders for the Mac app, for one
# architecture (arm64 or x86_64; cross-builds x86_64 on Apple Silicon and the
# reverse). The same decoders as tools/linux/build_ffmpeg.sh. The libraries are
# named @rpath/libavcodec.NN.dylib, so the app finds them in Contents/Frameworks.
set -eu
if [ "$#" -ne 4 ]; then
    echo "Usage: $0 FFmpeg-source build-folder install-folder arm64|x86_64" >&2
    exit 2
fi
source=$(cd "$1" && pwd)
mkdir -p -- "$2" "$3"
build=$(cd "$2" && pwd)
prefix=$(cd "$3" && pwd)
arch=$4
case "$arch" in arm64) ffarch=aarch64 ;; x86_64) ffarch=x86_64 ;; *) echo "arch: arm64 or x86_64" >&2; exit 2 ;; esac
min=${MACOSX_DEPLOYMENT_TARGET:-11.0}
cd "$build"

cross=
if [ "$(uname -m)" != "$arch" ]; then cross=--enable-cross-compile; fi

"$source/configure" --prefix=/usr --libdir=/usr/lib --install-name-dir=@rpath \
    --arch="$ffarch" --target-os=darwin $cross \
    --cc="clang -arch $arch" --extra-cflags="-arch $arch -mmacosx-version-min=$min" \
    --extra-ldflags="-arch $arch -mmacosx-version-min=$min" \
    --enable-shared --disable-static --disable-autodetect --disable-programs \
    --disable-doc --disable-debug --disable-avdevice --disable-avfilter --disable-network \
    --disable-x86asm --disable-everything --enable-avcodec --enable-avformat \
    --enable-avutil --enable-swscale --enable-swresample \
    --enable-decoder=bink,binkaudio_rdft,binkaudio_dct,vorbis,opus,flac,mp3,mp3float \
    --enable-decoder=pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le,pcm_u8 \
    --enable-demuxer=bink,ogg,flac,mp3,wav --enable-parser=vorbis,opus,flac,mpegaudio \
    --enable-protocol=file \
    "--extra-cflags=-ffile-prefix-map=$source/= -ffile-prefix-map=$build/="
make -j"${JOBS:-$(sysctl -n hw.ncpu)}"
make install DESTDIR="$prefix"
mkdir -p "$prefix/usr/share/ffmpeg"
cp "$source/COPYING.LGPLv2.1" "$prefix/usr/share/ffmpeg/copyright"
