/*
 * test_profile_new.c — Pruebas del nuevo sistema de registro de perfiles.
 *
 * Verifica que los perfiles se pueden añadir fácilmente en profile.h y se cargan
 * automáticamente en profile.c.
 */
#define _POSIX_C_SOURCE 200809L

#include "profile.h"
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
    tuxcorertd_plan_t plan;
    char why[TUXCORERTD_TEXT_LEN];
    
    /* Inicializar el registro de perfiles */
    tuxcorertd_profile_registry_init();

    /* Probar que los perfiles predefinidos están en el registro */
    const tuxcorertd_profile_config_t* config;

    /* ETHERTUX profile */
    config = tuxcorertd_profile_config_get(TUXCORERTD_CMD_ETHERTUX_PROFILE);
    CHECK(config != NULL);
    CHECK(config->profile_id == TUXCORERTD_CMD_ETHERTUX_PROFILE);
    CHECK(strcmp(config->name, "ethertux") == 0);
    CHECK(config->base_profile == TUXCORERTD_PROFILE_LOW_LATENCY);
    CHECK(config->core_start_idx == 1u);  /* Excluye core 0 */
    CHECK(config->flags & CACHE_AWARE);
    CHECK(config->flags & PERFORMANCE_OPT);
    CHECK(config->flags & HARDWARE_CONTROL);

    /* ETHERCAT profile */
    config = tuxcorertd_profile_config_get(TUXCORERTD_CMD_ETHERCAT_PROFILE);
    CHECK(config != NULL);
    CHECK(config->profile_id == TUXCORERTD_CMD_ETHERCAT_PROFILE);
    CHECK(strcmp(config->name, "ethercat") == 0);
    CHECK(config->base_profile == TUXCORERTD_PROFILE_LOW_LATENCY);
    CHECK(config->core_start_idx == 1u);  /* Excluye core 0 */
    CHECK(config->flags & CACHE_AWARE);
    CHECK(config->flags & PERFORMANCE_OPT);
    CHECK(config->flags & HARDWARE_CONTROL);
    CHECK(config->flags & REST_API);

    /* TUXRT profile */
    config = tuxcorertd_profile_config_get(TUXCORERTD_CMD_TUXRT_PROFILE);
    CHECK(config != NULL);
    CHECK(config->profile_id == TUXCORERTD_CMD_TUXRT_PROFILE);
    CHECK(strcmp(config->name, "tuxrt") == 0);
    CHECK(config->base_profile == TUXCORERTD_PROFILE_THROUGHPUT);
    CHECK(config->core_start_idx == 1u);  /* Excluye core 0 */
    CHECK(config->flags & CACHE_AWARE);
    CHECK(config->flags & PERFORMANCE_OPT);
    CHECK(config->flags & HARDWARE_CONTROL);
    CHECK(config->flags & REST_API);
    CHECK(config->flags & WORKQUEUE_ISOLATED);

    /* Probar plan_build con perfiles predefinidos */
    why[0] = '\0';
    CHECK(tuxcorertd_plan_build(&plan, TUXCORERTD_CMD_ETHERTUX_PROFILE,
                                NULL, 0u, 0u, why, sizeof why) == TUXCORERTD_OK);
    CHECK(plan.profile == TUXCORERTD_PROFILE_LOW_LATENCY);
    CHECK(plan.core_start_idx == 1u);
    CHECK(plan.core_count == 1u);
    CHECK(plan.max_cores == 1u);
    CHECK(plan.flags & CACHE_AWARE);
    CHECK(plan.flags & PERFORMANCE_OPT);
    CHECK(plan.flags & HARDWARE_CONTROL);
    CHECK(why[0] != '\0');

    why[0] = '\0';
    CHECK(tuxcorertd_plan_build(&plan, TUXCORERTD_CMD_ETHERCAT_PROFILE,
                                NULL, 0u, 0u, why, sizeof why) == TUXCORERTD_OK);
    CHECK(plan.profile == TUXCORERTD_PROFILE_LOW_LATENCY);
    CHECK(plan.core_start_idx == 1u);
    CHECK(plan.core_count == 1u);
    CHECK(plan.max_cores == 1u);
    CHECK(plan.flags & CACHE_AWARE);
    CHECK(plan.flags & PERFORMANCE_OPT);
    CHECK(plan.flags & HARDWARE_CONTROL);
    CHECK(plan.flags & REST_API);
    CHECK(why[0] != '\0');

    why[0] = '\0';
    CHECK(tuxcorertd_plan_build(&plan, TUXCORERTD_CMD_TUXRT_PROFILE,
                                NULL, 0u, 0u, why, sizeof why) == TUXCORERTD_OK);
    CHECK(plan.profile == TUXCORERTD_PROFILE_THROUGHPUT);
    CHECK(plan.core_start_idx == 1u);
    CHECK(plan.core_count == 0u);  /* Usa topología por defecto */
    CHECK(plan.max_cores == 0u);
    CHECK(plan.flags & CACHE_AWARE);
    CHECK(plan.flags & PERFORMANCE_OPT);
    CHECK(plan.flags & HARDWARE_CONTROL);
    CHECK(plan.flags & REST_API);
    CHECK(plan.flags & WORKQUEUE_ISOLATED);
    CHECK(why[0] != '\0');

    /* Probar perfil inexistente */
    why[0] = '\0';
    CHECK(tuxcorertd_plan_build(&plan, 99u, NULL, 0u, 0u, why, sizeof why) == TUXCORERTD_E_INVALID);
    CHECK(why[0] != '\0');

    if (g_fails == 0) {
        (void)printf("test_profile_new: OK\n");
    }
    return (g_fails == 0) ? 0 : 1;
}