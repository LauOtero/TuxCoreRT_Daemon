/*
 * test_integration.c — Prueba de integración cliente <-> daemon tuxcorertd.
 *
 * Arranca el daemon como proceso hijo sobre un socket efímero en /tmp y valida
 * el ciclo de vida completo SIN privilegios (el backend degrada, pero el
 * protocolo y la lógica de leases son idénticos):
 *
 *   1) handshake e integridad del protocolo;
 *   2) adquisición de un lease en un proceso cliente independiente;
 *   3) estado agregado con el lease vivo (nº de leases >= 1, estado != OFF);
 *   4) MUERTE ANORMAL del cliente (SIGKILL: sin RELEASE ni cierre limpio) y
 *      verificación de la AUTO-RESTAURACIÓN: al quedar 0 leases el daemon
 *      devuelve el kernel a su estado normal (estado OFF);
 *   5) parada ordenada del daemon (SIGTERM) con salida 0.
 *
 * Es la validación directa del requisito: "al terminar el/los procesos que usan
 * la configuración, el kernel vuelve a funcionar con normalidad".
 */
#define _POSIX_C_SOURCE 200809L

#include "server.h"
#include "tuxcorert/tuxcorert.h"

#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>

static int g_fails = 0;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            (void)fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, \
                          #cond);                                        \
            g_fails++;                                                   \
        }                                                                \
    } while (0)

static void sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec  = ms / 1000L;
    ts.tv_nsec = (ms % 1000L) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

/* Lee 1 byte tolerando EINTR. Devuelve el byte (0..255) o -1. */
static int read_byte(int fd)
{
    unsigned char b = 0u;
    for (;;) {
        ssize_t r = read(fd, &b, 1u);
        if (r == 1) {
            return (int)b;
        }
        if (r < 0 && errno == EINTR) {
            continue;
        }
        return -1;
    }
}

