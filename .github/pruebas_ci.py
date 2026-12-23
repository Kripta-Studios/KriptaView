# SPDX-License-Identifier: AGPL-3.0-only
from pathlib import Path
import subprocess
import tempfile
import unittest

import yaml


RAIZ = Path(__file__).resolve().parent


def flujo(nombre):
    ruta = RAIZ / "workflows" / f"{nombre}.yml"
    return yaml.load(ruta.read_text(encoding="utf-8"), Loader=yaml.BaseLoader)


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
