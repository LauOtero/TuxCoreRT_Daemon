/*
 * tuxcorert.h — API pública del cliente de control `libtuxcorertd` (C11).
 *
 * PROPÓSITO
 *   Permitir que cualquier proceso pida al daemon `tuxcorertd` que aplique (y luego
 *   revierta) la configuración de máximo rendimiento del sistema: aislamiento de
 *   núcleos, afinidad de IRQ, *governor*, C-states y tiempo real.
 *
 * MODELO DE CICLO DE VIDA (leases)
 *   `tuxcorertd_acquire()` crea un *lease* ligado a la conexión. El daemon mantiene
 *   la configuración **mientras exista al menos un lease activo** y la revierte
 *   automáticamente cuando el último cliente se desconecta —incluida la
 *   terminación anormal del proceso (el cierre del socket lo detecta el daemon).
 *   Así, "al terminar el/los procesos que usan la configuración, el kernel
 *   vuelve a funcionar con normalidad" sin intervención manual.
 *
 * RESILIENCIA
 *   Ninguna función aborta el proceso: todos los fallos se reportan como
 *   `tuxcorertd_err_t`. Si el daemon no está presente, `tuxcorertd_connect()` devuelve
 *   `TUXCORERTD_E_IO` y el llamante puede degradar (p. ej. libtuxwarp sigue en
 *   SCHED_OTHER + afinidad simple).
 *
 * DETERMINISMO / WCET
 *   Sin asignación dinámica: el cliente es una estructura de tamaño fijo que el
 *   llamante posee. Cada llamada hace 1 transacción (1 send + 1 recv) sobre
 *   socket de dominio Unix local, con coste O(1).
 */
#ifndef TUXCORERT_H
#define TUXCORERT_H

#include <stdint.h>

/* Forward declarations for OS detector types (defined in os_detector.h) */
typedef struct { int os; int arch; int major; int minor; int patch; int cpu_cores; double cpu_mhz; int has_sse; int has_neon; int is_rt; int qos_supported; } os_info_t;
typedef enum { OS_UNKNOWN = 0, OS_LINUX, OS_LINUX_RT, OS_MACOS, OS_MACOS_ARM64, OS_MACOS_X86_64, OS_RISCV64 } os_id_t;
typedef enum { ARCH_UNKNOWN = 0, ARCH_X86_64, ARCH_ARM64, ARCH_RISCV64, ARCH_I386, ARCH_ARM32 } arch_id_t;
typedef struct { int rt_throttling; int cpu_isolation; int irq_affinity; int sched_policy; int cpu_runtime_us; int cpu_period_us; } linux_rt_profile_t;
typedef struct { int qos_class; int cpu_priority; int core_type; int thread_priority; } macos_profile_t;

/* ------------------------------------------------------------
 * Perfiles predefinidos de configuración de núcleos
 * ------------------------------------------------------------ */

/* Perfil ethertux: optimizado para comunicaciones industriales Ethernet en tiempo real.
 * Incluye:
 *   - Aislamiento de núcleo dedicado para tareas de red
 *   - Prioridad SCHED_FIFO alta para procesamiento de paquetes
 *   - Afinidad IRQ optimizada para controladores Ethernet
 *   - Configuración resctrl clase L1 para latencia mínima
 *   - Offloads ETHTOOL desactivadas para camino crítico */
typedef struct {
    int cpu_isolation;       /* 1 = aislado, 0 = no */
    int ircp_priority;       /* Prioridad SCHED_FIFO (0-99, 0 = desactivado) */
    int irq_affinity;        /* 1 = habilitado, 0 = desactivado */
    int resctrl_class;       /* Clase resctrl: 0 = none, 1 = L1, 2 = L2, 3 = L3 */
    int ethtool_offloads;    /* 1 = desactivados (camino crítico), 0 = activados */
    int core_start_idx;      /* Índice de núcleo inicial (después de excluir core 0) */
    int core_count;          /* Número de núcleos a asignar */
} ethertux_profile_t;

