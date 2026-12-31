/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef KV_CONFIANZA_H
#define KV_CONFIANZA_H

#include "kv.h"
#include <time.h>

typedef enum confianza {
    CA_SIN_COMPROBAR, CA_LOCAL, CA_CORREO, CA_DESCONOCIDA, CA_FECHA, CA_USO, CA_REVOCADO, CA_RECHAZADO
} confianza;

#ifdef KV_CONFIANZA
#include <openssl/types.h>
typedef X509_STORE *almacen_local;
#else
typedef void *almacen_local;
#endif

/* Todas estas operaciones se ejecutan fuera del hilo de la interfaz.
 * El almacén corresponde a una consulta. La primera entrada es siempre
 * el certificado del firmante. El resto son candidatos a emisores. */
almacen_local abrir_almacen(void);
void cerrar_almacen(almacen_local a);
confianza consultar_cadena(almacen_local a, const kv_certificado *certs, int n, bool sello, const time_t *momento);

#endif
