// SPDX-License-Identifier: AGPL-3.0-only
// Un Worker con el motor y un documento. No decide nada: hace lo que le pide motor.js, de una en una.
// Petición {id, op, ...}; respuesta {id, ...} o {id, error}. Avisos sin petición: {aviso, ...}.
import crear from './kv.mjs';

const ERRORES = ['', 'KV_E_FICHERO', 'KV_E_FORMATO', 'KV_E_CONTRASENA', 'KV_E_MEMORIA', 'KV_E_ARGUMENTO', 'KV_E_LETRA'];
const LETRAS = /^\/letras\/((?:Arimo|Tinos|Cousine)-(?:Regular|Bold|Italic|BoldItalic)\.ttf)$/;
const POR_CARACTER = 10; // palabras de 32 bits de un kv_car: u, marcas, x[4], y[4]
const TROZO_MS = 12;     // lo que se tarda como mucho en volver a mirar si hay peticiones, si no hay nada más urgente

let M, doc = 0, datos = 0, paginas = 0, medidas = 0, busqueda = null;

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

// El motor abre las letras de sustitución al dibujar, sin poder esperar: se piden en ese momento y de forma síncrona, que en
// un Worker se puede.
function letrasADemanda(base) {
    const { FS } = M, abrir = FS.open;
    FS.mkdir('/letras');
    const probadas = new Set();
    FS.open = (ruta, ...resto) => {
        const m = typeof ruta === 'string' && LETRAS.exec(ruta);
        if (m && !probadas.has(ruta)) {
            probadas.add(ruta);
            const x = new XMLHttpRequest();
            x.open('GET', new URL(m[1], base), false);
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

function cerrar() {
    pararBusqueda();
    if (doc) M._kv_doc_cerrar(doc);
    if (datos) M._free(datos);
    doc = datos = paginas = medidas = 0;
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
        M ??= await crear(modulo && {
            instantiateWasm(imports, listo) {
                WebAssembly.instantiate(modulo, imports).then((i) => listo(i, modulo));
                return {};
            },
        });
        letrasADemanda(new URL('../letras/', import.meta.url));
        return {};
    },

    async abrir({ bytes, clave, modulo }) {
        if (!M) await operaciones.preparar({ modulo });
        cerrar();
        const blob = bytes instanceof Blob ? bytes : new Blob([bytes]);
        if (!blob.size) throw new Fallo('KV_E_FORMATO');
        datos = await copiar(blob);
        const c = cadenaC(clave), e = pedir(4);
        doc = M._web_abrir(datos, blob.size, c, e);
        const error = M.HEAP32[e / 4];
        M._free(e);
        M._free(c);
        if (!doc) {
            cerrar();
            throw new Fallo(ERRORES[error] || 'KV_E_FORMATO');
        }
        paginas = M._kv_doc_paginas(doc);
        medidas = M._kv_doc_medir(doc, 0);
        if (medidas < paginas) deFondo();
        // las que faltan van con el tamaño de la primera hasta que llegue su aviso
        const tam = tamanos(0, paginas);
        return { paginas, sabidos: medidas, tam, rasgos: M._kv_doc_rasgos(doc),
            guardable: M._kv_doc_guardable(doc) === 0, version: M._kv_doc_version(doc), pasar: [tam.buffer] };
    },

    async pintar({ pagina, ancho, alto, x, y, w, h, giro = 0, tema = 0 }) {
        conDocumento();
        const n = w * h * 4, p = pedir(n);
        try {
            const bien = M._web_pintar(doc, pagina, ancho, alto, x, y, w, h, giro, tema, 1, p) === 0;
            const imagen = await createImageBitmap(new ImageData(new Uint8ClampedArray(M.HEAPU8.buffer, p, n), w, h));
            return { imagen, bien, pasar: [imagen] };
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

    guardar({ campos = [], nuevas = [], notas = [] }) {
        conDocumento();
        const sueltos = [];
        const texto = (s) => { const p = cadenaC(s); sueltos.push(p); return p; };
        const numeros = (v, Tipo) => {
            if (!v?.length) return 0;
            const a = Tipo.from(v), p = pedir(a.byteLength);
            sueltos.push(p);
            M.HEAPU8.set(new Uint8Array(a.buffer), p);
            return p;
        };
        const ruta = '/salida.pdf';
        try {
            const e = M._web_edicion_nueva(campos.length, nuevas.length, notas.length);
            if (!e) throw new Fallo('KV_E_MEMORIA');
            for (const c of campos) M._web_edicion_campo(e, c.id, texto(c.valor));
            for (const n of notas) {
                M._web_edicion_cambiar(e, n.pagina, n.id, !!n.borrar, n.color ?? -1, texto(n.texto), numeros(n.caja, Float32Array));
            }
            for (const n of nuevas) {
                M._web_edicion_anotar(e, n.pagina, n.clase, n.color ?? 0, n.opacidad ?? 0, texto(n.texto), texto(n.autor),
                    numeros(n.cuadros, Float32Array), (n.cuadros?.length ?? 0) / 8, numeros(n.caja, Float32Array), n.cuerpo ?? 0,
                    numeros(n.puntos, Float32Array), (n.puntos?.length ?? 0) / 2, numeros(n.tramos, Int32Array),
                    n.tramos?.length ?? 0, n.grosor ?? 0);
            }
            const r = texto(ruta), error = M._web_guardar(doc, e, r);
            if (error) throw new Fallo(ERRORES[error]);
            const bytes = M.FS.readFile(ruta);
            return { bytes: bytes.buffer, pasar: [bytes.buffer] };
        } finally {
            for (const p of sueltos) M._free(p);
            if (M.FS.analyzePath(ruta).exists) M.FS.unlink(ruta);
        }
    },

    soltarMemoria() { if (doc) M._kv_doc_soltar_memoria(doc); return { bytes: M.HEAPU8.length }; },
    cerrar() { cerrar(); return {}; },
};

// De una en una, en el orden en que llegan: algunas esperan a promesas y no se pueden cruzar con otra sobre el mismo documento.
let turno = Promise.resolve();
onmessage = ({ data }) => {
    turno = turno.then(async () => {
        try {
            const { pasar = [], ...r } = await operaciones[data.op](data);
            postMessage({ id: data.id, ...r }, pasar);
        } catch (e) {
            // un fallo de WASM deja el motor en un estado desconocido: motor.js lo relanza
            const caido = e instanceof WebAssembly.RuntimeError || e instanceof RangeError;
            postMessage({ id: data.id, error: caido ? 'CAIDO' : e.codigo ?? 'CAIDO', detalle: String(e?.stack ?? e) });
        }
    });
};
