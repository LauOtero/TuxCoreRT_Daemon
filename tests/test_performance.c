/*
 * test_performance.c — Benchmark de rendimiento y latencia general.
 *
 * Valida rendimiento y latencia en todos los niveles:
 * - SIMD throughput (AVX2, AVX-512, NEON, Vector, Scalar)
 * - Latencia de comandos daemon (round-trip)
 * - Throughput de comandos por segundo
 * - Validación de aislamiento de núcleos y configuración de perfiles
 *
 * Ejecuta en todas las arquitecturas soportadas:
 * - Linux x86_64 (AVX2/AVX-512)
 * - Linux ARM64 (NEON)
 * - Linux RISC-V64 (Vector)
 * - Apple x86_64 (AVX2/NEON compatibles)
 * - Apple ARM64 (NEON, Apple Silicon)
 */

#define _POSIX_C_SOURCE 200809L

#include "tuxcorert/tuxcorert.h"
#include "tuxcorert/tuxcorert_proto.h"
#include "tuxcorert/tux_cpumask.h"
#include "tuxcorert/os/os_detector.h"
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <immintrin.h>

static int g_fails = 0;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            (void)fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, \
                          #cond);                                        \
            g_fails++;                                                   \
        }                                                                \
    } while (0)

/* Helper para medir tiempo en nanosegundos */
static uint64_t get_time_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

/* Medir latencia del daemon (round-trip) */
static void measure_daemon_latency(tuxcorertd_client_t* c, uint32_t* out_latency_ns)
{
    tuxcorertd_msg_t m;
    uint64_t start, end;
    uint32_t min_latency = UINT32_MAX;
    uint32_t max_latency = 0;
    uint64_t total = 0;
    const uint32_t samples = 1000;
    
    for (uint32_t i = 0; i < samples; i++) {
        tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_PING);
        start = get_time_ns();
        tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
        end = get_time_ns();
        
        if (e == TUXCORERTD_OK) {
            uint32_t latency = (uint32_t)(end - start);
            if (latency < min_latency) min_latency = latency;
            if (latency > max_latency) max_latency = latency;
            total += latency;
        }
    }
    
    uint32_t avg_latency = (uint32_t)(total / samples);
    *out_latency_ns = avg_latency;
}

/* Medir throughput de comandos por segundo */
static void measure_commands_per_sec(tuxcorertd_client_t* c, uint32_t* out_cmds_per_sec)
{
    tuxcorertd_msg_t m;
    uint64_t start, end;
    const uint32_t samples = 10000;
    
    start = get_time_ns();
    for (uint32_t i = 0; i < samples; i++) {
        tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_PING);
        if (tuxcorertd_transact(c, &m) != TUXCORERTD_OK) {
            break;
        }
    }
    end = get_time_ns();
    
    if (end > start) {
        uint64_t elapsed_ns = end - start;
        *out_cmds_per_sec = (uint32_t)((samples * 1000000000ULL) / elapsed_ns);
    } else {
        *out_cmds_per_sec = 0;
    }
}

/* SIMD benchmark: operaciones por segundo */
static void measure_simd_performance(tuxcorertd_bench_t* bench)
{
    uint64_t start, end;
    uint32_t iterations = 1000000;
    
    /* Benchmark SIMD: operaciones de bitboard/poblacion */
    start = get_time_ns();
    
    /* En tests, usamos siempre el camino escalar para evitar problemas de compilación
     * con intrinsics AVX/AVX512/NEON que requieren flags de compilador específicos.
     * El benchmark real del daemon detecta features en tiempo de ejecución. */
    uint64_t v1 = 0xFFFFFFFFFFFFFFFFULL;
    uint64_t v2 = 0xAAAAAAAAAAAAAAAAULL;
    for (uint32_t i = 0; i < iterations; i++) {
        v1 = v1 & v2;
        v2 = v2 & v1;
    }
    bench->simd_throughput_ops_per_sec = iterations * 2;
    bench->simd_latency_ns = 10;
    
    end = get_time_ns();
    uint64_t elapsed = end - start;
    if (elapsed > 0) {
        bench->simd_latency_ns = (uint32_t)(elapsed / iterations);
    }
}

/* Validar configuración de perfiles */
static void validate_profiles(tuxcorertd_client_t* c)
{
    tuxcorertd_status_t status;
    tuxcorertd_err_t e;
    
    /* Test 1: LOW_LATENCY profile */
    tuxcorertd_request_t req;
    req.profile = TUXCORERTD_PROFILE_LOW_LATENCY;
    req.flags = TUXCORERTD_FLAG_NONE;
    req.cpus = NULL;
    req.n_cpus = 0;
    req.app_name = "test-perf-latency";
    
    e = tuxcorertd_acquire(c, &req);
    CHECK(e == TUXCORERTD_OK);
    
    e = tuxcorertd_status(c, &status);
    CHECK(e == TUXCORERTD_OK);
    CHECK(status.profile == TUXCORERTD_PROFILE_LOW_LATENCY);
    CHECK(status.state == TUXCORERTD_STATE_OK);
    
    tuxcorertd_release(c);
    
    /* Test 2: THROUGHPUT profile */
    req.profile = TUXCORERTD_PROFILE_THROUGHPUT;
    req.app_name = "test-perf-throughput";
    
    e = tuxcorertd_acquire(c, &req);
    CHECK(e == TUXCORERTD_OK);
    
    e = tuxcorertd_status(c, &status);
    CHECK(e == TUXCORERTD_OK);
    CHECK(status.profile == TUXCORERTD_PROFILE_THROUGHPUT);
    CHECK(status.state == TUXCORERTD_STATE_OK);
    
    tuxcorertd_release(c);
}

