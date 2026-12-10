# ============================================================================
# Toolchain de compilación cruzada — Linux RISC-V 64 (rv64)
# ============================================================================
# Uso:
#   cmake -S . -B build/linux_riscv64 \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/linux_riscv64.cmake \
#         -DCMAKE_BUILD_TYPE=RELEASE
#
# Requiere una toolchain riscv64 (p. ej. `gcc-riscv64-linux-gnu` en Debian/Ubuntu
# o `riscv64-linux-gnu-gcc` en Arch/CachyOS). ISA base RV64GC + lp64d.
# ============================================================================

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR riscv64)

set(TUXCORERTD_CROSS_PREFIX "riscv64-linux-gnu" CACHE STRING "Prefijo de la toolchain cruzada")
set(CMAKE_C_COMPILER "${TUXCORERTD_CROSS_PREFIX}-gcc")

set(CMAKE_C_FLAGS_INIT "-march=rv64gc -mabi=lp64d")

if(EXISTS "/usr/${TUXCORERTD_CROSS_PREFIX}")
    set(CMAKE_FIND_ROOT_PATH "/usr/${TUXCORERTD_CROSS_PREFIX}")
endif()
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(TUXCORERTD_TARGET_ARCH "linux_riscv64" CACHE STRING "Arquitectura objetivo" FORCE)
