/*
 * test_proto.c — Pruebas del contrato binario del protocolo tuxcorertd.
 *
 * Verifica que el mensaje POD mantiene su tamaño y disposición (ABI estable
 * entre el daemon y los clientes, p. ej. libtuxwarp), la inicialización, la
 * validación de cabecera y el copiado seguro de texto.
 *
 * Sin dependencias externas: un contador de fallos y macros CHECK. Devuelve 0
 * si todo pasa, 1 si algo falla (código de salida interpretable por CTest).
 */
#define _POSIX_C_SOURCE 200809L

#include "tuxcorert/tuxcorert_proto.h"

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
    /* --- Tamaño ABI fijo: cualquier cambio exige subir la versión. --- */
    CHECK(sizeof(tuxcorertd_msg_t) == 704u);
    CHECK(TUXCORERTD_PROTO_MAGIC == 0x54585244u);
    CHECK(TUXCORERTD_PROTO_VERSION_MAJOR == 0u && TUXCORERTD_PROTO_VERSION_MINOR == 4u);
    CHECK(TUXCORERTD_PROTO_VERSION == 0x0004u);

    /* --- Inicialización --- */
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_ACQUIRE);
    CHECK(m.magic == TUXCORERTD_PROTO_MAGIC);
    CHECK(m.version == (uint16_t)TUXCORERTD_PROTO_VERSION);
    CHECK(m.cmd == (uint16_t)TUXCORERTD_CMD_ACQUIRE);
    CHECK(m.seq == 0u);
    CHECK(m.status == (int32_t)TUXCORERTD_OK);
    CHECK(m.profile == (uint32_t)TUXCORERTD_PROFILE_NONE);
    CHECK(m.session == 0u);
    CHECK(m.flags == TUXCORERTD_FLAG_NONE);
    CHECK(m.pid == 0);
    CHECK(m.state == (uint32_t)TUXCORERTD_STATE_OFF);
    CHECK(m.n_cpus == 0u);
    CHECK(m.text[0] == '\0');
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CPUS; i++) {
        if (m.cpus[i] != 0u) {
            CHECK(0);
            break;
        }
    }

    /* --- Validación de cabecera --- */
    CHECK(tuxcorertd_msg_valid(&m) == 1);

    tuxcorertd_msg_t bad = m;
    bad.magic = 0u;
    CHECK(tuxcorertd_msg_valid(&bad) == 0);

    bad = m;
    bad.version = (uint16_t)(TUXCORERTD_PROTO_VERSION + 1u);
    CHECK(tuxcorertd_msg_valid(&bad) == 0);

    bad = m;
    bad.n_cpus = (uint32_t)TUXCORERTD_MAX_CPUS + 1u;
    CHECK(tuxcorertd_msg_valid(&bad) == 0);

    bad = m;
    bad.n_cpus = (uint32_t)TUXCORERTD_MAX_CPUS;
    CHECK(tuxcorertd_msg_valid(&bad) == 1);

    /* --- Robustez ante punteros nulos (no debe abortar) --- */
    tuxcorertd_msg_init(NULL, (uint16_t)TUXCORERTD_CMD_HELLO);
    CHECK(tuxcorertd_msg_valid(NULL) == 0);
    tuxcorertd_msg_set_text(NULL, "x");

    /* --- Copiado de texto con truncado y terminación NUL --- */
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_RSP_OK);
    tuxcorertd_msg_set_text(&m, "hola");
    CHECK(strcmp(m.text, "hola") == 0);
    CHECK(m.text[4] == '\0');

    /* Cadena de longitud >= TEXT_LEN: se trunca a TEXT_LEN-1 y termina en NUL. */
    char big[TUXCORERTD_TEXT_LEN * 2];
    for (size_t i = 0u; i < sizeof big - 1u; i++) {
        big[i] = 'A';
    }
    big[sizeof big - 1u] = '\0';
    tuxcorertd_msg_set_text(&m, big);
    CHECK(m.text[TUXCORERTD_TEXT_LEN - 1u] == '\0');
    CHECK(strlen(m.text) == (size_t)(TUXCORERTD_TEXT_LEN - 1u));

    /* Texto NULL deja la cadena vacía. */
    tuxcorertd_msg_set_text(&m, NULL);
    CHECK(m.text[0] == '\0');

    if (g_fails == 0) {
        (void)printf("test_proto: OK\n");
    }
    return (g_fails == 0) ? 0 : 1;
}
