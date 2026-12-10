/*
 * registry.c — Registro de leases (clientes) y agregación de estado.
 *
 * PROPÓSITO
 *   Modelar el ciclo de vida de los "leases" del daemon tuxcorertd. Cada conexión
 *   que ha solicitado configuración ocupa una entrada de la tabla. El estado
 *   agregado (perfil dominante, unión de CPUs) se deriva de los leases vivos:
 *   mientras haya ≥ 1, la configuración permanece; al quedar 0, el servidor
 *   restaura el kernel.
 *
 * DETERMINISMO / WCET
 *   Tabla de tamaño fijo (TUXCORERTD_MAX_CLIENTS). Todas las operaciones son O(n) con
 *   n ≤ 64 (cota estática). Sin asignación dinámica ni recursión.
 *
 * SIDE EFFECTS
 *   Modifica exclusivamente la estructura `tuxcorertd_registry_t` recibida.
 */
#define _POSIX_C_SOURCE 200809L

#include "registry.h"

#include <stddef.h>

void tuxcorertd_registry_init(tuxcorertd_registry_t* r)
{
    if (r == NULL) {
        return;
    }
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        r->leases[i].fd      = -1;
        r->leases[i].pid     = 0;
        r->leases[i].uid     = 0u;
        r->leases[i].session = 0u;
        r->leases[i].profile = (uint32_t)TUXCORERTD_PROFILE_NONE;
        r->leases[i].n_cpus  = 0u;
        r->leases[i].active  = 0;
        for (uint32_t c = 0u; c < (uint32_t)TUXCORERTD_MAX_CPUS; c++) {
            r->leases[i].cpus[c] = 0u;
        }
        for (uint32_t c = 0u; c < (uint32_t)TUXCORERTD_APP_NAME_LEN; c++) {
            r->leases[i].app_name[c] = '\0';
        }
    }
    r->count        = 0u;
    r->next_session = 1u;
    r->state        = (uint32_t)TUXCORERTD_STATE_OFF;
    r->profile      = (uint32_t)TUXCORERTD_PROFILE_NONE;
    r->n_cpus       = 0u;
    for (uint32_t c = 0u; c < (uint32_t)TUXCORERTD_MAX_CPUS; c++) {
        r->cpus[c] = 0u;
    }
    for (uint32_t c = 0u; c < (uint32_t)TUXCORERTD_TEXT_LEN; c++) {
        r->detail[c] = '\0';
    }
}

/* Copia el nombre de aplicación truncándolo a TUXCORERTD_APP_NAME_LEN-1 y
 * garantizando terminación NUL. Bucle acotado, sin asignación. */
static void copy_app_name(char* dst, const char* src)
{
    uint32_t i = 0u;
    if (src != NULL) {
        for (; i < (uint32_t)TUXCORERTD_APP_NAME_LEN - 1u && src[i] != '\0'; i++) {
            dst[i] = src[i];
        }
    }
    dst[i] = '\0';
}

uint32_t tuxcorertd_registry_add(tuxcorertd_registry_t* r, int fd, int32_t pid,
                             uint32_t uid, const char* app_name,
                             uint32_t profile,
                             const uint32_t* cpus, uint32_t n_cpus)
{
    if (r == NULL || fd < 0) {
        return 0u;
    }

    /* Primer hueco libre (fd == -1). */
    uint32_t slot = (uint32_t)TUXCORERTD_MAX_CLIENTS;
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        if (!r->leases[i].active) {
            slot = i;
            break;
        }
    }
    if (slot == (uint32_t)TUXCORERTD_MAX_CLIENTS) {
        return 0u; /* Tabla llena. */
    }

    /* Genera un session id no nulo (evita 0 en el wrap). */
    uint32_t sid = r->next_session++;
    if (sid == 0u) {
        sid = r->next_session++;
    }

    tuxcorertd_lease_t* L = &r->leases[slot];
    L->fd      = fd;
    L->pid     = pid;
    L->uid     = uid;
    L->session = sid;
    L->profile = profile;
    L->active  = 1;
    copy_app_name(L->app_name, app_name);

    uint32_t k = 0u;
    if (cpus != NULL && n_cpus > 0u) {
        uint32_t cap = (n_cpus < (uint32_t)TUXCORERTD_MAX_CPUS)
                           ? n_cpus : (uint32_t)TUXCORERTD_MAX_CPUS;
        for (uint32_t i = 0u; i < cap; i++) {
            L->cpus[k++] = cpus[i];
        }
    }
    for (uint32_t i = k; i < (uint32_t)TUXCORERTD_MAX_CPUS; i++) {
        L->cpus[i] = 0u;
    }
    L->n_cpus = k;

    r->count++;
    return sid;
}

