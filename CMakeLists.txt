# =============================================================================
# tuxcorertd — Daemon de configuración dinámica de máximo rendimiento (TuxCoreRT)
#
# Provee dos artefactos:
#   - libtuxcorertd.so : cliente de control C-ABI (aísla y revierte el kernel)
#   - tuxcorertd       : el daemon (socket de dominio Unix, auto-restauración)
#
# Multiplataforma (Linux / macOS) y multiarquitectura (x86_64, arm64/aarch64,
# riscv64, apple-arm64, apple-x86_64) mediante toolchains en cmake/toolchain/.
#
# Sin dependencias: sólo libc (Linux) / libSystem (macOS).
# =============================================================================
cmake_minimum_required(VERSION 3.16)
project(tuxcorertd VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# --- Opciones ---------------------------------------------------------------
option(BUILD_TESTS "Compilar la suite de tests" ON)
option(BUILD_TOOLS "Compilar la herramienta de control tuxcorertdctl" ON)
option(ENABLE_LTO  "Habilitar optimización en tiempo de enlace" ON)

# --- Diagnóstico estricto (regla del proyecto) ------------------------------
# Se preserva el estándar -Wall -Wextra -Werror -Wpedantic. No se silencia nada:
# el código del daemon compila limpio sin excepciones.
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Werror -Wpedantic)
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_compile_definitions(DEBUG)
endif()

