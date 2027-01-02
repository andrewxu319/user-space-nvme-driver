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
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# google test
include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/03597a01ee50ed33e9dfd640b249b4be3799d395.zip
)
FetchContent_MakeAvailable(googletest)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(EMIT_ASM_DEFAULT ON)
    set(SANITIZER_DEFAULT ON)
    set(LTO_DEFAULT OFF)
    add_compile_options($<$<CONFIG:Debug>:-gsplit-dwarf>) # split dwarf data to speed up compilation
else()
    set(EMIT_ASM_DEFAULT OFF)
    set(SANITIZER_DEFAULT OFF)
    set(LTO_DEFAULT ON)
endif()

option(EMIT_ASM "Emit assembly" %{EMIT_ASM_DEFAULT})
if(EMIT_ASM)
    add_compile_options(-save-temps=obj -gdwarf-4 -masm=intel -fno-asynchronous-unwind-tables)
    # make disassembly explorer see the correct directory
    set(asm_dir ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/nvme_driver.dir)
    file(MAKE_DIRECTORY ${asm_dir})
    file(CREATE_LINK . ${asm_dir}/src SYMBOLIC)
endif()

option(ENABLE_SANITIZERS "Enable ASan and UBSan" %{SANITIZER_DEFAULT})
if(ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        set(SANITIZER_FLAGS
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
        )
        add_compile_options(${SANITIZER_FLAGS} -g)
        add_link_options(${SANITIZER_FLAGS})
        message("Using ASan and UBSan")
    else()
        message(WARNING "ASan and UBSan not supported by compiler.")
    endif()
endif()

# https://stackoverflow.com/questions/31355692/how-do-i-enable-link-time-optimization-lto-with-cmake
option(ENABLE_LTO "Enable link-time optimization" %{LTO_DEFAULT})
if(ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT ipo_supported OUTPUT error)
    if(ipo_supported)
        message(STATUS "Using LTO / IPO")
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
endif()

find_package(PkgConfig REQUIRED)

set(MESON_PKG_DIR "{CMAKE_SOURCE_DIR}/lib/libvfn/install/${CMAKE_BUILD_TYPE}")

set(ENV{PKG_CONFIG_PATH} "${MESON_PKG_DIR}:$ENV{PKG_CONFIG_PATH}")

pkg_check_modules(libvfn REQUIRED IMPORTED_TARGET libvfn)

add_subdirectory(src)
add_subdirectory(tests)
