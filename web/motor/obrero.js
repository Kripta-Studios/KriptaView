// SPDX-License-Identifier: AGPL-3.0-only
// Un Worker con el motor y un documento. No decide nada: hace lo que le pide motor.js, de una en una.
// Petición {id, op, datos}; respuesta {id, ...} o {id, error}. Avisos sin petición: {aviso, ...}.
import crear from './kv.mjs';

const ERRORES = ['', 'KV_E_FICHERO', 'KV_E_FORMATO', 'KV_E_CONTRASENA', 'KV_E_MEMORIA', 'KV_E_ARGUMENTO', 'KV_E_LETRA',
    'KV_E_PROTECCION', 'KV_E_CAMBIADO'];
// Con la dirección entera de cada fichero, para que al desplegar se le pueda poner un hash al nombre.
const LETRAS = new Map([
    ['Arimo-Regular.ttf', new URL('../letras/Arimo-Regular.ttf', import.meta.url)],
    ['Arimo-Bold.ttf', new URL('../letras/Arimo-Bold.ttf', import.meta.url)],
    ['Arimo-Italic.ttf', new URL('../letras/Arimo-Italic.ttf', import.meta.url)],
    ['Arimo-BoldItalic.ttf', new URL('../letras/Arimo-BoldItalic.ttf', import.meta.url)],
    ['Tinos-Regular.ttf', new URL('../letras/Tinos-Regular.ttf', import.meta.url)],
    ['Tinos-Bold.ttf', new URL('../letras/Tinos-Bold.ttf', import.meta.url)],
    ['Tinos-Italic.ttf', new URL('../letras/Tinos-Italic.ttf', import.meta.url)],
    ['Tinos-BoldItalic.ttf', new URL('../letras/Tinos-BoldItalic.ttf', import.meta.url)],
    ['Cousine-Regular.ttf', new URL('../letras/Cousine-Regular.ttf', import.meta.url)],
    ['Cousine-Bold.ttf', new URL('../letras/Cousine-Bold.ttf', import.meta.url)],
    ['Cousine-Italic.ttf', new URL('../letras/Cousine-Italic.ttf', import.meta.url)],
    ['Cousine-BoldItalic.ttf', new URL('../letras/Cousine-BoldItalic.ttf', import.meta.url)],
    ['reserva-0.otf', new URL('../letras/reserva-0.otf', import.meta.url)],
    ['reserva-1.otf', new URL('../letras/reserva-1.otf', import.meta.url)],
    ['reserva-2.otf', new URL('../letras/reserva-2.otf', import.meta.url)],
    ['reserva-3.otf', new URL('../letras/reserva-3.otf', import.meta.url)],
    ['reserva-4.otf', new URL('../letras/reserva-4.otf', import.meta.url)],
    ['reserva-5.otf', new URL('../letras/reserva-5.otf', import.meta.url)],
    ['reserva-6.otf', new URL('../letras/reserva-6.otf', import.meta.url)],
    ['reserva-7.otf', new URL('../letras/reserva-7.otf', import.meta.url)],
    ['reserva-8.otf', new URL('../letras/reserva-8.otf', import.meta.url)],
    ['reserva-9.otf', new URL('../letras/reserva-9.otf', import.meta.url)],
    ['reserva-10.otf', new URL('../letras/reserva-10.otf', import.meta.url)],
    ['reserva-11.otf', new URL('../letras/reserva-11.otf', import.meta.url)],
    ['cmap-22.bin', new URL('../letras/cmap-22.bin', import.meta.url)],
    ['cmap-24.bin', new URL('../letras/cmap-24.bin', import.meta.url)],
    ['cmap-26.bin', new URL('../letras/cmap-26.bin', import.meta.url)],
    ['cmap-31.bin', new URL('../letras/cmap-31.bin', import.meta.url)],
    ['cmap-40.bin', new URL('../letras/cmap-40.bin', import.meta.url)],
    ['cmap-42.bin', new URL('../letras/cmap-42.bin', import.meta.url)],
    ['cmap-44.bin', new URL('../letras/cmap-44.bin', import.meta.url)],
    ['cmap-46.bin', new URL('../letras/cmap-46.bin', import.meta.url)],
    ['cmap-48.bin', new URL('../letras/cmap-48.bin', import.meta.url)],
    ['cmap-52.bin', new URL('../letras/cmap-52.bin', import.meta.url)],
    ['cmap-54.bin', new URL('../letras/cmap-54.bin', import.meta.url)],
    ['cmap-56.bin', new URL('../letras/cmap-56.bin', import.meta.url)],
    ['simbolos-0.bin', new URL('../letras/simbolos-0.bin', import.meta.url)],
    ['simbolos-1.bin', new URL('../letras/simbolos-1.bin', import.meta.url)],
    ['cid-0.bin', new URL('../letras/cid-0.bin', import.meta.url)],
    ['cid-1.bin', new URL('../letras/cid-1.bin', import.meta.url)],
    ['cid-2.bin', new URL('../letras/cid-2.bin', import.meta.url)],
    ['cid-3.bin', new URL('../letras/cid-3.bin', import.meta.url)],
    ['cid-4.bin', new URL('../letras/cid-4.bin', import.meta.url)],
]);
const SALIDA = '/salida';        // lo que escribe el núcleo, en la memoria de JavaScript
const POR_CARACTER = 10; // palabras de 32 bits de un kv_car: u, marcas, x[4], y[4]
const TROZO_MS = 12;     // lo que se tarda como mucho en volver a mirar si hay peticiones, si no hay nada más urgente

