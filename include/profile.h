/*
 * profile.h — Construcción del "plan" de configuración a partir de un perfil.
 *
 * Un plan es la descripción inmutable de lo que el backend debe aplicar: el
 * perfil lógico y el conjunto de CPUs objetivo (resuelto a partir de la
 * topología si el cliente no lo especifica). Resolver el plan antes de aplicar
 * separa la política (qué queremos) del mecanismo (cómo se escribe en sysfs).
 */
/* Perfil configuration registry - nuevo sistema de perfiles escalable */

#ifndef TUXCORERTD_PROFILE_H
#define TUXCORERTD_PROFILE_H

#include "tuxcorert/tuxcorert_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Banderas del plan */
typedef enum {
    CPU_ISOLATION      = (1u << 0),
    SIMD_OPTIMIZATION  = (1u << 1),
    MOTION_CONTROL     = (1u << 2),
    ACCEL_SUPPORT      = (1u << 3),
    COMPRESSION        = (1u << 4),
    REST_API            = (1u << 5),
    DEVICE_MANAGER     = (1u << 6),
    HARDWARE_MONITORING = (1u << 7),
    TOPOLOGY_MAPPING    = (1u << 8),
    NUMA_SUPPORT        = (1u << 9),
    UI_COMPONENTS      = (1u << 10),
    TELEMETRY          = (1u << 11),
    MONITORING         = (1u << 12),
    DATA_ANALYSIS      = (1u << 13),
    WASM_SUPPORT       = (1u << 14),
    RUST_RUNTIME       = (1u << 15),
    HARDWARE_CONTROL   = (1u << 16),
    DOMOTICA_SUPPORT   = (1u << 17),
    SENSOR_MONITORING   = (1u << 18),
    LOAD_BALANCING      = (1u << 19),
    PERFORMANCE_OPT     = (1u << 20),
    CACHE_AWARE         = (1u << 21),
    WORKQUEUE_ISOLATED  = (1u << 22),
} tuxcorertd_plan_flags_t;

/* Macro de conveniencia para obtener todas las flags */
#define ALL \
    ((tuxcorertd_plan_flags_t)((1u << 23) - 1))

/* Configuración de un perfil específico */
typedef struct {
    uint32_t profile_id;                 /* tuxcorertd_cmd_t profile identifier */
    const char* name;                    /* Nombre legible del perfil */
    const char* description;             /* Descripción breve del perfil */
    uint32_t base_profile;               /* tuxcorertd_profile_t (LOW_LATENCY or THROUGHPUT) */
    uint32_t core_start_idx;             /* Índice de núcleo inicial (siempre >= 1, excluye core 0) */
    uint32_t default_core_count;         /* Número de cores por defecto (0 = usar topología) */
    tuxcorertd_plan_flags_t flags;       /* Banderas de configuración del plan */
    const char* why_text;                /* Texto explicativo para el campo 'why' */
} tuxcorertd_profile_config_t;

/* Registro de perfiles predefinidos - Fácil de extender añadiendo entradas aquí */
typedef struct {
    tuxcorertd_profile_config_t profile_configs[TUXCORERTD_CMD_ETHERCAT_PROFILE + 2];  // Tamaño suficiente para todos los perfiles
    uint32_t profile_count;
} tuxcorertd_profile_registry_t;

/* Acceso global al registro de perfiles */
extern tuxcorertd_profile_registry_t g_profile_registry;

/* Inicializar el registro de perfiles (llamar al inicio del daemon) */
void tuxcorertd_profile_registry_init(void);

/* Obtener configuración de un perfil por ID */
const tuxcorertd_profile_config_t* tuxcorertd_profile_config_get(uint32_t profile_id);

/* Plan structure - mantiene la compatibilidad con el API existente */
typedef struct {
    uint32_t profile;                  /* tuxcorertd_profile_t */
    uint32_t n_cpus;                   /* CPUs objetivo (0 => auto) */
    uint32_t cpus[TUXCORERTD_MAX_CPUS];    /* lista de CPUs (sin duplicados) */
    tuxcorertd_plan_flags_t flags;     /* Banderas de configuración del plan */
    uint32_t transport_type;           /* Tipo de transporte */
    uint32_t max_cores;                /* Maximum cores to use (excluding core 0) */
    uint32_t core_start_idx;           /* Índice de núcleo inicial (siempre >= 1) */
    uint32_t core_count;               /* Número de cores a asignar */
    uint32_t cpu_features;             /* Features detectadas en runtime */
} tuxcorertd_plan_t;

/* Construye un plan. Si n_cpus == 0, se usa la recomendación de topología
 * (CPUs dedicadas) eligiendo hasta `n_cores` NÚCLEOS FÍSICOS completos
 * (0 => TUXCORERTD_RT_CORES_DEFAULT, 2). `n_cores` se ignora cuando el cliente fija
 * la lista explícita de CPUs. Escribe en `why` (si no es NULL) el motivo de la
 * elección. Devuelve TUXCORERTD_OK o TUXCORERTD_E_INVALID. */
tuxcorertd_err_t tuxcorertd_plan_build(tuxcorertd_plan_t* plan,
                               uint32_t profile,
                               const uint32_t* cpus,
                               uint32_t n_cpus,
                               uint32_t n_cores,
                               char* why,
                               size_t why_len);

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERTD_PROFILE_H */