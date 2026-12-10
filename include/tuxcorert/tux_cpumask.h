#ifndef TUX_CPUMASK_H
#define TUX_CPUMASK_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Features de CPU (bitflags para g_st.cpu_features) */
typedef enum {
    CPU_AVX2      = (1u << 0),
    CPU_AVX512F   = (1u << 1),
    CPU_NEON      = (1u << 2),
    CPU_SCALAR    = (1u << 3),
    CPU_VECTOR    = (1u << 4),
} tuxcorertd_cpu_feature_t;

typedef struct __attribute__((aligned(64))) {
    uint64_t w[16]; /* Soporta hasta 1024 CPUs en 2 líneas de caché */
} tux_cpumask_t;

/* Operaciones de bitboard */
void tux_cpumask_clear(tux_cpumask_t* m);
void tux_cpumask_set(tux_cpumask_t* m, uint32_t cpu);
int tux_cpumask_has(const tux_cpumask_t* m, uint32_t cpu);

/* Operaciones vectorizadas (intrínsecos o fallback).
 * Estas funciones evalúan g_st.cpu_features en tiempo de selección,
 * cayendo al camino escalar si el hardware no está disponible. */
void tux_cpumask_and(tux_cpumask_t* res, const tux_cpumask_t* a, const tux_cpumask_t* b);
void tux_cpumask_andnot(tux_cpumask_t* res, const tux_cpumask_t* a, const tux_cpumask_t* b);
int tux_cpumask_is_zero(const tux_cpumask_t* m);

/* Tests y benchmarks */
int tuxcorertd_test_bitboard_throughput(void);

#ifdef __cplusplus
}
#endif

#endif /* TUX_CPUMASK_H */
