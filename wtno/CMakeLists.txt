# wtno-nx - Wolfenstein: The New Order (Xbox 360) on the Nintendo Switch, drawn with Vulkan (Mesa/NVK on Horizon).
#
# The build follows F.E.A.R. NX (infriker/fear-nx): the ReXGlue 0.10.0 SDK pinned there (third_party/rexglue-sdk,
# with its native-vulkan snapshot and overlays, plus sdk-patches/ of this project), the Mesa/NVK archives for Horizon
# (REXGLUE_SWITCH_NVK_SDK) and the app-owned Vulkan renderer (src/native).
#
#   cmake -S wtno -B wtno/out/sw -G Ninja -DCMAKE_BUILD_TYPE=Release \
#     -DCMAKE_TOOLCHAIN_FILE=wtno/tools/switch/toolchain.cmake \
#     -DREXSDK_DIR=$PWD/third_party/rexglue-sdk -DREXGLUE_SWITCH_NVK_SDK=$PWD/sdk/nvk \
#     -DWTNO_GENERATED_DIR=$PWD/wtno/recomp/generated/default
#   cmake --build wtno/out/sw --target wtno

cmake_minimum_required(VERSION 3.25)
project(wtno_nx VERSION 0.5.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/rexglue-sdk" CACHE PATH "Pinned ReXGlue 0.10 source")
set(WTNO_GENERATED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recomp/generated/default" CACHE PATH
    "Codegen output of your own default.xex (tools/codegen.sh)")
if(NOT EXISTS "${WTNO_GENERATED_DIR}/sources.cmake")
    message(FATAL_ERROR "Generate the recompiled code from your default.xex first (no sources.cmake under "
                        "'${WTNO_GENERATED_DIR}').")
endif()
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
include("${WTNO_GENERATED_DIR}/sources.cmake")

# The recompiled game: compiled as generated, with the GCC alias fix of src/wtno_nx_pch.h. wtno_register.cpp is one
# function of ~92,000 SetFunction calls run once at boot: unoptimized it builds in minutes and costs nothing.
set(wtno_tables "")
set(wtno_units "")
foreach(source IN LISTS GENERATED_SOURCES)
    get_filename_component(name "${source}" NAME)
    if(name MATCHES "^wtno_recomp[.][0-9]+[.]cpp$")
        list(APPEND wtno_units "${source}")
    else()
        list(APPEND wtno_tables "${source}")
    endif()
endforeach()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties("${WTNO_GENERATED_DIR}/wtno_register.cpp"
        PROPERTIES COMPILE_OPTIONS "-O0" SKIP_PRECOMPILE_HEADERS ON)
else()
    set_source_files_properties("${WTNO_GENERATED_DIR}/wtno_register.cpp"
        PROPERTIES COMPILE_OPTIONS "-O1" SKIP_PRECOMPILE_HEADERS ON)
endif()
add_library(wtno_tables OBJECT ${wtno_tables})
add_library(wtno_recomp OBJECT ${wtno_units})
foreach(target IN ITEMS wtno_recomp wtno_tables)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src" "${WTNO_GENERATED_DIR}")
    target_link_libraries(${target} PRIVATE rex::runtime)
    target_precompile_headers(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/wtno_nx_pch.h")
    target_compile_options(${target} PRIVATE -g0 -ffp-contract=off -fno-tree-slp-vectorize -fno-tree-vectorize)
endforeach()

set(WTNO_HOST_SOURCES
    src/main.cpp
    src/disco.cpp
    src/native/native_system.cpp
    src/native/native_renderer.cpp
    src/native/native_textures.cpp
    src/native/native_geometry_shaders.cpp)
add_executable(wtno ${WTNO_HOST_SOURCES})
target_include_directories(wtno PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${WTNO_GENERATED_DIR}"
    "${REXSDK_DIR}/thirdparty/imgui"
    "${REXSDK_DIR}/src/graphics"
    "${REXSDK_DIR}/thirdparty/glslang"
    "${REXSDK_DIR}/thirdparty/xxHash"
    "${REXSDK_DIR}/thirdparty/renderdoc")
target_link_libraries(wtno PRIVATE wtno_tables wtno_recomp)
target_compile_definitions(wtno PRIVATE WTNO_VERSION="${PROJECT_VERSION}")

if(REXGLUE_PLATFORM_SWITCH)
    rexglue_switch_configure_target(wtno GPU_PLUGINS xenos)
    if(REXGLUE_SWITCH_NVK_SDK AND NOT REXGLUE_SWITCH_NVK_SOURCE)
        target_link_directories(wtno BEFORE PRIVATE "${REXGLUE_SWITCH_NVK_SDK}/lib")
        foreach(archive IN ITEMS libvulkan.a libnak_rs.a)
            if(EXISTS "${REXGLUE_SWITCH_NVK_SDK}/lib/${archive}")
                set_property(TARGET wtno APPEND PROPERTY LINK_DEPENDS "${REXGLUE_SWITCH_NVK_SDK}/lib/${archive}")
            endif()
        endforeach()
    endif()
    set(WTNO_ICON "${CMAKE_CURRENT_SOURCE_DIR}/res/icon.jpg")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
        set(WTNO_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
    endif()
    rexglue_switch_add_nro(wtno NAME "Wolfenstein: The New Order" AUTHOR "ipungsx"
        VERSION "${PROJECT_VERSION}" ICON "${WTNO_ICON}")
else()
    # Desktop build (tests on a PC, same renderer through the desktop Vulkan driver). The renderer uses the Xenos
    # plugin's translator and Vulkan helpers directly, so the plugin is linked, not only loaded.
    target_link_libraries(wtno PRIVATE rex::runtime rexgpu-xenos xxhash)
    rexglue_configure_target(wtno GPU_PLUGINS xenos)
endif()
