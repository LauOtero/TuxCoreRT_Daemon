/*
 * backend_macos.c — Backend de plataforma macOS (XNU) para tuxcorertd.
 *
 * PROPÓSITO
 *   En macOS el kernel XNU NO permite aislar núcleos ni expulsar hilos del
 *   sistema —ni siquiera como root—: no existen cgroup v2, `isolcpus` ni
 *   afinidad de IRQ. Lo máximo disponible es solicitar al planificador de Apple
 *   una *política de tiempo real* por hilo (THREAD_TIME_CONSTRAINT_POLICY), que
 *   NO aísla un núcleo sino que informa de las cotas temporales. Esa política la
 *   aplica cada proceso cliente sobre sus propios hilos (sección §9 del
 *   documento rector); el daemon no puede hacerlo por ellos.
 *
 *   Por tanto este backend NO mantiene configuración global persistente: su
 *   `apply` reporta DEGRADED con una explicación y `restore` es un no-op. El
 *   cliente (libtuxwarp) sigue operando con la cota concedida por Mach.
 *
 * DETERMINISMO / WCET
 *   Sin asignación dinámica. Funciones constantes (O(1)); WCET despreciable.
 *
 * SIDE EFFECTS
 *   Ninguno: únicamente registro (log) y escritura del motivo en el resultado.
 */
#define _POSIX_C_SOURCE 200809L

#include "backend.h"
#include "tuxcorert/log.h"

#include <stddef.h>
#include <stdio.h>

/* No hay estado persistente en macOS: nada que revertir a nivel de sistema. */
static int g_active = 0;

const char* tuxcorertd_backend_name(void)
{
    return "macos";
}

tuxcorertd_err_t tuxcorertd_backend_apply(const tuxcorertd_plan_t* plan,
                                  tuxcorertd_apply_result_t* res)
{
    if (plan == NULL || res == NULL) {
        return TUXCORERTD_E_INVALID;
    }

    /* XNU no aísla núcleos ni expulsa hilos: degradación documentada. El cliente
     * aplica THREAD_TIME_CONSTRAINT_POLICY sobre sus propios hilos. */
    res->state = (uint32_t)TUXCORERTD_STATE_DEGRADED;
    (void)snprintf(res->detail, sizeof res->detail,
                   "XNU no aisla nucleos; el cliente usa politica Mach RT "
                   "(THREAD_TIME_CONSTRAINT_POLICY)");

    g_active = 1;
    TUXCORERTD_LOGW("backend macos: aislamiento no disponible (perfil=%u)",
                (unsigned)plan->profile);
    return TUXCORERTD_OK;
}

tuxcorertd_err_t tuxcorertd_backend_restore(tuxcorertd_apply_result_t* res)
{
    if (res == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    res->state = (uint32_t)TUXCORERTD_STATE_OFF;
    (void)snprintf(res->detail, sizeof res->detail,
                   "macOS: sin estado global que restaurar");
    g_active = 0;
    TUXCORERTD_LOGI("backend macos: restaurado (no-op)");
    return TUXCORERTD_OK;
}

int tuxcorertd_backend_is_active(void)
{
    return g_active;
}