tuxcorertd_lease_t* tuxcorertd_registry_find(tuxcorertd_registry_t* r, int fd)
{
    if (r == NULL) {
        return NULL;
    }
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        if (r->leases[i].active && r->leases[i].fd == fd) {
            return &r->leases[i];
        }
    }
    return NULL;
}

int tuxcorertd_registry_remove(tuxcorertd_registry_t* r, int fd)
{
    if (r == NULL) {
        return 0;
    }
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        if (r->leases[i].active && r->leases[i].fd == fd) {
            r->leases[i].fd      = -1;
            r->leases[i].pid     = 0;
            r->leases[i].uid     = 0u;
            r->leases[i].session = 0u;
            r->leases[i].profile = (uint32_t)TUXCORERTD_PROFILE_NONE;
            r->leases[i].n_cpus  = 0u;
            r->leases[i].active  = 0;
            for (uint32_t c = 0u; c < (uint32_t)TUXCORERTD_APP_NAME_LEN; c++) {
                r->leases[i].app_name[c] = '\0';
            }
            if (r->count > 0u) {
                r->count--;
            }
            return 1;
        }
    }
    return 0;
}

uint32_t tuxcorertd_registry_active(const tuxcorertd_registry_t* r)
{
    if (r == NULL) {
        return 0u;
    }
    return r->count;
}

uint32_t tuxcorertd_registry_dominant_profile(const tuxcorertd_registry_t* r)
{
    if (r == NULL || r->count == 0u) {
        return (uint32_t)TUXCORERTD_PROFILE_NONE;
    }

    /* Peso por perfil: LOW_LATENCY > THROUGHPUT. LOW_LATENCY es un superconjunto
     * (cpuset aislado + IRQ + governor + C-states + THP) que satisface también a
     * un cliente de THROUGHPUT, por lo que debe dominar cuando coexisten. Se
     * recorre la tabla (≤ 64 entradas) y se prioriza el perfil más exigente. */
    int have_low = 0;
    int have_thr = 0;
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        if (!r->leases[i].active) {
            continue;
        }
        if (r->leases[i].profile == (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY) {
            have_low = 1;
        } else if (r->leases[i].profile == (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT) {
            have_thr = 1;
        }
    }
    if (have_low) {
        return (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY;
    }
    if (have_thr) {
        return (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT;
    }
    return (uint32_t)TUXCORERTD_PROFILE_NONE;
}

uint32_t tuxcorertd_registry_union_cpus(const tuxcorertd_registry_t* r,
                                    uint32_t* out, uint32_t cap)
{
    if (r == NULL || out == NULL || cap == 0u) {
        return 0u;
    }

    uint32_t n = 0u;
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        if (!r->leases[i].active) {
            continue;
        }
        for (uint32_t c = 0u; c < r->leases[i].n_cpus && n < cap; c++) {
            uint32_t cpu = r->leases[i].cpus[c];
            int seen = 0;
            for (uint32_t k = 0u; k < n; k++) {
                if (out[k] == cpu) {
                    seen = 1;
                    break;
                }
            }
            if (!seen) {
                out[n++] = cpu;
            }
        }
    }
    return n;
}

const tuxcorertd_lease_t* tuxcorertd_registry_owner_of(const tuxcorertd_registry_t* r,
                                               uint32_t cpu)
{
    if (r == NULL) {
        return NULL;
    }
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        const tuxcorertd_lease_t* L = &r->leases[i];
        if (!L->active) {
            continue;
        }
        for (uint32_t c = 0u; c < L->n_cpus; c++) {
            if (L->cpus[c] == cpu) {
                return L;
            }
        }
    }
    return NULL;
}
