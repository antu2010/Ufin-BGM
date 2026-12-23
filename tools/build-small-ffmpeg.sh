#!/usr/bin/env bash
# Builds a private, AAC-only FFmpeg for Ufin-BGM. Your shared install in $DEVKITPRO/portlibs is not touched.
# The patch drops the FFT tables above 2048 points (about 0.5 MB of the plugin's memory); AAC needs at most 512.
#   tools/build-small-ffmpeg.sh            then:   make clean && make package
set -euo pipefail
: "${DEVKITPRO:?set DEVKITPRO}" "${DEVKITPPC:?set DEVKITPPC}"
export WUT_ROOT="${WUT_ROOT:-$DEVKITPRO/wut}"
PREFIX="${1:-$HOME/ffmpeg-bgm}"
SRC="$PREFIX-src"
rm -rf "$SRC"
git clone --depth 1 https://github.com/GaryOderNichts/FFmpeg-wiiu.git "$SRC"
cd "$SRC"
sed -i 's|\[size/2\]$|[(size) <= 2048 ? (size)/2 : 1]|' libavcodec/fft.h
sed -i "s/nbits < 2 || nbits > 17)/nbits < 2 || nbits > 11)/" libavcodec/fft_template.c
grep -q '(size) <= 2048' libavcodec/fft.h && grep -q 'nbits > 11' libavcodec/fft_template.c || { echo "patch did not apply: FFmpeg-wiiu changed"; exit 1; }
sed -i -e "s|--prefix=\$DEVKITPRO/portlibs/ppc/|--prefix=$PREFIX|" \
       -e 's|--enable-decoder=[^ ]*|--enable-decoder=aac|' -e 's|--enable-demuxer=[^ ]*|--enable-demuxer=mov|' \
       -e '/--enable-bsf=/d' -e '/--enable-filter=/d' \
       -e 's|--disable-everything|--disable-everything --disable-network --disable-avdevice --disable-avfilter --disable-swscale|' \
       -e 's|-O3 -Ofast"|-O3 -Ofast -ffunction-sections -fdata-sections"|' configure-wiiu
grep -q -- "--prefix=$PREFIX" configure-wiiu || { echo "could not set the install folder: not building"; exit 1; }
sh ./configure-wiiu
make -j"$(nproc)"
make install
echo "Done. Now: make clean && make package   (add FFMPEG_DIR=$PREFIX if it is not ~/ffmpeg-bgm)"