/* Perfil ethercat: optimizado para sistemas de control EtherCAT.
 * Incluye:
 *   - Asignación de núcleo maestro para ciclo EtherCAT
 *   - Asignación de núcleo de slave para procesamiento de bus
 *   - Priorización de interrupciones de tiempo de reloj EtherCAT
 *   - Configuración resctrl clase L2/L3 para aislamiento de cache
 *   - Soporte para hasta 2 núcleos dedicados */
typedef struct {
    int master_core_assign;  /* 1 = asignar núcleo maestro, 0 = no */
    int slave_core_assign;   /* 1 = asignar núcleo slave, 0 = no */
    int irq_prio_ethertcal;  /* Prioridad IRQ para reloj EtherCAT (1 = alta, 0 = normal) */
    int resctrl_class;       /* Clase resctrl: 0 = none, 1 = L1, 2 = L2, 3 = L3 */
    int cpu_isolation;       /* 1 = aislamiento general activado */
    int max_slaves;          /* Número máximo de slaves EtherCAT soportados */
    int core_start_idx;      /* Índice de núcleo inicial (después de excluir core 0) */
    int core_count;          /* Número de núcleos a asignar (máx. 2) */
} ethercat_profile_t;

/* Perfil tuxrt: adaptado para aplicaciones de control de movimiento en tiempo real.
 * Incluye:
 *   - Asignación dedicada de núcleos para motores, PWM, encoders
 *   - Generación de señales PWM en núcleo aislado
 *   - Lecturas de encoders con latencia mínima
 *   - Tareas de control de lazo cerrado en tiempo real
 *   - Configuración resctrl clase L3 para máxima隔离 (isolación) */
typedef struct {
    int motor_core_assign;   /* 1 = asignar núcleo para motores, 0 = no */
    int pwm_core_assign;     /* 1 = asignar núcleo para PWM, 0 = no */
    int encoder_core_assign; /* 1 = asignar núcleo para encoders, 0 = no */
    int control_core_assign; /* 1 = asignar núcleo para control lazo cerrado, 0 = no */
    int sched_policy;        /* Política SCHED_FIFO (1) o SCHED_OTHER (0) */
    int sched_priority;      /* Prioridad SCHED_FIFO (1-99, 0 = SCHED_OTHER) */
    int irq_affinity;        /* 1 = afinidad IRQ activada, 0 = desactivada */
    int resctrl_class;       /* Clase resctrl: 0 = none, 1 = L1, 2 = L2, 3 = L3 */
    int core_start_idx;      /* Índice de núcleo inicial (después de excluir core 0) */
    int core_count;          /* Número total de núcleos a asignar (máx. 4) */
} tuxrt_profile_t;

/* Inclusión completa de tipos después */
#include "tuxcorert_proto.h"

/* Marca de exportación/importación de la ABI pública. La biblioteca se compila
 * con visibilidad oculta (`C_VISIBILITY_PRESET hidden`); las funciones de esta
 * API deben exportarse explícitamente para poder enlazarse desde los
 * consumidores (tuxcorertdctl, libtuxwarp, plugins, wrappers). */
#if defined(__GNUC__) || defined(__clang__)
#define TUXCORERT_API __attribute__((visibility("default")))
#else
#define TUXCORERT_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------- */
/* Tipos públicos                                                              */
/* -------------------------------------------------------------------------- */

/* Cliente de control. El llamante lo posee; no hay memoria dinámica. */
typedef struct {
    int      fd;            /* descriptor de la conexión al daemon (-1 = cerrado) */
    uint32_t session;       /* id de lease asignado por el daemon (0 = ninguno) */
    uint32_t profile;       /* perfil del lease activo */
    uint32_t state;         /* tuxcorertd_state_t observado */
    int32_t  last_status;   /* último tuxcorertd_err_t recibido */
} tuxcorertd_client_t;

