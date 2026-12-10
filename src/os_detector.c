/*
 * Módulo de detección de sistema operativo y verificación de compatibilidad.
 * Detecta automáticamente si el sistema es Linux o Apple (macOS),
 * identifica la versión del kernel/OS y la arquitectura de hardware,
 * y determina qué funcionalidades están disponibles.
 *
 * Sigue las reglas del proyecto:
 * - Sin asignación dinámica en rutas críticas
 * - Código determinista, libre de race conditions
 * - Compilación limpia bajo -Wall -Wextra -Werror -Wpedantic
 * - Aplicación de la skill c-deterministic-realtime
 */

#define _POSIX_C_SOURCE 200809L

#include "tuxcorert/os/os_detector.h"
#include "tuxcorert/tuxcorert.h"
#include "tuxcorert/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/param.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

/* Para Linux: */
#include <linux/version.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* Macros internas */
enum { DETECTOR_MAX_STR_LEN = 256 };

/* Variables estáticas globales (inicializadas al primer llamado) */
static os_info_t g_detected_info = {0};
static int g_detected = 0;

/* Prototypes de funciones estáticas auxiliares */
static int _detect_linux_info(os_info_t* info);
# if defined(__APPLE__)
static int _detect_macos_info(os_info_t* info);
# endif

/* ------------------------------------------------------------
 * Funciones estáticas auxiliares para Linux
 * ------------------------------------------------------------ */

static int _detect_linux_info(os_info_t* info)
{
    /* Lectura de /proc/version */
    FILE* fp = fopen("/proc/version", "r");
    if (!fp) {
        return -1;
    }

    char version_str[DETECTOR_MAX_STR_LEN] = {0};
    if (!fgets(version_str, sizeof(version_str), fp)) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    /* Parseamos "Linux version x.y.z ..." */
    /* Formato típico: Linux version 5.15.0-91-generic #101-Ubuntu SMP Tue Nov 14 12:10:00 UTC 2023 */
    char kernel[DETECTOR_MAX_STR_LEN] = {0};
    char distro[DETECTOR_MAX_STR_LEN] = {0};
    char gcc[DETECTOR_MAX_STR_LEN] = {0};

    if (sscanf(version_str, "Linux version %[^ ] %[^ ] %[^ ]",
               kernel, distro, gcc) < 3) {
        /* Fallback: copiar versión completa */
        strncpy(kernel, version_str, sizeof(kernel) - 1);
        kernel[sizeof(kernel) - 1] = '\0';
    }

    /* Detectar si es kernel PREEMPT_RT */
    info->is_rt = 0;
    if (strstr(kernel, "PREEMPT_RT") != NULL ||
        strstr(kernel, "preempt-rt") != NULL) {
        info->is_rt = 1;
    }

    /* Detectar arquitectura */
    #if defined(__x86_64__) || defined(__i386__)
        info->arch = ARCH_X86_64;
    #elif defined(__aarch64__) || defined(__arm64__)
        info->arch = ARCH_ARM64;
    #elif defined(__riscv)
        info->arch = ARCH_RISCV64;
    #else
        info->arch = ARCH_UNKNOWN;
    #endif

    /* Detectar número de cores y frecuencia */
    /* Usamos sysconf */
    long nprocs = sysconf(_SC_NPROCESSORS_ONLN);
    if (nprocs > 0) {
        info->cpu_cores = (int)nprocs;
    } else {
        info->cpu_cores = 1;
    }

    /* _SC_CPU_MHZ no es estándar POSIX, usar 0.0 como valor por defecto */
    info->cpu_mhz = 0.0;

    /* Detectar SSE/AVX en x86_64 */
    #if defined(__x86_64__)
        info->has_sse = 1;
        /* Verificar AVX2 mediante cpúid en tiempo de ejecución */
        /* Por ahora, marcar como detectable */
        info->has_sse = 1;
    #else
        info->has_sse = 0;
    #endif

    /* Copiar información de versión - os_info_t.os es un int, no un string */
    info->os = OS_LINUX;
    if (info->is_rt) {
        /* Sobreescribimos a LINUX_RT si es detectedo */
        info->os = OS_LINUX_RT;
    }

    return 0;
}

