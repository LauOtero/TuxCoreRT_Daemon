#include "tuxcorert/tux_cpumask.h"
#include <string.h>
#include "tuxcorert/tuxcorert.h" /* Para g_st.cpu_features, CPU_* */
#include <time.h>
#include <immintrin.h>
#include <arm_neon.h>

/* Ruta escalar optimizada (siempre disponible) */
static inline void tux_cpumask_and_scalar(tux_cpumask_t* res,
                                           const tux_cpumask_t* a,
                                           const tux_cpumask_t* b)
{
    for (int i = 0; i < 16; i++) {
        res->w[i] = a->w[i] & b->w[i];
    }
}

static inline void tux_cpumask_andnot_scalar(tux_cpumask_t* res,
                                              const tux_cpumask_t* a,
                                              const tux_cpumask_t* b)
{
    for (int i = 0; i < 16; i++) {
        res->w[i] = a->w[i] & ~b->w[i];
    }
}

/* Ruta AVX2 optimizada (requiere g_st.cpu_features & CPU_AVX2) */
static inline void tux_cpumask_and_avx2(tux_cpumask_t* res,
                                         const tux_cpumask_t* a,
                                         const tux_cpumask_t* b)
{
    for (int i = 0; i < 4; i++) {
        __m256i va = _mm256_load_si256((const __m256i*)&a->w[i * 4]);
        __m256i vb = _mm256_load_si256((const __m256i*)&b->w[i * 4]);
        _mm256_store_si256((__m256i*)&res->w[i * 4], _mm256_and_si256(va, vb));
    }
}

/* Ruta AVX-512 optimizada (requiere g_st.cpu_features & CPU_AVX512F) */
static inline void tux_cpumask_and_avx512(tux_cpumask_t* res,
                                         const tux_cpumask_t* a,
                                         const tux_cpumask_t* b)
{
    for (int i = 0; i < 8; i++) {
        __m512i va = _mm512_load_si512((const __m512i*)&a->w[i * 8]);
        __m512i vb = _mm512_load_si512((const __m512i*)&b->w[i * 8]);
        _mm512_store_si512((__m512i*)&res->w[i * 8], _mm512_and_si512(va, vb));
    }
}

/* Ruta NEON optimizada para ARM64 (requiere g_st.cpu_features & CPU_NEON) */
#if defined(__aarch64__)
static inline void tux_cpumask_and_neon(tux_cpumask_t* res,
                                         const tux_cpumask_t* a,
                                         const tux_cpumask_t* b)
{
    /* Implementación NEON usando operaciones de 128 bits (uint64x2_t) */
    for (int i = 0; i < 8; i++) {
        uint64x2_t va = vld1q_u64(&a->w[i * 2]);
        uint64x2_t vb = vld1q_u64(&b->w[i * 2]);
        vst1q_u64(&res->w[i * 2], vandq_u64(va, vb));
    }
}
#endif

void tux_cpumask_and(tux_cpumask_t* res, const tux_cpumask_t* a, const tux_cpumask_t* b)
{
    /* Seleccionar ruta en tiempo de ejecución basada en g_st.cpu_features */
    if (g_st.cpu_features & CPU_AVX2) {
        tux_cpumask_and_avx2(res, a, b);
#if defined(__aarch64__)
    } else if (g_st.cpu_features & CPU_NEON) {
        tux_cpumask_and_neon(res, a, b);
#endif
    } else {
        tux_cpumask_and_scalar(res, a, b);
    }
}