/* Solicitud de adquisición. */
typedef struct {
    uint32_t        profile;  /* tuxcorertd_profile_t; 0 => LOW_LATENCY */
    uint32_t        flags;    /* TUXCORERTD_FLAG_* */
    const uint32_t* cpus;     /* lista explícita de CPUs (NULL y n_cpus=0 => auto) */
    uint32_t        n_cpus;   /* nº de elementos válidos en cpus[] */
    const char*     app_name; /* v0.2: nombre de la app (dueña del lease); NULL => "" */
} tuxcorertd_request_t;

/* Instantánea del estado del daemon. */
typedef struct {
    uint32_t state;          /* tuxcorertd_state_t */
    uint32_t profile;        /* perfil activo */
    uint32_t active_leases;  /* nº de leases vivos */
    uint32_t n_cpus;         /* CPUs efectivamente aisladas */
    uint32_t cpus[TUXCORERTD_MAX_CPUS];
    char     summary[TUXCORERTD_TEXT_LEN];
} tuxcorertd_status_t;

/* v0.2 — Resumen de núcleos libres (respuesta a tuxcorertd_query). */
typedef struct {
    uint32_t state;             /* tuxcorertd_state_t agregado del daemon */
    uint32_t profile;           /* perfil activo (NONE si OFF) */
    uint32_t active_leases;     /* nº de leases vivos */
    uint32_t n_free;            /* nº de núcleos libres en free_cpus[] */
    uint32_t free_cpus[TUXCORERTD_MAX_CPUS]; /* núcleos libres, orden de reserva */
    char     summary[TUXCORERTD_TEXT_LEN];
} tuxcorertd_free_cores_t;

/* v0.2 — Detalle de un núcleo (respuesta a tuxcorertd_core_info). */
typedef struct {
    uint32_t cpu;               /* índice de CPU consultado */
    uint32_t state;             /* tuxcorertd_core_state_t */
    uint32_t flags;             /* TUXCORERTD_COREFLAG_* */
    uint32_t profile;           /* perfil aplicado (NONE si libre) */
    int32_t  pid;               /* PID del dueño (0 si libre) */
    uint32_t uid;               /* UID del dueño (0 si libre) */
    uint32_t session;           /* id de lease del dueño (0 si libre) */
    uint32_t n_siblings;        /* nº de hermanos SMT (incl. la propia CPU) */
    uint32_t siblings[8];       /* índices lógicos de los hermanos SMT */
    char     app_name[TUXCORERTD_APP_NAME_LEN]; /* nombre de la app dueña */
} tuxcorertd_core_info_t;

/* v0.2 — Capacidades del sistema operativo. */
typedef struct {
    uint32_t os_id;            /* os_id_t: OS_UNKNOWN, OS_LINUX, OS_LINUX_RT, OS_MACOS, etc. */
    uint32_t os_version_major; /* versión mayor del SO */
    uint32_t os_version_minor; /* versión menor del SO */
    uint32_t supported_features; /* máscara de bits: features soportadas */
    uint32_t compatibility_level; /* nivel de compatibilidad (1 = base, 2 = reciente) */
    uint32_t limitations;       /* máscara de bits: limitaciones conocidas */
} tuxcorertd_os_capabilities_t;

/* -------------------------------------------------------------------------- */
/* API                                                                         */
/* -------------------------------------------------------------------------- */

/* Inicializa una estructura de cliente a un estado seguro (fd = -1). */
TUXCORERT_API void tuxcorertd_client_init(tuxcorertd_client_t* c);

/* Ruta del socket disponible (sondea las rutas conocidas). Devuelve NULL si no
 * existe ninguna. El puntero apunta a un literal estático: no liberar. */
TUXCORERT_API const char* tuxcorertd_default_socket(void);

