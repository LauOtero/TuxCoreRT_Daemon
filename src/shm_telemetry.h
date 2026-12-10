/*
 * shm_telemetry.h — Telemetría Zero-Syscall vía memoria compartida (SHM + Seqlock).
 *
 * Exponer una página de memoria compartida POSIX en modo solo lectura para
 * clientes (/dev/shm/tuxcorertd_telemetry, O_RDONLY + mmap) sincronizada
 * mediante un Seqlock con atómicos de C11 (<stdatomic.h>).
 */
#ifndef TUXCORERTD_SHM_TELEMETRY_H
#define TUXCORERTD_SHM_TELEMETRY_H

#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include "tuxcorert/tux_cpumask.h"
#include "tuxcorert/tuxcorert_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Estructura en memoria compartida (leída por clientes sin syscalls). */
typedef struct __attribute__((aligned(64))) {
    _Atomic uint64_t seq;          /* Par = consistente, Impar = escribiendo */
    uint32_t         state;        /* TUXCORERTD_STATE_* (OFF, OK, DEGRADED) */
    uint32_t         active_leases;
    tux_cpumask_t    isolated_cpus;
    uint64_t         smi_count;    /* Interrupciones SMI detectadas por BIOS */
    uint64_t         irq_breaches; /* Invasiones de IRQ en núcleos aislados */
} tuxcorert_shm_state_t;

#define TUXCORERTD_SHM_PATH "/dev/shm/tuxcorertd_telemetry"

/* Crea/mapea la página de memoria compartida (lado daemon). Devuelve puntero
 * o NULL en error. `owner=1` crea el objeto; `owner=0` lo abre. */
tuxcorert_shm_state_t* tuxcorert_shm_create(int owner);

/* Libera el mapeo (cierra y, si fue creador, elimina el objeto). */
void tuxcorert_shm_destroy(tuxcorert_shm_state_t* p, int owner);

/* Escribe un estado consistente usando el seqlock (un solo escritor: el daemon).
 * `st` es el buffer local del llamante con los valores a publicar. */
void tuxcorert_shm_write(tuxcorert_shm_state_t* p, const tuxcorert_shm_state_t* st);

/* Lee un estado consistente usando el seqlock (cliente lock-free, sin syscalls).
 * Reintenta hasta obtener una lectura coherente (seq par y estable).
 * Devuelve 0 si se leyó, -1 si `p` o `out` es NULL. */
int tuxcorert_shm_read(const tuxcorert_shm_state_t* p, tuxcorert_shm_state_t* out);

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERTD_SHM_TELEMETRY_H */
