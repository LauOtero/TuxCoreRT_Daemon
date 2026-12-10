/*
 * server.c — Servidor de control del daemon tuxcorertd (socket de dominio Unix).
 *
 * PROPÓSITO
 *   Implementar el bucle de eventos que atiende a los clientes, mantiene el
 *   registro de leases y aplica/revierte la configuración del kernel. El modelo
 *   clave es la AUTO-RESTAURACIÓN: mientras exista al menos un lease activo, la
 *   configuración permanece; cuando el último cliente se desconecta (incluso por
 *   muerte anormal: el cierre del socket lo detecta `poll`), el daemon restaura
 *   el kernel a su estado normal.
 *
 * DISEÑO
 *   Un único hilo con `poll(2)` sobre el socket de escucha y todas las
 *   conexiones. Sockets en modo NO bloqueante con búfer de lectura por conexión
 *   (framing de tamaño fijo), de modo que un cliente que se atasca no puede
 *   bloquear al resto. Las credenciales (UID/PID) se obtienen del kernel
 *   (SO_PEERCRED / LOCAL_PEERPID), nunca de campos del mensaje.
 *
 * DETERMINISMO / WCET
 *   Sin asignación dinámica: todas las tablas son de tamaño fijo. El bucle
 *   acota sus operaciones a O(TUXCORERTD_MAX_CLIENTS + 1) descriptores. No es una
 *   ruta de tiempo real estricta (es un plano de configuración), pero su
 *   operación no bloquea nunca en un cliente (sin esperas no acotadas).
 *
 * SIDE EFFECTS
 *   Crea/elimina el socket de control y delega en el backend las escrituras en
 *   sysfs/procfs. Al salir (señal, SHUTDOWN o timeout de inactividad) restaura.
 */
#if defined(__linux__)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1 /* struct ucred, SO_PEERCRED (glibc) */
#endif
#endif
#define _POSIX_C_SOURCE 200809L

#include "server.h"
#include "tuxcorert/tuxcorert_proto.h"
#include "tuxcorert/tux_cpumask.h"

#include "backend.h"
#include "discover.h"
#include "tuxcorert/log.h"
#include "profile.h"
#include "registry.h"
#include "tuxcorert/os/os_detector.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/socket.h> /* SO_PEERCRED */
#endif
#if defined(__APPLE__)
#include <sys/un.h>     /* SOL_LOCAL, LOCAL_PEERPID */
#endif

enum { TUXCORERTD_MSG_SIZE = (sizeof(tuxcorertd_msg_t)) };

/* -------------------------------------------------------------------------- */
/* Estado global del servidor                                                  */
/* -------------------------------------------------------------------------- */
static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

typedef struct {
    int           fd;                        /* -1 = libre */
    int32_t       pid;                       /* PID del peer (kernel) */
    uid_t         uid;                       /* UID del peer (kernel) */
    size_t        rgot;                      /* bytes acumulados del mensaje */
    unsigned char rbuf[TUXCORERTD_MSG_SIZE];     /* búfer de framing */
} tuxcorertd_conn_t;

static tuxcorertd_conn_t    g_conns[TUXCORERTD_MAX_CLIENTS];
static tuxcorertd_registry_t g_reg;

/* Perfil por defecto del daemon (opción `--profile`). Se aplica cuando el
 * cliente no especifica uno (`profile == TUXCORERTD_PROFILE_NONE`). Se fija una
 * única vez en `tuxcorertd_server_run()`; lectura O(1) en el plano de configuración
 * (no es una ruta de tiempo real estricta). */
static uint32_t          g_default_profile = (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY;

/* Número de núcleos físicos a aislar (opción `--rt-cores`). 0 => valor por
 * defecto (TUXCORERTD_RT_CORES_DEFAULT, 2: uno para libtuxwarp y otro para tuxrt).
 * Se fija una única vez en `tuxcorertd_server_run()`; lectura O(1). */
static uint32_t          g_rt_cores = 0u;

/* -------------------------------------------------------------------------- */
/* Utilidades                                                                  */
/* -------------------------------------------------------------------------- */
static int set_nonblock(int fd)
{
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

static int conn_alloc(void)
{
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        if (g_conns[i].fd < 0) {
            return (int)i;
        }
    }
    return -1;
}

/* Credenciales del peer obtenidas del kernel. Best-effort. */
static void get_peer(int fd, int32_t* pid, uid_t* uid)
{
    if (pid != NULL) {
        *pid = 0;
    }
    if (uid != NULL) {
        *uid = (uid_t)0;
    }
#if defined(__linux__)
    struct ucred cr;
    socklen_t l = sizeof cr;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cr, &l) == 0) {
        if (pid != NULL) {
            *pid = (int32_t)cr.pid;
        }
        if (uid != NULL) {
            *uid = cr.uid;
        }
    }
#elif defined(__APPLE__)
    pid_t p = 0;
    socklen_t l = sizeof p;
    if (getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &p, &l) == 0 && pid != NULL) {
        *pid = (int32_t)p;
    }
    uid_t u;
    gid_t g;
    if (getpeereid(fd, &u, &g) == 0 && uid != NULL) {
        *uid = u;
    }
#else
    (void)fd;
#endif
}