let M, doc = 0, datos = 0, clave = null, paginas = 0, medidas = 0, busqueda = null;
// Otras versiones del documento abierto, {doc, datos}: con otras notas, para dibujar, y como estaba en una firma ({largo}).
let fondo = null, firmado = null;
// Mientras el PDF se está bajando: {url, total, marca, hay}. `hay`, qué trozos de TROZO bytes están ya en `datos`.
let partes = null;
const TROZO = 1 << 16;
// Lo que recorre el fichero entero, o lo copia. motor.js espera a tenerlo; esto es por si se pide antes.
const ENTERAS = new Set(['buscar', 'adjuntos', 'adjunto', 'firmas', 'comparar', 'fondo', 'guardar', 'copiarPaginas', 'unir', 'firmado']);

class Fallo extends Error {
    constructor(codigo) { super(codigo); this.codigo = codigo; }
}

const pedir = (n) => M._malloc(n) || (() => { throw new Fallo('KV_E_MEMORIA'); })();
const cadenaC = (s) => {
    if (s === null || s === undefined) return 0;
    const n = M.lengthBytesUTF8(s) + 1, p = pedir(n);
    M.stringToUTF8(s, p, n);
    return p;
};
const lista = (p) => {
    if (!p) throw new Fallo('KV_E_MEMORIA');
    const s = M.UTF8ToString(p);
    M._free(p);
    return JSON.parse(s);
};
const conDocumento = () => { if (!doc) throw new Fallo('KV_E_ARGUMENTO'); };
const comprobar = (error) => { if (error) throw new Fallo(ERRORES[error] ?? 'KV_E_FORMATO'); };
// Los bytes que haya dejado el núcleo en SALIDA, sin copiarlos.
const salida = () => {
    const { contents, usedBytes } = M.FS.lookupPath(SALIDA).node;
    return usedBytes ? contents.subarray(0, usedBytes) : new Uint8Array(0);
};
const borrarSalida = () => { if (M.FS.analyzePath(SALIDA).exists) M.FS.unlink(SALIDA); };

