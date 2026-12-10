#!/usr/bin/env bash
# =============================================================================
# build-all.sh — Compilación multiarquitectura de tuxcorertd.
#
# Compila el daemon y la biblioteca cliente para las arquitecturas de libtuxwarp:
#   linux-x86_64, linux-arm64, linux-riscv64, apple-x86_64, apple-arm64.
#
# Ejecuta la suite de tests SOLO en la build nativa (los binarios cruzados no son
# ejecutables en el host). Instala cada arquitectura en dist/<arch>/, de modo que
# el SDK de tuxcorertd quede ensamblado de forma aislada por arquitectura:
#   dist/<arch>/sbin/tuxcorertd        (daemon)
#   dist/<arch>/bin/tuxcorertdctl      (herramienta de control)
#   dist/<arch>/lib/libtuxcorertd.so*  (.so.0, .so.0.x / .dylib)
#   dist/<arch>/include/tuxcorertd/*.h (API pública del cliente)
#
# Uso:
#   ./build-all.sh [--arch=LISTA] [--all] [--list] [--jobs=N] [--clean] [--help]
# =============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${SCRIPT_DIR}"

BUILD_DIR="${SCRIPT_DIR}/build"
DIST_DIR="${SCRIPT_DIR}/dist"
TOOLCHAINS="${SCRIPT_DIR}/cmake/toolchain"
JOBS="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)"

# toolchain|tests  (tests=ON solo en la build nativa)
declare -A ARCH_CONFIG=(
    ["linux-x86_64"]="native|ON"
    ["linux-arm64"]="${TOOLCHAINS}/linux_arm64.cmake|OFF"
    ["linux-riscv64"]="${TOOLCHAINS}/linux_riscv64.cmake|OFF"
    ["apple-x86_64"]="${TOOLCHAINS}/apple_x86_64.cmake|OFF"
    ["apple-arm64"]="${TOOLCHAINS}/apple_arm64.cmake|OFF"
)

ALL_ARCHS=("linux-x86_64" "linux-arm64" "linux-riscv64" "apple-x86_64" "apple-arm64")
DEFAULT_ARCHS=("linux-x86_64" "linux-arm64")

SELECTED_ARCHS=()
BUILD_ALL=false
LIST_ONLY=false
CLEAN_BUILD=false

log()  { printf '\033[1;34m==>\033[0m %s\n' "$*" >&2; }
ok()   { printf '\033[1;32m  OK\033[0m %s\n' "$*" >&2; }
warn() { printf '\033[1;33m  !! \033[0m %s\n' "$*" >&2; }
fail() { printf '\033[1;31m  XX \033[0m %s\n' "$*" >&2; }

have_cmd() { command -v "$1" >/dev/null 2>&1; }

usage() {
    cat <<EOF
Uso: $0 [OPCIONES]

Opciones:
  --arch=LISTA   Arquitecturas a compilar (separadas por coma)
                 Disponibles: ${ALL_ARCHS[*]}
  --all          Compilar todas las arquitecturas disponibles
  --list         Listar arquitecturas y su disponibilidad, y salir
  --jobs=N       Paralelismo de compilación (def. ${JOBS})
  --clean        Limpiar build/ y dist/ antes de compilar
  --help         Mostrar esta ayuda

Ejemplos:
  $0                          # nativo + linux-arm64 (si hay toolchain)
  $0 --all
  $0 --arch=linux-x86_64
  $0 --arch=apple-arm64 --jobs=8
EOF
}

# Obtiene la raíz de OSXCross si está disponible (layout estándar target/bin+SDK).
detect_osxcross() {
    local root="${OSXCROSS_ROOT:-$HOME/osxcross}"
    if [[ -d "${root}/target/bin" && -d "${root}/target/SDK" ]]; then
        printf '%s\n' "${root}"
        return 0
    fi
    return 1
}

check_compiler_available() {
    local arch="$1"
    case "$arch" in
        linux-x86_64) have_cmd cc || have_cmd gcc ;;
        linux-arm64)  have_cmd aarch64-linux-gnu-gcc ;;
        linux-riscv64) have_cmd riscv64-linux-gnu-gcc || have_cmd riscv64-unknown-linux-gnu-gcc ;;
        apple-arm64|apple-x86_64) detect_osxcross >/dev/null 2>&1 ;;
        *) return 1 ;;
    esac
}

