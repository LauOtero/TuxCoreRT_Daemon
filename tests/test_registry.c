/*
 * test_registry.c — Pruebas del registro de leases y de la agregación de estado.
 *
 * Cubre: alta/baja de leases, búsqueda, contador de activos, perfil dominante
 * (con la prioridad documentada LOW_LATENCY > THROUGHPUT), unión de CPUs sin
 * duplicados y saturación de la tabla (sin desbordar).
 */
#define _POSIX_C_SOURCE 200809L

#include "registry.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_fails = 0;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            (void)fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, \
                          #cond);                                        \
            g_fails++;                                                   \
        }                                                                \
    } while (0)

int main(void)
{
    tuxcorertd_registry_t r;
    tuxcorertd_registry_init(&r);
    CHECK(tuxcorertd_registry_active(&r) == 0u);
    CHECK(tuxcorertd_registry_dominant_profile(&r) == (uint32_t)TUXCORERTD_PROFILE_NONE);
    CHECK(tuxcorertd_registry_find(&r, 10) == NULL);
    CHECK(tuxcorertd_registry_remove(&r, 10) == 0);

    /* --- Alta de un lease con CPUs explícitas --- */
    const uint32_t cpus_a[3] = { 4u, 5u, 6u };
    uint32_t s1 = tuxcorertd_registry_add(&r, 10, 1000, 42u, "app-a",
                                      (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT,
                                      cpus_a, 3u);
    CHECK(s1 != 0u);
    CHECK(tuxcorertd_registry_active(&r) == 1u);

    tuxcorertd_lease_t* l = tuxcorertd_registry_find(&r, 10);
    CHECK(l != NULL);
    if (l != NULL) {
        CHECK(l->fd == 10);
        CHECK(l->pid == 1000);
        CHECK(l->uid == 42u);
        CHECK(strcmp(l->app_name, "app-a") == 0);
        CHECK(l->session == s1);
        CHECK(l->profile == (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT);
        CHECK(l->n_cpus == 3u);
        CHECK(l->cpus[0] == 4u && l->cpus[1] == 5u && l->cpus[2] == 6u);
    }
    CHECK(tuxcorertd_registry_find(&r, 11) == NULL);

    /* --- Segundo lease (perfil más exigente), por otra conexión --- */
    const uint32_t cpus_b[3] = { 5u, 6u, 7u };
    uint32_t s2 = tuxcorertd_registry_add(&r, 11, 1001, 43u, "app-b",
                                      (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY,
                                      cpus_b, 3u);
    CHECK(s2 != 0u);
    CHECK(s2 != s1);
    CHECK(tuxcorertd_registry_active(&r) == 2u);

    /* --- v2: dueño de un núcleo (owner_of) --- */
    {
        const tuxcorertd_lease_t* o4 = tuxcorertd_registry_owner_of(&r, 4u);
        CHECK(o4 != NULL && o4->fd == 10);
        const tuxcorertd_lease_t* o7 = tuxcorertd_registry_owner_of(&r, 7u);
        CHECK(o7 != NULL && o7->fd == 11);
        CHECK(tuxcorertd_registry_owner_of(&r, 9u) == NULL); /* libre */
        CHECK(tuxcorertd_registry_owner_of(NULL, 4u) == NULL);
    }

    /* LOW_LATENCY domina aunque su valor numérico sea menor. */
    CHECK(tuxcorertd_registry_dominant_profile(&r) ==
          (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY);

    /* Unión de CPUs: {4,5,6} U {5,6,7} = {4,5,6,7} (sin duplicados). */
    uint32_t u[TUXCORERTD_MAX_CPUS];
    uint32_t nu = tuxcorertd_registry_union_cpus(&r, u, (uint32_t)TUXCORERTD_MAX_CPUS);
    CHECK(nu == 4u);
    {
        int found[4] = { 0, 0, 0, 0 };
        for (uint32_t i = 0u; i < nu; i++) {
            if (u[i] >= 4u && u[i] <= 7u) {
                found[u[i] - 4u] = 1;
            }
        }
        CHECK(found[0] && found[1] && found[2] && found[3]);
    }

    /* --- Baja del lease más exigente: domina THROUGHPUT --- */
    CHECK(tuxcorertd_registry_remove(&r, 11) == 1);
    CHECK(tuxcorertd_registry_active(&r) == 1u);
    CHECK(tuxcorertd_registry_dominant_profile(&r) ==
          (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT);

    /* --- Baja del último lease: estado OFF --- */
    CHECK(tuxcorertd_registry_remove(&r, 10) == 1);
    CHECK(tuxcorertd_registry_active(&r) == 0u);
    CHECK(tuxcorertd_registry_dominant_profile(&r) == (uint32_t)TUXCORERTD_PROFILE_NONE);
    CHECK(tuxcorertd_registry_union_cpus(&r, u, (uint32_t)TUXCORERTD_MAX_CPUS) == 0u);

    /* --- Saturación de la tabla: no se desborda y rechaza el exceso --- */
    tuxcorertd_registry_init(&r);
    uint32_t ok = 0u;
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS + 5u; i++) {
        uint32_t sid = tuxcorertd_registry_add(&r, (int)(100 + i), (int32_t)i,
                                           0u, NULL,
                                           (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY,
                                           NULL, 0u);
        if (sid != 0u) {
            ok++;
        }
    }
    CHECK(ok == (uint32_t)TUXCORERTD_MAX_CLIENTS);
    CHECK(tuxcorertd_registry_active(&r) == (uint32_t)TUXCORERTD_MAX_CLIENTS);

    /* --- Robustez ante nulos --- */
    CHECK(tuxcorertd_registry_active(NULL) == 0u);
    CHECK(tuxcorertd_registry_remove(NULL, 1) == 0);
    CHECK(tuxcorertd_registry_find(NULL, 1) == NULL);
    CHECK(tuxcorertd_registry_add(NULL, 1, 1, 0u, NULL, 1u, NULL, 0u) == 0u);
    CHECK(tuxcorertd_registry_dominant_profile(NULL) == (uint32_t)TUXCORERTD_PROFILE_NONE);
    CHECK(tuxcorertd_registry_union_cpus(NULL, u, 4u) == 0u);

    if (g_fails == 0) {
        (void)printf("test_registry: OK\n");
    }
    return (g_fails == 0) ? 0 : 1;
}
