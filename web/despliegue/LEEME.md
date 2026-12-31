# Poner KriptaView en un servidor

`dist/` son ficheros estáticos: no hay ningún programa que ejecutar, ni base de datos, ni nada que llegue al servidor. Los PDF se abren, se cambian y se guardan en el navegador de cada persona.

Estos guiones la ponen en `/kriptaview/` dentro de un dominio que ya sirve otras webs con [Caddy](https://caddyserver.com) 2.7 o posterior, sin tocarlas. Hacen falta `bash`, `curl` y `perl`, que Ubuntu ya trae.

1. **Escribe en un fichero** las rutas de las otras webs, una por línea: la portada y una de cada aplicación. Se miran antes y después: si alguna responde distinto, se deshace todo. Las que ya fallen hoy también valen: tienen que seguir igual.
2. **Ensaya.** No cambia nada; dice qué haría, enseña el cambio del Caddyfile y avisa si algo lo va a impedir:
   ```sh
   DOMINIO=ejemplo.org RAIZ=/home/yo/kriptaview ./desplegar.sh --ensayo --rutas ~/rutas.txt
   ```
3. **Despliega:** lo mismo sin `--ensayo`.
4. **Para volver** a la versión anterior, `./volver.sh --rutas ~/rutas.txt`, con el mismo `DOMINIO` y la misma `RAIZ`. Para quitarla del todo, con `--quitar`.

**Sudo.** No hace falta si el Caddyfile y la carpeta son tuyos: la recarga va por la API local de Caddy. Si el ensayo dice que falta permiso, lánzalo entero con `sudo` delante de las variables; lo que cree quedará a nombre del dueño de la carpeta. Los guiones no piden contraseñas. Caddy tiene que poder entrar en la carpeta: en Ubuntu, las de `/home` están cerradas a los demás y el ensayo dice cómo abrir paso.

Qué hace `desplegar.sh`, por orden: comprueba permisos, tamaño y sitio en el disco; comprueba que Caddy está usando lo que dice el Caddyfile, para no meter al recargar cambios de otros; valida la configuración nueva con `caddy validate`; mira las otras rutas; copia el Caddyfile en `copias/`; deja la versión en `versiones/`; cambia el enlace `actual` de una vez; recarga Caddy (nunca lo reinicia) y vuelve a mirar las rutas. Guarda dos versiones, de 60 MB como mucho cada una.

Se puede cambiar con variables, todas al principio de `comun.sh`: `DOMINIO` hay que ponerla siempre; las demás tienen un valor de partida, entre ellas `RAIZ` (`/home/kripta/kriptaview`), `CADDYFILE` y `BASE`, por dónde se miran las rutas.

**Sin estos guiones:** sirve `dist/` en cualquier carpeta de una web con HTTPS, por ejemplo con `import` de `kriptaview.caddy` dentro del bloque del dominio. Con otro servidor hacen falta el tipo `application/wasm` y las cabeceras que lleva ese fichero.
