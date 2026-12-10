/*
 * io.h — Transporte de mensajes del protocolo sobre socket de dominio Unix.
 *
 * SOCK_STREAM no preserva fronteras de mensaje; como el mensaje del protocolo
 * tiene tamaño FIJO, el *framing* se resuelve leyendo/escribiendo exactamente
 * sizeof(tuxcorertd_msg_t) bytes. Los bucles manejan EINTR y escrituras parciales
 * sin asignación ni recursión.
 */
#ifndef TUXCORERTD_IO_H
#define TUXCORERTD_IO_H

#include "tuxcorert/tuxcorert_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Envía un mensaje completo. Devuelve 0 si envió sizeof(tuxcorertd_msg_t) bytes,
 * -1 en error (o si el peer cerró). */
int tuxcorertd_io_send(int fd, const tuxcorertd_msg_t* m);

/* Recibe un mensaje completo. Devuelve 0 si leyó sizeof(tuxcorertd_msg_t) bytes,
 * 0 con *eof=1 si el peer cerró limpiamente antes de un mensaje completo,
 * y -1 en error. */
int tuxcorertd_io_recv(int fd, tuxcorertd_msg_t* m, int* eof);

#ifdef __cplusplus
}
#endif

#endif /* TUXCORERTD_IO_H */
