# SPDX-License-Identifier: AGPL-3.0-only
"""Ejecuta kv_medicion en procesos separados y resume sus entregas. Solo requiere la biblioteca estándar."""
import argparse
from contextlib import contextmanager
import os
from pathlib import Path
from statistics import median
import subprocess
import tempfile
import time

from atlas import generar


@contextmanager
def pantalla(env, aislada):
    if not aislada:
        yield []
        return
    with tempfile.TemporaryDirectory(prefix='kv-sway-') as directorio:
        raiz = Path(directorio)
        conf = raiz / 'sway.conf'
        conf.write_text('output * mode 1280x900\ndefault_border none\ndefault_floating_border none\n'
                        'xwayland disable\nfocus_follows_mouse no\nseat * hide_cursor 1000\n')
        for k in ('DISPLAY', 'WAYLAND_DISPLAY', 'SWAYSOCK', 'AT_SPI_BUS_ADDRESS', 'DBUS_SESSION_BUS_ADDRESS'):
            env.pop(k, None)
        env.update(XDG_RUNTIME_DIR=str(raiz), GDK_BACKEND='wayland', WLR_BACKENDS='headless',
                   WLR_RENDERER='pixman', WLR_LIBINPUT_NO_DEVICES='1', WLR_HEADLESS_OUTPUTS='1')
        with (raiz / 'sway.log').open('w') as log:
            p = subprocess.Popen(['sway', '-c', conf], env=env, stdout=log, stderr=log)
            try:
                for _ in range(100):
                    if p.poll() is not None:
                        break
                    socket = next((f for f in raiz.glob('wayland-*') if f.is_socket()), None)
                    if socket:
                        env['WAYLAND_DISPLAY'] = socket.name
                        yield ['dbus-run-session', '--']
                        return
                    time.sleep(.05)
                raise SystemExit('Sway no arrancó.\n' + (raiz / 'sway.log').read_text())
            finally:
                if p.poll() is None:
                    p.terminate()
                    try:
                        p.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        p.wait()


def ejecutar(args, carpeta, pdf, vuelta):
    env = os.environ.copy()
    env.update(G_DEBUG='fatal-criticals', GSETTINGS_BACKEND='memory', XDG_CONFIG_HOME=str(carpeta / 'config'),
               XDG_CACHE_HOME=str(carpeta / 'cache'), XDG_DATA_HOME=str(carpeta / 'datos'))
    with pantalla(env, args.sway) as inicio:
        ejecucion = subprocess.run([*inicio, args.ejecutable.resolve(), pdf, str(args.velocidad), str(args.segundos)],
                                   env=env, capture_output=True, text=True, timeout=100 + 2 * args.segundos)
    if args.salida:
        (args.salida / f'pasada-{vuelta}.log').write_text(ejecucion.stdout + ejecucion.stderr)
    if ejecucion.returncode:
        raise SystemExit(ejecucion.stdout + ejecucion.stderr + f'Ha fallado la pasada {vuelta}.')
    medidas = {}
    for linea in ejecucion.stdout.splitlines():
        if linea.startswith('PREPARADO '):
            print(vuelta, linea, flush=True)
        if not linea.startswith(('primera_pieza_ms=', 'METRICA ', 'RECUPERACION ')):
            continue
        datos = dict(p.split('=', 1) for p in linea.split() if '=' in p)
        fase = datos.pop('modo', 'inicio' if 'primera_pieza_ms' in datos else 'recuperación')
        medidas[fase] = {k: float(v) for k, v in datos.items()}
    if set(medidas) != {'inicio', 'scroll', 'zoom', 'recuperación'}:
        raise SystemExit(f'Pasada {vuelta} sin todas las medidas.\n{ejecucion.stdout}')
    return medidas


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ejecutable', type=Path, help='Ruta a kv_medicion')
    parser.add_argument('--pdf', type=Path, help='Usar este documento en vez del atlas de veinte páginas')
    parser.add_argument('--sway', action='store_true', help='Crear una pantalla privada sin salida física')
    parser.add_argument('--repeticiones', type=int, default=7)
    parser.add_argument('--velocidad', type=float, default=2., help='Alturas de ventana por segundo')
    parser.add_argument('--segundos', type=float, default=4., help='Duración de cada fase')
    parser.add_argument('--salida', type=Path, help='Carpeta nueva en la que conservar los registros')
    args = parser.parse_args()
    if args.repeticiones < 1 or not 0 < args.velocidad <= 100 or not 0 < args.segundos <= 100:
        parser.error('Revisa la duración, la velocidad y el número de repeticiones.')
    if not args.ejecutable.is_file() or (args.pdf and not args.pdf.is_file()):
        parser.error('Falta el ejecutable o el PDF.')
    if args.salida:
        if args.salida.exists():
            parser.error('Ya existe la carpeta de registros.')
        args.salida.mkdir()
    with tempfile.TemporaryDirectory(prefix='kv-medicion-') as directorio:
        carpeta = Path(directorio)
        pdf = args.pdf.resolve() if args.pdf else carpeta / 'atlas.pdf'
        if not args.pdf:
            generar(pdf, 20, False)
        lista = [ejecutar(args, carpeta, pdf, i + 1) for i in range(args.repeticiones)]
    print('Fase y medida                         Mediana       Mínimo       Máximo')
    for fase, fila in lista[0].items():
        for k in fila:
            valores = [r[fase][k] for r in lista]
            total = f'   Total {sum(valores):.0f}' if k in ('n', 'cuadros_blancos', 'cuadros_con_huecos') else ''
            print(f'{fase + " " + k:36s} {median(valores):10.3f} {min(valores):12.3f} {max(valores):12.3f}{total}')


if __name__ == '__main__':
    main()
