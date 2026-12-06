cmake_minimum_required(VERSION 3.22)
project(Noctis C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

if(NOT ANDROID)
    message(FATAL_ERROR
        "Noctis is an Android NDK project. Configure with the NDK toolchain file, e.g.:\n"
        "  cmake -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake "
        "-DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static ...")
endif()

# Plan Q11: arm64-v8a only. Plan Q35: API 29 floor.
if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Noctis is arm64-v8a only (got ANDROID_ABI=${ANDROID_ABI}).")
endif()

# Hard requirement (Stage 0 lesson): the C++ runtime must be linked statically.
# A DT_NEEDED on libc++_shared.so makes the load fail in games that do not
# ship that library — Bullet Force does not.
if(NOT ANDROID_STL STREQUAL "c++_static")
    message(FATAL_ERROR "ANDROID_STL must be c++_static (got '${ANDROID_STL}').")
endif()

option(NOCTIS_BUILD_BULLET_FORCE "Build the Bullet Force game module" OFF)

add_subdirectory(framework)
add_subdirectory(engines/unity)

if(NOCTIS_BUILD_BULLET_FORCE)
    add_subdirectory(games/bullet-force)
endif()
