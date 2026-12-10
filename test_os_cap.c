/* Programa para mostrar capacidades del sistema operativo */
#include "tuxcorert/os/os_detector.h"
#include <stdio.h>
#include <stdint.h>

int main(void) {
    uint32_t os_id = 0;
    uint32_t version_major = 0;
    uint32_t version_minor = 0;
    uint32_t supported_features = 0;
    uint32_t compatibility_level = 0;
    uint32_t limitations = 0;
    int ret;

    /* Obtener capabilities */
    ret = os_detector_get_os_capabilities(&os_id, &version_major, &version_minor,
                                          &supported_features, &compatibility_level, &limitations);
    if (ret != 0) {
        printf("Error: no se pudieron obtener capabilities\n");
        return 1;
    }

    /* Detectar SO para imprimir nombre */
    const char *os_name;
    switch (os_id) {
        case OS_LINUX: os_name = "Linux"; break;
        case OS_LINUX_RT: os_name = "Linux RT"; break;
        case OS_MACOS: os_name = "macOS"; break;
        case OS_MACOS_ARM64: os_name = "macOS Apple Silicon"; break;
        case OS_MACOS_X86_64: os_name = "macOS Intel"; break;
        case OS_RISCV64: os_name = "Linux RISC-V"; break;
        default: os_name = "Desconocido"; break;
    }

    printf("Sistema operativo capabilities:\n");
    printf("  OS ID: %u (%s)\n", os_id, os_name);
    printf("  Version: %u.%u\n", version_major, version_minor);
    printf("  Supported features (bitmask): 0x%08x\n", supported_features);
    printf("  Compatibility level: %u\n", compatibility_level);
    printf("  Limitations (bitmask): 0x%08x\n", limitations);

    /* Interpretar features */
    printf("\nFeatures:\n");
#if defined(__linux__)
    if (supported_features & (1u << 0))
        printf("  - Bit 0: RT throttling support on Linux\n");
    if (supported_features & (1u << 1))
        printf("  - Bit 1: RT throttling disabled/configured\n");
    if (supported_features & (1u << 2))
        printf("  - Bit 2: SSE/AVX support on x86_64 Linux\n");
    if (supported_features & (1u << 3))
        printf("  - Bit 3: NEON support on ARM64 Linux\n");
#elif defined(__APPLE__)
    if (supported_features & (1u << 4))
        printf("  - Bit 4: QoS support on macOS\n");
    if (supported_features & (1u << 5))
        printf("  - Bit 5: NEON on Apple Silicon\n");
    if (supported_features & (1u << 6))
        printf("  - Bit 6: SSE on macOS x86_64\n");
#endif

    /* Interpretar limitaciones */
    printf("\nLimitaciones:\n");
#if defined(__linux__)
    if (limitations & (1u << 0))
        printf("  - Sin isolation de CPUs en kernel normal\n");
#elif defined(__APPLE__)
    if (limitations & (1u << 1))
        printf("  - Limitaciones de QoS en macOS\n");
#endif

    printf("\nArquitectura del sistema detectada con éxito.\n");
    return 0;
}