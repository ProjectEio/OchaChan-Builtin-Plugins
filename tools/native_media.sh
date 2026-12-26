set -eu
export PATH=/usr/bin
stage="$PWD/stage"
ccache_bin="${OCHA_CCACHE:-}"
if [ -n "$ccache_bin" ]; then
    ccache_bin="$(cygpath -u "$ccache_bin" 2>/dev/null || printf '%s' "$ccache_bin")"
fi
prefix=""
if [ -n "$ccache_bin" ]; then prefix="$ccache_bin "; fi
if [ "$1" = windows ]; then
    export PATH=/mingw64/bin:/usr/bin
    target=(--target-os=mingw32 --arch=x86_64 --disable-x86asm --cc="${prefix}gcc" --ar=ar --ranlib=ranlib --nm=nm --strip=strip)
else
    export PATH="$(cygpath -u "$ANDROID_NDK_HOME")/toolchains/llvm/prebuilt/windows-x86_64/bin:/usr/bin:/mingw64/bin"
    target=(--target-os=android --arch=aarch64 --cc="${prefix}clang --target=aarch64-linux-android34"
            --ar=llvm-ar --nm=llvm-nm --ranlib=llvm-ranlib --strip=llvm-strip --host-cc="$(cygpath -u "$HOST_CLANG")")
fi
mkdir -p out-ffmpeg
cd out-ffmpeg
bash ../ffmpeg/configure --prefix="$stage" --enable-cross-compile "${target[@]}" \
    --disable-everything --disable-autodetect --disable-network --disable-programs --disable-doc --disable-debug \
    --disable-avdevice --disable-avfilter --disable-postproc --enable-static --disable-shared --enable-pic --enable-small \
    --enable-protocol=file --enable-demuxer="${3:-bink,smacker,adx,hca,usm}" \
    --enable-parser="${4:-mpegvideo,adx}" \
    --enable-decoder="${5:-bink,binkaudio_dct,binkaudio_rdft,smacker,smackaud,pcm_s16le,pcm_u8,adpcm_adx,hca,mpeg1video,mpeg2video}"
make -j"${2:-8}"
make install
