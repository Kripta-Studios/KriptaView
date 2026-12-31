# SPDX-License-Identifier: AGPL-3.0-only
"""Verifica las dependencias de las fuentes antes de invocar al compilador."""
from pathlib import Path
import re
import subprocess
import sys


RAIZ = Path(__file__).resolve().parents[1]
APPS = {"android", "linux", "mac", "windows"}
CABECERAS = {".h", ".hpp", ".inc"}
FUENTES = CABECERAS | {".c", ".m", ".mm", ".cc", ".cpp", ".java", ".kt"}
INCLUIR = re.compile(r'^\s*#\s*(?:include|import)\b\s*(.*)')
GRAFICA = re.compile(r"(?:gtk|gdk|glib|cairo|jni|android|AppKit|UIKit|Cocoa|QuartzCore)[-/.]")
LITERAL = r'''"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*' '''.strip()
COMENTARIOS = re.compile(LITERAL + r"|//[^\n]*|/\*.*?\*/", re.DOTALL)

# Las esperas de las pruebas tienen un único punto por lenguaje. El resto
# marca el ritmo de una medición o reintenta una escritura del sistema.
ESPERAS = {
    "nucleo/tests/esperar.h": 1,
    "nucleo/src/kv_doc.c": 1,  # que pase el tic del reloj del disco: nadie avisa
    "android/pruebas/Pruebas.java": 1,
    "android/java/com/kriptastudios/kriptaview/Guardado.java": 1,
    "nucleo/herramientas/lectura.c": 1,
    "nucleo/herramientas/mutar.c": 1,
    "mac/fuente/KVGuion.m": 2,
}


# Las que Windows no trae y ponen el motor y el núcleo: en los demás sistemas son del sistema
DE_SISTEMA = {"pthread.h", "dlfcn.h", "random.h", "resource.h", "time.h", "unistd.h"}


def dependencia(ruta, nombre, cabeceras):
    modulo = ruta.parts[0]
    destino = Path(nombre.replace("\\", "/"))
    origen = cabeceras.get(destino.name)
    if "motor" in destino.parts or origen == "motor":
        if ruta.parts[:2] != ("nucleo", "src"):
            return "solo nucleo/src puede incluir el motor"
    elif modulo in APPS:
        if origen == "nucleo" and destino.name in {"prueba.h", "letra.h"} and ruta.name.startswith("prueba"):
            return
        if origen and origen not in {modulo, "publica"}:
            return "los clientes solo comparten la API de nucleo/include"
    elif origen in APPS or (ruta.parts[1] in {"src", "include"} and GRAFICA.match(nombre)):
        return "el núcleo no puede depender de una interfaz"
    elif ruta.parts[1] == "include" and origen == "nucleo":
        return "una cabecera pública incluye otra privada"


def revisar(ruta, fuente, cabeceras):
    if ruta.suffix == ".supp":
        for i, linea in enumerate(fuente.splitlines(), 1):
            if linea.strip() and not linea.startswith("#") and (
                ruta != Path("nucleo/tests/fugas.supp") or linea != "leak:bp_build_page_tree_index"
            ):
                yield i, "nueva excepción del detector de fugas"
        return
    if ruta.name == "CMakeLists.txt":
        for i, linea in enumerate(fuente.splitlines(), 1):
            if re.search(r"\b(?:SKIP_RETURN_CODE|SKIP_REGULAR_EXPRESSION|DISABLED\s+(?:TRUE|ON|1))\b", linea, re.I):
                yield i, "prueba desactivada"
            if "suppressions=" in linea and not (ruta == Path("nucleo/tests/CMakeLists.txt") and
                    re.fullmatch(r'set_tests_properties\(nav PROPERTIES ENVIRONMENT "LSAN_OPTIONS='
                                 r'suppressions=\$\{CMAKE_CURRENT_SOURCE_DIR\}/fugas\.supp"\)', linea)):
                yield i, "solo nav necesita la excepción de fugas del motor"
            for aviso in re.findall(r"-Wno-[\w-]+", linea):
                if ruta != Path("mac/CMakeLists.txt") or aviso != "-Wno-unused-parameter":
                    yield i, f"aviso desactivado ({aviso})"
            if ruta.parts[0] in APPS and "nucleo/src" in linea:
                yield i, "el cliente añade cabeceras privadas del núcleo"
        return
    fuente = fuente.replace("\\\n", "")
    for m in re.finditer(r"\b(?:NOLINT\w*|cppcheck-suppress\w*)\b", fuente):
        yield fuente.count("\n", 0, m.start()) + 1, "silencio del analizador"
    fuente = COMENTARIOS.sub(lambda m: " " + "\n"*m[0].count("\n") if m[0][0] == "/" else m[0], fuente)
    esperas = ESPERAS.get(ruta.as_posix(), 0)
    for i, linea in enumerate(fuente.splitlines(), 1):
        if inc := INCLUIR.match(linea):
            archivo = re.match(r'["<]([^">]+)[">]', inc[1])
            if not archivo:
                yield i, "la cabecera debe indicarse de forma literal"
                continue
            motivo = dependencia(ruta, archivo[1], cabeceras)
            if motivo:
                yield i, f"{motivo} ({archivo[1]})"
        codigo = re.sub(LITERAL, "", linea)
        if ruta.parts[:2] != ("nucleo", "src") and re.search(r"\bbp_\w+", codigo):
            yield i, "solo nucleo/src puede llamar al motor"
        if re.search(r"#\s*pragma\b.*\bdiagnostic\s+ignored\b|\breturn\s+77\s*;", codigo):
            yield i, "advertencia o prueba desactivada"
        for _ in re.finditer(r"\b(?:sleep|usleep|nanosleep|g_usleep)\s*\(", codigo):
            if not esperas:
                yield i, "esperar una señal o condición en vez de dormir el hilo"
            else:
                esperas -= 1


def de_sistema(ruta):
    return ruta.name in DE_SISTEMA and ruta.parts[:2] in {("nucleo", "windows"), ("motor", "src"), ("motor", "tests")} \
        and "windows" in ruta.parts


def main():
    datos = subprocess.check_output(["git", "ls-files", "-z", "--", *sorted(APPS), "nucleo", "CMakeLists.txt"],
                                    cwd=RAIZ)
    rutas = [Path(p) for p in datos.decode().split("\0") if p]
    cabeceras = {p.name: "publica" if p.parent == Path("nucleo/include") else p.parts[0]
                 for p in rutas if p.suffix in CABECERAS and not de_sistema(p)}
    motor = RAIZ / "motor"
    if not (motor / "CMakeLists.txt").is_file():
        sys.exit("Falta el submódulo del motor.")
    for p in motor.rglob("*"):
        if p.suffix in CABECERAS and not de_sistema(p.relative_to(RAIZ)):
            cabeceras.setdefault(p.name, "motor")
    errores = 0
    for ruta in rutas:
        if ruta.suffix not in FUENTES and ruta.suffix != ".supp" and ruta.name != "CMakeLists.txt":
            continue
        for numero, motivo in revisar(ruta, (RAIZ / ruta).read_text(encoding="utf-8"), cabeceras):
            print(f"{ruta}:{numero}: {motivo}", file=sys.stderr)
            errores += 1
    return bool(errores)


if __name__ == "__main__":
    sys.exit(main())