# --- Rutas ------------------------------------------------------------------
set(TUXCORERTD_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Cabeceras públicas instalables.
file(GLOB TUXCORERTD_PUBLIC_HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/include/tuxcorert/*.h)

# --- Backend de plataforma (exactamente uno) --------------------------------
if(APPLE)
    set(TUXCORERTD_BACKEND ${CMAKE_CURRENT_SOURCE_DIR}/src/backend_macos.c)
else()
    set(TUXCORERTD_BACKEND ${CMAKE_CURRENT_SOURCE_DIR}/src/backend_linux.c)
endif()

# --- Biblioteca cliente libtuxcorertd -------------------------------------------
add_library(tuxcorertd_client SHARED
    src/client.c
    src/io.c)

set_target_properties(tuxcorertd_client PROPERTIES
    OUTPUT_NAME tuxcorertd
    VERSION     ${PROJECT_VERSION}
    SOVERSION   ${PROJECT_VERSION_MAJOR}
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

target_compile_definitions(tuxcorertd_client PRIVATE BUILDING)
foreach(_dir ${TUXCORERTD_INCLUDE_DIRS})
    target_include_directories(tuxcorertd_client PUBLIC $<BUILD_INTERFACE:${_dir}>)
endforeach()
target_include_directories(tuxcorertd_client PUBLIC $<INSTALL_INTERFACE:include>)

# --- Daemon tuxcorertd ----------------------------------------------------------
add_executable(tuxcorertd_daemon
    src/daemon_main.c
    src/server.c
    src/registry.c
    src/profile.c
    src/discover.c
    src/log.c
    src/os_detector.c
    ${TUXCORERTD_BACKEND})

set_target_properties(tuxcorertd_daemon PROPERTIES
    OUTPUT_NAME tuxcorertd
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

foreach(_dir ${TUXCORERTD_INCLUDE_DIRS})
    target_include_directories(tuxcorertd_daemon PRIVATE ${_dir})
endforeach()

# --- LTO --------------------------------------------------------------------
set(TUXCORERTD_LTO_OK FALSE)
if(ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT TUXCORERTD_IPO_RESULT OUTPUT TUXCORERTD_IPO_MSG)
    if(TUXCORERTD_IPO_RESULT)
        set(TUXCORERTD_LTO_OK TRUE)
        set_property(TARGET tuxcorertd_client PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
        set_property(TARGET tuxcorertd_daemon PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    else()
        message(STATUS "tuxrtd: LTO no disponible (${TUXCORERTD_IPO_MSG})")
    endif()
endif()

# --- Herramienta de control tuxcorertdctl ---------------------------------------
if(BUILD_TOOLS)
    add_executable(tuxcorertdctl tools/tuxcorertdctl.c)
    target_link_libraries(tuxcorertdctl PRIVATE tuxcorertd_client)
    foreach(_dir ${TUXCORERTD_INCLUDE_DIRS})
        target_include_directories(tuxcorertdctl PRIVATE ${_dir})
    endforeach()
    set_target_properties(tuxcorertdctl PROPERTIES
        OUTPUT_NAME tuxcorertdctl
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    if(TUXCORERTD_LTO_OK)
        set_property(TARGET tuxcorertdctl PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
endif()

# --- Tests ------------------------------------------------------------------
if(BUILD_TESTS)
    enable_testing()

    set(TUXCORERTD_UNIT_TESTS test_proto test_registry test_profile test_discover test_profile_new test_bench)
    foreach(_t ${TUXCORERTD_UNIT_TESTS})
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${_t}.c")
            add_executable(${_t}
                tests/${_t}.c
                src/registry.c
                src/profile.c
                src/discover.c
                src/log.c)
            foreach(_dir ${TUXCORERTD_INCLUDE_DIRS})
                target_include_directories(${_t} PRIVATE ${_dir})
            endforeach()
            set_target_properties(${_t} PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
            add_test(NAME ${_t} COMMAND ${_t})
        endif()
    endforeach()

    # Test de integración cliente<->daemon (sin privilegios: el backend degrada).
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_integration.c")
        add_executable(test_integration
            tests/test_integration.c
            src/server.c
            src/registry.c
            src/profile.c
            src/discover.c
            src/log.c
            src/client.c
            src/io.c
            src/os_detector.c
            ${TUXCORERTD_BACKEND})
        foreach(_dir ${TUXCORERTD_INCLUDE_DIRS})
            target_include_directories(test_integration PRIVATE ${_dir})
        endforeach()
        set_target_properties(test_integration PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
        add_test(NAME test_integration COMMAND test_integration)
    endif()

    # Test de rendimiento y latencia general
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_performance.c")
        add_executable(test_bench
            tests/test_performance.c
            src/server.c
            src/registry.c
            src/profile.c
            src/discover.c
            src/log.c
            src/client.c
            src/io.c
            src/os_detector.c
            ${TUXCORERTD_BACKEND})
        foreach(_dir ${TUXCORERTD_INCLUDE_DIRS})
            target_include_directories(test_bench PRIVATE ${_dir})
        endforeach()
        set_target_properties(test_bench PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
        add_test(NAME test_bench COMMAND test_bench)
    endif()
endif()

# --- Arquitectura de empaquetado --------------------------------------------
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
    set(TUXCORERTD_PKG_ARCH "aarch64")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "riscv64|RISCV64")
    set(TUXCORERTD_PKG_ARCH "riscv64")
else()
    set(TUXCORERTD_PKG_ARCH "x86_64")
endif()

# --- Instalación ------------------------------------------------------------
install(TARGETS tuxcorertd_client
    EXPORT TuxCoreRTTargets
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
    INCLUDES DESTINATION include)

install(TARGETS tuxcorertd_daemon RUNTIME DESTINATION sbin)

if(BUILD_TOOLS)
    install(TARGETS tuxcorertdctl RUNTIME DESTINATION bin)
endif()

install(FILES ${TUXCORERTD_PUBLIC_HEADERS} DESTINATION include/tuxcorert)

install(EXPORT TuxCoreRTTargets
    FILE TuxCoreRTTargets.cmake
    NAMESPACE TuxCoreRT::
    DESTINATION lib/cmake/TuxCoreRT)

# Configuración de servicios (systemd en Linux, launchd en macOS).
if(APPLE)
    install(FILES launchd/com.tuxedort.tuxcorertd.plist
        DESTINATION share/tuxcorertd/launchd)
else()
    install(FILES systemd/tuxcorertd.service
        DESTINATION share/tuxcorertd/systemd)
endif()

# --- Instalaci\302\263n de p\303\251ginas de manual (man pages) -----------------
install(FILES man/man1/tuxcorertd.1 DESTINATION share/man/man1)
install(FILES man/man1/tuxcorertdctl.1 DESTINATION share/man/man1)
install(FILES man/man1/tuxcorertd_config.1 DESTINATION share/man/man1)
install(FILES man/man1/tuxcorertd_proto.1 DESTINATION share/man/man1)
install(FILES man/man1/tuxcorertd_index.1 DESTINATION share/man/man1)

# --- Empaquetado (CPack) ----------------------------------------------------
set(CPACK_PACKAGE_NAME "tuxcorertd")
set(CPACK_PACKAGE_VENDOR "TuxCoreRT")
set(CPACK_PACKAGE_CONTACT "TuxCoreRT <dev@tuxcorert.local>")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Daemon de configuración dinámica de máximo rendimiento del ecosistema TuxCoreRT")
set(CPACK_PACKAGE_FILE_NAME "tuxcorertd-${PROJECT_VERSION}-${TUXCORERTD_PKG_ARCH}")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6")
set(CPACK_GENERATOR "TGZ")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")
include(CPack)