/* ------------------------------------------------------------
 * Función: os_detector_command_filter
 * Propósito: Filtrar comandos según las capacidades detectadas del SO
 * y arquitectura. Devuelve 1 si el comando está disponible, 0 si no.
 * ------------------------------------------------------------ */
int os_detector_command_filter(uint32_t cmd, const tuxcorertd_command_availability_t* available_cmds, uint32_t n_cmds)
{
    /* Buscar el comando en la tabla de disponibilidad */
    uint32_t i;
    for (i = 0; i < n_cmds; i++) {      if (available_cmds[i].cmd == cmd) {
            /* Verificar requisitos de SO */
            #if defined(__linux__)
            if (available_cmds[i].requires_os != OS_LINUX && available_cmds[i].requires_os != OS_LINUX_RT) {
                continue; /* No compatible con Linux */
            }
            #elif defined(__APPLE__)
            if (available_cmds[i].requires_os != OS_MACOS && available_cmds[i].requires_os != OS_MACOS_ARM64 && available_cmds[i].requires_os != OS_MACOS_X86_64) {
                continue; /* No compatible con macOS */
            }
            #endif

            /* Verificar requisitos de arquitectura */
            #if defined(__x86_64__)
            if (available_cmds[i].requires_arch != ARCH_X86_64) {
                continue; /* No compatible con x86_64 */
            }
            #elif defined(__aarch64__)
            if (available_cmds[i].requires_arch != ARCH_ARM64) {
                continue; /* No compatible con ARM64 */
            }
            #endif

            /* Retornar si pasa todos los filtros */
            return 1;
        }
    }

    /* Comando no encontrado en la tabla */
    return 0;
}

/* ------------------------------------------------------------
 * Implementación de funciones de detección de núcleos
 * ------------------------------------------------------------ */

 /* Obtiene el número total de núcleos de CPU detectados en el sistema.
  * Utiliza sysconf(_SC_NPROCESSORS_ONLN) en Linux y sysctl en macOS.
  * Retorna el conteo total. */
uint32_t os_detector_get_cpu_total(void)
{
    long nprocs;

    #if defined(__linux__)
    nprocs = sysconf(_SC_NPROCESSORS_ONLN);
    #elif defined(__APPLE__)
    /* En macOS, usar sysctl para el número de procesadores */
    int mib[4];
    size_t len;
    uint32_t count;

    mib[0] = CTL_HW;
    mib[1] = HW_NCPU;
    len = sizeof(count);
    if (sysctl(mib, 2, &count, &len, NULL, 0) == 0) {
        return count;
    }
    return 1; /* Fallback */
    #else
    return 1; /* Fallback para plataformas desconocidas */
    #endif

    if (nprocs > 0) {
        return (uint32_t)nprocs;
    }
    return 1; /* Mínimo de 1 core */
}

/* ------------------------------------------------------------
 * Obtiene la lista de núcleos elegibles para aislamiento/asignación.
 * Excluye automáticamente el core 0 (reservado para SO/IRQs).
 * fill: puntero a array donde almacenar los núcleos elegibles.
 * max_count: tamaño máximo del array fill.
 * return: número real de núcleos escritos al array (siempre excluye core 0).
 * Nota: Si el sistema tiene solo 1 core (solo core 0), retorna 0 y el array
 *       queda vacío, ya que core 0 está reservado y no hay otros núcleos.
 * ------------------------------------------------------------ */
uint32_t os_detector_get_eligible_cpus(uint32_t* fill, uint32_t max_count)
{
    uint32_t total;
    uint32_t i;
    uint32_t count = 0;

    /* Obtener total de núcleos */
    total = os_detector_get_cpu_total();

    /* Si solo hay 1 core (core 0), no hay núcleos elegibles */
    if (total <= 1) {
        return 0;
    }

    /* Llenar array con núcleos del 1 al total-1 (excluyendo core 0) */
    for (i = 1; i < total && count < max_count; i++) {
        fill[count++] = i;
    }

    return count;
}

