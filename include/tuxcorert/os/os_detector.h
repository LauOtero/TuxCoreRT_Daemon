#ifndef TUXCORERT_OS_DETECTOR_H
#define TUXCORERT_OS_DETECTOR_H

/*
 * Módulo de detección de sistema operativo y verificación de compatibilidad.
 * Detecta automáticamente si el sistema es Linux o Apple (macOS/macOS),
 * identifica la versión del kernel/OS y la arquitectura de hardware,
 * y determina qué funcionalidades están disponibles.
 *
 * Sigue las reglas del proyecto:
 * - Sin asignación dinámica en rutas críticas
 * - Código determinista, libre de race conditions
 * - Compilación limpia bajo -Wall -Wextra -Werror -Wpedantic
 * - Aplicación de la skill c-deterministic-realtime
 */

/* Tipos de sistema operativo y arquitectura definidos en tuxcorert.h (incluido
   transitivamente desde esta cabecera en la línea 17). No se redeclaran aquí
   para evitar conflictos de definición múltiple. */

#include <tuxcorert/tuxcorert.h>

/*
 * Funciones de detección pública
 */

/* Detecta el sistema operativo y llena la estructura os_info_t.
 * Retorna 0 si éxito, -1 si error (sistema no soportado). */
int os_detector_detect(os_info_t* info);

/* Verifica si una funcionalidad está disponible en el sistema actual.
 * feature: nombre de la feature a verificar (strings literales).
 * Retorna 1 si disponible, 0 si no, -1 si error. */
int os_detector_has_feature(const char* feature);

/* Obtiene el ID de sistema operativo actual. */
os_id_t os_detector_get_os_id(void);

/* Obtiene el ID de arquitectura actual. */
arch_id_t os_detector_get_arch_id(void);

/* Obtiene las capabilities del sistema operativo actual.
 * fill: puntero a donde almacenar las capabilities (puede ser NULL para solo obtener el tamaño).
 * Los campos escritos son: os_id, version_major, version_minor, supported_features, compatibility_level, limitations.
 * Retorna 0 si éxito, -1 si error. */
int os_detector_get_os_capabilities(uint32_t* os_id, uint32_t* version_major, uint32_t* version_minor, uint32_t* supported_features, uint32_t* compatibility_level, uint32_t* limitations);

/* Filtra si un comando está disponible según las capacidades detectadas.
 * cmd: comando tuxcorertd_cmd_t a verificar
 * available_cmds: tabla de disponibilidad de comandos
 * n_cmds: número de entradas en la tabla
 * Retorna 1 si el comando está disponible para el entorno actual, 0 si no. */
int os_detector_command_filter(uint32_t cmd, const tuxcorertd_command_availability_t* available_cmds, uint32_t n_cmds);

/* ------------------------------------------------------------
 * Información de núcleos de CPU
 * ------------------------------------------------------------ */

/* Número total de núcleos de CPU detectados en el sistema. */
uint32_t os_detector_get_cpu_total(void);

/* Obtiene la lista de núcleos elegibles para aislamiento/asignación.
 * Excluye automáticamente el core 0 (reservado para SO/IRQs).
 * fill: puntero a array donde almacenar los núcleos elegibles.
 * max_count: tamaño máximo del array fill.
 * return: número real de núcleos escritos al array (siempre excluye core 0).
 * Nota: Si el sistema tiene solo 1 core (solo core 0), retorna 0 y el array
 *       queda vacío, ya que core 0 está reservado y no hay otros núcleos.
 */
uint32_t os_detector_get_eligible_cpus(uint32_t* fill, uint32_t max_count);

/* Verifica si un número de core está excluido por las reglas de selección.
 * core: número de core a verificar.
 * Retorna 1 si el core ESTÁ excluido (es el core 0), 0 si NO está excluido. */
int os_detector_is_core_excluded(uint32_t core);

/*
 * Perfiles de configuración predefinidos
 * (usando los tipos definidos en tuxcorert.h)
 */

/* Obtiene el perfil Linux RT recomendado basado en la detección actual. */
linux_rt_profile_t os_detector_get_linux_rt_profile(void);

/* Obtiene el perfil macOS recomendado basado en la detección actual. */
macos_profile_t os_detector_get_macos_profile(void);

/* Aplica la configuración del perfil detectado.
 * profile_type: 'LINUX_RT' o 'MACOS'
 * Retorna 0 si éxito, -1 si error, 1 si funcionalidad no soportada en esta plataforma. */
int os_detector_apply_profile(int profile_type);

#endif /* TUXCORERT_OS_DETECTOR_H */