# Cross-compilation helper for Android ARM64 (delegates to Android NDK toolchain)
if(NOT DEFINED ENV{ANDROID_NDK_HOME} AND NOT DEFINED ANDROID_NDK)
    message(FATAL_ERROR "Set ANDROID_NDK or environment variable ANDROID_NDK_HOME to use android-arm64.cmake")
endif()

if(NOT DEFINED ANDROID_NDK)
    set(ANDROID_NDK "$ENV{ANDROID_NDK_HOME}")
endif()

set(ANDROID_ABI "arm64-v8a" CACHE STRING "Android ABI")
set(ANDROID_PLATFORM "android-26" CACHE STRING "Android API level")
set(ANDROID_STL "c++_static" CACHE STRING "Android C++ STL")

include("${ANDROID_NDK}/build/cmake/android.toolchain.cmake")
