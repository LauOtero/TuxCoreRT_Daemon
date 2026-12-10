/*
 * server.h — Servidor de control (socket de dominio Unix) del daemon tuxcorertd.
 */
#ifndef TUXCORERTD_SERVER_H
#define TUXCORERTD_SERVER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char* socket_path;  /* ruta del socket; NULL => por defecto */
    int         foreground;   /* 1 = no daemonizar */
    int         verbose;      /* nivel de log (0..3) */
    uint32_t    default_profile; /* perfil por defecto si el cliente no pide */
    uint32_t    rt_cores;     /* núcleos físicos a aislar (0 => 2 por defecto) */
    int         idle_timeout_s;  /* >0: restaurar tras N s sin clientes (0 = nunca) */
} tuxcorertd_config_t;

/* Ejecuta el bucle principal del servidor. Bloquea hasta SHUTDOWN/señal.
 * Devuelve 0 en salida limpia, != 0 en error. */
int tuxcorertd_server_run(const tuxcorertd_config_t* cfg);

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERTD_SERVER_H */
