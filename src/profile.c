/*
 * profile.c — Construcción del plan de configuración usando registro de perfiles.
 *
 * PROPÓSITO
 *   Traducir una petición del cliente (perfil + lista opcional de CPUs) a un
 *   plan inmutable listo para el backend. Si el cliente no fija CPUs, se usa la
 *   recomendación de topología (CPUs dedicadas) calculada por `discover`.
 *
 * ARQUITECTURA
 *   - Registro de perfiles en `g_profile_registry` (array de tuxcorertd_profile_config_t)
 *   - Fácil de extender: añadir nueva entrada en `profile_registry_init()`
 *   - Sin asignación dinámica, bucles acotados, determinista
 *
 * DETERMINISMO / WCET
 *   Sin asignación dinámica. Bucles acotados por TUXCORERTD_MAX_CPUS. La deduplicación
 *   es O(n^2) con n ≤ 128 (cota fija y pequeña), sin recursión.
 *
 * SIDE EFFECTS
 *   Ninguno fuera de los búferes del llamante.
 */
#define _POSIX_C_SOURCE 200809L

#include "profile.h"
#include "discover.h"

#include <stddef.h>
#include <string.h>

/* Copia `s` en `dst` garantizando terminación NUL y sin desbordar. */
static void copy_str(char* dst, size_t cap, const char* s)
{
    if (dst == NULL || cap == 0u) {
        return;
    }
    size_t i = 0u;
    if (s != NULL) {
        for (; i < cap - 1u && s[i] != '\0'; i++) {
            dst[i] = s[i];
        }
    }
    dst[i] = '\0';
}

/* ¿La CPU `cpu` ya está presente en out[0..n)? Búsqueda lineal acotada. */
static int contains(const uint32_t* out, uint32_t n, uint32_t cpu)
{
    for (uint32_t i = 0u; i < n; i++) {
        if (out[i] == cpu) {
            return 1;
        }
    }
    return 0;
}

/* Copia sin duplicados y con cota. Devuelve el número copiado. */
static uint32_t copy_unique(uint32_t* out, uint32_t cap,
                            const uint32_t* in, uint32_t n)
{
    uint32_t k = 0u;
    for (uint32_t i = 0u; i < n && k < cap; i++) {
        if (!contains(out, k, in[i])) {
            out[k++] = in[i];
        }
    }
    return k;
}

/* Registro global de perfiles - INICIALIZAR AL INICIO DEL DAEMON */
tuxcorertd_profile_registry_t g_profile_registry = { .profile_count = 0 };

/* Funciones auxiliares para registrar perfiles */
static void register_profile(uint32_t profile_id, const char* name, const char* description,
                            uint32_t base_profile, uint32_t core_start_idx,
                            uint32_t default_core_count, tuxcorertd_plan_flags_t flags,
                            const char* why_text)
{
    if (g_profile_registry.profile_count >= TUXCORERTD_CMD_ETHERCAT_PROFILE + 2) {
        return;  // Prevenir overflow
    }
    
    tuxcorertd_profile_config_t* config = &g_profile_registry.profile_configs[g_profile_registry.profile_count++];
    config->profile_id = profile_id;
    config->name = name;
    config->description = description;
    config->base_profile = base_profile;
    config->core_start_idx = core_start_idx;
    config->default_core_count = default_core_count;
    config->flags = flags;
    config->why_text = why_text;
}

/* Inicializar el registro de perfiles (llamar al inicio del daemon) */
void tuxcorertd_profile_registry_init(void)
{
    g_profile_registry.profile_count = 0;
    
    /* Perfil ETHERTUX - Comunicaciones Ethernet industrial */
    register_profile(
        TUXCORERTD_CMD_ETHERTUX_PROFILE,
        "ethertux",
        "Comunicaciones Ethernet industrial - latencia ultra-baja",
        TUXCORERTD_PROFILE_LOW_LATENCY,
        1u,  /* core_start_idx = 1 (excluir core 0) */
        1u,  /* default_core_count = 1 núcleo físico */
        CACHE_AWARE |
        PERFORMANCE_OPT |
        HARDWARE_CONTROL,
        "perfil ethertux: 1 núcleo físico excluyendo core 0"
    );
    
    /* Perfil ETHERCAT - Sistemas de control EtherCAT */
    register_profile(
        TUXCORERTD_CMD_ETHERCAT_PROFILE,
        "ethercat",
        "Sistemas de control EtherCAT - jitter mínimo en tiempo real",
        TUXCORERTD_PROFILE_LOW_LATENCY,
        1u,  /* core_start_idx = 1 (excluir core 0) */
        1u,  /* default_core_count = 1 núcleo físico */
        CACHE_AWARE |
        PERFORMANCE_OPT |
        HARDWARE_CONTROL |
        REST_API,
        "perfil ethercat: 1 núcleo físico excluyendo core 0"
    );
    
    /* Perfil TUXRT - Control de movimiento en tiempo real */
    register_profile(
        TUXCORERTD_CMD_TUXRT_PROFILE,
        "tuxrt",
        "Control de movimiento en tiempo real - máximo rendimiento",
        TUXCORERTD_PROFILE_THROUGHPUT,
        1u,  /* core_start_idx = 1 (excluir core 0) */
        0u,  /* default_core_count = 0 (usar topología recomendada) */
        CACHE_AWARE |
        PERFORMANCE_OPT |
        HARDWARE_CONTROL |
        REST_API |
        WORKQUEUE_ISOLATED,
        "perfil tuxrt: múltiples núcleos para control de movimiento"
    );
}

