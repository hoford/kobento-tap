# kobento-tap — Taps (real-world data providers) for RemoteCompose documents.
#
#   cmake -S . -B build -G Ninja && cmake --build build
#
# Builds the TapForth VM and Tap host (tapcore), the tools (tapc, taprun), the tests, and —
# when ../kobento-libs is next to this checkout — kobento-tap-player on the rcplayer runtime.
# To reuse an existing Skia download, point FetchContent at it, e.g.
#   -DFETCHCONTENT_SOURCE_DIR_SKIA=../kobento-desktop/build/_deps/skia-src

cmake_minimum_required(VERSION 3.20)
project(KobentoTap LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJCXX)
endif()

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
    src/vm/fdlibm.cpp
    src/host/tap_host.cpp
    src/host/services.cpp
    src/host/text.cpp
    src/host/fixtures.cpp
    src/host/conform.cpp
    src/host/sys_core.cpp
    src/host/sys_net.cpp
    src/host/sys_storage.cpp
    src/host/sys_compute.cpp
    src/host/sys_google.cpp
    src/host/sys_keyed.cpp
    src/host/sys_media.cpp
    src/host/sys_system.cpp
)
if(APPLE)
    target_sources(tapcore PRIVATE src/host/sys_mac.mm)
    set_source_files_properties(src/host/sys_mac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(tapcore PUBLIC "-framework Foundation" "-framework IOKit" "-framework CoreWLAN")
else()
    # No native system readings yet off macOS: Taps that need system.* do not load there.
    target_sources(tapcore PRIVATE src/host/sys_none.cpp)
endif()
target_include_directories(tapcore PUBLIC src)
target_link_libraries(tapcore PUBLIC CURL::libcurl)
# -ffp-contract=off: no fused multiply-add. Java never fuses, and a fused a*b+c rounds once
# instead of twice, so it would change results (FFT, statistics) in the last bit.
target_compile_options(tapcore PRIVATE -Wall -Wextra -Wno-unused-parameter -ffp-contract=off)

add_executable(tapc tools/tapc.cpp)
target_link_libraries(tapc PRIVATE tapcore)
add_executable(taprun tools/taprun.cpp)
target_link_libraries(taprun PRIVATE tapcore)

enable_testing()
add_executable(tap_tests tests/tap_tests.cpp)
target_link_libraries(tap_tests PRIVATE tapcore)
add_test(NAME tap_tests COMMAND tap_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
# The shared conformance cases: the Java port runs the same ones (conformance/run.sh).
file(GLOB CONFORM_CASES LIST_DIRECTORIES true ${CMAKE_CURRENT_SOURCE_DIR}/conformance/cases/*)
add_test(NAME conformance COMMAND tapc conform ${CONFORM_CASES} WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

# ── kobento-tap-player on rcplayer (kobento-libs) ──────────────────────
set(KOBENTO_LIBS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../kobento-libs" CACHE PATH "kobento-libs checkout")
option(KOBENTO_TAP_PLAYER "Build kobento-tap-player (needs kobento-libs; fetches Skia)" ON)
if(KOBENTO_TAP_PLAYER AND EXISTS "${KOBENTO_LIBS_DIR}/CMakeLists.txt")
    set(RCX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${KOBENTO_LIBS_DIR}" kobento-libs)
    add_executable(kobento-tap-player player/main.cpp)
    target_link_libraries(kobento-tap-player PRIVATE rcplayer tapcore)
    # The Taps in a RemoteCompose document, evaluated by rccore (no renderer).
    add_executable(tap_rc_test tests/rc_tests.cpp)
    target_link_libraries(tap_rc_test PRIVATE rccore tapcore)
    add_test(NAME tap_rc_test COMMAND tap_rc_test ${CMAKE_CURRENT_SOURCE_DIR})
elseif(KOBENTO_TAP_PLAYER)
    message(WARNING "kobento-libs not found at ${KOBENTO_LIBS_DIR}: kobento-tap-player is not built")
endif()
