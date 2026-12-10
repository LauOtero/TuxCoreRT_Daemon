/*
 * client.c — Cliente de control `libtuxcorertd` (implementa include/tuxcorert/tuxcorert.h).
 *
 * PROPÓSITO
 *   Encapsular la conversación con el daemon `tuxcorertd` sobre un socket de dominio
 *   Unix: handshake de versión, adquisición/liberación de leases y consulta de
 *   estado. El cliente NO requiere privilegios; es el daemon quien los usa.
 *
 * DETERMINISMO / WCET
 *   Sin asignación dinámica: el estado vive en la estructura del llamante. Cada
 *   operación es 1 transacción (1 send + 1 recv) de tamaño fijo sobre socket
 *   local. No hay bucles de longitud variable salvo los de I/O (acotados).
 *
 * SIDE EFFECTS
 *   Abre/cierra un descriptor de socket. `disconnect` libera el lease en el
 *   daemon, de modo que, si era el último cliente, el kernel se restaura.
 */
#define _POSIX_C_SOURCE 200809L

#include "tuxcorert/tuxcorert.h"
#include "io.h"

#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

/* Rutas conocidas, en orden de preferencia. */
static const char* const k_paths[] = {
    TUXCORERTD_SOCKET_PATH_DEFAULT,
    TUXCORERTD_SOCKET_PATH_ALT,
    TUXCORERTD_SOCKET_PATH_USER,
};
enum { TUXCORERTD_N_PATHS = (sizeof k_paths / sizeof k_paths[0]) };

void tuxcorertd_client_init(tuxcorertd_client_t* c)
{
    if (c == NULL) {
        return;
    }
    c->fd          = -1;
    c->session     = 0u;
    c->profile     = (uint32_t)TUXCORERTD_PROFILE_NONE;
    c->state       = (uint32_t)TUXCORERTD_STATE_OFF;
    c->last_status = (int32_t)TUXCORERTD_OK;
}

const char* tuxcorertd_default_socket(void)
{
    for (size_t i = 0u; i < TUXCORERTD_N_PATHS; i++) {
        if (access(k_paths[i], F_OK) == 0) {
            return k_paths[i];
        }
    }
    return NULL;
}

