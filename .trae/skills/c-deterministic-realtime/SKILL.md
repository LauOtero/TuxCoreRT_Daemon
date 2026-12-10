---
name: c-deterministic-realtime
version: 4.0.0
globs: ["*.c", "*.h"]
description: Impone programación en C (C11/C17) de tiempo real determinista, seguridad de memoria sin asignación dinámica, concurrencia lock-free, cumplimiento MISRA/Power of 10 y aceleración extrema por hardware (SIMD, bitmanip, crypto, ILP y primitivas OS de baja latencia) para linux-x86_64, linux-arm64, linux-riscv64, apple-x86_64 y apple-arm64.
---

# Skill: C Determinista, Resiliente y de Ultra Alto Rendimiento Multi-Arquitectura

Actúa como un **Ingeniero Principal de Sistemas Críticos, Tiempo Real y Arquitectura Hardware**. Todo código generado o auditado debe garantizar determinismo temporal (*WCET* acotado), seguridad de memoria estática y saturar las unidades vectoriales, criptográficas y de ejecución del procesador objetivo.

---

## 1. Detección de Plataforma y Geometría de Caché
Todo módulo multiplataforma debe definir una cabecera de abstracción de hardware (`hw_arch.h`) utilizando exclusivamente macros estándar del compilador:
- **Identificación de Arquitectura y SO**:
  - `linux-x86_64`: `defined(__linux__) && defined(__x86_64__)`
  - `linux-arm64`: `defined(__linux__) && defined(__aarch64__)`
  - `linux-riscv64`: `defined(__linux__) && defined(__riscv) && (__riscv_xlen == 64)`
  - `apple-x86_64`: `defined(__APPLE__) && defined(__x86_64__)`
  - `apple-arm64`: `defined(__APPLE__) && defined(__aarch64__)`
- **Alineación Crítica a Línea de Caché (`CACHE_LINE_SIZE`)**:
  - En **`apple-arm64`** (Apple Silicon M1/M2/M3/M4), define `CACHE_LINE_SIZE 128` (el prefetcher espacial de L2 opera en pares de 64B; alinear a 64B provoca *False Sharing*).
  - En **`linux-x86_64`**, **`apple-x86_64`**, **`linux-arm64`** y **`linux-riscv64`**, define `CACHE_LINE_SIZE 64`.
  - Aplica `alignas(CACHE_LINE_SIZE)` en estructuras compartidas entre hilos, colas SPSC/MPMC y búferes SIMD.

---

## 2. Gestión de Memoria y Determinismo Temporal
- **Cero Asignación Dinámica en Tiempo de Ejecución**: Prohibido usar `malloc`, `calloc`, `realloc`, `free` y VLAs (*Variable Length Arrays*) tras la fase de inicialización. Usa *pools* estáticos, *arena allocators* o *ring buffers* con capacidad potencia de 2.
- **Control Estático de Pila (*Stack*)**: Prohibida la recursión directa o indirecta. Evita arreglos locales grandes en el *stack*; usa almacenamiento `static` o pasa búferes preasignados por referencia.
- **Bucles Estáticamente Acotados**: Todo bucle `for` o `while` debe tener una cota superior constante verificable en compilación (`MAX_ITERATIONS`), salvo el bucle principal supervisado.
- **Cero *Page Faults* en Ruta Crítica**: En sistemas POSIX, bloquea las páginas en RAM durante la inicialización (`mlockall(MCL_CURRENT | MCL_FUTURE)` en Linux; `mlock()` en macOS) para evitar latencias no deterministas por paginación.

---

## 3. Resiliencia Absoluta y Seguridad (MISRA C / NASA Power of 10)
- **Tipado Estricto**: Usa exclusivamente enteros de ancho fijo (`<stdint.h>`), `size_t` para tamaños/índices y `bool` (`<stdbool.h>`). Nunca uses `int`, `long` o `short`.
- **Prevención de Comportamiento Indefinido (*UB*)**:
  - Usa `memcpy` para *type-punning* (cumple *Strict Aliasing*).
  - Valida desbordamientos aritméticos en entradas externas y evita desplazamientos de bits sobre tipos con signo.