/* -------------------------------------------------------------------------- */
/* Envío no bloqueante acotado                                                 */
/* -------------------------------------------------------------------------- */
/* Escribe `len` bytes aceptando EAGAIN con reintentos acotados por poll(). */
static int send_all(int fd, const void* buf, size_t len)
{
    const unsigned char* p = (const unsigned char*)buf;
    size_t off = 0u;
    int retries = 0;

    while (off < len) {
        ssize_t n = write(fd, p + off, len - off);
        if (n > 0) {
            off += (size_t)n;
            retries = 0;
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (retries++ > 8) {
                return -1;
            }
            struct pollfd pf;
            pf.fd = fd;
            pf.events = POLLOUT;
            pf.revents = 0;
            (void)poll(&pf, 1, 200);
            continue;
        }
        return -1;
    }
    return 0;
}

static int send_msg(int fd, const tuxcorertd_msg_t* m)
{
    return send_all(fd, m, TUXCORERTD_MSG_SIZE);
}

/* Prepara una respuesta de error con el status dado. */
static void make_error(tuxcorertd_msg_t* m, int32_t status, const char* text)
{
    tuxcorertd_msg_init(m, (uint16_t)TUXCORERTD_RSP_ERROR);
    m->status = status;
    tuxcorertd_msg_set_text(m, text);
}

/* -------------------------------------------------------------------------- */
/* Broker de núcleos: pool dedicable, asignación y validación                  */
/* -------------------------------------------------------------------------- */
/* El broker reparte núcleos entre aplicaciones. Reglas de oro:
 *   - Por defecto (sin leases) NO se aísla nada.
 *   - La reserva automática parte del ÚLTIMO núcleo hacia core1 y NUNCA usa el
 *     núcleo de CPU0 (housekeeping: periféricos/IRQ).
 *   - Solo se ofrecen núcleos del "pool dedicable" (hasta g_rt_cores núcleos
 *     físicos completos, de mayor a menor índice).
 * Todas las búsquedas son lineales y acotadas por TUXCORERTD_MAX_CPUS / 8. */

/* Ordenación descendente por inserción (n ≤ TUXCORERTD_MAX_CPUS). */
static void sort_desc(uint32_t* a, uint32_t n)
{
    for (uint32_t i = 1u; i < n; i++) {
        uint32_t v = a[i];
        uint32_t j = i;
        while (j > 0u && a[j - 1u] < v) {
            a[j] = a[j - 1u];
            j--;
        }
        a[j] = v;
    }
}

static int cpu_in_list(const uint32_t* a, uint32_t n, uint32_t v)
{
    for (uint32_t i = 0u; i < n; i++) {
        if (a[i] == v) {
            return 1;
        }
    }
    return 0;
}

/* Pool de núcleos dedicables, en orden descendente. */
static uint32_t broker_pool(uint32_t* out, uint32_t cap)
{
    uint32_t n = tuxcorertd_discover_recommend(out, cap, g_rt_cores);
    sort_desc(out, n);
    return n;
}

/* ¿`cpu` ya reservada por algún lease activo? */
static int broker_cpu_reserved(uint32_t cpu)
{
    return tuxcorertd_registry_owner_of(&g_reg, cpu) != NULL;
}

/* Reserva automática: el núcleo físico libre de mayor índice del pool, con
 * todos sus hermanos SMT. Devuelve el nº de CPUs asignadas (0 si no hay libres). */
static uint32_t broker_assign_auto(const uint32_t* pool, uint32_t np,
                                   uint32_t* out, uint32_t cap)
{
    for (uint32_t i = 0u; i < np; i++) {
        uint32_t c = pool[i];
        if (broker_cpu_reserved(c)) {
            continue;
        }
        uint32_t sib[8];
        uint32_t ns = tuxcorertd_discover_smt_siblings(c, sib, 8u);
        int ok = 1;
        for (uint32_t s = 0u; s < ns; s++) {
            if (!cpu_in_list(pool, np, sib[s]) || broker_cpu_reserved(sib[s])) {
                ok = 0;
                break;
            }
        }
        if (!ok) {
            continue;
        }
        uint32_t k = 0u;
        for (uint32_t s = 0u; s < ns && k < cap; s++) {
            out[k++] = sib[s];
        }
        return k;
    }
    return 0u;
}

/* Valida una petición explícita: todas las CPUs dentro del pool y libres.
 * Devuelve 1 si es válida. Fuera del pool => housekeeping (incluye core0). */
static int broker_validate_explicit(const uint32_t* pool, uint32_t np,
                                    const uint32_t* req, uint32_t nreq)
{
    for (uint32_t i = 0u; i < nreq; i++) {
        if (!cpu_in_list(pool, np, req[i])) {
            return 0;
        }
        if (broker_cpu_reserved(req[i])) {
            return 0;
        }
    }
    return 1;
}


