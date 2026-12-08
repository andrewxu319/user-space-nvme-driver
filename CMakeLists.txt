cmake_minimum_required(VERSION 3.19)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CMAKE_CXX_COMPILER "clang++" CACHE STRING "C++ compiler" FORCE)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(CMAKE_CXX_COMPILER "g++" CACHE STRING "C++ compiler" FORCE)
endif()

Project(UserSpaceNVMeDriver LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)

find_package(PkgConfig REQUIRED)

set(MESON_PKG_DIR "{CMAKE_SOURCE_DIR}/lib/libvfn/install/${CMAKE_BUILD_TYPE}")

set(ENV{PKG_CONFIG_PATH} "${MESON_PKG_DIR}:$ENV{PKG_CONFIG_PATH}")

pkg_check_modules(libvfn REQUIRED IMPORTED_TARGET libvfn)

add_subdirectory(src)
add_subdirectory(tests)