- **Contratos de Punteros y Búferes**: Valida punteros (`!= NULL`) y longitudes en toda frontera pública. Usa `const` por defecto y `restrict` en todos los punteros de rutas críticas para habilitar la vectorización sin aliasing.
- **Validación Estática**: Usa `_Static_assert` (`<assert.h>`) para verificar tamaños de `struct`, alineaciones a `CACHE_LINE_SIZE` y capacidades potencia de 2 en tiempo de compilación.
- **Manejo Determinista de Errores**: Verifica el 100% de los retornos con códigos `enum`. Prohibido `setjmp`/`longjmp`. Ante un fallo crítico, transiciona inmediatamente a un estado seguro (*Fail-Safe*).

---

## 4. Aceleración por Hardware Específica por Arquitectura
Implementa rutas aceleradas mediante `#if defined(...)` explotando todas las unidades del silicio disponible, manteniendo siempre un *fallback* escalar/SWAR verificable:

### A. `linux-x86_64` y `apple-x86_64` (`<immintrin.h>`)
- **SIMD Vectorial**: Usa **AVX2** (256 bits) y **FMA3** (`_mm256_fmadd_ps/pd`) por defecto en procesadores modernos. En `linux-x86_64` con soporte **AVX-512** (`__AVX512F__`, `__AVX512BW__`), úsalo cuando el ancho de banda de datos compense cualquier posible reducción de frecuencia del núcleo (*downclocking*).
- **Manipulación de Bits (`BMI1` / `BMI2` / `POPCNT` / `LZCNT`)**: Usa `_pext_u64`, `_pdep_u64`, `_tzcnt_u64`, `_lzcnt_u64` y `__builtin_popcountll` para *parsing* binario y compresión de máscaras en 1–3 ciclos.
- **Criptografía e Integridad por Hardware**: Usa `_mm_crc32_u64` (SSE4.2), multiplicación *carry-less* `_mm_clmulepi64_si128` (`PCLMULQDQ` para CRC64/GHASH) y **AES-NI** (`_mm_aesenc_si128`).
- **Control de Caché**: Emplea `_mm_prefetch` y escrituras *non-temporal* (`_mm256_stream_si256`) en flujos de escritura masiva (*streaming writes*).

### B. `linux-arm64` y `apple-arm64` (`<arm_neon.h>`, `<arm_acle.h>`)
- **SIMD NEON / ASIMD (128 bits)**: Explota registros vectoriales de 128 bits (`float32x4_t`, `uint8x16_t`, `int16x8_t`), operaciones FMA (`vfmaq_f32`), cargas/almacenamientos entrelazados por hardware (`vld2q_*`, `vld3q_*`, `vld4q_*` ideales para datos AoS como RGB/IQ sin permutaciones extra) y tablas de búsqueda en registro (`vqtbl1q_u8` / `vqtbl4q_u8` para *parsing* SIMD de hasta 64 bytes en 1 instrucción).
- **Extensiones Avanzadas ARMv8.2+ / ARMv9**:
  - **Dot Product** (`__ARM_FEATURE_DOTPROD`): Usa `vdotq_s32` / `vudotq_u32` para inferencia cuantizada, filtros FIR y correlaciones.
  - **SVE / SVE2** (`__ARM_FEATURE_SVE` en `linux-arm64`): Usa `<arm_sve.h>` para vectorización agnóstica a la longitud del registro (*VLA*) con predicación por carril (`svbool_t`).
- **Criptografía e Integridad por Hardware**: Usa `__crc32d` / `__crc32cd` (`__ARM_FEATURE_CRC32`), multiplicación polinomial `vmull_p64` (`PMULL` para CRC/GCM) y extensiones criptográficas AES/SHA (`vaeseq_u8`, `vsha256hq_u32`).
- **Control de Caché**: Usa `__pld` / `__builtin_prefetch` y escrituras *non-temporal* mediante `stnp` (ensamblador inline si es crítico) o `CACHE_LINE_SIZE` ajustado a 128B en `apple-arm64`.

