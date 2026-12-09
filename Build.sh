#!/bin/bash
export ANDROID_NDK=/path/to/android-ndk-r25c
export TOOLCHAIN=$ANDROID_NDK/build/cmake/android.toolchain.cmake
mkdir -p build && cd build
cmake .. \
  -DCMAKE_TOOLCHAIN_FILE=$TOOLCHAIN \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-29 \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
# output: build/libmestro_lol.so
