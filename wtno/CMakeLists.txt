# wtno - Wolfenstein: The New Order (Xbox 360) on the Nintendo Switch, as a homebrew NRO.
#
# Modelled on ds2-nx (https://github.com/VasilkovND/ds2-nx). Unlike Dead Space 2, no recompiled tree of this game
# exists anywhere: tools/codegen.sh generates it from YOUR default.xex with ReXGlue v0.10.0 (recomp/).
#
# Configure (Switch; tools/build_linux.sh does all of this):
#   cmake -S wtno -B wtno/out/sw -G Ninja -DCMAKE_BUILD_TYPE=Release \
#     -DCMAKE_TOOLCHAIN_FILE=tools/switch/cmake/switch-devkitA64.cmake \
#     -DREXSDK_DIR=$PWD/sdk -DWTNO_GEN_DIR=$PWD/wtno/recomp/generated/default -DREXGLUE_SWITCH_DEKO3D=ON
#   cmake --build wtno/out/sw

cmake_minimum_required(VERSION 3.25)
project(wtno LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(cmake/wtno_switch.cmake)

set(WTNO_SOURCES
    src/main.cpp
    src/wtno_cpu.cpp
    src/wtno_disco.cpp
)
list(APPEND WTNO_SOURCES
    src/wtno_shader_dump.cpp
    src/wtno_shaders.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../shaders/ds_shader_library.cpp)
if(REXGLUE_PLATFORM_SWITCH)
    list(APPEND WTNO_SOURCES src/wtno_menu.cpp)
else()
    # Desktop build (tests on a PC): no options overlay. The shader collection works the same as on the Switch.
    list(APPEND WTNO_SOURCES src/wtno_host.cpp)
    set_source_files_properties(src/wtno_shader_dump.cpp PROPERTIES COMPILE_DEFINITIONS XXH_INLINE_ALL)
endif()
if(REXGLUE_SWITCH_DEKO3D)
    list(APPEND WTNO_SOURCES src/wtno_gpu.cpp)
endif()

add_executable(wtno ${WTNO_SOURCES})

if(REXGLUE_SWITCH_DEKO3D)
    wtno_setup_target(wtno)
    rexglue_switch_add_deko3d(wtno)
    target_compile_definitions(wtno PRIVATE WTNO_DEKO3D=1)
else()
    wtno_setup_target(wtno GPU_PLUGINS xenos)
endif()

target_include_directories(wtno PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../shaders
                           ${REXSDK_DIR}/thirdparty/xxHash)

# The Switch CPU uses ARMv8.0 exclusive loads/stores. Avoid a runtime
# dispatch to an out-of-line helper in recompiled lwarx/stwcx. loops.
option(WTNO_INLINE_ATOMICS "Inline guest atomics on Switch" ON)
if(WTNO_INLINE_ATOMICS AND REXGLUE_PLATFORM_SWITCH AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
   AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 11)
    target_compile_options(wtno_recomp PRIVATE -mno-outline-atomics)
endif()

set(WTNO_VERSION "0.5.6")
execute_process(COMMAND git rev-parse --short=10 HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
                OUTPUT_VARIABLE WTNO_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT WTNO_COMMIT)
    set(WTNO_COMMIT "unknown")
endif()
target_compile_definitions(wtno PRIVATE WTNO_VERSION="${WTNO_VERSION}" WTNO_COMMIT="${WTNO_COMMIT}")

# Debug modes (ZL + ZR shortcuts, telemetria.flag) are ON while the port is being brought up.
option(WTNO_DEPURACION "Debug modes: ZL + ZR shortcuts, telemetria.flag" ON)
target_compile_definitions(wtno PRIVATE WTNO_DEPURACION=$<BOOL:${WTNO_DEPURACION}>)

if(REXGLUE_PLATFORM_SWITCH)
    # Homebrew Menu icon: the game's own title image from YOUR default.xex when tools/make_icon.py has made
    # assets/icon.jpg (never committed); otherwise res/icon.jpg, ours, with nothing from the game.
    option(WTNO_ICON_DEL_DISCO "Homebrew menu icon from your own disc (assets/icon.jpg)" ON)
    set(WTNO_ICON "${CMAKE_CURRENT_SOURCE_DIR}/res/icon.jpg")
    if(WTNO_ICON_DEL_DISCO AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
        set(WTNO_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
    endif()
    message(STATUS "wtno: icon ${WTNO_ICON}")
    rexglue_switch_add_nro(wtno
        NAME "Wolfenstein: The New Order"
        AUTHOR "ipungsx"
        VERSION "${WTNO_VERSION}"
        ICON "${WTNO_ICON}")
endif()
