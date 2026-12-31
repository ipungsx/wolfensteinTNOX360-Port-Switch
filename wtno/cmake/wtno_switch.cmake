# wtno_switch.cmake - the recompiled tree and the SDK for the WTNO build (from condemned-nx and ds2-nx's ds2_switch.cmake).
#
#   WTNO_GEN_DIR   generated/default of tools/codegen.sh (made from YOUR default.xex; never committed)
#   REXSDK_DIR    this repository's sdk/ (rexglue-sdk-nx, with sdk-patches/ applied)
#
# The tree is compiled as a mirror of symlinks (tools/prepare_tree.py) whose PCH is the Switch one
# (tools/make_nx_pch.py: GCC's DEFINE_REX_FUNC, per-thread mtmsrd regions).

set(WTNO_GEN_DIR "" CACHE PATH "generated/default of tools/codegen.sh (holds sources.cmake)")
if(NOT EXISTS "${WTNO_GEN_DIR}/sources.cmake")
    message(FATAL_ERROR
        "WTNO_GEN_DIR must point at the codegen output of your default.xex "
        "(no sources.cmake under '${WTNO_GEN_DIR}'). Run tools/codegen.sh first.")
endif()

set(REXSDK_DIR "" CACHE PATH "Path to the rexglue-sdk-nx source tree")
if(NOT REXSDK_DIR)
    get_filename_component(REXSDK_DIR "${CMAKE_CURRENT_LIST_DIR}/../../sdk" ABSOLUTE)
endif()
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
message(STATUS "wtno: ReXGlue SDK from ${REXSDK_DIR}")

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(WTNO_TREE "${CMAKE_BINARY_DIR}/generated_nx")
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/../tools/prepare_tree.py"
            "${WTNO_GEN_DIR}" "${WTNO_TREE}"
    RESULT_VARIABLE _cco_tree_rc)
if(NOT _cco_tree_rc EQUAL 0)
    message(FATAL_ERROR "wtno: tools/prepare_tree.py failed (${_cco_tree_rc})")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${WTNO_GEN_DIR}/wtno_pch.h"
    "${WTNO_GEN_DIR}/sources.cmake"
    "${CMAKE_CURRENT_LIST_DIR}/../tools/prepare_tree.py"
    "${CMAKE_CURRENT_LIST_DIR}/../tools/make_nx_pch.py")

option(WTNO_FAST_GUEST "Use ARM64 integer VMX paths and cooperative guest delay hints" ON)
if(REXGLUE_PLATFORM_SWITCH AND WTNO_FAST_GUEST)
    # The extra pass only rewrites links in the build tree. Track the originals
    # too, so changes from a later codegen cannot leave a stale optimized copy.
    file(GLOB_RECURSE _wtno_cpp CONFIGURE_DEPENDS "${WTNO_GEN_DIR}/*.cpp")
    set(_wtno_fast_script "${CMAKE_CURRENT_LIST_DIR}/../tools/guest_fastpaths.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_wtno_cpp} "${_wtno_fast_script}"
        "${CMAKE_CURRENT_LIST_DIR}/../tools/guest_workers.py")
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${_wtno_fast_script}"
                "${WTNO_GEN_DIR}" "${WTNO_TREE}" "${CMAKE_BINARY_DIR}/guest_fast"
        COMMAND_ERROR_IS_FATAL ANY)
endif()

set(REXGLUE_RECOMP_DEBUG_INFO "none" CACHE STRING
    "Debug info level for generated code: line-tables-only, full, or none")
set(REXGLUE_RECOMP_OPTIONS "")
if(REXGLUE_RECOMP_DEBUG_INFO STREQUAL "none")
    list(APPEND REXGLUE_RECOMP_OPTIONS $<$<CXX_COMPILER_ID:Clang,AppleClang,GNU>:-g0>)
endif()

include("${WTNO_TREE}/sources.cmake")
set(WTNO_GUEST_SOURCES ${GENERATED_SOURCES})
set_source_files_properties(${WTNO_GUEST_SOURCES} PROPERTIES COMPILE_OPTIONS "${REXGLUE_RECOMP_OPTIONS}")
# wtno_register.cpp is one function of ~92,000 SetFunction calls, run once at boot: GCC at -O3 spent over an
# hour on it. Unoptimized it builds in minutes and costs nothing at run time.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_property(SOURCE "${WTNO_TREE}/wtno_register.cpp" APPEND PROPERTY COMPILE_OPTIONS -O0)
else()
    # Clang refuses a PCH built with optimization in a -O0 file; it builds the register file quickly anyway.
    set_property(SOURCE "${WTNO_TREE}/wtno_register.cpp" APPEND PROPERTY COMPILE_OPTIONS -O1)
endif()
list(LENGTH WTNO_GUEST_SOURCES _cco_n)
message(STATUS "wtno: ${_cco_n} recompiled sources from ${WTNO_GEN_DIR}")

# Usage: wtno_setup_target(<target> [GPU_PLUGINS xenos])
macro(wtno_setup_target target_name)
    add_library(${target_name}_recomp OBJECT ${WTNO_GUEST_SOURCES})
    target_include_directories(${target_name}_recomp PRIVATE "${WTNO_TREE}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(${target_name}_recomp PRIVATE rex::runtime)
    rexglue_apply_target_settings(${target_name}_recomp)
    target_precompile_headers(${target_name}_recomp PRIVATE "${WTNO_TREE}/wtno_pch.h")
    if(REXGLUE_PLATFORM_SWITCH AND WTNO_FAST_GUEST)
        # Force Ninja to rebuild even if toggling back to an older symlink target.
        target_compile_definitions(${target_name}_recomp PRIVATE WTNO_FAST_GUEST=1)
        target_precompile_headers(${target_name}_recomp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/wtno_guest_neon.h")
    endif()
    target_compile_options(${target_name}_recomp PRIVATE ${REXGLUE_RECOMP_OPTIONS})
    target_link_libraries(${target_name} PRIVATE ${target_name}_recomp)
    target_include_directories(${target_name} PRIVATE "${WTNO_TREE}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(${target_name} PRIVATE rex::runtime)
    rexglue_configure_target(${target_name} ${ARGN})
endmacro()