/* Obtener configuración de un perfil por ID */
const tuxcorertd_profile_config_t* tuxcorertd_profile_config_get(uint32_t profile_id)
{
    for (uint32_t i = 0u; i < g_profile_registry.profile_count; i++) {
        if (g_profile_registry.profile_configs[i].profile_id == profile_id) {
            return &g_profile_registry.profile_configs[i];
        }
    }
    return NULL;
}

tuxcorertd_err_t tuxcorertd_plan_build(tuxcorertd_plan_t* plan,
                               uint32_t profile,
                               const uint32_t* cpus,
                               uint32_t n_cpus,
                               uint32_t n_cores,
                               char* why,
                               size_t why_len)
{
    if (plan == NULL) {
        return TUXCORERTD_E_INVALID;
    }

    /* Perfil válido: NONE no es válido (perfil inválido). */
    if (profile == (uint32_t)TUXCORERTD_PROFILE_NONE) {
        if (why != NULL && why_len > 0u) {
            copy_str(why, why_len, "perfil invalido");
        }
        return TUXCORERTD_E_INVALID;
    }
    
    if (profile != (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY &&
        profile != (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT) {
        /* Intentar aplicar perfil especial desde el registro */
        const tuxcorertd_profile_config_t* config = tuxcorertd_profile_config_get(profile);
        if (config != NULL && why != NULL && why_len > 0u) {
            copy_str(why, why_len, config->why_text);
            
            /* Aplicar configuración del perfil del registro */
            plan->profile = config->base_profile;
            plan->core_start_idx = config->core_start_idx;
            plan->core_count = config->default_core_count;
            plan->max_cores = config->default_core_count;
            plan->flags = config->flags;
            
            /* Si n_cores fue especificado por el cliente, sobrescribir core_count/max_cores */
            if (n_cores > 0u) {
                plan->core_count = n_cores;
                plan->max_cores = n_cores;
            }
            
            return TUXCORERTD_OK;
        }
        
        if (why != NULL && why_len > 0u) {
            copy_str(why, why_len, "perfil invalido");
        }
        return TUXCORERTD_E_INVALID;
    }

    /* Perfiles estándar: LOW_LATENCY o THROUGHPUT */
    plan->profile = profile;
    plan->n_cpus  = 0u;
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CPUS; i++) {
        plan->cpus[i] = 0u;
    }

    if (cpus != NULL && n_cpus > 0u) {
        /* Lista explícita del cliente: se deduplica y se acota. */
        uint32_t cap = (n_cpus < (uint32_t)TUXCORERTD_MAX_CPUS)
                           ? n_cpus : (uint32_t)TUXCORERTD_MAX_CPUS;
        plan->n_cpus = copy_unique(plan->cpus, (uint32_t)TUXCORERTD_MAX_CPUS,
                                   cpus, cap);
        if (why != NULL && why_len > 0u) {
            copy_str(why, why_len, "CPUs explicitas del cliente");
        }
        if (plan->n_cpus == 0u) {
            return TUXCORERTD_E_INVALID;
        }
        return TUXCORERTD_OK;
    }

    /* Auto: usar la recomendación de topología (hasta `n_cores` núcleos
     * físicos completos, nunca el núcleo de periféricos). */
    plan->n_cpus = tuxcorertd_discover_recommend(plan->cpus,
                                             (uint32_t)TUXCORERTD_MAX_CPUS,
                                             n_cores);
    if (why != NULL && why_len > 0u) {
        if (plan->n_cpus == 0u) {
            copy_str(why, why_len,
                     "sin CPUs dedicadas recomendadas (sistema pequeno)");
        } else {
            copy_str(why, why_len,
                     "CPUs dedicadas por topologia (isolcpus o N nucleos fisicos)");
        }
    }
    return TUXCORERTD_OK;
}