// ---------- letras chinas, japonesas y coreanas ----------
// Las que un PDF no lleva dentro. El motor pregunta por cada una al dibujar. Si está en un trozo que aún no ha llegado, se apunta en
// `faltan`, que va en la respuesta: motor.js lo trae y lo pone con la operación `letras`.
const ESTILOS = { 0: 's', 1: 'sn', 4: 'm', 5: 'mn' };   // de palo seco o con serifa, y negrita: BP_FONT_… del motor
const EN_MAPA = [0, 2, 3, 1];                           // el sitio en el mapa de cada BP_SCRIPT_…
const faltan = new Set(), puestas = new Set();
let mapa = null, corrientes = 0;    // mapa: por carácter y escritura, el trozo en que está; 0, en ninguno
function letra(escritura, estilo, u, ruta, cabe) {
    if (!mapa) { faltan.add('mapa'); return -1; }
    const suyo = mapa.subarray(4 * u, 4 * u + 4), t = suyo[EN_MAPA[escritura]] || suyo[2] || suyo[3] || suyo[0] || suyo[1];
    if (!t) return 0;
    const nombre = ESTILOS[t > corrientes ? estilo & 4 : estilo] + t;
    if (!puestas.has(nombre)) { faltan.add(nombre); return -1; }
    M.stringToUTF8(`/asia/${nombre}.otf`, ruta, cabe);
    return 1;
}
function abrirMapa(b) {
    mapa = new Uint8Array(4 * 0x32000);
    for (let i = 0, u = 0; i < b.length; i += 4) {
        let d = b[i++];
        if (d === 255) { d = b[i] << 16 | b[i + 1] << 8 | b[i + 2]; i += 3; }
        u += d;
        mapa.set(b.subarray(i, i + 4), 4 * u);
    }
}

