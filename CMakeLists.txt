# kobento-tap — Taps (real-world data providers) for RemoteCompose documents.
#
#   cmake -S . -B build -G Ninja && cmake --build build
#
# Builds the TapForth VM and Tap host (tapcore), the tools (tapc, taprun), the tests, and —
# when ../kobento-libs is next to this checkout — kobento-tap-player on the rcplayer runtime.
# To reuse an existing Skia download, point FetchContent at it, e.g.
#   -DFETCHCONTENT_SOURCE_DIR_SKIA=../kobento-desktop/build/_deps/skia-src

cmake_minimum_required(VERSION 3.20)
project(KobentoTap LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 17)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(CURL REQUIRED)

# ── tapcore: VM + host + syscalls ───────────────────────────────────────
add_library(tapcore STATIC
    src/json/json.cpp
    src/vm/tapforth.cpp
    src/host/tap_host.cpp
    src/host/sys_core.cpp
    src/host/sys_net.cpp
)
if(APPLE)
    target_sources(tapcore PRIVATE src/host/sys_mac.mm)
    set_source_files_properties(src/host/sys_mac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(tapcore PUBLIC "-framework Foundation" "-framework IOKit" "-framework CoreWLAN")
else()
    message(FATAL_ERROR "kobento-tap: only the macOS system syscalls exist so far (src/host/sys_mac.mm)")
endif()
target_include_directories(tapcore PUBLIC src)
target_link_libraries(tapcore PUBLIC CURL::libcurl)
target_compile_options(tapcore PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_executable(tapc tools/tapc.cpp)
target_link_libraries(tapc PRIVATE tapcore)
add_executable(taprun tools/taprun.cpp)
target_link_libraries(taprun PRIVATE tapcore)

enable_testing()
add_executable(tap_tests tests/tap_tests.cpp)
target_link_libraries(tap_tests PRIVATE tapcore)
add_test(NAME tap_tests COMMAND tap_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

# ── kobento-tap-player on rcplayer (kobento-libs) ──────────────────────
set(KOBENTO_LIBS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../kobento-libs" CACHE PATH "kobento-libs checkout")
option(KOBENTO_TAP_PLAYER "Build kobento-tap-player (needs kobento-libs; fetches Skia)" ON)
if(KOBENTO_TAP_PLAYER AND EXISTS "${KOBENTO_LIBS_DIR}/CMakeLists.txt")
    set(RCX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${KOBENTO_LIBS_DIR}" kobento-libs)
    add_executable(kobento-tap-player player/main.cpp)
    target_link_libraries(kobento-tap-player PRIVATE rcplayer tapcore)
elseif(KOBENTO_TAP_PLAYER)
    message(WARNING "kobento-libs not found at ${KOBENTO_LIBS_DIR}: kobento-tap-player is not built")
endif()
