# SPDX-License-Identifier: AGPL-3.0-only
from pathlib import Path
import subprocess
import tempfile
import unittest

import yaml

from fronteras import revisar


RAIZ = Path(__file__).resolve().parent


def flujo(nombre):
    ruta = RAIZ / "workflows" / f"{nombre}.yml"
    return yaml.load(ruta.read_text(encoding="utf-8"), Loader=yaml.BaseLoader)


class Fronteras(unittest.TestCase):
    cabeceras = {"kv.h": "publica", "kv_hilo.h": "publica", "kv_interno.h": "nucleo",
                 "prueba.h": "nucleo", "lector.h": "linux", "bp_internal.h": "motor"}

    def detectar(self, ruta, linea):
        return list(revisar(Path(ruta), linea, self.cabeceras))

    def test_api_publica(self):
        for ruta, linea in [
            ("linux/fuente/documento.c", '#include "kv_hilo.h"'),
            ("mac/visor.m", '#import <kv.h>'),
            ("linux/pruebas/prueba_orden.c", '#include "prueba.h"'),
            ("nucleo/src/kv.c", '#include "bp_internal.h"\nbp_renderizar();'),
            ("linux/fuente/texto.c", '/* bp_dato */ puts("bp_texto"); // bp_otro'),
        ]:
            with self.subTest(ruta=ruta, linea=linea):
                self.assertFalse(self.detectar(ruta, linea))

    def test_cruces(self):
        for ruta, linea in [
            ("linux/fuente/lector.h", '#include "../nucleo/src/kv_interno.h"'),
            ("mac/app.m", '# import /* privado */ <kv_interno.h>'),
            ("android/puente.c", '#include "bp_internal.h"'),
            ("android/puente.c", '#include "../motor/tests/prueba.h"'),
            ("linux/fuente/lector.c", '#include "prueba.h"'),
            ("mac/visor.m", '#include CABECERA'),
            ("linux/CMakeLists.txt", 'include_directories(../nucleo/src)'),
            ("nucleo/include/kv.h", '#include "kv_interno.h"'),
            ("nucleo/src/pagina.c", '#include "lector.h"'),
            ("nucleo/src/pagina.c", '#include <gtk/gtk.h>'),
            ("nucleo/tests/texto.c", "bp_pagina p;"),
        ]:
            with self.subTest(ruta=ruta, linea=linea):
                self.assertTrue(self.detectar(ruta, linea))

    def test_excepciones_acotadas(self):
        for ruta, llamada in [("nucleo/tests/esperar.h", "nanosleep(&t, NULL);"),
                             ("android/pruebas/Pruebas.java", "Thread.sleep(1);")]:
            with self.subTest(ruta=ruta):
                self.assertFalse(self.detectar(ruta, llamada))
                self.assertTrue(self.detectar(ruta, llamada + llamada))
        self.assertTrue(self.detectar("nucleo/tests/otra.c", "usleep(250);"))
        self.assertTrue(self.detectar("nucleo/tests/fugas.supp", "leak:otra_funcion"))
        self.assertTrue(self.detectar("mac/CMakeLists.txt", "target_compile_options(app PRIVATE -Wno-shadow)"))
        self.assertTrue(self.detectar("nucleo/tests/CMakeLists.txt",
                                      'set_tests_properties(otra PROPERTIES ENVIRONMENT "LSAN_OPTIONS=suppressions=otra")'))

    def test_diagnosticos_y_pruebas(self):
        for linea in ("// cppcheck-suppress memoria", "/* NOLINT */", "return 77;",
                      '#pragma clang diagnostic ignored "-Wshadow"', "g_usleep(1000);"):
            with self.subTest(linea=linea):
                self.assertTrue(self.detectar("linux/pruebas/pruebas.c", linea))
        self.assertTrue(self.detectar("nucleo/tests/CMakeLists.txt", "SKIP_RETURN_CODE 77"))


