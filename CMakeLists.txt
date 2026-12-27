cmake_minimum_required(VERSION 3.20)

# The version lives in one place, the VERSION file; everything else is generated from it (docs/RELEASING.md).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" BOOTLEG_VERSION LIMIT_COUNT 1)
project(bootleg VERSION ${BOOTLEG_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT: nothing to install

# The shared core: plain C++20 with no Windows or game dependencies, unit-tested on the build host.
add_library(bootleg_core STATIC
  src/core/frame.cpp
  src/core/gate.cpp
  src/core/json.cpp
  src/core/mkv.cpp
  src/core/pin.cpp
  src/core/recorder.cpp
  src/core/session.cpp
  src/core/settings.cpp
  src/core/stamp.cpp
  src/core/text.cpp
  src/core/timeline.cpp
  src/core/turn.cpp
)
target_include_directories(bootleg_core PUBLIC src ${CMAKE_BINARY_DIR}/generated)
configure_file(src/version.h.in ${CMAKE_BINARY_DIR}/generated/bootleg_version.h @ONLY)

if(BOOTLEG_HOST_TESTS)
  enable_testing()
  add_executable(core_tests tests/main.cpp tests/gate_tests.cpp tests/stamp_tests.cpp tests/recorder_tests.cpp
                 tests/settings_tests.cpp tests/mkv_tests.cpp tests/pin_tests.cpp tests/text_tests.cpp tests/turn_tests.cpp
                 tests/method_hook_tests.cpp)
  target_link_libraries(core_tests bootleg_core)
  add_test(NAME core_tests COMMAND core_tests)
  return()
endif()

if(NOT WIN32)
  message(FATAL_ERROR "Configure with cmake/clang-cl-x86.cmake (tools/build.sh), or -DBOOTLEG_HOST_TESTS=ON for the tests.")
endif()

enable_language(RC)

# A Windows version resource for a DLL target, so its file properties show the release.
function(bootleg_version_resource target file_name description)
  set(RC_FILE_NAME ${file_name})
  set(RC_DESCRIPTION ${description})
  configure_file(${CMAKE_SOURCE_DIR}/src/version.rc.in ${CMAKE_BINARY_DIR}/generated/${target}.rc @ONLY)
  target_sources(${target} PRIVATE ${CMAKE_BINARY_DIR}/generated/${target}.rc)
endfunction()

add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
# Store only the PDB's file name in the DLLs, not the build machine's path.
add_link_options(/pdbaltpath:%_PDB%)
add_compile_options(/W3 /utf-8 -Wno-microsoft-include -Wno-nonportable-include-path -Wno-pragma-pack)

# Code shared by both hosts that knows Windows, Direct3D 8 and the game client.
add_library(bootleg_win STATIC
  src/win/actors.cpp
  src/win/audio.cpp
  src/win/capture.cpp
  src/win/client.cpp
  src/win/encoder.cpp
  src/win/game.cpp
  src/win/host.cpp
  src/win/util.cpp
  src/win/stamp_draw.cpp
)
target_link_libraries(bootleg_win PUBLIC bootleg_core)

if(NOT ASHITA_SDK)
  message(FATAL_ERROR "Set ASHITA_SDK to Ashita v4's plugins/sdk directory.")
endif()
target_include_directories(bootleg_win SYSTEM PUBLIC "${ASHITA_SDK}/d3d8/includes")

add_library(bootleg_ashita SHARED src/ashita/plugin.cpp src/ashita/exports.def)
set_target_properties(bootleg_ashita PROPERTIES OUTPUT_NAME bootleg)
target_include_directories(bootleg_ashita SYSTEM PRIVATE "${ASHITA_SDK}")
bootleg_version_resource(bootleg_ashita bootleg.dll "bootleg for Ashita v4: frame-accurate cutscene capture")
# The SDK asks for Psapi.lib by that spelling; the xwin libraries are lower-case.
target_link_options(bootleg_ashita PRIVATE /nodefaultlib:Psapi.lib)
target_link_libraries(bootleg_ashita PRIVATE bootleg_win "${ASHITA_SDK}/d3d8/lib/d3d8.lib" user32 gdi32 psapi ole32)

# Windower 4: a Lua C module loaded by the bootleg addon. It imports the Lua C API from Windower's LuaCore.dll.
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/luacore.lib
  COMMAND ${CMAKE_AR} /def:${CMAKE_SOURCE_DIR}/src/windower/luacore.def /machine:x86 /out:${CMAKE_BINARY_DIR}/luacore.lib
  DEPENDS ${CMAKE_SOURCE_DIR}/src/windower/luacore.def)
add_custom_target(luacore_lib DEPENDS ${CMAKE_BINARY_DIR}/luacore.lib)
add_library(bootleg_windower SHARED src/windower/native.cpp)
set_target_properties(bootleg_windower PROPERTIES OUTPUT_NAME bootleg_native)
add_dependencies(bootleg_windower luacore_lib)
bootleg_version_resource(bootleg_windower bootleg_native.dll "bootleg for Windower 4: frame-accurate cutscene capture")
target_link_libraries(bootleg_windower PRIVATE bootleg_win "${ASHITA_SDK}/d3d8/lib/d3d8.lib"
  "${ASHITA_SDK}/d3d8/lib/dinput8.lib" "${ASHITA_SDK}/d3d8/lib/dxguid.lib" ${CMAKE_BINARY_DIR}/luacore.lib
  user32 gdi32 ole32)

# The test addon that hooks Direct3D next to bootleg (tests/windower/drawtest, docs/verification.md). Not packaged.
add_library(drawtest SHARED tests/windower/drawtest/drawtest.cpp)
set_target_properties(drawtest PROPERTIES OUTPUT_NAME drawtest_native)
add_dependencies(drawtest luacore_lib)
target_link_libraries(drawtest PRIVATE bootleg_win ${CMAKE_BINARY_DIR}/luacore.lib)