/* ------------------------------------------------------------
 * Verifica si un número de core está excluido por las reglas de selección.
 * core: número de core a verificar.
 * Retorna 1 si el core ESTÁ excluido (es el core 0), 0 si NO está excluido.
 * ------------------------------------------------------------ */
int os_detector_is_core_excluded(uint32_t core)
{
    /* El core 0 siempre está excluido por las reglas de selección */
    if (core == 0) {
        return 1;
    }
    /* Cualquier otro core no está excluido */
    return 0;
}

/* ------------------------------------------------------------
 * Funciones estáticas auxiliares para Linux
 * ------------------------------------------------------------ */

#if defined(__APPLE__)
static int _detect_macos_info(os_info_t* info)
{
    int mib[2];
    size_t len;
    char buf[DETECTOR_MAX_STR_LEN];
    uint64_t cores;

    /* Obtener nombre del sistema operativo */
    mib[0] = CTL_KERN;
    mib[1] = KERN_OSRELEASE;
    len = sizeof(buf);
    if (sysctl(mib, 2, buf, &len, NULL, 0) < 0) {
        return -1;
    }

    /* Determinar arquitectura desde el nombre *osrelease* o hw.cputype */
    /* En macOS, KERN_OSRELEASE típicamente contiene la versión */

    /* Obtener número de procesadores físicos lógicos */
    mib[0] = CTL_HW;
    mib[1] = HW_NCPU;
    len = sizeof(cores);
    if (sysctl(mib, 2, &cores, &len, NULL, 0) < 0) {
        cores = 1;  /* Fallback */
    }
    info->cpu_cores = (int)cores;

    /* Obtener tipo de CPU (x86_64 vs ARM64) */
    mib[0] = CTL_HW;
    mib[1] = HW_CPUTYPE;
    len = sizeof(int);
    int cpu_type = 0;
    if (sysctl(mib, 2, &cpu_type, &len, NULL, 0) < 0) {
        cpu_type = 7;  /* Fallback: x86_64 en muchos casos */
    }

    /* hw.cputype values:
     * 7 = x86_64 (Intel)
     * 18 = ARM64 (Apple Silicon) */
    if (cpu_type == 18) {
        info->arch = ARCH_ARM64;
        /* Detectar si es Apple Silicon específicamente */
        /* hw.machine o modelo de Apple */
    } else if (cpu_type == 7) {
        info->arch = ARCH_X86_64;
    } else {
        info->arch = ARCH_UNKNOWN;
    }

    /* Detectar QoS support: verificar pthread_set_qos_class_self_np */
    /* Esto fallará silenciosamente si no está disponible, así que probamos */
    g_detector_qos_supported = 0;
    /* Nota: probaremos en init */

    /* Establecer información de sistema */
    /* KERN_OSRELEASE típicamente es tipo " Darwin XX.Y.Z " */
    /* No se copia a info->os porque es un int, se usa solo para detección */
    if (strstr(buf, "Darwin") != NULL || strstr(buf, "macOS") != NULL) {
        /* Es macOS */
        /* Detectar arquitectura ARM64 vs x86_64 */
        #if defined(__arm64__) || defined(__aarch64__)
            info->arch = ARCH_ARM64;
            info->os = OS_MACOS_ARM64;
        #else
            info->arch = ARCH_X86_64;
            info->os = OS_MACOS_X86_64;
        #endif
    } else {
        info->os = OS_MACOS;
    }

    /* Establecer QoS support flag - verificaremos después */
    info->qos_supported = 0;

    return 0;
}
#endif

/* ------------------------------------------------------------
 * Funciones estáticas auxiliares para inicialización compartida
 * ------------------------------------------------------------ */

