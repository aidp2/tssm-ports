#!/bin/sh
# Build the shared, LGPL movie and mod-audio decoders used by the Linux zip.
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 FFmpeg-source build-folder install-folder" >&2
    exit 2
fi
source=$(cd "$1" && pwd)
mkdir -p -- "$2" "$3"
build=$(cd "$2" && pwd)
prefix=$(cd "$3" && pwd)
cd "$build"

"$source/configure" --prefix=/usr --libdir=/usr/lib \
    --enable-shared --disable-static --disable-autodetect --disable-programs \
    --disable-doc --disable-debug --disable-avdevice --disable-avfilter --disable-network \
    --disable-x86asm --disable-everything --enable-avcodec --enable-avformat \
    --enable-avutil --enable-swscale --enable-swresample \
    --enable-decoder=bink,binkaudio_rdft,binkaudio_dct,vorbis,opus,flac,mp3,mp3float \
    --enable-decoder=pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le,pcm_u8 \
    --enable-demuxer=bink,ogg,flac,mp3,wav --enable-parser=vorbis,opus,flac,mpegaudio \
    --enable-protocol=file \
    "--extra-cflags=-ffile-prefix-map=$source/= -ffile-prefix-map=$build/="
make -j"${JOBS:-$(getconf _NPROCESSORS_ONLN)}"
make install DESTDIR="$prefix"
mkdir -p "$prefix/usr/share/ffmpeg"
cp "$source/COPYING.LGPLv2.1" "$prefix/usr/share/ffmpeg/copyright"
