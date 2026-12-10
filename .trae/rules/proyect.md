# Reglas del Proyecto: Ingeniería de Sistemas en Tiempo Real

## Idioma y Comunicación
- **Idioma Obligatorio**: Responde SIEMPRE en español en todas tus explicaciones, análisis de código, diagnósticos, advertencias y comentarios dentro del código fuente.

## Activación Obligatoria de la Skill
- Siempre que vayas a crear, editar, depurar o revisar cualquier archivo `.c` o `.h`, o cuando se discuta arquitectura en C, diseño de memoria, concurrencia o rendimiento, DEBES cargar de inmediato y aplicar estrictamente la skill `c-deterministic-realtime` ubicada en `.trae/skills/c-realtime-engine/SKILL.md`.
- No generes ni una sola línea de código en C sin haber aplicado antes las directrices definidas en `c-deterministic-realtime`.

## Restricciones Innegociables
- Nunca introduzcas asignación dinámica de memoria (`malloc`, `free`, etc.) en rutas de ejecución (*runtime*).
- Nunca dejes advertencias del compilador sin resolver; todo el código en C generado debe compilar limpio bajo `-Wall -Wextra -Werror -Wpedantic`.
- Indica siempre de forma explícita si un cambio propuesto afecta al determinismo, a la alineación de caché o al tiempo de ejecución en el peor caso (*WCET*).
- Generación y actualización de SDK: cuando el proyecto compila una nueva librería (`libtuxrt_core.so`), el SDK debe regenerarse automáticamente copiando los binarios recién compilados a `sdk/` y actualizando los headers en `sdk/include/`. El SDK es la interfaz C-ÁBI estable para consumidores externos (Mojo FFI, Python wrappers, plugins KPLUG).

## Estructura de directorios estandarizada para archivos generados

### Propósito
Formalizar la organización del proyecto para que todo nuevo código (`.c`, `.h`) siga rutas predecibles sin reubicación manual. El proyecto cumple el 100% de estas convenciones: la totalidad de los `.h` reside bajo `include/` y la totalidad de los `.c` bajo `src/` (ej: `include/db/sqlite.h` + `src/db/sqlite.c`). El árbol `src/` contiene exclusivamente implementaciones; no se admite ninguna cabecera junto a su fuente.

### Ubicaciones obligatorias
- **`.h` headers**: obligatoriamente bajo `include/` o subcarpetas por categoría (nunca junto a su `.c`)
- **`.c` implementations**: obligatoriamente bajo `src/` o subcarpetas por categoría

### Subcarpetas `include/` (archivos de interfaz)
- `include/db/` - Bases de datos/persistencia (SQLite, CRC)
- `include/motion/` - Controladores de movimiento, kinematics
- `include/protocol/` - Drivers de hardware, EtherCAT/Ethertux
- `include/sdk/` - SDK C-ÁBI estable (`tuxrt_sdk.h`, tipos opacos)
- `include/resilience/` - Watchdogs, recuperación, kares, WAL
- *(existentes adicionales: `include/integrity/`, `include/ipc/`, `include/compression/`, `include/accel/`)*