/* Conecta al daemon. `socket_path` NULL => tuxcorertd_default_socket().
 * Devuelve TUXCORERTD_OK o un error (TUXCORERTD_E_IO si el daemon no está). */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_connect(tuxcorertd_client_t* c, const char* socket_path);

/* Handshake de versión. Opcional: acquire/status lo hacen implícitamente. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_hello(tuxcorertd_client_t* c);

/* Solicita la aplicación del perfil (crea el lease). */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_acquire(tuxcorertd_client_t* c, const tuxcorertd_request_t* req);

/* Libera el lease de esta conexión (la conexión sigue abierta). */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_release(tuxcorertd_client_t* c);

/* Consulta el estado agregado del daemon. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_status(tuxcorertd_client_t* c, tuxcorertd_status_t* out);

/* v0.2 — Consulta los núcleos libres del pool dedicable y el estado agregado.
 * `out->free_cpus[]` viene en el orden en que el broker los reservaría (de
 * mayor a menor índice). No requiere privilegios. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_query(tuxcorertd_client_t* c, tuxcorertd_free_cores_t* out);

/* v0.2 — Consulta el detalle de un núcleo: uso, dueño (PID/UID/nombre de app),
 * perfil aplicado y topología SMT. `cpu` fuera de rango => TUXCORERTD_E_INVALID. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_core_info(tuxcorertd_client_t* c, uint32_t cpu,
                                         tuxcorertd_core_info_t* out);

/* v0.2 — Consulta las capacidades del sistema operativo.
 * Devuelve información sobre el SO detectado, features soportadas, compatibilidad
 * y limitaciones. No requiere privilegios. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_os_capabilities(tuxcorertd_client_t* c,
                                     tuxcorertd_os_capabilities_t* out);

/* Orden administrativa: pedir al daemon que restaure el kernel y termine.
 * Requiere privilegios de root en el lado del daemon (devuelve TUXCORERTD_E_PERM si
 * el peer no es root). El daemon responde antes de salir. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_shutdown(tuxcorertd_client_t* c);

/* Cierra la conexión. Si había un lease activo, el daemon lo libera y, si era
 * el último, restaura el kernel. Idempotente. */
TUXCORERT_API void tuxcorertd_disconnect(tuxcorertd_client_t* c);

/* Texto legible de un código de error (literal estático). */
TUXCORERT_API const char* tuxcorertd_strerror(tuxcorertd_err_t e);

TUXCORERT_API int tuxcorertd_backend_is_active(void);

/* Función de entrada: detectar features de CPU al iniciar el daemon */
void tuxcorertd_backend_init_cpu_features(void);

/* Obtiene las features de CPU detectadas (bitmask de tuxcorertd_cpu_feature_t). */
uint32_t tuxcorertd_backend_get_cpu_features(void);

/* Test de validación de features de CPU */
TUXCORERT_API int tuxcorertd_test_cpu_features_validate(void);

/* Comando BENCH: benchmark de rendimiento y latencia */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_bench(tuxcorertd_client_t* c, tuxcorertd_bench_t* out);

/* Transacción de bajo nivel: envía mensaje y recibe respuesta. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_transact(tuxcorertd_client_t* c, tuxcorertd_msg_t* m);

/* Módulo de detección de sistema operativo */
TUXCORERT_API int os_detector_detect(os_info_t* info);
TUXCORERT_API int os_detector_has_feature(const char* feature);
TUXCORERT_API os_id_t os_detector_get_os_id(void);
TUXCORERT_API arch_id_t os_detector_get_arch_id(void);
TUXCORERT_API linux_rt_profile_t os_detector_get_linux_rt_profile(void);
TUXCORERT_API macos_profile_t os_detector_get_macos_profile(void);
TUXCORERT_API int os_detector_apply_profile(int profile_type);

/* Strings de ayuda */
TUXCORERT_API const char* os_detector_get_os_string(void);
TUXCORERT_API const char* os_detector_get_arch_string(void);

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERT_H */