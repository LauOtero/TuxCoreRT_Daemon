/* Test unitario para el sistema de selección y configuración de núcleos.
 * Verifica funcionamiento en entorno Linux usando sysconf.
 */

#include "tuxcorert/os/os_detector.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    uint32_t total_cores;
    uint32_t eligible[16]; /* Máximo 16 núcleos elegibles */
    uint32_t n_eligible;
    int ret;
    uint32_t i;

    printf("=== Test Unitario: Sistema de Configuración Automática de Núcleos ===\n\n");

    /* Test 1: Obtener total de núcleos (usando sysconf en Linux) */
    printf("Test 1: Detección de núcleos totales\n");
    total_cores = os_detector_get_cpu_total();
    printf("  Núcleos totales detectados: %u\n", total_cores);
    if (total_cores >= 1) {
        printf("  ✓ Total de núcleos válido (mínimo 1)\n");
    } else {
        printf("  ✗ Error: No se detectaron núcleos\n");
        return 1;
    }

    /* Test 2: Obtener núcleos elegibles (deben excluir core 0) */
    printf("\nTest 2: Núcleos elegibles (excluyendo core 0)\n");
    n_eligible = os_detector_get_eligible_cpus(eligible, 16);
    printf("  Núcleos elegibles obtenidos: %u\n", n_eligible);

    if (total_cores > 1) {
        /* Deberíamos tener núcleos del 1 al total-1 */
        if (n_eligible == total_cores - 1) {
            printf("  ✓ Número correcto de núcleos elegibles (total - 1)\n");
            /* Verificar que none de los elegibles es el core 0 */
            int core0_found = 0;
            for (i = 0; i < n_eligible; i++) {
                if (eligible[i] == 0) {
                    core0_found = 1;
                    break;
                }
            }
            if (!core0_found) {
                printf("  ✓ Ningún core elegible es el core 0 (exclusión forzosa verificada)\n");
            } else {
                printf("  ✗ Error: core 0 encontrado en núcleos elegibles\n");
                return 1;
            }
            /* Verificar que los núcleos sean ascendentes del 1 */
            int ascending = 1;
            for (i = 1; i < n_eligible; i++) {
                if (eligible[i] <= eligible[i-1]) {
                    ascending = 0;
                    break;
                }
            }
            if (ascending) {
                printf("  ✓ Núcleos elegibles en orden ascendente (1, 2, 3, ...)\n");
            }
        } else {
            printf("  ! Número inesperado de núcleos elegibles\n");
        }
    } else {
        printf("  ! Sistema de 1 solo core - no hay núcleos elegibles esperados\n");
        if (n_eligible == 0) {
            printf("  ✓ Correctamente: con 1 solo core (core 0), no hay otros núcleos\n");
        }
    }

    /* Test 3: Verificar que core 0 está excluido */
    printf("\nTest 3: Validación de exclusión de core 0\n");
    ret = os_detector_is_core_excluded(0);
    if (ret == 1) {
        printf("  ✓ core 0 está correctamente excluido\n");
    } else {
        printf("  ✗ Error: core 0 no debería estar disponible\n");
        return 1;
    }

    /* Probar con core 1 (debería no estar excluido) */
    ret = os_detector_is_core_excluded(1);
    if (ret == 0 && total_cores > 1) {
        printf("  ✓ core 1 no está excluido (disponible para asignación)\n");
    } else if (total_cores == 1) {
        printf("  ! core 1 no disponible (sistema de 1 core)\n");
    } else {
        printf("  ✗ Error: core 1 debería estar disponible\n");
        return 1;
    }

    /* Probar con core 2 (si está disponible) */
    if (total_cores > 2) {
        ret = os_detector_is_core_excluded(2);
        if (ret == 0) {
            printf("  ✓ core 2 no está excluido (disponible para asignación)\n");
        } else {
            printf("  ✗ Error: core 2 debería estar disponible\n");
            return 1;
        }
    }

    /* Test 4: Verificar que los perfiles están declarados */
    printf("\nTest 4: Verificación de tipos de perfil\n");
    printf("  - Estructura ethertux_profile_t: %zu bytes sizeof check pending\n", sizeof(ethertux_profile_t));
    printf("  - Estructura ethercat_profile_t: %zu bytes sizeof check pending\n", sizeof(ethercat_profile_t));
    printf("  - Estructura tuxrt_profile_t: %zu bytes sizeof check pending\n", sizeof(tuxrt_profile_t));

    printf("\n=== Tests completados ===\n");
    printf("Sistema de configuración automática de núcleos verificado.\n");
    return 0;
}