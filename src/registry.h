/*
 * registry.h — Registro de leases (clientes) y agregación de estado.
 *
 * Tabla de tamaño fijo (sin asignación dinámica). Cada conexión con un lease
 * activo ocupa una entrada. El estado del sistema se deriva del conjunto de
 * leases: mientras haya ≥ 1, la configuración permanece aplicada; al quedar 0,
 * el servidor invoca la restauración.
 */
#ifndef TUXCORERTD_REGISTRY_H
#define TUXCORERTD_REGISTRY_H

#include "tuxcorert/tuxcorert_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { TUXCORERTD_MAX_CLIENTS = 64u };

typedef struct {
    int      fd;        /* descriptor de la conexión del lease (-1 = libre) */
    int32_t  pid;       /* PID del cliente (informativo) */
    uint32_t uid;       /* v0.2: UID del cliente (credenciales del socket) */
    uint32_t session;   /* id de lease */
    uint32_t profile;   /* perfil solicitado */
    uint32_t n_cpus;    /* CPUs solicitadas en este lease (0 => auto) */
    uint32_t cpus[TUXCORERTD_MAX_CPUS];
    char     app_name[TUXCORERTD_APP_NAME_LEN]; /* v0.2: nombre de app (dueño del core) */
    int      active;    /* 1 = lease vivo */
} tuxcorertd_lease_t;

typedef struct {
    tuxcorertd_lease_t leases[TUXCORERTD_MAX_CLIENTS];
    uint32_t       count;   /* nº de leases activos */
    uint32_t       next_session;
    /* Estado agregado del último apply/restore, para STATUS. */
    uint32_t       state;                    /* tuxcorertd_state_t */
    uint32_t       profile;                  /* perfil activo (0 si OFF) */
    uint32_t       n_cpus;
    uint32_t       cpus[TUXCORERTD_MAX_CPUS];
    char           detail[TUXCORERTD_TEXT_LEN];
} tuxcorertd_registry_t;

/* Inicializa el registro (todos los slots libres). */
void tuxcorertd_registry_init(tuxcorertd_registry_t* r);

/* Añade un lease para `fd`. `cpus`/`n_cpus` pueden ir vacíos (0 => auto).
 * `uid` y `app_name` identifican al dueño (el nombre se trunca de forma segura
 * a TUXCORERTD_APP_NAME_LEN-1). Devuelve el session id (>0) o 0 si no hay hueco. */
uint32_t tuxcorertd_registry_add(tuxcorertd_registry_t* r, int fd, int32_t pid,
                             uint32_t uid, const char* app_name,
                             uint32_t profile,
                             const uint32_t* cpus, uint32_t n_cpus);

/* Busca el lease de `fd` (NULL si no existe). */
tuxcorertd_lease_t* tuxcorertd_registry_find(tuxcorertd_registry_t* r, int fd);

/* Elimina el lease de `fd`. Devuelve 1 si lo eliminó, 0 si no existía. */
int tuxcorertd_registry_remove(tuxcorertd_registry_t* r, int fd);

/* Nº de leases activos. */
uint32_t tuxcorertd_registry_active(const tuxcorertd_registry_t* r);

/* Perfil dominante entre los leases activos (el de mayor "peso"; empate =>
 * el de mayor valor). Devuelve TUXCORERTD_PROFILE_NONE si no hay leases. */
uint32_t tuxcorertd_registry_dominant_profile(const tuxcorertd_registry_t* r);

/* Unión de las CPUs solicitadas por los leases activos, copiada a out[].
 * Devuelve el número de CPUs distintas (máx. cap). */
uint32_t tuxcorertd_registry_union_cpus(const tuxcorertd_registry_t* r,
                                    uint32_t* out, uint32_t cap);

/* v0.2 — Devuelve el lease ACTIVO que tiene reservada `cpu`, o NULL si ninguna
 * conexión la ha solicitado (núcleo libre). Búsqueda lineal acotada por el
 * número de leases (≤ TUXCORERTD_MAX_CLIENTS). */
const tuxcorertd_lease_t* tuxcorertd_registry_owner_of(const tuxcorertd_registry_t* r,
                                               uint32_t cpu);

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERTD_REGISTRY_H */
