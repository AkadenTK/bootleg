# Cross-compiles 32-bit Windows binaries with clang-cl and lld-link against an xwin-unpacked MSVC CRT and SDK.
# XWIN_DIR points at the unpacked tree.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86)

if(NOT XWIN_DIR)
  set(XWIN_DIR "$ENV{XWIN_DIR}")
endif()
if(NOT XWIN_DIR)
  message(FATAL_ERROR "Set XWIN_DIR to the xwin-unpacked 32-bit MSVC CRT and Windows SDK.")
endif()
set(XWIN_DIR "${XWIN_DIR}" CACHE PATH "xwin-unpacked MSVC CRT and Windows SDK")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES XWIN_DIR)

set(CMAKE_C_COMPILER clang-cl)
set(CMAKE_CXX_COMPILER clang-cl)
set(CMAKE_LINKER lld-link)
set(CMAKE_AR llvm-lib)
set(CMAKE_RC_COMPILER llvm-rc)
set(CMAKE_MT llvm-mt)

set(_target "--target=i686-pc-windows-msvc")
set(_inc "/imsvc${XWIN_DIR}/crt/include /imsvc${XWIN_DIR}/sdk/include/ucrt /imsvc${XWIN_DIR}/sdk/include/um /imsvc${XWIN_DIR}/sdk/include/shared")
set(CMAKE_C_FLAGS_INIT "${_target} ${_inc}")
set(CMAKE_CXX_FLAGS_INIT "${_target} ${_inc} /EHsc")
set(_libs "/libpath:${XWIN_DIR}/crt/lib/x86 /libpath:${XWIN_DIR}/sdk/lib/um/x86 /libpath:${XWIN_DIR}/sdk/lib/ucrt/x86")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_libs}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_libs}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_libs}")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