tuxcorertd_err_t tuxcorertd_connect(tuxcorertd_client_t* c, const char* socket_path)
{
    if (c == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_client_init(c);

    const char* path = socket_path;
    if (path == NULL) {
        path = tuxcorertd_default_socket();
    }
    if (path == NULL) {
        c->last_status = (int32_t)TUXCORERTD_E_IO;
        return TUXCORERTD_E_IO;
    }
    if (strlen(path) >= sizeof(((struct sockaddr_un*)0)->sun_path)) {
        c->last_status = (int32_t)TUXCORERTD_E_INVALID;
        return TUXCORERTD_E_INVALID;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        c->last_status = (int32_t)TUXCORERTD_E_IO;
        return TUXCORERTD_E_IO;
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    (void)memcpy(addr.sun_path, path, strlen(path));

    if (connect(fd, (struct sockaddr*)&addr, sizeof addr) != 0) {
        (void)close(fd);
        c->last_status = (int32_t)TUXCORERTD_E_IO;
        return TUXCORERTD_E_IO;
    }

    c->fd = fd;
    c->last_status = (int32_t)TUXCORERTD_OK;
    return TUXCORERTD_OK;
}

/* Realiza una transacción: envía `m` y deja la respuesta en `m`. */
TUXCORERT_API tuxcorertd_err_t tuxcorertd_transact(tuxcorertd_client_t* c, tuxcorertd_msg_t* m)
{
    if (c == NULL || m == NULL || c->fd < 0) {
        return TUXCORERTD_E_IO;
    }
    if (tuxcorertd_io_send(c->fd, m) != 0) {
        c->last_status = (int32_t)TUXCORERTD_E_IO;
        return TUXCORERTD_E_IO;
    }
    tuxcorertd_msg_t rsp;
    int eof = 0;
    if (tuxcorertd_io_recv(c->fd, &rsp, &eof) != 0 || eof) {
        c->last_status = (int32_t)TUXCORERTD_E_IO;
        return TUXCORERTD_E_IO;
    }
    if (!tuxcorertd_msg_valid(&rsp)) {
        c->last_status = (int32_t)TUXCORERTD_E_PROTO;
        return TUXCORERTD_E_PROTO;
    }
    *m = rsp;

    c->last_status = rsp.status;
    c->state       = rsp.state;
    if (rsp.status != (int32_t)TUXCORERTD_OK) {
        return (tuxcorertd_err_t)rsp.status;
    }
    return TUXCORERTD_OK;
}

tuxcorertd_err_t tuxcorertd_hello(tuxcorertd_client_t* c)
{
    if (c == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_HELLO);
    return tuxcorertd_transact(c, &m);
}

tuxcorertd_err_t tuxcorertd_acquire(tuxcorertd_client_t* c, const tuxcorertd_request_t* req)
{
    if (c == NULL || req == NULL) {
        return TUXCORERTD_E_INVALID;
    }

    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_ACQUIRE);
    /* profile 0 => LOW_LATENCY (perfil por defecto razonable). */
    m.profile = (req->profile == (uint32_t)TUXCORERTD_PROFILE_NONE)
                    ? (uint32_t)TUXCORERTD_PROFILE_LOW_LATENCY : req->profile;
    m.flags   = req->flags;
    m.pid     = (int32_t)getpid();

    uint32_t n = req->n_cpus;
    if (n > (uint32_t)TUXCORERTD_MAX_CPUS) {
        return TUXCORERTD_E_INVALID;
    }
    if (req->cpus != NULL && n > 0u) {
        for (uint32_t i = 0u; i < n; i++) {
            m.cpus[i] = req->cpus[i];
        }
    }
    m.n_cpus = n;

    /* v0.2: el nombre de aplicación viaja en `text` (queda registrado como
     * dueño del lease). NULL o "" => nombre genérico en el daemon. */
    tuxcorertd_msg_set_text(&m, req->app_name);

    tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
    if (e == TUXCORERTD_OK) {
        c->session = m.session;
        c->profile = m.profile;
    }
    return e;
}

tuxcorertd_err_t tuxcorertd_release(tuxcorertd_client_t* c)
{
    if (c == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_RELEASE);
    m.session = c->session;
    tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
    if (e == TUXCORERTD_OK) {
        c->session = 0u;
        c->profile = (uint32_t)TUXCORERTD_PROFILE_NONE;
    }
    return e;
}

tuxcorertd_err_t tuxcorertd_status(tuxcorertd_client_t* c, tuxcorertd_status_t* out)
{
    if (c == NULL || out == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_STATUS);
    tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
    if (e != TUXCORERTD_OK) {
        return e;
    }

    out->state        = m.state;
    out->profile      = m.profile;
    out->active_leases = m.seq; /* el daemon anota el nº de leases en `seq` */
    return TUXCORERTD_OK;
}

tuxcorertd_err_t tuxcorertd_os_capabilities(tuxcorertd_client_t* c, tuxcorertd_os_capabilities_t* out)
{
    if (c == NULL || out == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;

    /* Iniciar mensaje con el nuevo comando OS_CAPABILITIES */
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_OS_CAPABILITIES);
    tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
    if (e != TUXCORERTD_OK) {
        return e;
    }

    /* Copiar los campos de capabilities de la respuesta a la estructura de salida. */
    if (out->os_id != 0u) {
        out->os_id = m.os_id;
    }
    if (out->os_version_major != 0u) {
        out->os_version_major = m.os_version_major;
    }
    if (out->os_version_minor != 0u) {
        out->os_version_minor = m.os_version_minor;
    }
    if (out->supported_features != 0u) {
        out->supported_features = m.supported_features;
    }
    if (out->compatibility_level != 0u) {
        out->compatibility_level = m.compatibility_level;
    }
    if (out->limitations != 0u) {
        out->limitations = m.limitations;
    }

    return TUXCORERTD_OK;
}

tuxcorertd_err_t tuxcorertd_query(tuxcorertd_client_t* c, tuxcorertd_free_cores_t* out)
{
    if (c == NULL || out == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_QUERY);
    tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
    if (e != TUXCORERTD_OK) {
        return e;
    }
    if (m.cmd != (uint16_t)TUXCORERTD_RSP_CORES) {
        c->last_status = (int32_t)TUXCORERTD_E_PROTO;
        return TUXCORERTD_E_PROTO;
    }

    out->state         = m.state;
    out->profile       = m.profile;
    out->active_leases = m.seq;   /* el daemon anota el nº de leases en `seq` */
    out->n_free        = m.n_cpus;
    for (uint32_t i = 0u; i < (uint32_t)TUXCORERTD_MAX_CPUS; i++) {
        out->free_cpus[i] = (i < m.n_cpus) ? m.cpus[i] : 0u;
    }
    size_t i = 0u;
    for (; i < sizeof out->summary - 1u && m.text[i] != '\0'; i++) {
        out->summary[i] = m.text[i];
    }
    out->summary[i] = '\0';
    return TUXCORERTD_OK;
}

tuxcorertd_err_t tuxcorertd_core_info(tuxcorertd_client_t* c, uint32_t cpu,
                              tuxcorertd_core_info_t* out)
{
    if (c == NULL || out == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_COREINFO);
    m.cpus[0] = cpu;   /* COREINFO: cpus[0] = índice de CPU consultado */
    m.n_cpus  = 1u;

    tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
    if (e != TUXCORERTD_OK) {
        return e;
    }
    if (m.cmd != (uint16_t)TUXCORERTD_RSP_CORES) {
        c->last_status = (int32_t)TUXCORERTD_E_PROTO;
        return TUXCORERTD_E_PROTO;
    }

    out->cpu     = m.cpus[0];   /* eco del índice consultado */
    out->state   = m.state;
    out->flags   = m.flags;
    out->profile = m.profile;
    out->pid     = m.pid;
    out->uid     = m.cpus[1];   /* UID del dueño (0 si libre) */
    out->session = m.session;

    uint32_t ns = m.cpus[2];    /* nº de hermanos SMT (incl. la propia) */
    if (ns > 8u) {
        ns = 8u;
    }
    out->n_siblings = ns;
    for (uint32_t i = 0u; i < 8u; i++) {
        out->siblings[i] = (i < ns) ? m.cpus[3u + i] : 0u;
    }
    size_t i = 0u;
    for (; i < sizeof out->app_name - 1u && m.text[i] != '\0'; i++) {
        out->app_name[i] = m.text[i];
    }
    out->app_name[i] = '\0';
    return TUXCORERTD_OK;
}

tuxcorertd_err_t tuxcorertd_shutdown(tuxcorertd_client_t* c)
{
    if (c == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_SHUTDOWN);
    return tuxcorertd_transact(c, &m);
}

tuxcorertd_err_t tuxcorertd_bench(tuxcorertd_client_t* c, tuxcorertd_bench_t* out)
{
    if (c == NULL || out == NULL) {
        return TUXCORERTD_E_INVALID;
    }
    tuxcorertd_msg_t m;
    tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_BENCH);
    tuxcorertd_err_t e = tuxcorertd_transact(c, &m);
    if (e != TUXCORERTD_OK) {
        return e;
    }
    if (m.cmd != (uint16_t)TUXCORERTD_RSP_BENCH) {
        c->last_status = (int32_t)TUXCORERTD_E_PROTO;
        return TUXCORERTD_E_PROTO;
    }
    
    out->simd_throughput_ops_per_sec = m.cpus[0];
    out->simd_latency_ns = m.cpus[1];
    out->daemon_latency_ns = m.cpus[2];
    out->commands_per_sec = m.cpus[3];
    
    return TUXCORERTD_OK;
}