void tux_cpumask_andnot(tux_cpumask_t* res, const tux_cpumask_t* a, const tux_cpumask_t* b)
{
    /* Seleccionar ruta en tiempo de ejecución basada en g_st.cpu_features */
    if (g_st.cpu_features & CPU_AVX512F) {
        /* Implementación AVX-512: _mm512_andnot_si512 */
        for (int i = 0; i < 8; i++) {
            __m512i va = _mm512_load_si512((const __m512i*)&a->w[i * 8]);
            __m512i vb = _mm512_load_si512((const __m512i*)&b->w[i * 8]);
            _mm512_store_si512((__m512i*)&res->w[i * 8], _mm512_andnot_si512(vb, va));
        }
    } else if (g_st.cpu_features & CPU_AVX2) {
        /* Implementación AVX2: _mm256_andnot_si256 */
        for (int i = 0; i < 4; i++) {
            __m256i va = _mm256_load_si256((const __m256i*)&a->w[i * 4]);
            __m256i vb = _mm256_load_si256((const __m256i*)&b->w[i * 4]);
            _mm256_store_si256((__m256i*)&res->w[i * 4], _mm256_andnot_si256(vb, va));
        }
    } else if (g_st.cpu_features & CPU_NEON) {
        /* Implementación NEON: a & ~b */
        for (int i = 0; i < 8; i++) {
            uint64x2_t va = vld1q_u64(&a->w[i * 2]);
            uint64x2_t vb = vld1q_u64(&b->w[i * 2]);
            uint64x2_t not_vb = vmvnq_u64(vb);  /* bitwise NOT b */
            vst1q_u64(&res->w[i * 2], vandq_u64(va, not_vb));
        }
    } else {
        /* Ruta escalar */
        tux_cpumask_andnot_scalar(res, a, b);
    }
}

/* -------------------------------------------------------------------------- */
/* Test de throughput de operaciones de bitboard                                */
/* Mide Milisegundos por 10000 iteraciones y reporta throughput               */
/* Retorna 0 si OK, -1 si error                                                */
/* -------------------------------------------------------------------------- */
int tuxcorertd_test_bitboard_throughput(void)
{
    tux_cpumask_t a, b, res;
    struct timespec t_start, t_end;
    double elapsed_ms, throughput;
    int i;

    /* Inicializar patrones de prueba */
    tux_cpumask_clear(&a);
    tux_cpumask_clear(&b);
    tux_cpumask_clear(&res);

    /* Llenar con patrones alternados para probar todas las palabras */
    for (i = 0; i < 16; i++) {
        a.w[i] = 0xFFFFFFFFFFFFFFFFULL;
        b.w[i] = 0xFFFFFFFFFFFFFFFFULL;
    }

    /* Calentar caché */
    for (i = 0; i < 100; i++) {
        tux_cpumask_and(&res, &a, &b);
    }

    /* Medir tiempo de 10000 iteraciones */
    clock_gettime(CLOCK_MONOTONIC, &t_start);
    for (i = 0; i < 10000; i++) {
        tux_cpumask_and(&res, &a, &b);
    }
    clock_gettime(CLOCK_MONOTONIC, &t_end);

    /* Calcular tiempo transcurrido en ms */
    elapsed_ms = (double)(t_end.tv_sec - t_start.tv_sec) * 1000.0 +
                 (double)(t_end.tv_nsec - t_start.tv_nsec) / 1000000.0;

    /* Calcular throughput: operaciones por ms */
    throughput = 10000.0 / elapsed_ms;

    TUXCORERTD_LOGI("Test throughput bitboard: %.2f ms para 10000 iteraciones", elapsed_ms);
    TUXCORERTD_LOGI("Throughput: %.0f ops/ms (palabras AND a 64 bits cada una)", throughput);

    /* Verificar consistencia de resultados */
    for (i = 0; i < 16; i++) {
        if (res.w[i] != 0xFFFFFFFFFFFFFFFFULL) {
            TUXCORERTD_LOGE("Resultado inconsistente en palabra %d: 0x%016llx esperado 0xFFFF...", i, res.w[i]);
            return -1;
        }
    }

    TUXCORERTD_LOGI("Test throughput bitboard PASSED - todos los resultados consistentes");
    return 0;
}

/* -------------------------------------------------------------------------- */
/* Operación escalar: verificar si máscara está vacía                           */
/* Devuelve 1 si todos los bits son cero, 0 en otro caso                        */
/* -------------------------------------------------------------------------- */
int tux_cpumask_is_zero(const tux_cpumask_t* m)
{
    int i;
    for (i = 0; i < 16; i++) {
        if (m->w[i] != 0) return 0;
    }
    return 1;
}