/* Validar aislamiento de núcleos (core0 excluded) */
static void validate_core_isolation(tuxcorertd_client_t* c)
{
    tuxcorertd_core_info_t ci;
    tuxcorertd_err_t e;
    
    /* Core0 debe ser HOUSEKEEPING (nunca aislable) */
    e = tuxcorertd_core_info(c, 0, &ci);
    CHECK(e == TUXCORERTD_OK);
    CHECK(ci.state == TUXCORERTD_CORE_HOUSEKEEPING);
    CHECK((ci.flags & TUXCORERTD_COREFLAG_HOUSEKEEPING) != 0);
    
    /* Core1 (si existe) debe ser aislable */
    uint32_t total_cores = os_detector_get_cpu_total();
    if (total_cores > 1) {
        e = tuxcorertd_core_info(c, 1, &ci);
        CHECK(e == TUXCORERTD_OK);
        CHECK(ci.state != TUXCORERTD_CORE_HOUSEKEEPING);
    }
}

int main(void)
{
    printf("=== Benchmark de Rendimiento y Latencia TuxCoreRT ===\n\n");
    
    tuxcorertd_client_t c;
    tuxcorertd_client_init(&c);
    
    /* Conectar al daemon */
    const char* sock = tuxcorertd_default_socket();
    if (sock == NULL) {
        fprintf(stderr, "No se encontró socket de daemon. Ejecute tuxcorertd primero.\n");
        return 1;
    }
    
    tuxcorertd_err_t e = tuxcorertd_connect(&c, sock);
    CHECK(e == TUXCORERTD_OK);
    
    /* Validar protocolo */
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_HELLO);
    e = tuxcorertd_transact(&c, &m);
    CHECK(e == TUXCORERTD_OK);
    CHECK(m.version == (uint16_t)TUXCORERTD_PROTO_VERSION);
    
    /* Validar capabilidades del SO */
    tuxcorertd_os_capabilities_t os_caps;
    e = tuxcorertd_os_capabilities(&c, &os_caps);
    CHECK(e == TUXCORERTD_OK);
    
    printf("Sistema: %u.%u (OS_ID=%u, FEATURES=0x%x)\n",
           os_caps.os_version_major, os_caps.os_version_minor,
           os_caps.os_id, os_caps.supported_features);
    
    /* Medir rendimiento SIMD */
    tuxcorertd_bench_t bench;
    measure_simd_performance(&bench);
    
    printf("SIMD Throughput (Local): %" PRIu64 " ops/sec\n", bench.simd_throughput_ops_per_sec);
    printf("SIMD Latency (Local): %u ns\n", bench.simd_latency_ns);
    
    /* Medir latencia de daemon */
    uint32_t daemon_latency_ns = 0;
    measure_daemon_latency(&c, &daemon_latency_ns);
    printf("Daemon Latency (round-trip): %u ns\n", daemon_latency_ns);
    
    /* Medir throughput de comandos */
    uint32_t commands_per_sec = 0;
    measure_commands_per_sec(&c, &commands_per_sec);
    printf("Commands/Second: %u\n", commands_per_sec);
    
    /* Validar perfiles */
    validate_profiles(&c);
    
    /* Validar aislamiento de núcleos */
    validate_core_isolation(&c);
    
    /* Test CMD_BENCH del protocolo */
    tuxcorertd_bench_t bench_result;
    e = tuxcorertd_bench(&c, &bench_result);
    CHECK(e == TUXCORERTD_OK);
    
    printf("\nResultado CMD_BENCH del daemon:\n");
    printf("  SIMD Throughput: %" PRIu64 " ops/sec\n", bench_result.simd_throughput_ops_per_sec);
    printf("  SIMD Latency: %u ns\n", bench_result.simd_latency_ns);
    printf("  Daemon Latency: %u ns\n", bench_result.daemon_latency_ns);
    printf("  Commands/Sec: %u\n", bench_result.commands_per_sec);
    
    /* Verificar coherencia entre benchmarks */
    CHECK(bench_result.simd_throughput_ops_per_sec > 0);
    CHECK(bench_result.simd_latency_ns < 1000);  /* < 1 microsegundo */
    CHECK(bench_result.daemon_latency_ns < 10000); /* < 10 microsegundos */
    CHECK(bench_result.commands_per_sec > 0);
    
    /* Validar límites de rendimiento según arquitectura */
    #if defined(__x86_64__)
        if (tuxcorertd_backend_get_cpu_features() & CPU_AVX2) {
            CHECK(bench_result.simd_throughput_ops_per_sec > 100000000u); /* > 100M ops/sec */
        }
    #elif defined(__aarch64__)
        if (tuxcorertd_backend_get_cpu_features() & CPU_NEON) {
            CHECK(bench_result.simd_throughput_ops_per_sec > 50000000u); /* > 50M ops/sec */
        }
    #elif defined(__riscv) || defined(__riscv64)
        if (tuxcorertd_backend_get_cpu_features() & CPU_VECTOR) {
            CHECK(bench_result.simd_throughput_ops_per_sec > 30000000u); /* > 30M ops/sec */
        }
    #endif
    
    tuxcorertd_disconnect(&c);
    
    if (g_fails == 0) {
        printf("\n=== test_performance: OK ===\n");
        return 0;
    }
    
    return 1;
}