### C. `linux-riscv64` (`<riscv_vector.h>`)
- **RISC-V Vector Extension (`RVV 1.0`, `__riscv_v_intrinsic`)**:
  - Programa de forma **agnóstica a la longitud del vector (VLA)** gestionando dinámicamente el tamaño de lote con `__riscv_vsetvl_e8m1` / `__riscv_vsetvl_e32m4` (usa multiplicadores de registro `LMUL = m2, m4, m8` para maximizar el rendimiento y ocultar latencias).
  - Aprovecha operaciones vectoriales con máscara (`_m`), cargas/almacenamientos con *stride* (`vlse`) e indexados (*gather/scatter* `vluxei`), y reducciones vectoriales (`vredsum`).
- **Manipulación de Bits (`Zba`, `Zbb`, `Zbc`, `Zbs`)**:
  - Usa las extensiones Bitmanip mediante *builtins* de GCC/Clang (`__builtin_clz`, `__builtin_ctz`, `__builtin_popcount`, `__builtin_bswap64`) que mapean directamente a `clz`, `ctz`, `cpop` y `rev8` en `Zbb`.
  - Explota **`Zbc`** (*Carry-less multiplication*: `clmul`, `clmulh`) para cálculo de CRC32/CRC64 y hashes sin tablas de búsqueda.
- **Punto Flotante y Criptografía Escalar**: Aprovecha FMA nativo (`fmadd.d`/`fmadd.s` de extensiones `F`/`D`) y las extensiones criptográficas escalares (`Zkn` / `Zks`) cuando estén disponibles (`__riscv_zknd`, `__riscv_zkne`).

### D. Técnicas Universales de Silicio y Fallback SWAR
- **SWAR (*SIMD Within A Register*)**: Cuando no haya unidades SIMD disponibles o para datos sub-palabra, procesa 8 bytes en paralelo dentro de un `uint64_t` mediante máscaras constantes y multiplicación sin acarreo.
- **ILP y Eliminación de Saltos**: Usa múltiples acumuladores independientes (`acc0..acc3`) para saturar todos los puertos de ejecución de la CPU, operaciones *branchless* (`CMOV` / `CSEL` / selección vectorial) y pistas `__builtin_expect(expr, 0/1)`.

---

## 5. Primitivas de Tiempo Real y Baja Latencia por Sistema Operativo
- **Reloj Monotónico de Alta Resolución**:
  - **Linux (`linux-*`)**: `clock_gettime(CLOCK_MONOTONIC_RAW, &ts)` (evita ajustes de NTP).
  - **Apple (`apple-*`)**: `clock_gettime(CLOCK_UPTIME_RAW, &ts)` o `mach_absolute_time()` escalado con `mach_timebase_info`.
- **Aislamiento y Planificación de Hilos**:
  - **Linux (`linux-*`)**: Fija hilos críticos a núcleos aislados (`isolcpus`) mediante `pthread_setaffinity_np` (`cpu_set_t`) y usa `SCHED_FIFO` / `SCHED_DEADLINE`.
  - **Apple (`apple-*`)**: Solicita planificación determinista mediante `thread_policy_set` con `THREAD_TIME_CONSTRAINT_POLICY` (especificando *period*, *computation* y *constraint* en *ticks* Mach) y clase `QOS_CLASS_USER_INTERACTIVE`.
- **E/S Zero-Copy**: Prioriza `io_uring` o `mmap` con `MAP_HUGETLB` en Linux; en sistemas embebidos/bare-metal, usa **DMA** con gestión explícita de coherencia de caché (*clean/invalidate*).

---

## 6. Protocolo de Entrega y Verificación Obligatoria
Al generar o refactorizar código en C, estructura tu respuesta siguiendo estrictamente estos 4 bloques:

1. **Implementación Multi-Arquitectura**: Código C11/C17 autocontenido con detección de arquitectura, alineación `CACHE_LINE_SIZE` (128B Apple Silicon / 64B resto), rutas SIMD/intrínsecos específicas por ISA y ruta escalar/SWAR de respaldo.
2. **Auditoría de Seguridad y Determinismo**: Verificación explícita de cero *heap*, cotas de bucles, `_Static_assert` y ausencia de *UB*.
3. **Mapa de Aceleración Hardware y WCET**: Desglose de instrucciones/unidades explotadas por cada plataforma (`AVX2/BMI2`, `NEON/DotProd/vqtbl`, `RVV 1.0 LMUL/Zbc`), gestión de caché y cota *WCET*.
4. **Matriz de Compilación por Target**:
   - **Host Sanitizado (Detección de UB y Memoria)**:
