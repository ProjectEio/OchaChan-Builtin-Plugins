set -eu
export PATH=/usr/bin
export PATH="$(cygpath -u "$ANDROID_NDK_HOME")/toolchains/llvm/prebuilt/windows-x86_64/bin:/usr/bin:/mingw64/bin"
stage="$PWD/stage"
mkdir -p obj
cd obj
bash ../librempeg/configure --prefix="$stage" --enable-cross-compile \
  --target-os=android --arch=aarch64 --cc="clang --target=aarch64-linux-android34" \
  --ar=llvm-ar --nm=llvm-nm --ranlib=llvm-ranlib --strip=llvm-strip --host-cc="$(cygpath -u "$HOST_CLANG")" \
  --disable-everything --disable-autodetect --disable-network --disable-programs --disable-doc --disable-debug \
  --disable-avdevice --enable-static --disable-shared --enable-pic --enable-small \
  --enable-gpl --enable-version3 --enable-protocol=file --enable-demuxer=bink \
  --enable-decoder=bink2,binkaudio_dct,binkaudio_rdft
make -j"$1"
make install
