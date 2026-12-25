/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVComun.h"

/* La pantalla sin documento: lo abierto antes, por donde iba, y «Abrir PDF». */
void KVEnsenarInicio(void);
void KVQuitarInicio(void);
void KVInicioSiNoQuedaNada(void); /* al cerrar el último documento */
void KVInicioEspera(BOOL si);     /* se está abriendo algo: si tarda, sale una rueda */