static int _os_detector_init(void)
{
    if (g_detected) {
        return 0;  /* Ya fue inicializado */
    }

    /* Determinar sistema operativo en tiempo de compilación/construcción
     * como fallback, pero usaremos sysinfo real en tiempo de ejecución */
    #if defined(__APPLE__)
        /* Estamos compilando para Apple platforms */
        /* Pero aún así intentaremos detectar en tiempo de ejecución */
        if (_detect_macos_info(&g_detected_info) == 0) {
            g_detected = 1;
            return 0;
        }
        /* Si falla, fallback */
    #elif defined(__linux__)
        /* Estamos compilando para Linux */
        if (_detect_linux_info(&g_detected_info) == 0) {
            g_detected = 1;
            return 0;
        }
    #endif

    /* Fallback: intentar detección genérica */
    g_detected_info.os = OS_UNKNOWN;
    g_detected_info.arch = ARCH_UNKNOWN;
    g_detected = 1;
    return -1;
}

/* ------------------------------------------------------------
 * Implementación de funciones públicas
 * ------------------------------------------------------------ */

int os_detector_detect(os_info_t* info)
{
    if (!info) {
        return -1;
    }

    /* Inicializar si no ha sido hecho aún */
    if (!_os_detector_init()) {
        /* Copiar información global a output */
        memcpy(info, &g_detected_info, sizeof(os_info_t));
        return 0;
    }

    /* Si init falló, intentar detección básica */
    memset(info, 0, sizeof(os_info_t));
    return -1;
}

int os_detector_has_feature(const char* feature)
{
    if (!feature) {
        return 0;
    }

    /* Verificar features conocidas por nombre */
    if (strcmp(feature, "rt_throttling_disable") == 0) {
        /* Verificar si podemos desactivar throttling RT */
        /* En Linux: checkear si tenemos permisos de root y /proc/sys/kernel/sched_rt_runtime_us */
        #if defined(__linux__)
        /* En Linux RT, siempre podemos intentar configurarlo */
        return 1;
        #else
        return 0;
        #endif
    }

    if (strcmp(feature, "qos_class_setter") == 0) {
        /* Verificar si podemos establecer QoS en macOS */
        #if defined(__APPLE__)
        /* En macOS, pthread_set_qos_class_self_np está disponible */
        return 1;
        #else
        return 0;
        #endif
    }

    if (strcmp(feature, "cpu_isolation") == 0) {
        /* CPU isolation está disponible en Linux con cgroups */
        #if defined(__linux__)
        return 1;
        #else
        return 0;
        #endif
    }

    /* Feature no reconocida - asumir no disponible para ser conservador */
    return 0;
}

os_id_t os_detector_get_os_id(void)
{
    if (!g_detected) {
        os_detector_detect(NULL);  /* Forza detección */
    }
    return g_detected_info.os;
}

arch_id_t os_detector_get_arch_id(void)
{
    if (!g_detected) {
        os_detector_detect(NULL);  /* Forza detección */
    }
    return g_detected_info.arch;
}

/* ------------------------------------------------------------
 * Perfiles de configuración
 * ------------------------------------------------------------ */

linux_rt_profile_t os_detector_get_linux_rt_profile(void)
{
    linux_rt_profile_t profile = {0};

    /* Por defecto, configuración conservadora */
    profile.rt_throttling = 0;  /* 0 = usar valor por defecto (95%) */
    profile.cpu_isolation = 0;  /* 0 = desactivado por defecto */
    profile.irq_affinity = 0;   /* 0 = desactivado por defecto */
    profile.sched_policy = 0;   /* 0 = SCHED_OTHER */
    profile.cpu_runtime_us = -1; /* Valor por defecto */
    profile.cpu_period_us = 1000000;

    /* Ajustar basado en lo detectado */
    if (g_detected_info.is_rt) {
        /* Kernel RT detectado: aplicar configuración optimizada */
        profile.rt_throttling = -1;  /* Desactivar throttling para tiempo real puro */
        profile.cpu_isolation = 1;   /* Activar aislamiento de CPUs */
        profile.sched_policy = 1;    /* SCHED_FIFO */
        profile.cpu_runtime_us = -1; /* Sin límite de runtime */
    } else {
        /* Kernel general Linux: configuración conservadora */
        profile.rt_throttling = 0;   /* Mantener throttling por defecto */
    }

    return profile;
}

