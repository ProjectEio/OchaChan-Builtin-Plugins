set -eu
export PATH=/usr/bin

stage="$PWD/stage"
export PATH="$(cygpath -u "$ANDROID_NDK_HOME")/toolchains/llvm/prebuilt/windows-x86_64/bin:/usr/bin"
ccache_bin="${OCHA_CCACHE:-}"
if [ -n "$ccache_bin" ]; then
 ccache_bin="$(cygpath -u "$ccache_bin" 2>/dev/null || printf '%s' "$ccache_bin")"
fi
prefix=""
if [ -n "$ccache_bin" ]; then prefix="$ccache_bin "; fi
export CC="${prefix}clang --target=aarch64-linux-android26"
export CXX="${prefix}clang++ --target=aarch64-linux-android26"
export LD=ld.lld AR=llvm-ar RANLIB=llvm-ranlib STRIP=llvm-strip NM=llvm-nm
mkdir -p "out-$1"; cd "out-$1"
case "$1" in
ffi)
 bash ../libffi/configure --host=aarch64-linux-android --build=x86_64-w64-mingw32 --prefix="$stage" --with-pic --disable-exec-static-tramp --disable-shared --disable-dependency-tracking --disable-builddir --disable-multi-os-directory --disable-structs --disable-raw-api --disable-docs
 make -j4
 make install
 ;;
ffmpeg)
 export PATH="$PATH:/mingw64/bin"
 bash ../ffmpeg/configure --prefix="$stage" --enable-cross-compile --target-os=android --arch=aarch64 \
  --cc="$CC" --ar=llvm-ar --nm=llvm-nm --ranlib=llvm-ranlib --strip=llvm-strip --host-cc="$(cygpath -u "$HOST_CLANG")" \
  --disable-everything --disable-autodetect --disable-network --disable-programs --disable-doc --disable-debug \
  --disable-avdevice --disable-avfilter --disable-swresample --disable-postproc \
  --enable-static --disable-shared --enable-pic --enable-small --enable-protocol=file --enable-demuxer=asf \
  --enable-parser=vc1 --enable-decoder=vc1,wmv3,wmv2,wmapro,wmav2
 make -j8
 make install
 ;;
esac
