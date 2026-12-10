/*
 * log.h — Registro estructurado mínimo del daemon tuxcorertd.
 *
 * Sin asignación dinámica: escribe con una sola llamada `write(2)` a stderr
 * (o a syslog si se configura). Los mensajes se truncan a un búfer estático.
 */
#ifndef TUXCORERTD_LOG_H
#define TUXCORERTD_LOG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TUXCORERTD_LOG_ERROR = 0,
    TUXCORERTD_LOG_WARN  = 1,
    TUXCORERTD_LOG_INFO  = 2,
    TUXCORERTD_LOG_DEBUG = 3
} tuxcorertd_log_level_t;

/* Fija el nivel mínimo que se emite. */
void tuxcorertd_log_set_level(tuxcorertd_log_level_t level);

/* Selecciona syslog (1) en lugar de stderr (0). Requiere haber llamado antes a
 * openlog por el llamante; aquí solo se conmuta el destino. */
void tuxcorertd_log_use_syslog(int enable);

/* Emite un mensaje con marca de tiempo UTC y nivel. */
#if defined(__GNUC__)
void tuxcorertd_logf(tuxcorertd_log_level_t level, const char* fmt, ...)
    __attribute__((format(printf, 2, 3)));
#else
void tuxcorertd_logf(tuxcorertd_log_level_t level, const char* fmt, ...);
#endif

#define TUXCORERTD_LOGE(...) tuxcorertd_logf(TUXCORERTD_LOG_ERROR, __VA_ARGS__)
#define TUXCORERTD_LOGW(...) tuxcorertd_logf(TUXCORERTD_LOG_WARN,  __VA_ARGS__)
#define TUXCORERTD_LOGI(...) tuxcorertd_logf(TUXCORERTD_LOG_INFO,  __VA_ARGS__)
#define TUXCORERTD_LOGD(...) tuxcorertd_logf(TUXCORERTD_LOG_DEBUG, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERTD_LOG_H */