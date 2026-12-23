/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los formatos y cálculos habituales de los formularios, leídos de su JavaScript sin ejecutarlo. */
#ifndef KV_CALCULO_H
#define KV_CALCULO_H

#include <stdbool.h>

/* ¿Es una llamada a AFNumber_Format, AFPercent_Format, AFDate_Format, AFTime_Format o AFSpecial_Format? */
bool kv_formato_conocido(const char *js);
/* Lo que se guarda en /V de lo que alguien ha escrito: en los números, sin separadores de miles y con punto decimal. free(). */
char *kv_formato_guardar(const char *js, const char *escrito);
/* Al revés: lo guardado como lo escribiría alguien en ese campo, «1.234» como «1,234» si sus decimales van con coma. Con
 * kv_formato_guardar vuelve a dar lo mismo. free(). */
char *kv_formato_editar(const char *js, const char *guardado);
/* Lo que se enseña de lo guardado; si no se entiende, lo mismo. `rojo`: un negativo que se pinta así; puede ser NULL.
 * free(). */
char *kv_formato_ver(const char *js, const char *guardado, bool *rojo);

/* Da a `uno` el valor guardado de cada campo con ese nombre, o de los que cuelgan de él; NULL si está vacío. */
typedef void kv_uno(void *acumulado, const char *valor);
typedef void kv_cada(void *ctx, const char *nombre, kv_uno *uno, void *acumulado);
/* Resultado de AFSimple_Calculate, de la notación simplificada de Acrobat o de `event.value = ` una cuenta con campos y
 * números, para guardarlo en /V: free(). NULL si es otra cosa. Con `cada` NULL solo dice si se entiende. */
char *kv_calcular(const char *js, kv_cada *cada, void *ctx);

#endif /* KV_CALCULO_H */
