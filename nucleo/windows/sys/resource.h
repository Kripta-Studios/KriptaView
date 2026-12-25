/* SPDX-License-Identifier: AGPL-3.0-only */
/* La memoria máxima y el tiempo de procesador de este proceso, para las herramientas de medir. */
#ifndef KV_RESOURCE_H
#define KV_RESOURCE_H
#include <sys/time.h>
#define RUSAGE_SELF 0
struct rusage { struct timeval ru_utime, ru_stime; long ru_maxrss; /* KiB */ };
int getrusage(int quien, struct rusage *r);
#endif