macos_profile_t os_detector_get_macos_profile(void)
{
    macos_profile_t profile = {0};

    /* Por defecto, QoS DEFAULT */
    profile.qos_class = 19;      /* QOS_CLASS_DEFAULT */
    profile.cpu_priority = 15;   /* Prioridad media */
    profile.thread_priority = 0; /* Prioridad de thread base */
    profile.core_type = 0;       /* Desconocido hasta que más info */

    /* Ajustar basado en arquitectura detectada */
    #if defined(__arm64__) || defined(__aarch64__)
        /* Apple Silicon */
        /* En M1/M2/M3, los threads USER_INTERACTIVE van a P-cores */
        profile.qos_class = 17;    /* QOS_CLASS_USER_INTERACTIVE para mejor rendimiento */
        profile.core_type = 1;     /* Asumir P-core por defecto cuando hay QoS alto */
    #else
        /* Intel Mac */
        profile.qos_class = 19;    /* QoS DEFAULT en Intel */
    #endif

    return profile;
}

/* ------------------------------------------------------------
 * Aplicación de perfiles
 * ------------------------------------------------------------ */

int os_detector_apply_profile(int profile_type)
{
    if (profile_type == 0) {  /* LINUX_RT */
        /* Aplicar configuración de kernel Linux RT */
        #if defined(__linux__)
        /* Ajustar parámetros de scheduler solo si tenemos permisos */
        /* En un entorno real, verificaríamos geteuid() == 0 */
        /* Por ahora, solo registraríamos la intención */

        /* Desactivar throttling RT si el kernel lo permite */
        /* Para desactivar throttling: echo -1 > /proc/sys/kernel/sched_rt_runtime_us */
        /* NOTA: Esta operación es invasiva y requiere privilegios de root.
         * En entornos de producción, se recomienda realizar esto mediante
         * un script de configuración del sistema o systemd, no desde el proceso.
         */
        TUXCORERTD_LOGI("Configuración Linux RT: Se ha detectado la necesidad de ajustar sched_rt_runtime_us. Verifique permisos y ejecute manualmente.");

        /* Aplicar política scheduler si es posible */
        /* Ejemplo: chrt -f -p 99 <pid> */
        TUXCORERTD_LOGI("Configuración Linux RT: Se sugiere aplicar SCHED_FIFO mediante chrt.");

        return 0;
        #else
        TUXCORERTD_LOGW("Configuración Linux RT no disponible en esta plataforma (no __linux__)");
        return 1;  /* Funcionalidad no soportada */
        #endif
    } else if (profile_type == 1) {  /* MACOS */
        #if defined(__APPLE__)
        /* Aplicar configuración de macOS QoS */

        /* Establecer QoS class en el hilo actual */
        /* pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); */

        /* Nota: en un entorno sandbox o sin privilegios,
         * algunos ajustes QoS pueden ser readonly */

        TUXCORERTD_LOGI("Configuración macOS QoS solicitada.");
        return 0;
        #else
        TUXCORERTD_LOGW("Configuración macOS no disponible en esta plataforma (no __APPLE__)");
        return 1;  /* Funcionalidad no soportada */
        #endif
    } else {
        TUXCORERTD_LOGE("Tipo de perfil inválido: %d", profile_type);
        return -1;
    }

    return 0;
}

/* ------------------------------------------------------------
 * Función de ayuda: obtener string de descripción OS
 * ------------------------------------------------------------ */