void tuxcorertd_disconnect(tuxcorertd_client_t* c)
{
    if (c == NULL) {
        return;
    }
    if (c->fd >= 0) {
        /* Un RELEASE best-effort libera el lease si sigue vivo; si el daemon ya
         * limpió el lease (o no existe), el cierre del socket basta. */
        if (c->session != 0u) {
            tuxcorertd_msg_t m;
            tuxcorertd_msg_init(&m, (uint16_t)TUXCORERTD_CMD_RELEASE);
            m.session = c->session;
            if (tuxcorertd_io_send(c->fd, &m) == 0) {
                tuxcorertd_msg_t rsp;
                int eof = 0;
                (void)tuxcorertd_io_recv(c->fd, &rsp, &eof);
            }
        }
        (void)close(c->fd);
        c->fd = -1;
    }
    tuxcorertd_client_init(c);
}

const char* tuxcorertd_strerror(tuxcorertd_err_t e)
{
    switch (e) {
        case TUXCORERTD_OK:         return "ok";
        case TUXCORERTD_E_PROTO:    return "mensaje de protocolo corrupto";
        case TUXCORERTD_E_VERSION:  return "version de protocolo incompatible";
        case TUXCORERTD_E_INVALID:  return "parametros invalidos";
        case TUXCORERTD_E_NOTSUP:   return "operacion no soportada en esta plataforma";
        case TUXCORERTD_E_PERM:     return "privilegios insuficientes";
        case TUXCORERTD_E_BUSY:     return "recurso ocupado por una peticion incompatible";
        case TUXCORERTD_E_IO:       return "error de E/S (daemon ausente?)";
        case TUXCORERTD_E_NOTFOUND: return "lease o sesion inexistente";
        case TUXCORERTD_E_INTERNAL: return "fallo interno del daemon";
        default:                return "error desconocido";
    }
}
