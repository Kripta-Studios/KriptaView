/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef KV_COLOR_H
#define KV_COLOR_H

#include "kv.h"

bool kv_tema_vale(kv_tema t);
void kv_colorear(kv_tema t, uint8_t *px, size_t n); /* n píxeles RGBA */

#endif