// Lo que se le pasa al núcleo y hay que soltar al acabar.
class Sueltos {
    #v = [];
    pedir(n) { const p = pedir(n); this.#v.push(p); return p; }
    texto(s) { const p = cadenaC(s); this.#v.push(p); return p; }
    bytes(b) {
        const v = ArrayBuffer.isView(b) ? new Uint8Array(b.buffer, b.byteOffset, b.byteLength) : new Uint8Array(b);
        const p = this.pedir(v.length);
        M.HEAPU8.set(v, p);
        return p;
    }
    numeros(v, Tipo) { return v?.length ? this.bytes(Tipo.from(v)) : 0; }
    soltar() { for (const p of this.#v) M._free(p); }
}
const conSueltos = (f) => {
    const s = new Sueltos();
    try { return f(s); } finally { s.soltar(); }
};

// El motor abre las letras de sustitución al dibujar, sin poder esperar: se piden en ese momento y de forma síncrona, que en
// un Worker se puede.
function letrasADemanda() {
    const { FS } = M, abrir = FS.open;
    FS.mkdir('/letras');
    const probadas = new Set();
    FS.open = (ruta, ...resto) => {
        const url = typeof ruta === 'string' && ruta.startsWith('/letras/') && LETRAS.get(ruta.slice(8));
        if (url && !probadas.has(ruta)) {
            probadas.add(ruta);
            const x = new XMLHttpRequest();
            x.open('GET', url, false);
            x.responseType = 'arraybuffer';
            try {
                x.send();
                if (x.response?.byteLength) FS.writeFile(ruta, new Uint8Array(x.response));
            } catch { /* sin esa letra, el motor busca otra parecida */ }
        }
        return abrir.call(FS, ruta, ...resto);
    };
    M._web_letras();
}

// ---------- por trozos ----------
// Lo llama el motor en mitad de una lectura, así que se pide de forma síncrona. Con n = 0 le hace falta el fichero entero: está dañado
// o cifrado. Entonces, o si falla la red, se deja a medias y motor.js sigue con otro Worker cuando esté todo.
function traer(desde, n) {
    if (!partes) return;
    if (!n) throw new Fallo('ENTERO');
    const { hay, total } = partes, fin = Math.floor((desde + n - 1) / TROZO);
    for (let i = Math.floor(desde / TROZO); i <= fin; i++) {
        if (hay[i]) continue;
        let j = i + 1;
        while (j <= fin && !hay[j]) j++;
        bajarTrozo(i * TROZO, Math.min(j * TROZO, total));
        i = j;
    }
}
function bajarTrozo(a, b) {
    const x = new XMLHttpRequest();
    x.open('GET', partes.url, false);
    x.responseType = 'arraybuffer';
    x.setRequestHeader('Range', `bytes=${a}-${b - 1}`);
    try { x.send(); } catch { throw new Fallo('KV_E_RED'); }
    const v = x.status === 206 && x.getResponseHeader('Content-Range') === `bytes ${a}-${b - 1}/${partes.total}`
        && (x.getResponseHeader('ETag') ?? x.getResponseHeader('Last-Modified')) === partes.marca && x.response;
    if (v?.byteLength !== b - a) throw new Fallo('KV_E_RED');
    ponerTrozo(a, new Uint8Array(v));
    postMessage({ aviso: 'trozo', desde: a, bytes: v }, [v]);
}
// Solo cuentan los trozos enteros
function ponerTrozo(a, v) {
    M.HEAPU8.set(v, partes.datos + a);
    const b = a + v.length;
    for (let i = Math.ceil(a / TROZO); i * TROZO < b && Math.min((i + 1) * TROZO, partes.total) <= b; i++) partes.hay[i] = 1;
}

// Bytes de contenido de una página: motor.js decide con ellos cuántos Workers hacen falta. A medio bajar no se mira.
let pesos = new Map();
const pesoDe = (pagina) => {
    if (partes) return 0;
    if (!pesos.has(pagina)) pesos.set(pagina, M._kv_doc_peso(doc, pagina));
    return pesos.get(pagina);
};

const soltar = (v) => {
    if (!v) return;
    if (v.doc) M._kv_doc_cerrar(v.doc);
    if (v.datos) M._free(v.datos);
};
function cerrar() {
    pararBusqueda();
    soltar(fondo);
    soltar(firmado);
    soltar({ doc, datos });
    fondo = firmado = clave = partes = null;
    M._web_trozos(0, 0);
    doc = datos = paginas = medidas = 0;
    pesos = new Map();
}

// Devuelve {doc, datos}. `p`, los bytes en la memoria del motor: se los queda, también si falla.
function abrirEn(p, n, con) {
    return conSueltos((s) => {
        const e = s.pedir(4), d = M._web_abrir(p, n, s.texto(con), e);
        if (d) return { doc: d, datos: p };
        const error = M.HEAP32[e / 4];
        M._free(p);
        throw new Fallo(ERRORES[error] || 'KV_E_FORMATO');
    });
}
// Lo que haya en SALIDA, abierto como otra versión del documento.
function abrirSalida() {
    const v = salida(), p = pedir(v.length);
    M.HEAPU8.set(v, p);
    borrarSalida();
    return abrirEn(p, v.length, clave);
}

// Directo a la memoria del motor, sin tener el fichero dos veces.
async function copiar(blob) {
    const p = pedir(blob.size);
    let i = 0;
    try {
        for (const lector = blob.stream().getReader(); ;) {
            const { done, value } = await lector.read();
            if (done) break;
            M.HEAPU8.set(value, p + i);
            i += value.length;
        }
    } catch (e) {
        M._free(p);
        throw new Fallo('KV_E_FICHERO');
    }
    return p;
}

// La edición de puente.c. La función de puente.c que la recibe la suelta.
function edicion(s, { campos = [], nuevas = [], notas = [] }) {
    const e = M._web_edicion_nueva(campos.length, nuevas.length, notas.length), imagenes = new Map();
    if (!e) throw new Fallo('KV_E_MEMORIA');
    for (const c of campos) M._web_edicion_campo(e, c.id, s.texto(c.valor));
    for (const n of notas) {
        M._web_edicion_cambiar(e, n.pagina, n.id, !!n.borrar, n.color ?? -1, s.texto(n.texto), s.numeros(n.caja, Float32Array));
    }
    for (const n of nuevas) {
        M._web_edicion_anotar(e, n.pagina, n.clase, n.color ?? 0, n.opacidad ?? 0, s.texto(n.texto), s.texto(n.autor),
            s.numeros(n.cuadros, Float32Array), (n.cuadros?.length ?? 0) / 8, s.numeros(n.caja, Float32Array), n.cuerpo ?? 0,
            s.numeros(n.puntos, Float32Array), (n.puntos?.length ?? 0) / 2, s.numeros(n.tramos, Int32Array),
            n.tramos?.length ?? 0, n.grosor ?? 0);
        const i = n.imagen, b = i?.jpeg ?? i?.rgba;
        if (!b) continue;
        if (i.rgba && b.byteLength !== 4 * i.ancho * i.alto) throw new Fallo('KV_E_ARGUMENTO');
        if (!imagenes.has(b)) {
            const p = s.bytes(b);
            imagenes.set(b, i.jpeg ? M._web_edicion_imagen(e, p, b.byteLength, 0, 0, 0) : M._web_edicion_imagen(e, 0, 0, p, i.ancho, i.alto));
        }
        M._web_edicion_sello(e, imagenes.get(b));
    }
    return e;
}
// Ejecuta `f`, que escribe en SALIDA y devuelve un kv_err. El resultado, en un Blob.
function escribir(f) {
    try {
        conSueltos((s) => comprobar(f(s, s.texto(SALIDA))));
        return new Blob([salida()], { type: 'application/pdf' });
    } finally {
        borrarSalida();
    }
}
const deHexadecimal = (t) => Uint8Array.from({ length: t.length / 2 }, (_, i) => parseInt(t.substr(2 * i, 2), 16));

function tamanos(desde, hasta) {
    const n = hasta - desde, p = pedir(8 * n + 8);
    M._web_tamanos(doc, desde, n, p);
    const t = M.HEAPF32.slice(p / 4, p / 4 + 2 * n);
    M._free(p);
    return t;
}

// ---------- trabajo de fondo ----------
const canal = new MessageChannel();
let enCola = false;
canal.port1.onmessage = () => {
    enCola = false;
    if (!doc) return;
    if (medidas < paginas) {
        const hasta = M._kv_doc_medir(doc, TROZO_MS), tam = tamanos(medidas, hasta);
        postMessage({ aviso: 'tamanos', desde: medidas, tam }, [tam.buffer]);
        medidas = hasta;
    }
    if (busqueda) buscarMas();
    if (busqueda || medidas < paginas) deFondo();
};
function deFondo() {
    if (!enCola) { enCola = true; canal.port2.postMessage(0); }
}

function pararBusqueda() {
    if (busqueda) M._kv_busqueda_cerrar(busqueda.b);
    busqueda = null;
}
function buscarMas() {
    const { b, id, primera } = busqueda;
    const sigue = !!M._kv_busqueda_seguir(b, TROZO_MS), estado = pedir(12);
    M._kv_busqueda_estado(b, estado, estado + 4, estado + 8);
    const [total, vistas] = M.HEAP32.subarray(estado / 4);
    M._free(estado);
    const nuevos = total - busqueda.total, p = pedir(12 * nuevos + 12);
    let n = 0;
    for (; busqueda.vistas < vistas; busqueda.vistas++) {
        n += M._kv_busqueda_pagina(b, (primera + busqueda.vistas) % paginas, p + 12 * n, nuevos - n);
    }
    busqueda.total = total;
    const hallazgos = M.HEAP32.slice(p / 4, p / 4 + 3 * n);
    M._free(p);
    if (n || !sigue) {
        postMessage({ aviso: 'hallazgos', busqueda: id, hallazgos, total, vistas, terminada: !sigue }, [hallazgos.buffer]);
    }
    if (!sigue) pararBusqueda();
}

// ---------- peticiones ----------
const operaciones = {
    // Opcional: arrancar antes de tener el PDF. Con `modulo` (WebAssembly.Module), sin volver a compilarlo.
    async preparar({ modulo }) {
        if (M) return {};
        M = await crear(modulo ? {
            instantiateWasm(imports, listo) {
                WebAssembly.instantiate(modulo, imports).then((i) => listo(i, modulo));
                return {};
            },
        } : { locateFile: () => new URL('./kv.wasm', import.meta.url).href });
        letrasADemanda();
        M.traer = traer;
        M.FS.mkdir('/asia');
        M.letra = letra;
        return {};
    },

    // `bytes`, o `trozos` para empezar sin tenerlo entero: {url, total, marca, tengo: [[desde, ArrayBuffer]…]}. `marca`, su ETag o su
    // fecha, para no mezclar dos versiones.
    async abrir({ bytes, clave: con = null, modulo, trozos }) {
        await operaciones.preparar({ modulo });
        cerrar();
        if (trozos) {
            const { url, total, marca, tengo } = trozos, p = pedir(total);
            partes = { url, total, marca, datos: p, hay: new Uint8Array(Math.ceil(total / TROZO)) };
            for (const [desde, v] of tengo) ponerTrozo(desde, new Uint8Array(v));
            M._web_trozos(p, total);
            ({ doc, datos } = abrirEn(p, total, con));
        } else {
            if (!bytes.size) throw new Fallo('KV_E_FORMATO');
            ({ doc, datos } = abrirEn(await copiar(bytes), bytes.size, con));
        }
        clave = con;
        paginas = M._kv_doc_paginas(doc);
        medidas = M._kv_doc_medir(doc, 0);
        if (medidas < paginas && !partes) deFondo();
        // las que faltan van con el tamaño de la primera hasta que llegue su aviso
        const medida = tamanos(0, paginas);
        return { paginas, sabidos: medidas, tam: medida, rasgos: M._kv_doc_rasgos(doc),
            guardable: ERRORES[M._kv_doc_guardable(doc)] || 0, version: M._kv_doc_version(doc), peso: pesoDe(0), pasar: [medida.buffer] };
    },

    async pintar({ pagina, ancho, alto, x, y, w, h, giro = 0, tema = 0, sinValores = false }) {
        conDocumento();
        const n = w * h * 4, p = pedir(n);
        try {
            const bien = M._web_pintar(fondo?.doc ?? doc, pagina, ancho, alto, x, y, w, h, giro, tema, sinValores, p) === 0;
            const imagen = await createImageBitmap(new ImageData(new Uint8ClampedArray(M.HEAPU8.buffer, p, n), w, h));
            return { imagen, bien, peso: pesoDe(pagina), pasar: [imagen] };
        } finally {
            M._free(p);
        }
    },

    texto({ pagina }) {
        conDocumento();
        const t = M._kv_doc_texto(doc, pagina);
        if (!t) throw new Fallo('KV_E_MEMORIA');
        const n = M._kv_texto_n(t), v = M._kv_texto_cars(t) / 4;
        const u = new Uint32Array(n), marcas = new Uint32Array(n), cajas = new Float32Array(8 * n);
        for (let i = 0, k = v; i < n; i++, k += POR_CARACTER) {
            u[i] = M.HEAPU32[k];
            marcas[i] = M.HEAPU32[k + 1];
            cajas.set(M.HEAPF32.subarray(k + 2, k + POR_CARACTER), 8 * i);
        }
        M._kv_texto_soltar(t);
        return { u, marcas, cajas, pasar: [u.buffer, marcas.buffer, cajas.buffer] };
    },

    enlaces({ pagina }) { conDocumento(); return { lista: lista(M._web_enlaces(doc, pagina)) }; },
    notas({ pagina }) { conDocumento(); return { lista: lista(M._web_notas(doc, pagina)) }; },
    campos({ pagina }) { conDocumento(); return { lista: lista(M._web_campos(doc, pagina)) }; },
    indice() { conDocumento(); return { lista: lista(M._web_indice(doc)) }; },
    etiquetas() { conDocumento(); return { lista: lista(M._web_etiquetas(doc)) }; },
    meta() { conDocumento(); return { meta: lista(M._web_meta(doc)) }; },

    buscar({ id, consulta, opciones = 0, pagina = 0 }) {
        conDocumento();
        pararBusqueda();
        const c = cadenaC(consulta), b = M._kv_busqueda_por_trozos(doc, c, opciones, pagina);
        M._free(c);
        if (!b) throw new Fallo('KV_E_MEMORIA');
        busqueda = { b, id, primera: Math.min(Math.max(pagina, 0), paginas - 1), vistas: 0, total: 0 };
        deFondo();
        return {};
    },
    pararBusqueda() { pararBusqueda(); return {}; },

    vistos({ pagina, valores }) {
        conDocumento();
        return conSueltos((s) => ({ lista: lista(M._web_vistos(doc, pagina, edicion(s, { campos: valores }))) }));
    },
    calcular({ campos }) {
        conDocumento();
        return conSueltos((s) => ({ lista: lista(M._web_calcular(doc, edicion(s, { campos }))) }));
    },
    // Los renglones de una nota de texto nueva
    renglones(nota) {
        conDocumento();
        return conSueltos((s) => {
            const e = s.pedir(4), r = M._web_renglones(doc, edicion(s, { nuevas: [nota] }), e);
            comprobar(M.HEAP32[e / 4]);
            return lista(r);
        });
    },
    imagenTam({ jpeg }) {
        return conSueltos((s) => {
            const t = s.pedir(8);
            if (!M._web_imagen_tam(s.bytes(jpeg), jpeg.byteLength, t, t + 4)) throw new Fallo('KV_E_FORMATO');
            return { ancho: M.HEAP32[t / 4], alto: M.HEAP32[t / 4 + 1] };
        });
    },

    capas() { conDocumento(); return { lista: lista(M._web_capas(doc)), version: M._kv_doc_version(doc) }; },
    // Sin capa, todas como las trae el documento
    cambiarCapa({ id, encendida }) {
        conDocumento();
        for (const d of fondo ? [doc, fondo.doc] : [doc]) {
            if (id) comprobar(M._kv_doc_capa_poner(d, id, !!encendida)); else M._kv_doc_capas_reponer(d);
        }
        return operaciones.capas();
    },
    adjuntos({ pagina = -1 }) { conDocumento(); return { lista: lista(M._web_adjuntos(doc, pagina)) }; },
    adjunto({ id, tope = 2 ** 31 }) {
        conDocumento();
        try {
            conSueltos((s) => comprobar(M._web_adjunto(doc, id, tope, s.texto(SALIDA))));
            const { buffer } = salida().slice();
            return { bytes: buffer, pasar: [buffer] };
        } finally {
            borrarSalida();
        }
    },
    firmas() {
        conDocumento();
        const v = lista(M._web_firmas(doc));
        if (!v) throw new Fallo('KV_E_FORMATO');
        for (const f of v) {
            f.certificados = f.certificados.map(deHexadecimal);
            f.certificados_sello = f.certificados_sello.map(deHexadecimal);
        }
        return { lista: v };
    },
    // La página de ahora frente a la de la versión firmada
    comparar({ largo, pagina }) {
        conDocumento();
        if (firmado?.largo !== largo) {
            soltar(firmado);
            firmado = null;
            try {
                conSueltos((s) => comprobar(M._web_firmado(doc, largo, s.texto(SALIDA))));
                firmado = { largo, ...abrirSalida() };
            } finally {
                borrarSalida();
            }
        }
        return conSueltos((s) => {
            const c = s.pedir(16), cambia = M._web_comparar(firmado.doc, doc, pagina, c);
            return { cambia, caja: [...M.HEAPF32.subarray(c / 4, c / 4 + 4)] };
        });
    },
    lectura({ pagina }) {
        conDocumento();
        return conSueltos((s) => {
            const p = s.pedir(8), t = M._web_lectura(doc, pagina, p, p + 4);
            if (!t) throw new Fallo('KV_E_MEMORIA');
            const [donde, n] = M.HEAP32.subarray(p / 4), texto = M.UTF8ToString(t);
            const posiciones = M.HEAP32.slice(donde / 4, donde / 4 + (donde ? n : 0));
            M._free(t);
            M._free(donde);
            return { texto, posiciones, pasar: [posiciones.buffer] };
        });
    },

    // Lo que se dibuja desde ahora: el documento con estos cambios en las notas que ya tenía. Sin ninguno, el original.
    fondo({ notas = [] }) {
        conDocumento();
        soltar(fondo);
        fondo = null;
        if (!notas.length) return {};
        try {
            conSueltos((s) => comprobar(M._web_guardar(doc, edicion(s, { notas }), s.texto(SALIDA), 0)));
            fondo = abrirSalida();
        } finally {
            borrarSalida();
        }
        M._web_capas_como(doc, fondo.doc);
        return {};
    },

    guardar(datos) {
        conDocumento();
        const n = datos.nuevas?.length ?? 0;
        let ids;
        const bytes = escribir((s, ruta) => {
            const p = s.pedir(4 * n + 4), error = M._web_guardar(doc, edicion(s, datos), ruta, p);
            ids = [...M.HEAP32.subarray(p / 4, p / 4 + n)];
            return error;
        });
        return { bytes, ids };
    },
    copiarPaginas({ hojas }) {
        conDocumento();
        const v = hojas.flatMap((h) => [h.pagina, h.giro ?? 0]);
        return { bytes: escribir((s, ruta) => M._web_copiar_paginas(doc, s.numeros(v, Int32Array), hojas.length, ruta)) };
    },
    // En `hojas`, el documento 0 es el abierto y los demás, los de `docs`
    async unir({ docs = [], hojas }) {
        conDocumento();
        const otros = [], v = hojas.flatMap((h) => [h.doc, h.pagina, h.giro ?? 0]);
        try {
            for (const d of docs) otros.push(abrirEn(await copiar(d.bytes), d.bytes.size, d.clave));
            const todos = [doc, ...otros.map((o) => o.doc)];
            return { bytes: escribir((s, ruta) =>
                M._web_unir(s.numeros(todos, Int32Array), todos.length, s.numeros(v, Int32Array), hojas.length, ruta)) };
        } finally {
            otros.forEach(soltar);
        }
    },
    firmado({ largo }) {
        conDocumento();
        return { bytes: escribir((_, ruta) => M._web_firmado(doc, largo, ruta)) };
    },

    // Un trozo que faltaba. Lo que esté guardado a medio dibujar se suelta.
    letras({ nombre, bytes, corrientes: n }) {
        if (nombre === 'mapa') { abrirMapa(bytes); corrientes = n; } else { M.FS.writeFile(`/asia/${nombre}.otf`, bytes); puestas.add(nombre); }
        for (const d of [doc, fondo?.doc, firmado?.doc]) if (d) M._kv_doc_soltar_memoria(d);
        return {};
    },
    soltarMemoria() {
        soltar(firmado);
        firmado = null;
        for (const d of [doc, fondo?.doc]) if (d) M._kv_doc_soltar_memoria(d);
        return { bytes: M.HEAPU8.length };
    },
    cerrar() { cerrar(); return {}; },
};

// De una en una, en el orden en que llegan: algunas esperan a promesas y no se pueden cruzar con otra sobre el mismo documento.
let turno = Promise.resolve();
onmessage = ({ data }) => {
    turno = turno.then(async () => {
        try {
            if (partes && ENTERAS.has(data.op)) throw new Fallo('ENTERO');
            faltan.clear();
            const { pasar = [], ...r } = await operaciones[data.op](data.datos ?? {});
            if (faltan.size) r.faltan = [...faltan];
            postMessage({ id: data.id, ...r }, pasar);
        } catch (e) {
            // un fallo de WASM deja el motor en un estado desconocido: motor.js lo relanza
            const caido = e instanceof WebAssembly.RuntimeError || e instanceof RangeError;
            postMessage({ id: data.id, error: caido ? 'CAIDO' : e.codigo ?? 'CAIDO', detalle: String(e?.stack ?? e) });
        }
    });
};