class Controles(unittest.TestCase):
    def test_solo_la_entrada_cancela_ejecuciones(self):
        for nombre in ("pruebas", "publicar"):
            entrada = flujo(nombre)
            self.assertEqual(entrada["concurrency"], {
                "group": "${{ github.workflow }}-${{ github.ref }}",
                "cancel-in-progress": "true",
            })
            self.assertEqual(entrada["permissions"], {"contents": "read"})
        self.assertNotIn("concurrency", flujo("compilar"))
        for nombre in ("pruebas", "publicar", "compilar"):
            for trabajo in flujo(nombre)["jobs"].values():
                self.assertNotIn("concurrency", trabajo, "La rama se cancela como unidad.")

    def test_matriz_completa_solo_en_prueba_y_paquetes(self):
        self.assertEqual(flujo("pruebas")["jobs"]["pruebas"]["with"]["completa"],
                         "${{ github.ref == 'refs/heads/prueba' }}")
        self.assertEqual(flujo("publicar")["jobs"]["pruebas"]["with"]["completa"], "true")

    def test_se_publica_lo_que_se_compila(self):
        escritorio = flujo("compilar")["jobs"]["escritorio"]["strategy"]["matrix"]["sistema"]
        publicar = str(flujo("publicar")["jobs"]["paquetes"])
        for sistema, paquete in [("ubuntu-24.04", "x86_64"), ("ubuntu-24.04-arm", "aarch64"), ("macos-15", ".dmg"),
                                  ("windows-2025", "windows-x86_64")]:
            with self.subTest(sistema=sistema):
                self.assertIn(f'"{sistema}"', escritorio)
                self.assertIn(paquete, publicar)
        self.assertIn("KriptaView-web.zip", str(flujo("compilar")["jobs"]["web"]))
        self.assertIn("KriptaView-web.zip", publicar)
        self.assertEqual(flujo("compilar")["jobs"]["ios"]["uses"], "./.github/workflows/ios.yml")
        self.assertIn("KriptaView-ios.ipa", str(flujo("ios")["jobs"]["dispositivo"]))
        self.assertIn("KriptaView-ios.ipa", publicar)

    def test_reparto_de_ios(self):
        guion = RAIZ.parent / "ios/pruebas/partes.sh"
        todas = subprocess.run([guion], capture_output=True, text=True)
        self.assertEqual(todas.returncode, 0, todas.stderr)
        trabajos = flujo("ios")["jobs"]
        estrategia = trabajos["simulador"]["strategy"]
        partes = [subprocess.run([guion, str(n)], capture_output=True, text=True, check=True).stdout.split()
                  for n in estrategia["matrix"]["parte"]]
        self.assertEqual(sorted(sum(partes, [])), sorted(todas.stdout.split()))
        self.assertEqual(estrategia["fail-fast"], "false")
        for trabajo in trabajos.values(): # publicar.yml recoge todo lo que se llame KriptaView-*
            for paso in trabajo["steps"]:
                nombre = str(paso.get("with", {}).get("name", ""))
                self.assertTrue(nombre == "KriptaView-iOS" or not nombre.startswith("KriptaView-"), nombre)

    def ensayar_apt(self, respuestas, peticiones, exito):
        with tempfile.TemporaryDirectory() as carpeta:
            raiz = Path(carpeta)
            doble = raiz / "sudo"
            doble.write_text("""#!/bin/bash
[[ "$1" == timeout && "$5" == apt-get ]] || exit 99
if [[ " $* " == *' update '* ]]; then echo update; else echo install; fi
read -r codigo
exit "$codigo"
""")
            doble.chmod(0o700)
            r = subprocess.run(["/bin/bash", RAIZ / "apt.sh", "ninja-build"],
                               env={"PATH": carpeta}, input=respuestas, capture_output=True,
                               text=True, timeout=5)
            self.assertEqual(r.returncode == 0, exito, r.stdout + r.stderr)
            reales = [s for s in r.stdout.splitlines() if s in ("update", "install")]
            self.assertEqual(reales, peticiones.split())

    def test_apt(self):
        self.ensayar_apt("0\n0\n", "update install", True)
        self.ensayar_apt("124\n0\n100\n0\n", "update update install install", True)
        self.ensayar_apt("100\n100\n", "update update", False)
        self.ensayar_apt("0\n124\n124\n", "update install install", False)


if __name__ == "__main__":
    unittest.main()