int main(void)
{
    char sock[128];
    (void)snprintf(sock, sizeof sock, "/tmp/tuxrtd-test-%ld.sock", (long)getpid());
    (void)unlink(sock);

    /* --- Arranque del daemon como proceso hijo --- */
    pid_t srv = fork();
    if (srv == 0) {
        tuxcorertd_config_t cfg;
        cfg.socket_path     = sock;
        cfg.foreground      = 1;
        cfg.verbose         = 0; /* solo errores: tests silenciosos */
        cfg.default_profile = (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY;
        cfg.rt_cores        = 0u; /* 0 => valor por defecto (2 núcleos físicos) */
        cfg.idle_timeout_s  = 0;
        int rc = tuxcorertd_server_run(&cfg);
        _exit(rc);
    }
    CHECK(srv > 0);
    if (srv <= 0) {
        return 1;
    }

    /* --- Espera a que el socket esté publicado --- */
    int up = 0;
    for (int i = 0; i < 100; i++) {
        if (access(sock, F_OK) == 0) {
            up = 1;
            break;
        }
        sleep_ms(50);
    }
    CHECK(up == 1);
    if (!up) {
        (void)kill(srv, SIGKILL);
        (void)waitpid(srv, NULL, 0);
        return 1;
    }

    /* --- Cliente de larga vida en su propio proceso --- */
    int pfd[2];
    CHECK(pipe(pfd) == 0);

    pid_t cli = fork();
    if (cli == 0) {
        (void)close(pfd[0]);
        tuxcorertd_client_t c;
        tuxcorertd_client_init(&c);
        if (tuxcorertd_connect(&c, sock) != TUXCORERTD_OK) {
            _exit(10);
        }
        tuxcorertd_request_t req;
        req.profile  = (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY;
        req.flags    = TUXCORERTD_FLAG_NONE;
        req.cpus     = NULL;
        req.n_cpus   = 0u;
        req.app_name = "test-integration"; /* v2: dueño registrado */
        if (tuxcorertd_acquire(&c, &req) != TUXCORERTD_OK) {
            _exit(11);
        }
        char ready = 'R';
        ssize_t w = write(pfd[1], &ready, 1u);
        (void)w;
        for (;;) {
            (void)pause(); /* espera a ser terminado de forma anormal */
        }
    }
    CHECK(cli > 0);
    (void)close(pfd[1]);

    if (cli > 0) {
        int rb = read_byte(pfd[0]);
        CHECK(rb == 'R');
    }
    (void)close(pfd[0]);

    /* --- Estado con el lease vivo --- */
    {
        tuxcorertd_client_t c;
        tuxcorertd_client_init(&c);
        CHECK(tuxcorertd_connect(&c, sock) == TUXCORERTD_OK);
        tuxcorertd_status_t st;
        if (tuxcorertd_status(&c, &st) == TUXCORERTD_OK) {
            CHECK(st.active_leases >= 1u);
            CHECK(st.state != (uint32_t)TUXCORERTD_STATE_OFF);
        } else {
            CHECK(0);
        }
        tuxcorertd_disconnect(&c);
    }

    /* --- v2: broker de núcleos (QUERY y COREINFO) --- */
    {
        tuxcorertd_client_t c;
        tuxcorertd_client_init(&c);
        CHECK(tuxcorertd_connect(&c, sock) == TUXCORERTD_OK);

        tuxcorertd_free_cores_t q;
        CHECK(tuxcorertd_query(&c, &q) == TUXCORERTD_OK);

        /* Core0 es SIEMPRE housekeeping (periféricos/IRQ). */
        tuxcorertd_core_info_t ci0;
        CHECK(tuxcorertd_core_info(&c, 0u, &ci0) == TUXCORERTD_OK);
        CHECK(ci0.state == (uint32_t)TUXCORERTD_CORE_HOUSEKEEPING);
        CHECK((ci0.flags & (uint32_t)TUXCORERTD_COREFLAG_HOUSEKEEPING) != 0u);

        /* Debe haber algún núcleo USED cuyo dueño sea este cliente. */
        int found_owner = 0;
        for (uint32_t cpu = 0u; cpu < 64u; cpu++) {
            tuxcorertd_core_info_t ci;
            if (tuxcorertd_core_info(&c, cpu, &ci) != TUXCORERTD_OK) {
                break; /* índice fuera del rango online */
            }
            if (ci.state == (uint32_t)TUXCORERTD_CORE_USED &&
                strcmp(ci.app_name, "test-integration") == 0) {
                found_owner = 1;
            }
        }
        CHECK(found_owner == 1);

        /* Índice fuera de rango => TUXCORERTD_E_INVALID. */
        tuxcorertd_core_info_t bad;
        CHECK(tuxcorertd_core_info(&c, 100000u, &bad) == TUXCORERTD_E_INVALID);

        tuxcorertd_disconnect(&c);
    }

    /* --- Muerte anormal del cliente (SIGKILL) --- */
    if (cli > 0) {
        CHECK(kill(cli, SIGKILL) == 0);
        int wst = 0;
        CHECK(waitpid(cli, &wst, 0) == cli);
    }

    /* --- Auto-restauración: leases -> 0 y estado OFF --- */
    {
        int restored = 0;
        for (int i = 0; i < 60; i++) {
            tuxcorertd_client_t c;
            tuxcorertd_client_init(&c);
            if (tuxcorertd_connect(&c, sock) != TUXCORERTD_OK) {
                sleep_ms(50);
                continue;
            }
            tuxcorertd_status_t st;
            if (tuxcorertd_status(&c, &st) == TUXCORERTD_OK) {
                if (st.active_leases == 0u &&
                    st.state == (uint32_t)TUXCORERTD_STATE_OFF) {
                    restored = 1;
                }
            }
            tuxcorertd_disconnect(&c);
            if (restored) {
                break;
            }
            sleep_ms(100);
        }
        CHECK(restored == 1);
    }

    /* --- El daemon sigue vivo y responde (HELLO) --- */
    {
        tuxcorertd_client_t c;
        tuxcorertd_client_init(&c);
        CHECK(tuxcorertd_connect(&c, sock) == TUXCORERTD_OK);
        CHECK(tuxcorertd_hello(&c) == TUXCORERTD_OK);
        tuxcorertd_disconnect(&c);
    }

    /* --- Parada ordenada --- */
    CHECK(kill(srv, SIGTERM) == 0);
    int sst = 0;
    CHECK(waitpid(srv, &sst, 0) == srv);
    CHECK(WIFEXITED(sst) && WEXITSTATUS(sst) == 0);

    (void)unlink(sock);

    if (g_fails == 0) {
        (void)printf("test_integration: OK\n");
    }
    return (g_fails == 0) ? 0 : 1;
}
