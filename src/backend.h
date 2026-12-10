/*
 * backend.h — Contrato del backend de plataforma (aplicar/restaurar).
 *
 * Se compila EXACTAMENTE un backend por plataforma:
 *   - backend_linux.c  (Linux: cgroup v2 cpuset, IRQ, governor, C-states, THP)
 *   - backend_macos.c  (XNU: sin aislamiento global -> degrada documentadamente)
 *
 * Todos exponen el mismo contrato. `apply` debe ser idempotente y dejar el
 * sistema restaurable con `restore`. El backend guarda internamente los valores
 * previos para poder revertir exactamente.
 */
#ifndef TUXCORERTD_BACKEND_H
#define TUXCORERTD_BACKEND_H

#include "tuxcorert/tuxcorert_proto.h"
#include "profile.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Resultado de aplicar/restaurar. */
typedef struct {
    uint32_t state;                  /* tuxcorertd_state_t */
    char     detail[TUXCORERTD_TEXT_LEN];/* explicación legible */
} tuxcorertd_apply_result_t;

/* Nombre del backend ("linux", "macos", "stub"). */
const char* tuxcorertd_backend_name(void);

/* Aplica el plan. Devuelve TUXCORERTD_OK (aunque el estado sea DEGRADED) o un
 * error fatal. En `res` deja el estado efectivo y un motivo legible. */
tuxcorertd_err_t tuxcorertd_backend_apply(const tuxcorertd_plan_t* plan,
                                  tuxcorertd_apply_result_t* res);

/* Restaura el estado previo. Idempotente: si no había nada activo, no hace
 * nada y devuelve TUXCORERTD_OK. */
tuxcorertd_err_t tuxcorertd_backend_restore(tuxcorertd_apply_result_t* res);

/* ¿Hay alguna configuración aplicada por este backend? */
int tuxcorertd_backend_is_active(void);

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERTD_BACKEND_H */