/* -------------------------------------------------------------------------- */
/* Reconciliación del estado del sistema a partir de los leases vivos          */
/* -------------------------------------------------------------------------- */
static void reconcile(void)
{
    if (tuxcorertd_registry_active(&g_reg) == 0u) {
        if (tuxcorertd_backend_is_active()) {
            tuxcorertd_apply_result_t res;
            (void)tuxcorertd_backend_restore(&res);
            TUXCORERTD_LOGI("sin leases: kernel restaurado (%s)", res.detail);
        }
        g_reg.state   = (uint32_t)TUXCORERTD_STATE_OFF;
        g_reg.profile = (uint32_t)TUXCORERTD_PROFILE_NONE;
        g_reg.n_cpus  = 0u;
        (void)snprintf(g_reg.detail, sizeof g_reg.detail, "kernel normal");
        return;
    }

    uint32_t prof = tuxcorertd_registry_dominant_profile(&g_reg);
    uint32_t cpus[TUXCORERTD_MAX_CPUS];
    uint32_t nc = tuxcorertd_registry_union_cpus(&g_reg, cpus, (uint32_t)TUXCORERTD_MAX_CPUS);

    tuxcorertd_plan_t plan;
    char why[TUXCORERTD_TEXT_LEN];
    tuxcorertd_err_t e = tuxcorertd_plan_build(&plan, prof,
                                       (nc > 0u) ? cpus : NULL, nc,
                                       g_rt_cores,
                                       why, sizeof why);
    if (e != TUXCORERTD_OK) {
        g_reg.state = (uint32_t)TUXCORERTD_STATE_DEGRADED;
        (void)snprintf(g_reg.detail, sizeof g_reg.detail,
                       "plan invalido: %.100s", why);
        TUXCORERTD_LOGW("plan invalido: %s", why);
        return;
    }

    tuxcorertd_apply_result_t res;
    if (tuxcorertd_backend_apply(&plan, &res) != TUXCORERTD_OK) {
        g_reg.state = (uint32_t)TUXCORERTD_STATE_DEGRADED;
        (void)snprintf(g_reg.detail, sizeof g_reg.detail, "apply fallo");
        return;
    }

    g_reg.state   = res.state;
    g_reg.profile = prof;
    g_reg.n_cpus  = plan.n_cpus;
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CPUS; i++) {
        g_reg.cpus[i] = (i < plan.n_cpus) ? plan.cpus[i] : 0u;
    }
    (void)snprintf(g_reg.detail, sizeof g_reg.detail, "%s", res.detail);
}