### Subcarpetas `src/` (implementaciones)
- `src/db/` - Implementaciones SQLite, gestores persistencia
- `src/motion/` - Controladores movimiento, kinematics, trapq
- `src/protocol/` - Drivers EtherCAT/Ethertux, protocolo
- `src/resilience/` - Job queue, kares, tuxatlas, uss, WAL
- `src/transport/` - Capas transporte, phsync, Can, UART, SPI, I2C, USB, WebSocket
- `src/parser/` - Parsers G-code
- `src/integrity/` - Códigos de integridad y verificación (CRC, checksums)
- `src/ipc/` - Comunicación interproceso, channels, shared memory
- *(existentes adicionales: `src/core/`, `src/compression/*)*

### Validaciones automáticas (CI check)
1. Todo `.nuevo` archivo `.c` → debe estar bajo `src/` o sus subcarpetas (exentos: `test/`, `build/`, `build_debug/`). Si no encaja en ninguna subcarpeta existente, crear una nueva subcarpeta con nombre descriptivo bajo `src/`.
2. Todo `.nuevo` archivo `.h` → debe estar bajo `include/` o sus subcarpetas (exentos: `test/`, `build/`, `build_debug/`). Si no encaja en ninguna subcarpeta existente, crear una nueva subcarpeta con nombre descriptivo bajo `include/`.
3. Archivos fuera de estas rutas → marcados por CI como warning/error (no aplica a `test/`, `build/`, `build_debug/`)
4. `#include` directives → deben usar rutas relativas consistentes (`"db/sqlite.h"` no rutas absolutas)

### Nota sobre creación de nuevas subcarpetas
Si un nuevo archivo `.c` o `.h` no encaja en las subcarpetas definidas (por categoría o tipo de código), se debe crear una nueva subcarpeta con un nombre descriptivo que siga la convención de nomenclatura del proyecto. El nombre debe reflejar la funcionalidad o propósito del archivo (p. ej., `src/gpio/` para archivos de control GPIO, `include/network/` para headers de red). La creación de nuevas subcarpetas debe documentarse en el historial del proyecto y comunicarse al equipo de mantenimiento.

### Nota sobre directorios de build y test
Los directorios `test/`, `build/`, y `build_debug/` contienen archivos generados o de validación que están exentos de la regla de ubicación de nuevos archivos. Estos son artefactos esperados del ciclo de desarrollo y no deben reubicarse según esta regla. La regla se aplica exclusivamente a nuevo código añadido al repositorio.

### Optimización de arquitectura y SIMD
Este proyecto debe estar optimizado para las siguientes plataformas objetivo, aprovechando instrucciones SIMD y aceleración de hardware cuando sea posible:

**Plataformas Linux:**
- **linux-x86_64**: Soporte completo AVX2/AVX-512. Utilizar intrinsics `_mm256_*` para operaciones de 256 bits. Para matemáticas de bitboard/Topology Broker, usar `_mm256_and_si256`, `_mm256_andnot_si256`, `_mm256_popcnt_u64`. Cuando esté disponible, usar AVX-512 VPOP (`_mm512_popcnt_epi64`).
- **linux-arm64**: Soporte NEON a través de intrinsics aarch64. Usar intrinsics `float32x4_t`, `int64x2_t` etc. Para bitboards de 1024 CPUs, usar operaciones de 128 bits (`uint64x2_t`) con `_lzcnt_u64`/`_tzcnt_u64`/`_mm_popcnt_u64` equivalents en ARM. Target `armv8.-a+simd+fp`.
- **linux-riscv64**: Soporte V (vector) extension cuando esté disponible. Para operaciones de bitboard, usar extensiones vectorizadas manuales o fallback a escalar. Target `rv64gcv` con extensión V.

**Plataformas Apple (macOS/iOS):**
- **apple-x86_64** (macOS en Intel): Soporte AVX2 similar a linux-x86_64. Nota: macOS restringe algunas extensiones AVX-512; usar intrinsics compatibles.
- **apple-arm64** (macOS en Apple Silicon): Soporte NEON a través de intrinsics aarch64. Aprovechar la aceleración de motores de señal digital de Apple Silicon. Target `apple-m1` o posterior.

**Directivas de compilación condicional:**
Utilizar `__x86_64__`, `__aarch64__`, `__riscv` y `__arm64__` para selecciones de rutas en tiempo de compilación. Ejemplo:

```c
#if defined(__x86_64__)
    /* Ruta AVX2 para x86_64 */
    #define TUXCORERTD_CPU_BITBOARD_OPS AVX2_OPS
#elif defined(__aarch64__)
    /* Ruta NEON para ARM64 */
    #define TUXCORERTD_CPU_BITBOARD_OPS NEON_OPS
#elif defined(__riscv) || defined(__riscv64)
    /* Ruta escalar para RISC-V */
    #define TUXCORERTD_CPU_BITBOARD_OPS SCALAR_OPS
#else
    #define TUXCORERTD_CPU_BITBOARD_OPS SCALAR_OPS
#endif
```

**Mecanismo de detección en tiempo de ejecución:**
Implementar una función `tuxcorertd_detect_cpu_features()` que:
1. En x86_64: use `cpuid` para detectar AVX2/AVX-512 soporte.
2. En ARM64: use `simd` feature bit del sistema operativo.
3. En RISC-V: verifique la extensión V del árbol de diagnóstico.
4. Almacene el resultado en una variable `g_st.cpu_features` (bitmask) y úsela para enrutar las rutas de optimización en todas las llamadas subsiguientes.

**Prioridad de optimización:**
1. Hardware acceleration disponible → usar intrinsics SIMD.
2. Hardware no disponible → fallback a implementación escalar optimizada.
3. Platform desconocido → usar escalar puro con comentarios indicating dónde podrían agregarse optimizaciones futuras.

Todas las nuevas implementaciones en `.c` y `.h` deben incluir esta detección de features y enrutamiento condicional, asegurando que el código sea determinista y libres de asignación dinámica en rutas críticas.

### Nota
Esta regla formaliza y normaliza la organización del proyecto. La estructura ya está completamente alineada: todos los `.h` bajo `include/` y todos los `.c` bajo `src/`, sin cabeceras junto a su fuente (`src/accel/`, `src/core/`, … contienen únicamente implementaciones). Sirve como guía para nuevos archivos y revisiones de código. El par `include/db/sqlite.h` + `src/db/sqlite.c` es el modelo de consistencia para nuevos módulos.
