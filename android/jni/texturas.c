/* SPDX-License-Identifier: AGPL-3.0-only */
#include "texturas.h"

#include <stdlib.h>

#ifdef __ANDROID__
#include <android/hardware_buffer.h>
#include <android/hardware_buffer_jni.h>
#endif

static JavaVM *g_vm;
static pthread_key_t g_clave;
static jmethodID g_crear, g_quitar;

static void al_acabar(void *x) {
    (void)x;
    (*g_vm)->DetachCurrentThread(g_vm);
}

JNIEnv *kva_entorno(void) {
    JNIEnv *j = NULL;
    if ((*g_vm)->GetEnv(g_vm, (void **)&j, JNI_VERSION_1_6) == JNI_OK) return j;
    JavaVMAttachArgs a = {JNI_VERSION_1_6, "kv-dibujo", NULL};
#ifdef __ANDROID__
    if ((*g_vm)->AttachCurrentThreadAsDaemon(g_vm, &j, &a) != JNI_OK) return NULL;
#else
    if ((*g_vm)->AttachCurrentThreadAsDaemon(g_vm, (void **)&j, &a) != JNI_OK) return NULL;
#endif
    pthread_setspecific(g_clave, j); /* solo los hilos enganchados aquí: los de Java no se sueltan */
    return j;
}

bool kva_texturas_cargar(JavaVM *vm, JNIEnv *j, jclass escucha) {
    g_vm = vm;
    if (pthread_key_create(&g_clave, al_acabar) != 0) return false;
    g_crear = (*j)->GetMethodID(j, escucha, "crearTextura", "(Ljava/lang/Object;II)Ljava/lang/Object;");
    g_quitar = (*j)->GetMethodID(j, escucha, "quitarTextura", "(Ljava/lang/Object;)V");
    return g_crear && g_quitar;
}

bool kva_texturas_iniciar(kva_texturas *t, JNIEnv *j, jobject escucha, jobjectArray tabla) {
    int n = (*j)->GetArrayLength(j, tabla);
    t->libres = malloc((size_t)n * sizeof(int));
    if (!t->libres) return false;
    for (int i = 0; i < n; i++) t->libres[i] = n - 1 - i;
    t->n_libres = n;
    t->escucha = (*j)->NewGlobalRef(j, escucha);
    t->tabla = (*j)->NewGlobalRef(j, tabla);
    pthread_mutex_init(&t->mu, NULL);
    return true;
}

void kva_texturas_acabar(kva_texturas *t, JNIEnv *j) {
    if (!t->libres) return;
    (*j)->DeleteGlobalRef(j, t->escucha);
    (*j)->DeleteGlobalRef(j, t->tabla);
    pthread_mutex_destroy(&t->mu);
    free(t->libres);
    t->libres = NULL;
}

static void memoria_soltar(kva_textura *x) {
#ifdef __ANDROID__
    if (x->cerrada) AHardwareBuffer_unlock(x->memoria, NULL);
    AHardwareBuffer_release(x->memoria);
#else
    free(x->memoria);
#endif
    x->memoria = NULL;
}

void *kva_tomar(void *ctx, int w, int h, uint8_t **px, size_t *paso) {
    kva_texturas *t = ctx;
    if (w <= 0 || h <= 0) return NULL;
    kva_textura *x = calloc(1, sizeof(*x));
    if (!x) return NULL;
    x->w = w;
    x->h = h;
    x->ranura = -1;
#ifdef __ANDROID__
    AHardwareBuffer_Desc d = {
        .width = (uint32_t)w,
        .height = (uint32_t)h,
        .layers = 1,
        .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
        /* también lectura: el tema y el giro releen lo pintado, y sin caché de CPU iría a paso de tortuga */
        .usage = AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN |
                 AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE,
    };
    AHardwareBuffer *b = NULL;
    void *p = NULL;
    if (AHardwareBuffer_allocate(&d, &b) != 0) { free(x); return NULL; }
    x->memoria = b;
    if (AHardwareBuffer_lock(b, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1, NULL,
                             &p) != 0) {
        memoria_soltar(x);
        free(x);
        return NULL;
    }
    x->cerrada = true;
    AHardwareBuffer_describe(b, &d); /* el paso real, en píxeles */
    *px = p;
    *paso = (size_t)d.stride * 4;
#else
    x->memoria = malloc((size_t)w * (size_t)h * 4);
    if (!x->memoria) { free(x); return NULL; }
    *px = x->memoria;
    *paso = (size_t)w * 4;
#endif
    pthread_mutex_lock(&t->mu);
    if (t->n_libres > 0) x->ranura = t->libres[--t->n_libres];
    pthread_mutex_unlock(&t->mu);
    if (x->ranura < 0) { memoria_soltar(x); free(x); return NULL; }
    return x;
}

void kva_lista(void *ctx, void *textura) {
    kva_texturas *t = ctx;
    kva_textura *x = textura;
    JNIEnv *j = kva_entorno();
#ifdef __ANDROID__
    AHardwareBuffer_unlock(x->memoria, NULL); /* espera a que la escritura sea visible para la GPU */
    x->cerrada = false;
#endif
    if (!j) return;
    /* los hilos nativos no vuelven a Java: sin marco propio, las referencias locales se acumularían */
    if ((*j)->PushLocalFrame(j, 8) != 0) { (*j)->ExceptionClear(j); return; }
#ifdef __ANDROID__
    jobject m = AHardwareBuffer_toHardwareBuffer(j, x->memoria);
#else
    jobject m = (*j)->NewDirectByteBuffer(j, x->memoria, (jlong)x->w * x->h * 4);
#endif
    if (m) {
        jobject b = (*j)->CallObjectMethod(j, t->escucha, g_crear, m, (jint)x->w, (jint)x->h);
        if (!(*j)->ExceptionCheck(j)) (*j)->SetObjectArrayElement(j, t->tabla, x->ranura, b);
    }
    if ((*j)->ExceptionCheck(j)) (*j)->ExceptionClear(j); /* sin memoria: esa pieza no se dibuja */
    (*j)->PopLocalFrame(j, NULL);
}

void kva_soltar(void *ctx, void *textura) {
    kva_texturas *t = ctx;
    kva_textura *x = textura;
    if (!x) return;
    JNIEnv *j = kva_entorno();
    if (j && (*j)->PushLocalFrame(j, 8) == 0) {
        jobject b = (*j)->GetObjectArrayElement(j, t->tabla, x->ranura);
        if (b) {
            (*j)->SetObjectArrayElement(j, t->tabla, x->ranura, NULL);
            (*j)->CallVoidMethod(j, t->escucha, g_quitar, b);
        }
        if ((*j)->ExceptionCheck(j)) (*j)->ExceptionClear(j);
        (*j)->PopLocalFrame(j, NULL);
    }
    memoria_soltar(x);
    pthread_mutex_lock(&t->mu);
    t->libres[t->n_libres++] = x->ranura;
    pthread_mutex_unlock(&t->mu);
    free(x);
}