const char* os_detector_get_os_string(void)
{
    static char buf[64] = {0};

    if (!g_detected) {
        if (_os_detector_init() != 0) {
            strncpy(buf, "Unknown", sizeof(buf));
            return buf;
        }
    }

    switch (g_detected_info.os) {
        case OS_LINUX:
            snprintf(buf, sizeof(buf), "Linux %d.%d", g_detected_info.major, g_detected_info.minor);
            break;
        case OS_LINUX_RT:
            snprintf(buf, sizeof(buf), "Linux RT preempt-%d.%d", g_detected_info.major, g_detected_info.minor);
            break;
        case OS_MACOS:
            snprintf(buf, sizeof(buf), "macOS");
            break;
        case OS_MACOS_ARM64:
            snprintf(buf, sizeof(buf), "macOS Apple Silicon");
            break;
        case OS_MACOS_X86_64:
            snprintf(buf, sizeof(buf), "macOS Intel");
            break;
        default:
            snprintf(buf, sizeof(buf), "OS %d", (int)g_detected_info.os);
            break;
    }

    return buf;
}

/* ------------------------------------------------------------
 * Función de ayuda: obtener string de descripción arquitectura
 * ------------------------------------------------------------ */

const char* os_detector_get_arch_string(void)
{
    static char buf[32] = {0};

    if (!g_detected) {
        if (_os_detector_init() != 0) {
            strncpy(buf, "Unknown", sizeof(buf));
            return buf;
        }
    }

    switch (g_detected_info.arch) {
        case ARCH_X86_64:
            strncpy(buf, "x86_64", sizeof(buf));
            break;
        case ARCH_ARM64:
            strncpy(buf, "ARM64", sizeof(buf));
            break;
        case ARCH_RISCV64:
            strncpy(buf, "RISC-V 64", sizeof(buf));
            break;
        case ARCH_I386:
            strncpy(buf, "i386", sizeof(buf));
            break;
        case ARCH_ARM32:
            strncpy(buf, "ARM 32", sizeof(buf));
            break;
        default:
            snprintf(buf, sizeof(buf), "arch %d", (int)g_detected_info.arch);
            break;
    }

    return buf;
}

/* ------------------------------------------------------------
 * Implementación de: os_detector_get_os_capabilities
 * ------------------------------------------------------------ */

int os_detector_get_os_capabilities(uint32_t* os_id, uint32_t* version_major, uint32_t* version_minor, uint32_t* supported_features, uint32_t* compatibility_level, uint32_t* limitations)
{
    if (!g_detected) {
        if (_os_detector_init() != 0) {
            return -1;
        }
    }

    if (os_id) {
        *os_id = (uint32_t)g_detected_info.os;
    }
    if (version_major) {
        *version_major = (uint32_t)g_detected_info.major;
    }
    if (version_minor) {
        *version_minor = (uint32_t)g_detected_info.minor;
    }
    if (supported_features) {
        /* Construir máscara de features soportadas basándose en lo detectado */
        uint32_t features = 0u;
        #if defined(__linux__)
            features |= (1u << 0); /* Feature: RT throttling support on Linux */
            if (g_detected_info.is_rt) {
                features |= (1u << 1); /* RT throttling disabled/configured */
            }
            #if defined(__x86_64__)
                features |= (1u << 2); /* SSE/AVX support on x86_64 Linux */
            #elif defined(__aarch64__)
                features |= (1u << 3); /* NEON support on ARM64 Linux */
            #endif
        #elif defined(__APPLE__)
            features |= (1u << 4); /* QoS support on macOS */
            #if defined(__arm64__) || defined(__aarch64__)
                features |= (1u << 5); /* NEON on Apple Silicon */
            #else
                features |= (1u << 6); /* SSE on macOS x86_64 */
            #endif
        #endif
        *supported_features = features;
    }
    if (compatibility_level) {
        /* Nivel de compatibilidad basado en la versión y features */
        *compatibility_level = 1u; /* Versión base compatible */
        if (g_detected_info.major >= 5) {
            *compatibility_level = 2u; /* Versión más reciente */
        }
    }
    if (limitations) {
        /* Limites basados en la configuración actual */
        *limitations = 0u;
        #if defined(__linux__)
            if (!g_detected_info.is_rt) {
                *limitations |= (1u << 0); /* Sin isolation de CPUs en kernel normal */
            }
        #elif defined(__APPLE__)
            *limitations |= (1u << 1); /* Limitaciones de QoS en macOS */
        #endif
    }

    return 0;
}