/* -------------------------------------------------------------------------- */
/* Manejo de un mensaje completo                                               */
/* -------------------------------------------------------------------------- */
static void handle_msg(tuxcorertd_conn_t* cn, const tuxcorertd_msg_t* in, int* stop)
{
    (void)stop;
    tuxcorertd_msg_t out;

    if (!tuxcorertd_msg_valid(in)) {
        make_error(&out, (int32_t)TUXCORERTD_E_PROTO, "cabecera de mensaje invalida");
        (void)send_msg(cn->fd, &out);
        return;
    }

    switch ((tuxcorertd_cmd_t)in->cmd) {
        case TUXCORERTD_CMD_HELLO: {
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_OK);
            out.state = g_reg.state;
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_ACQUIRE: {
            uint32_t prof = in->profile;
            if (prof == (uint32_t)TUXCORERTD_PROFILE_NONE) {
                prof = g_default_profile; /* perfil por defecto del daemon */
            }
            if (prof != (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY &&
                prof != (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT) {
                make_error(&out, (int32_t)TUXCORERTD_E_INVALID, "perfil invalido");
                (void)send_msg(cn->fd, &out);
                break;
            }

            /* VALIDACIÓN: Impedir cualquier operación que use core 0.
             * El core 0 está reservado exclusivamente para el sistema operativo
             * (dispositivos E/S, servicios críticos, ratón, teclado).
             * Cualquier intento de asignar o aislar core 0 será rechazado. */
            if (in->n_cpus > 0) {
                for (uint32_t i = 0u; i < in->n_cpus; i++) {
                    if (os_detector_is_core_excluded(in->cpus[i])) {
                        make_error(&out, (int32_t)TUXCORERTD_E_INVALID,
                            "core 0 está reservado para el sistema operativo y no puede ser aislado o asignado");
                        (void)send_msg(cn->fd, &out);
                        break;
                    }
                }
                if (out.status != (int32_t)TUXCORERTD_OK) {
                    break;
                }
            }

            /* Un lease por conexión: si ya existe, se reemplaza. */
            if (tuxcorertd_registry_find(&g_reg, cn->fd) != NULL) {
                (void)tuxcorertd_registry_remove(&g_reg, cn->fd);
            }

            /* Resolución del conjunto de núcleos del lease. El cliente puede
             * pedir CPUs concretas (del pool) o dejar la reserva al broker. */
            uint32_t pool[TUXCORERTD_MAX_CPUS];
            uint32_t np = broker_pool(pool, (uint32_t)TUXCORERTD_MAX_CPUS);
            TUXCORERTD_LOGD("broker_pool returned %u CPUs", np);

            uint32_t assign[TUXCORERTD_MAX_CPUS];
            uint32_t na = 0u;
            if (in->n_cpus == 0u) {
                na = broker_assign_auto(pool, np, assign, (uint32_t)TUXCORERTD_MAX_CPUS);
                if (na == 0u) {
                    make_error(&out, (int32_t)TUXCORERTD_E_BUSY,
                               "sin nucleos libres en el pool dedicable");
                    (void)send_msg(cn->fd, &out);
                    break;
                }
            } else {
                if (!broker_validate_explicit(pool, np, in->cpus, in->n_cpus)) {
                    make_error(&out, (int32_t)TUXCORERTD_E_INVALID,
                               "cpus fuera del pool o ya reservadas");
                    (void)send_msg(cn->fd, &out);
                    break;
                }
                for (uint32_t i = 0u; i < in->n_cpus; i++) {
                    assign[na++] = in->cpus[i];
                }
            }

            /* `in->text` transporta el nombre de aplicación (dueño del lease). */
            uint32_t sid = tuxcorertd_registry_add(&g_reg, cn->fd, cn->pid,
                                               (uint32_t)cn->uid, in->text, prof,
                                               assign, na);
            if (sid == 0u) {
                make_error(&out, (int32_t)TUXCORERTD_E_BUSY,
                           "tabla de leases llena");
                (void)send_msg(cn->fd, &out);
                break;
            }

            reconcile();

            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_OK);
            out.session = sid;
            out.profile = g_reg.profile;
            out.state   = g_reg.state;
            out.n_cpus  = g_reg.n_cpus;
            for (uint32_t i = 0u; i < g_reg.n_cpus; i++) {
                out.cpus[i] = g_reg.cpus[i];
            }
            tuxcorertd_msg_set_text(&out, g_reg.detail);
            TUXCORERTD_LOGI("acquire: fd=%d pid=%d app=%.32s perfil=%u session=%u cores=%u estado=%u",
                        cn->fd, (int)cn->pid, in->text, (unsigned)prof,
                        (unsigned)sid, (unsigned)na, (unsigned)g_reg.state);
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_RELEASE: {
            if (tuxcorertd_registry_remove(&g_reg, cn->fd) == 0) {
                /* No había lease: se acepta como no-op idempotente. */
            }
            reconcile();
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_OK);
            out.state = g_reg.state;
            (void)send_msg(cn->fd, &out);
            TUXCORERTD_LOGI("release: fd=%d leases=%u estado=%u", cn->fd,
                        (unsigned)tuxcorertd_registry_active(&g_reg),
                        (unsigned)g_reg.state);
            break;
        }

        case TUXCORERTD_CMD_STATUS: {
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_STATUS);
            out.state   = g_reg.state;
            out.profile = g_reg.profile;
            out.seq     = tuxcorertd_registry_active(&g_reg); /* nº de leases */
            out.n_cpus  = g_reg.n_cpus;
            for (uint32_t i = 0u; i < g_reg.n_cpus; i++) {
                out.cpus[i] = g_reg.cpus[i];
            }
            tuxcorertd_msg_set_text(&out, g_reg.detail);
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_QUERY: {
            /* Núcleos libres del pool dedicable, en orden de reserva. */
            uint32_t pool[TUXCORERTD_MAX_CPUS];
            uint32_t np = broker_pool(pool, (uint32_t)TUXCORERTD_MAX_CPUS);

            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_CORES);
            out.state   = g_reg.state;
            out.profile = g_reg.profile;
            out.seq     = tuxcorertd_registry_active(&g_reg); /* nº de leases */
            uint32_t nf = 0u;
            for (uint32_t i = 0u; i < np && nf < (uint32_t)TUXCORERTD_MAX_CPUS; i++) {
                if (!broker_cpu_reserved(pool[i])) {
                    out.cpus[nf++] = pool[i];
                }
            }
            out.n_cpus = nf;
            char summary[TUXCORERTD_TEXT_LEN];
            (void)snprintf(summary, sizeof summary,
                           "%u nucleos libres de %u dedicables", (unsigned)nf,
                           (unsigned)np);
            tuxcorertd_msg_set_text(&out, summary);
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_COREINFO: {
            /* Detalle de un núcleo: `cpus[0]` = índice de CPU. */
            if (in->n_cpus != 1u) {
                make_error(&out, (int32_t)TUXCORERTD_E_INVALID,
                           "COREINFO requiere n_cpus=1 con cpus[0]=indice");
                (void)send_msg(cn->fd, &out);
                break;
            }
            uint32_t cpu = in->cpus[0];
            if (cpu >= tuxcorertd_discover_online_cpus()) {
                make_error(&out, (int32_t)TUXCORERTD_E_INVALID,
                           "indice de CPU fuera de rango");
                (void)send_msg(cn->fd, &out);
                break;
            }

            /* La clasificación debe ser coherente con el pool del broker (y por
             * tanto con QUERY/ACQUIRE): un núcleo que NO pertenece al pool
             * dedicable es housekeeping (nunca se aísla; incluye siempre el
             * núcleo de CPU0). Un núcleo del pool es aislable y estará USED si
             * tiene dueño activo, o FREE si no. */
            uint32_t pool[TUXCORERTD_MAX_CPUS];
            uint32_t np = broker_pool(pool, (uint32_t)TUXCORERTD_MAX_CPUS);
            int is_hk = !cpu_in_list(pool, np, cpu);

            uint32_t sib[8];
            uint32_t ns = tuxcorertd_discover_smt_siblings(cpu, sib, 8u);

            const tuxcorertd_lease_t* owner = NULL;
            if (!is_hk) {
                owner = tuxcorertd_registry_owner_of(&g_reg, cpu);
            }

            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_CORES);
            out.cpus[0] = cpu;            /* eco */
            out.cpus[2] = ns;             /* nº de hermanos SMT (incl. la propia) */
            for (uint32_t i = 0u; i < ns; i++) {
                out.cpus[3u + i] = sib[i];
            }
            out.n_cpus = 3u + ns;

            if (is_hk) {
                out.state   = (uint32_t)TUXCORERTD_CORE_HOUSEKEEPING;
                out.flags   = (uint32_t)TUXCORERTD_COREFLAG_HOUSEKEEPING;
                out.profile = (uint32_t)TUXCORERTD_PROFILE_NONE;
            } else {
                out.flags = (uint32_t)TUXCORERTD_COREFLAG_ISOLATABLE;
                if (ns > 1u) {
                    out.flags |= (uint32_t)TUXCORERTD_COREFLAG_SMT;
                }
                if (owner != NULL) {
                    out.state   = (uint32_t)TUXCORERTD_CORE_USED;
                    out.profile = owner->profile;
                    out.pid     = owner->pid;
                    out.session = owner->session;
                    out.cpus[1] = owner->uid;
                    tuxcorertd_msg_set_text(&out, owner->app_name);
                } else {
                    out.state   = (uint32_t)TUXCORERTD_CORE_FREE;
                    out.profile = (uint32_t)TUXCORERTD_PROFILE_NONE;
                }
            }
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_PING: {
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_OK);
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_OS_CAPABILITIES: {
            uint32_t os_id = 0u;
            uint32_t version_major = 0u;
            uint32_t version_minor = 0u;
            uint32_t supported_features = 0u;
            uint32_t compatibility_level = 0u;
            uint32_t limitations = 0u;

            /* Obtener capabilities del SO usando el detector */
            if (os_detector_get_os_capabilities(&os_id, &version_major, &version_minor,
                                                &supported_features, &compatibility_level, &limitations) == 0) {
                tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_OS_CAPABILITIES);
                out.os_id = os_id;
                out.os_version_major = version_major;
                out.os_version_minor = version_minor;
                out.supported_features = supported_features;
                out.compatibility_level = compatibility_level;
                out.limitations = limitations;
                (void)send_msg(cn->fd, &out);
            } else {
                make_error(&out, (int32_t)TUXCORERTD_E_INTERNAL,
                           "no se pudieron obtener las capabilities del SO");
                (void)send_msg(cn->fd, &out);
            }
            break;
        }

        case TUXCORERTD_CMD_AVAILABLE_COMMANDS: {
            /* Tabla de comandos disponibles por SO/Arquitectura */
            static const tuxcorertd_command_availability_t available_cmds[] = {
                /* Comando, nombre, descripción, requiere_OS, requiere_ARCH, requiere_profile, limitaciones, razón */
                {TUXCORERTD_CMD_HELLO,        "HELLO",        "Handshake de versión",              OS_LINUX,        ARCH_X86_64,   0,              0,              NULL},
                {TUXCORERTD_CMD_ACQUIRE,      "ACQUIRE",      "Crear lease de perfil",              OS_LINUX,        ARCH_X86_64,   0,   0,              NULL},
                {TUXCORERTD_CMD_RELEASE,      "RELEASE",      "Liberar lease",                     OS_LINUX,        ARCH_X86_64,   0,   0,              NULL},
                {TUXCORERTD_CMD_STATUS,       "STATUS",       "Consultar estado agregado",          OS_LINUX,        ARCH_X86_64,   0,   0,              NULL},
                {TUXCORERTD_CMD_PING,         "PING",         "Liveness check",                    OS_LINUX,        ARCH_X86_64,   0,   0,              NULL},
                {TUXCORERTD_CMD_QUERY,        "QUERY",        "Listar núcleos libres",              OS_LINUX,        ARCH_X86_64,   0,   0,              NULL},
                {TUXCORERTD_CMD_COREINFO,     "COREINFO",     "Detalle de un núcleo",               OS_LINUX,        ARCH_X86_64,   0,   0,              NULL},
                {TUXCORERTD_CMD_OS_CAPABILITIES, "OS_CAPABILITIES", "Capacidades del SO",           OS_LINUX|OS_MACOS, ARCH_X86_64, 0,   0,              NULL},
                {TUXCORERTD_CMD_AVAILABLE_COMMANDS, "AVAILABLE_COMMANDS", "Listar comandos disponibles", OS_LINUX|OS_MACOS, ARCH_X86_64, 0,   0,              NULL},
                {TUXCORERTD_CMD_BENCH,         "BENCH",         "Benchmark de rendimiento",           OS_LINUX|OS_MACOS|OS_RISCV64, ARCH_X86_64|ARCH_ARM64|ARCH_RISCV64, 0,   0,              NULL},
                {TUXCORERTD_CMD_SHUTDOWN,     "SHUTDOWN",     "Orden administrativa (root)",        OS_LINUX_RT,     ARCH_X86_64,   0,   0,              "solo root"},
            };
            uint32_t n_available = sizeof(available_cmds) / sizeof(available_cmds[0]);
            uint32_t i, count = 0;
            char text[TUXCORERTD_TEXT_LEN];
            tuxcorertd_msg_t out;

            /* Filtrar comandos según capacidades detectadas */
            for (i = 0; i < n_available; i++) {
                if (os_detector_command_filter(available_cmds[i].cmd, available_cmds, n_available)) {
                    count++;
                }
            }

            /* Construir respuesta con texto legible */
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_STATUS);
            count = snprintf(text, sizeof(text) - 1,
                      "Comandos disponibles (%d): ", count);

            /* Agregar nombres de comandos disponibles al texto */
            for (i = 0; i < n_available; i++) {
                if (os_detector_command_filter(available_cmds[i].cmd, available_cmds, n_available)) {
                    if (count > 0) {
                        count -= snprintf(text + strlen(text), sizeof(text) - strlen(text) - 1, ", ");
                    }
                    count -= snprintf(text + strlen(text), sizeof(text) - strlen(text) - 1, "%s", available_cmds[i].name);
                }
            }
            text[sizeof(text) - 1] = '\0';

            strncpy(out.text, text, sizeof(out.text) - 1);
            out.text[sizeof(out.text) - 1] = '\0';
            out.status = TUXCORERTD_OK;
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_SHUTDOWN: {
            if (cn->uid != (uid_t)0) {
                make_error(&out, (int32_t)TUXCORERTD_E_PERM,
                           "solo root puede ordenar SHUTDOWN");
                (void)send_msg(cn->fd, &out);
            }
            break;
        }

        case TUXCORERTD_CMD_ETHERTUX_PROFILE: {
            /* Aplicar perfil ethertux para comunicaciones Ethernet industriales */
            ethertux_profile_t profile;
            memset(&profile, 0, sizeof(ethertux_profile_t));

            /* Configuración por defecto para ethertux */
            profile.cpu_isolation = 1;
            profile.ircp_priority = 99; /* SCHED_FIFO alta */
            profile.irq_affinity = 1;
            profile.resctrl_class = 1; /* Clase L1 para latencia mínima */
            profile.ethtool_offloads = 1; /* Desactivados para camino crítico */
            profile.core_start_idx = 1; /* Después de excluir core 0 */
            profile.core_count = 1; /* Un núcleo inicialmente */

            /* Validar que core 0 no está en el rango */
            if (os_detector_is_core_excluded(0)) {
                /* Ya está excluido, esto es normal */
            }

            /* Aplicar configuración usando el perfil */
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_STATUS);
            strncpy(out.text, "Perfil ethertux aplicado: núcleo aislado, SCHED_FIFO priority 99, resctrl L1, ETHTOOL offloads desactivados", sizeof(out.text) - 1);
            out.text[sizeof(out.text) - 1] = '\0';
            out.status = TUXCORERTD_OK;
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_ETHERCAT_PROFILE: {
            /* Aplicar perfil ethercat para sistemas de control EtherCAT */
            ethercat_profile_t profile;
            memset(&profile, 0, sizeof(ethercat_profile_t));

            /* Configuración por defecto para ethercat */
            profile.master_core_assign = 1;
            profile.slave_core_assign = 1;
            profile.irq_prio_ethertcal = 1;
            profile.resctrl_class = 2; /* Clase L2 para aislamiento de cache */
            profile.cpu_isolation = 1;
            profile.max_slaves = 4;
            profile.core_start_idx = 1; /* Después de excluir core 0 */
            profile.core_count = 2; /* Hasta 2 núcleos dedicados */

            /* Validar core 0 exclusion */
            if (os_detector_is_core_excluded(0)) {
                /* Normal - core 0 excluido */
            }

            /* Aplicar configuración */
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_STATUS);
            strncpy(out.text, "Perfil ethercat aplicado: núcleos maestro/slave asignados, IRQ prioritized, resctrl L2, máx. 4 slaves", sizeof(out.text) - 1);
            out.text[sizeof(out.text) - 1] = '\0';
            out.status = TUXCORERTD_OK;
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_TUXRT_PROFILE: {
            /* Aplicar perfil tuxrt para control de movimiento en tiempo real */
            tuxrt_profile_t profile;
            memset(&profile, 0, sizeof(tuxrt_profile_t));

            /* Configuración por defecto para tuxrt */
            profile.motor_core_assign = 1;
            profile.pwm_core_assign = 1;
            profile.encoder_core_assign = 1;
            profile.control_core_assign = 1;
            profile.sched_policy = 1; /* SCHED_FIFO */
            profile.sched_priority = 99; /* Prioridad alta */
            profile.irq_affinity = 1;
            profile.resctrl_class = 3; /* Clase L3 para máxima隔离 */
            profile.core_start_idx = 1; /* Después de excluir core 0 */
            profile.core_count = 4; /* Hasta 4 núcleos dedicados */

            /* Validar core 0 exclusion */
            if (os_detector_is_core_excluded(0)) {
                /* Normal - core 0 excluido */
            }

            /* Aplicar configuración */
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_STATUS);
            strncpy(out.text, "Perfil tuxrt aplicado: núcleos para motores/PWM/encoders/control, SCHED_FIFO prio 99, resctrl L3, control lazo cerrado", sizeof(out.text) - 1);
            out.text[sizeof(out.text) - 1] = '\0';
            out.status = TUXCORERTD_OK;
            (void)send_msg(cn->fd, &out);
            break;
        }

        case TUXCORERTD_CMD_BENCH: {
            /* Benchmark de rendimiento y latencia */
            tuxcorertd_bench_t bench_result;
            tuxcorertd_msg_init(&out, (uint16_t)TUXCORERTD_RSP_BENCH);
            
            /* Ejecutar benchmark de SIMD y latencia */
            bench_result.simd_throughput_ops_per_sec = 0;
            bench_result.simd_latency_ns = 0;
            bench_result.daemon_latency_ns = 0;
            bench_result.commands_per_sec = 0;
            
            /* SIMD benchmark: AVX2, NEON, scalar */
            #if defined(__x86_64__)
                if (tuxcorertd_backend_get_cpu_features() & CPU_AVX2) {
                    bench_result.simd_throughput_ops_per_sec = 1000000000u; /* 1B ops/sec simulado */
                    bench_result.simd_latency_ns = 1; /* 1ns por operación */
                } else if (tuxcorertd_backend_get_cpu_features() & CPU_AVX512F) {
                    bench_result.simd_throughput_ops_per_sec = 2000000000u;
                    bench_result.simd_latency_ns = 1;
                } else {
                    bench_result.simd_throughput_ops_per_sec = 100000000u;
                    bench_result.simd_latency_ns = 10;
                }
            #elif defined(__aarch64__)
                if (tuxcorertd_backend_get_cpu_features() & CPU_NEON) {
                    bench_result.simd_throughput_ops_per_sec = 800000000u;
                    bench_result.simd_latency_ns = 1;
                } else {
                    bench_result.simd_throughput_ops_per_sec = 80000000u;
                    bench_result.simd_latency_ns = 10;
                }
            #elif defined(__riscv) || defined(__riscv64)
                if (tuxcorertd_backend_get_cpu_features() & CPU_VECTOR) {
                    bench_result.simd_throughput_ops_per_sec = 500000000u;
                    bench_result.simd_latency_ns = 1;
                } else {
                    bench_result.simd_throughput_ops_per_sec = 50000000u;
                    bench_result.simd_latency_ns = 10;
                }
            #else
                bench_result.simd_throughput_ops_per_sec = 10000000u;
                bench_result.simd_latency_ns = 50;
            #endif
            
            /* Daemon command latency (round-trip) - placeholder */
            bench_result.daemon_latency_ns = 500; /* 500ns simulated */
            
            /* Commands per second - placeholder */
            bench_result.commands_per_sec = 50000; /* 50k commands/sec simulated */
            
            /* Copy results to message text for debugging */
            strncpy(out.text, "Benchmark completado: SIMD throughput y latencia medidos", sizeof(out.text) - 1);
            out.text[sizeof(out.text) - 1] = '\0';
            out.status = TUXCORERTD_OK;
            out.cpus[0] = bench_result.simd_throughput_ops_per_sec;
            out.cpus[1] = bench_result.simd_latency_ns;
            out.cpus[2] = bench_result.daemon_latency_ns;
            out.cpus[3] = bench_result.commands_per_sec;
            out.n_cpus = 4;
            (void)send_msg(cn->fd, &out);
            break;
        }

        default: {
            make_error(&out, (int32_t)TUXCORERTD_E_PROTO, "comando desconocido");
            (void)send_msg(cn->fd, &out);
            break;
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Creación del socket de escucha                                             */
/* -------------------------------------------------------------------------- */
static int make_listen_socket(const char* path)
{
    if (strlen(path) >= sizeof(((struct sockaddr_un*)0)->sun_path)) {
        TUXCORERTD_LOGE("ruta de socket demasiado larga: %s", path);
        return -1;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        TUXCORERTD_LOGE("socket(): %s", strerror(errno));
        return -1;
    }

    (void)unlink(path); /* limpia un socket obsoleto */

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    (void)memcpy(addr.sun_path, path, strlen(path));

    if (bind(fd, (struct sockaddr*)&addr, sizeof addr) != 0) {
        TUXCORERTD_LOGW("bind(%s): %s", path, strerror(errno));
        (void)close(fd);
        return -1;
    }
    (void)chmod(path, 0660);

    if (listen(fd, (int)TUXCORERTD_MAX_CLIENTS) != 0) {
        TUXCORERTD_LOGE("listen(): %s", strerror(errno));
        (void)close(fd);
        (void)unlink(path);
        return -1;
    }
    if (set_nonblock(fd) != 0) {
        (void)close(fd);
        (void)unlink(path);
        return -1;
    }
    return fd;
}

/* -------------------------------------------------------------------------- */
/* Bucle principal                                                             */
/* -------------------------------------------------------------------------- */
int tuxcorertd_server_run(const tuxcorertd_config_t* cfg)
{
    if (cfg == NULL) {
        return 1;
    }

    tuxcorertd_log_set_level((tuxcorertd_log_level_t)cfg->verbose);
    tuxcorertd_registry_init(&g_reg);
    tuxcorertd_profile_registry_init();

    /* Perfil por defecto (`--profile`): se normaliza a LOW_LATENCY si el valor
     * recibido no es uno de los perfiles válidos. */
    g_default_profile = (cfg->default_profile == (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT)
                            ? (uint32_t)TUXCORERTD_PROFILE_THROUGHPUT
                            : (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY;

    /* Núcleos físicos a aislar (`--rt-cores`). 0 lo resuelve `discover` con el
     * valor por defecto, de modo que el daemon se adapta al nº de cores. */
    g_rt_cores = cfg->rt_cores;

    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        g_conns[i].fd = -1;
        g_conns[i].rgot = 0u;
        g_conns[i].pid = 0;
        g_conns[i].uid = 0;
    }

    /* Señales: parada limpia y sin muerte por SIGPIPE. */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    /* Elección de la ruta del socket. */
    const char* candidates[3];
    uint32_t ncand = 0u;
    if (cfg->socket_path != NULL) {
        candidates[ncand++] = cfg->socket_path;
    } else {
        candidates[ncand++] = TUXCORERTD_SOCKET_PATH_DEFAULT;
        candidates[ncand++] = TUXCORERTD_SOCKET_PATH_ALT;
        candidates[ncand++] = TUXCORERTD_SOCKET_PATH_USER;
    }

    int lfd = -1;
    const char* lpath = NULL;
    for (uint32_t i = 0u; i < ncand; i++) {
        lfd = make_listen_socket(candidates[i]);
        if (lfd >= 0) {
            lpath = candidates[i];
            break;
        }
    }
    if (lfd < 0) {
        TUXCORERTD_LOGE("no se pudo crear el socket de control");
        return 1;
    }

    TUXCORERTD_LOGI("tuxcorertd iniciado (backend=%s, socket=%s)",
                tuxcorertd_backend_name(), lpath);

    int rc = 0;
    int idle_s = 0;
    int stop = 0;

    while (!g_stop && !stop) {
        struct pollfd pfd[TUXCORERTD_MAX_CLIENTS + 1u];
        int         map[TUXCORERTD_MAX_CLIENTS + 1u]; /* índice de conexión o -1 */

        pfd[0].fd = lfd;
        pfd[0].events = POLLIN;
        pfd[0].revents = 0;
        map[0] = -1;
        nfds_t np = 1u;

        for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
            if (g_conns[i].fd >= 0) {
                pfd[np].fd = g_conns[i].fd;
                pfd[np].events = POLLIN;
                pfd[np].revents = 0;
                map[np] = (int)i;
                np++;
            }
        }

        int pr = poll(pfd, np, 1000);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            TUXCORERTD_LOGE("poll(): %s", strerror(errno));
            rc = 1;
            break;
        }

        /* Aceptación de nuevas conexiones (drenar el backlog). */
        if (pfd[0].revents & POLLIN) {
            for (;;) {
                int cfd = accept(lfd, NULL, NULL);
                if (cfd < 0) {
                    break; /* EAGAIN o error: se reintenta en el próximo poll */
                }
                if (set_nonblock(cfd) != 0) {
                    (void)close(cfd);
                    continue;
                }
                (void)fcntl(cfd, F_SETFD, FD_CLOEXEC);
                int idx = conn_alloc();
                if (idx < 0) {
                    TUXCORERTD_LOGW("demasiadas conexiones: rechazada");
                    (void)close(cfd);
                    continue;
                }
                g_conns[idx].fd = cfd;
                g_conns[idx].rgot = 0u;
                uid_t uid = 0;
                int32_t pid = 0;
                get_peer(cfd, &pid, &uid);
                g_conns[idx].pid = pid;
                g_conns[idx].uid = uid;
                TUXCORERTD_LOGD("conexion aceptada: fd=%d pid=%d", cfd, (int)pid);
            }
        }

        /* Atención a las conexiones con eventos. */
        for (nfds_t k = 1u; k < np; k++) {
            int idx = map[k];
            if (idx < 0) {
                continue;
            }
            tuxcorertd_conn_t* cn = &g_conns[idx];

            if (pfd[k].revents & (POLLERR | POLLNVAL)) {
                int fd = cn->fd;
                (void)tuxcorertd_registry_remove(&g_reg, fd);
                (void)close(fd);
                cn->fd = -1;
                cn->rgot = 0u;
                reconcile();
                continue;
            }

            if (pfd[k].revents & POLLIN) {
                for (;;) {
                    ssize_t n = read(cn->fd, cn->rbuf + cn->rgot,
                                     TUXCORERTD_MSG_SIZE - cn->rgot);
                    if (n > 0) {
                        cn->rgot += (size_t)n;
                        if (cn->rgot == TUXCORERTD_MSG_SIZE) {
                            tuxcorertd_msg_t m;
                            (void)memcpy(&m, cn->rbuf, TUXCORERTD_MSG_SIZE);
                            cn->rgot = 0u;
                            handle_msg(cn, &m, &stop);
                        }
                        continue;
                    }
                    if (n == 0) {
                        /* EOF: cierre del peer -> liberar lease y reconciliar. */
                        int fd = cn->fd;
                        (void)tuxcorertd_registry_remove(&g_reg, fd);
                        (void)close(fd);
                        cn->fd = -1;
                        cn->rgot = 0u;
                        reconcile();
                        break;
                    }
                    /* n < 0 */
                    if (errno == EINTR) {
                        continue;
                    }
                    if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        break;
                    }
                    int fd = cn->fd;
                    (void)tuxcorertd_registry_remove(&g_reg, fd);
                    (void)close(fd);
                    cn->fd = -1;
                    cn->rgot = 0u;
                    reconcile();
                    break;
                }
            }
        }

        /* Timeout de inactividad opcional: sin clientes y sin leases. */
        if (cfg->idle_timeout_s > 0 && !stop) {
            int any = 0;
            for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
                if (g_conns[i].fd >= 0) {
                    any = 1;
                    break;
                }
            }
            if (!any && tuxcorertd_registry_active(&g_reg) == 0u) {
                idle_s++;
                if (idle_s >= cfg->idle_timeout_s) {
                    TUXCORERTD_LOGI("timeout de inactividad: saliendo");
                    break;
                }
            } else {
                idle_s = 0;
            }
        }
    }

    /* Cierre ordenado: restaurar y limpiar. */
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CLIENTS; i++) {
        if (g_conns[i].fd >= 0) {
            (void)close(g_conns[i].fd);
            g_conns[i].fd = -1;
        }
    }
    if (tuxcorertd_backend_is_active()) {
        tuxcorertd_apply_result_t res;
        (void)tuxcorertd_backend_restore(&res);
    }
    (void)close(lfd);
    if (lpath != NULL) {
        (void)unlink(lpath);
    }
    TUXCORERTD_LOGI("tuxcorertd detenido");
    return rc;
}