build_arch() {
    local arch="$1"
    local config="${ARCH_CONFIG[$arch]}"
    local toolchain tests
    IFS='|' read -r toolchain tests <<< "$config"

    if ! check_compiler_available "$arch"; then
        warn "Compilador no disponible para ${arch} -> omitida"
        return 1
    fi

    local build_path="${BUILD_DIR}/${arch}"
    local prefix="${DIST_DIR}/${arch}"
    local cmake_args=(
        -S . -B "${build_path}"
        -DCMAKE_BUILD_TYPE=Release
        -DBUILD_TESTS="${tests}"
        -DBUILD_TOOLS=ON
    )

    if [[ "$toolchain" != "native" ]]; then
        cmake_args+=(-DCMAKE_TOOLCHAIN_FILE="${toolchain}")
        if [[ "$arch" == apple-* ]]; then
            local root
            root="$(detect_osxcross)" || { warn "OSXCross no disponible -> omitida ${arch}"; return 1; }
            cmake_args+=(-DOSXCROSS_ROOT="${root}")
        fi
    fi

    log "[${arch}] Configurando..."
    if ! cmake "${cmake_args[@]}"; then
        fail "CMake falló para ${arch}"
        return 1
    fi

    log "[${arch}] Compilando (${JOBS} jobs)..."
    if ! cmake --build "${build_path}" --parallel "${JOBS}"; then
        fail "Compilación falló para ${arch}"
        return 1
    fi

    if [[ "$arch" == "linux-x86_64" && "$tests" == "ON" ]]; then
        log "[${arch}] Ejecutando tests (ctest)..."
        if ! ctest --test-dir "${build_path}" --output-on-failure; then
            fail "Tests fallaron para ${arch}"
            return 1
        fi
    fi

    log "[${arch}] Instalando en ${prefix}..."
    rm -rf "${prefix}"
    if ! cmake --install "${build_path}" --prefix "${prefix}" >/dev/null; then
        fail "Install falló para ${arch}"
        return 1
    fi
    ok "${arch} -> ${prefix}"
    return 0
}

parse_args() {
    for arg in "$@"; do
        case "$arg" in
            --arch=*) IFS=',' read -ra SELECTED_ARCHS <<< "${arg#*=}" ;;
            --all)    BUILD_ALL=true ;;
            --list)   LIST_ONLY=true ;;
            --jobs=*) JOBS="${arg#*=}" ;;
            --clean)  CLEAN_BUILD=true ;;
            --help|-h) usage; exit 0 ;;
            *) fail "Opción desconocida: $arg"; usage; exit 1 ;;
        esac
    done
    if [[ "$BUILD_ALL" == true ]]; then
        SELECTED_ARCHS=("${ALL_ARCHS[@]}")
    fi
    if [[ ${#SELECTED_ARCHS[@]} -eq 0 && "$LIST_ONLY" == false ]]; then
        SELECTED_ARCHS=("${DEFAULT_ARCHS[@]}")
    fi
}

parse_args "$@"

if [[ "$LIST_ONLY" == true ]]; then
    echo "Arquitecturas soportadas:"
    for arch in "${ALL_ARCHS[@]}"; do
        if check_compiler_available "$arch"; then
            echo "  ${arch}  (disponible)"
        else
            echo "  ${arch}  (requiere toolchain)"
        fi
    done
    exit 0
fi

# Validación de arquitecturas
VALID_ARCHS=()
for arch in "${SELECTED_ARCHS[@]}"; do
    if [[ -z "${ARCH_CONFIG[$arch]:-}" ]]; then
        fail "Arquitectura desconocida: ${arch}"
        echo "Disponibles: ${!ARCH_CONFIG[*]}"
        exit 1
    fi
    if check_compiler_available "$arch"; then
        VALID_ARCHS+=("$arch")
    else
        warn "Omitiendo ${arch} (toolchain no disponible)"
    fi
done

if [[ ${#VALID_ARCHS[@]} -eq 0 ]]; then
    fail "Ninguna arquitectura válida"
    exit 1
fi

if [[ "$CLEAN_BUILD" == true ]]; then
    log "Limpiando build/ y dist/..."
    rm -rf "${BUILD_DIR}" "${DIST_DIR}"
fi
mkdir -p "${BUILD_DIR}" "${DIST_DIR}"

log "tuxcorertd build-all"
echo "  BUILD_DIR = ${BUILD_DIR}"
echo "  DIST_DIR  = ${DIST_DIR}"
echo "  JOBS      = ${JOBS}"
echo "  ARCHS     = ${VALID_ARCHS[*]}"
echo

BUILT=()
FAILED=()
for arch in "${VALID_ARCHS[@]}"; do
    if build_arch "$arch"; then
        BUILT+=("$arch")
    else
        FAILED+=("$arch")
    fi
done

echo
if [[ ${#BUILT[@]} -gt 0 ]]; then
    ok "Compiladas: ${BUILT[*]}"
fi
if [[ ${#FAILED[@]} -gt 0 ]]; then
    warn "Fallaron/omitidas: ${FAILED[*]}"
fi
log "Distribuciones en ${DIST_DIR}/<arch>/"
exit 0
