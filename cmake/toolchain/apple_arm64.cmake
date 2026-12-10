# ============================================================================
# Toolchain de compilación cruzada — Apple/macOS ARM64 (Darwin, Apple Silicon)
# ============================================================================
# Requiere osxcross + SDK de macOS en el host. Compilador y herramientas (ar,
# ranlib, install_name_tool, ld64) se autodetectan bajo ${OSXCROSS_ROOT}/target/bin.
#
# Uso:
#   cmake -S . -B build/apple_arm64 \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/apple_arm64.cmake \
#         -DOSXCROSS_ROOT=$HOME/osxcross -DCMAKE_BUILD_TYPE=RELEASE
#
# NOTA: el enlazador se fija con -fuse-ld al ld64 de osxcross. Sin esto, clang
# resuelve el GNU `ld` del host, que no entiende los argumentos de ld64.
# ============================================================================

set(CMAKE_SYSTEM_NAME Darwin)
set(CMAKE_SYSTEM_PROCESSOR arm64)

set(TUXCORERTD_TARGET_ARCH "apple_arm64" CACHE STRING "Arquitectura objetivo" FORCE)

if(NOT OSXCROSS_ROOT)
    if(DEFINED ENV{OSXCROSS_ROOT})
        set(OSXCROSS_ROOT "$ENV{OSXCROSS_ROOT}" CACHE PATH "Raíz de osxcross" FORCE)
    else()
        set(OSXCROSS_ROOT "$ENV{HOME}/osxcross" CACHE PATH "Raíz de osxcross" FORCE)
    endif()
endif()
set(_tuxcorertd_apple_bin "${OSXCROSS_ROOT}/target/bin")

set(_tuxcorertd_apple_cc "")
if(OSXCROSS_ROOT)
    file(GLOB _tuxcorertd_apple_cc_candidates "${_tuxcorertd_apple_bin}/arm64-apple-darwin*-clang")
    list(FILTER _tuxcorertd_apple_cc_candidates EXCLUDE REGEX "-cmake")
    if(_tuxcorertd_apple_cc_candidates)
        list(SORT _tuxcorertd_apple_cc_candidates)
        list(GET _tuxcorertd_apple_cc_candidates -1 _tuxcorertd_apple_cc)
    endif()
endif()

if(NOT _tuxcorertd_apple_cc)
    message(FATAL_ERROR
        "No se encontró el compilador cruzado de Apple (osxcross) para arm64.\n"
        "Define -DOSXCROSS_ROOT=/ruta/a/osxcross. La compilación para macOS no es\n"
        "posible desde un host Linux sin osxcross + SDK de macOS.")
endif()

set(CMAKE_C_COMPILER "${_tuxcorertd_apple_cc}")

get_filename_component(_tuxcorertd_apple_cc_name "${_tuxcorertd_apple_cc}" NAME)
string(REGEX REPLACE "-clang$" "" _tuxcorertd_apple_triple "${_tuxcorertd_apple_cc_name}")

set(CMAKE_AR                "${_tuxcorertd_apple_bin}/${_tuxcorertd_apple_triple}-ar"                CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB            "${_tuxcorertd_apple_bin}/${_tuxcorertd_apple_triple}-ranlib"            CACHE FILEPATH "" FORCE)
set(CMAKE_INSTALL_NAME_TOOL "${_tuxcorertd_apple_bin}/${_tuxcorertd_apple_triple}-install_name_tool" CACHE FILEPATH "" FORCE)
set(_tuxcorertd_apple_ld         "${_tuxcorertd_apple_bin}/${_tuxcorertd_apple_triple}-ld")

set(_tuxcorertd_apple_sdk "")
if(OSXCROSS_ROOT)
    file(GLOB _tuxcorertd_apple_sdk_candidates "${OSXCROSS_ROOT}/target/SDK/MacOSX*.sdk")
    if(_tuxcorertd_apple_sdk_candidates)
        list(SORT _tuxcorertd_apple_sdk_candidates)
        list(GET _tuxcorertd_apple_sdk_candidates -1 _tuxcorertd_apple_sdk)
    endif()
endif()
if(NOT _tuxcorertd_apple_sdk)
    message(FATAL_ERROR
        "No se encontró el SDK de macOS bajo ${OSXCROSS_ROOT}/target/SDK (MacOSX*.sdk).")
endif()
set(CMAKE_OSX_SYSROOT "${_tuxcorertd_apple_sdk}" CACHE PATH "SDK de macOS (osxcross)" FORCE)
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Mínimo de macOS" FORCE)

set(_tuxcorertd_apple_ld_flag "-fuse-ld=${_tuxcorertd_apple_ld}")
string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT    " ${_tuxcorertd_apple_ld_flag}")
string(APPEND CMAKE_SHARED_LINKER_FLAGS_INIT " ${_tuxcorertd_apple_ld_flag}")
string(APPEND CMAKE_MODULE_LINKER_FLAGS_INIT " ${_tuxcorertd_apple_ld_flag}")

set(CMAKE_FIND_ROOT_PATH
    "${CMAKE_OSX_SYSROOT}"
    "${CMAKE_OSX_SYSROOT}/usr")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
