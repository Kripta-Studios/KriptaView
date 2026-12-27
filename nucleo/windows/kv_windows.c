/* SPDX-License-Identifier: AGPL-3.0-only */
/* Funciones de POSIX para el núcleo en Windows: kv_windows.h. */
#include "kv_windows.h"
#undef open
#undef stat
#undef fstat
#undef write
#undef read
#undef unlink
#undef rename
#undef fopen
#undef mmap
#undef ino_t
#include <stdarg.h>
#include <stdbool.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include <bcrypt.h>
#include <psapi.h>
#include "sys/resource.h"

/* ==================== Rutas ==================== */

wchar_t *kv_w_ruta(const char *ruta) {
    if (!ruta || !*ruta) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, ruta, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof(*w)) : NULL;
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, ruta, -1, w, n);
    for (wchar_t *c = w; *c; c++)
        if (*c == L'/') *c = L'\\';
    if (wcsncmp(w, L"\\\\?\\", 4) == 0 || wcsncmp(w, L"\\\\.\\", 4) == 0) return w;
    DWORD largo = GetFullPathNameW(w, 0, NULL, NULL);
    if (largo < MAX_PATH - 12) return w; /* también las que GetFullPathNameW no entiende: ya fallarán al abrir */
    wchar_t *e = malloc(((size_t)largo + 16) * sizeof(*e));
    if (!e) {
        free(w);
        return NULL;
    }
    GetFullPathNameW(w, largo, e + 8, NULL);
    free(w);
    /* \\?\C:\... y \\?\UNC\servidor\... */
    const bool red = e[8] == L'\\' && e[9] == L'\\';
    const size_t k = wcslen(e + 8) + 1;
    if (red) {
        memmove(e + 8, e + 10, (k - 2) * sizeof(*e));
        memcpy(e, L"\\\\?\\UNC\\", 8 * sizeof(*e));
    } else {
        memmove(e + 4, e + 8, k * sizeof(*e));
        memcpy(e, L"\\\\?\\", 4 * sizeof(*e));
    }
    return e;
}

static int error_de(DWORD e) {
    switch (e) {
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_NAME: case ERROR_BAD_NETPATH: return ENOENT;
    case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: case ERROR_WRITE_PROTECT:
    case ERROR_USER_MAPPED_FILE: return EACCES;
    case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return ENOSPC;
    case ERROR_FILE_EXISTS: case ERROR_ALREADY_EXISTS: return EEXIST;
    case ERROR_NOT_ENOUGH_MEMORY: case ERROR_OUTOFMEMORY: case ERROR_COMMITMENT_LIMIT: return ENOMEM;
    default: return EIO;
    }
}
static int mal(void) {
    errno = error_de(GetLastError());
    return -1;
}

/* ==================== Abrir ==================== */

static int abrir(const wchar_t *w, int modo) {
    const int acceso = modo & (_O_RDONLY | _O_WRONLY | _O_RDWR);
    DWORD quiere = acceso == _O_WRONLY ? GENERIC_WRITE : acceso == _O_RDWR ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ;
    DWORD como = modo & _O_CREAT ? (modo & _O_EXCL ? CREATE_NEW : modo & _O_TRUNC ? CREATE_ALWAYS : OPEN_ALWAYS)
                                 : modo & _O_TRUNC ? TRUNCATE_EXISTING : OPEN_EXISTING;
    HANDLE h = CreateFileW(w, quiere, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, como,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return mal();
    int fd = _open_osfhandle((intptr_t)h, (modo & (_O_RDONLY | _O_WRONLY | _O_RDWR | _O_APPEND)) | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) CloseHandle(h);
    return fd;
}

int kv_w_open(const char *ruta, int modo, ...) {
    wchar_t *w = kv_w_ruta(ruta);
    if (!w) {
        errno = ENOENT;
        return -1;
    }
    int fd = abrir(w, modo);
    free(w);
    return fd;
}

bool kv_w_temporal(char *ruta, size_t n) {
    wchar_t w[MAX_PATH + 1];
    DWORD k = GetTempPathW(MAX_PATH + 1, w);
    return k > 0 && k <= MAX_PATH && WideCharToMultiByte(CP_UTF8, 0, w, -1, ruta, (int)n, NULL, NULL) > 0;
}

int kv_w_mkstemp(char *t) {
    static const char LETRAS[] = "abcdefghijklmnopqrstuvwxyz234567";
    size_t n = strlen(t);
    if (n < 6 || strcmp(t + n - 6, "XXXXXX") != 0) {
        errno = EINVAL;
        return -1;
    }
    for (int i = 0; i < 100; i++) {
        uint8_t b[6];
        if (kv_w_getrandom(b, sizeof(b), 0) != (ssize_t)sizeof(b)) return -1;
        for (int k = 0; k < 6; k++) t[n - 6 + (size_t)k] = LETRAS[b[k] & 31];
        int fd = kv_w_open(t, _O_RDWR | _O_CREAT | _O_EXCL);
        if (fd >= 0 || errno != EEXIST) return fd;
    }
    return -1;
}

/* Uno que, si el programa se corta antes de acabarlo, borra el propio Windows: deja de ser así con fsync(), que es lo último
 * que se hace antes de ponerlo en su sitio. Donde no se puede (FAT, algunas redes), uno corriente. */
typedef struct disposicion { DWORD marcas; } disposicion;
static bool no_borrar(HANDLE h) { /* que no se borre al cerrarlo */
    disposicion d = {8 /* FILE_DISPOSITION_FLAG_ON_CLOSE, sin FILE_DISPOSITION_FLAG_DELETE */};
    return SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)21 /* FileDispositionInfoEx */, &d, sizeof(d));
}

static HANDLE abrir_fugaz(const wchar_t *w) {
    return CreateFileW(w, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
}

int kv_w_mkstemp_fugaz(char *t) {
    const int fd = kv_w_mkstemp(t);
    if (fd < 0) return fd;
    wchar_t *w = kv_w_ruta(t);
    HANDLE a = w ? abrir_fugaz(w) : INVALID_HANDLE_VALUE;
    if (a == INVALID_HANDLE_VALUE) {
        free(w);
        return fd;
    }
    /* Lo de dejar de ser fugaz se prueba con uno y no tiene vuelta atrás: el que se usa es otro. */
    const bool puede = no_borrar(a);
    HANDLE b = puede ? abrir_fugaz(w) : INVALID_HANDLE_VALUE;
    free(w);
    CloseHandle(a);
    if (puede && b == INVALID_HANDLE_VALUE) return fd;
    _close(fd);
    const int otro = puede ? _open_osfhandle((intptr_t)b, _O_BINARY | _O_NOINHERIT) : -1;
    if (otro >= 0) return otro;
    if (puede) CloseHandle(b);
    memset(t + strlen(t) - 6, 'X', 6); /* ese ya se ha borrado */
    return kv_w_mkstemp(t);
}

int kv_w_dup(int fd) {
    HANDLE de = (HANDLE)_get_osfhandle(fd), h;
    if (de == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }
    HANDLE yo = GetCurrentProcess();
    if (!DuplicateHandle(yo, de, yo, &h, 0, FALSE, DUPLICATE_SAME_ACCESS)) return mal();
    int n = _open_osfhandle((intptr_t)h, _O_BINARY | _O_NOINHERIT);
    if (n < 0) CloseHandle(h);
    return n;
}

FILE *kv_w_fopen(const char *ruta, const char *modo) {
    wchar_t m[8], *w = kv_w_ruta(ruta);
    size_t i = 0;
    for (; modo[i] && i < 6; i++) m[i] = (wchar_t)modo[i];
    if (!strchr(modo, 'b')) m[i++] = L'b';
    m[i] = 0;
    FILE *f = !strcmp(ruta, "/dev/null") ? _wfopen(L"NUL", m) : w ? _wfopen(w, m) : NULL;
    free(w);
    return f;
}

int kv_w_pipe(int fd[2]) { return _pipe(fd, 65536, _O_BINARY | _O_NOINHERIT); }

/* ==================== Datos del fichero ==================== */

static struct timespec fecha(uint64_t t) { /* desde 1601, en décimas de microsegundo */
    return (struct timespec){(time_t)((int64_t)(t / 10000000u) - 11644473600LL), (long)(t % 10000000u) * 100};
}

static int datos(HANDLE h, struct kv_w_stat *s) {
    BY_HANDLE_FILE_INFORMATION i;
    memset(s, 0, sizeof(*s));
    const DWORD tipo = GetFileType(h);
    if (tipo != FILE_TYPE_DISK) {
        s->st_mode = tipo == FILE_TYPE_PIPE ? 0x1000 : 0x2000;
        return 0;
    }
    if (!GetFileInformationByHandle(h, &i)) return mal();
    s->st_dev = i.dwVolumeSerialNumber;
    s->st_ino = (uint64_t)i.nFileIndexHigh << 32 | i.nFileIndexLow;
    s->st_mode = (i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? 0x4000 : 0x8000) |
                 (i.dwFileAttributes & FILE_ATTRIBUTE_READONLY ? 0444 : 0666);
    s->st_size = (int64_t)i.nFileSizeHigh << 32 | i.nFileSizeLow;
    s->st_mtim = fecha((uint64_t)i.ftLastWriteTime.dwHighDateTime << 32 | i.ftLastWriteTime.dwLowDateTime);
    FILE_BASIC_INFO b;
    if (GetFileInformationByHandleEx(h, FileBasicInfo, &b, sizeof(b))) s->st_ctim = fecha((uint64_t)b.ChangeTime.QuadPart);
    return 0;
}

int kv_w_fstat(int fd, struct kv_w_stat *s) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h != INVALID_HANDLE_VALUE) return datos(h, s);
    errno = EBADF;
    return -1;
}

/* En FAT32 y exFAT no hay ChangeTime. Por red llega la que diga el servidor, que en esos discos es la de modificación; y como
 * sistema de ficheros puede decir también NTFS. */
bool kv_w_toque_de_fiar(int fd) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    wchar_t s[MAX_PATH + 1];
    FILE_REMOTE_PROTOCOL_INFO r;
    if (h == INVALID_HANDLE_VALUE || GetFileInformationByHandleEx(h, FileRemoteProtocolInfo, &r, sizeof(r))) return false;
    return GetVolumeInformationByHandleW(h, NULL, 0, NULL, NULL, NULL, s, MAX_PATH + 1) &&
           (!wcscmp(s, L"NTFS") || !wcscmp(s, L"ReFS"));
}

int kv_w_stat(const char *ruta, struct kv_w_stat *s) {
    wchar_t *w = kv_w_ruta(ruta);
    HANDLE h = w ? CreateFileW(w, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL) : INVALID_HANDLE_VALUE;
    free(w);
    if (h == INVALID_HANDLE_VALUE) return mal();
    int r = datos(h, s);
    CloseHandle(h);
    return r;
}

/* ==================== Leer y escribir ==================== */

ssize_t kv_w_pread(int fd, void *b, size_t n, int64_t pos) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }
    /* ReadFile mueve la posición del fichero, y pread no: se devuelve a su sitio por si quien lo abrió la usa. */
    LARGE_INTEGER antes, cero = {.QuadPart = 0};
    const bool tenia = SetFilePointerEx(h, cero, &antes, FILE_CURRENT);
    OVERLAPPED o = {0};
    o.Offset = (DWORD)(uint64_t)pos;
    o.OffsetHigh = (DWORD)((uint64_t)pos >> 32);
    DWORD leido = 0;
    const BOOL bien = ReadFile(h, b, n > 1u << 30 ? 1u << 30 : (DWORD)n, &leido, &o);
    const DWORD e = GetLastError();
    if (tenia) SetFilePointerEx(h, antes, NULL, FILE_BEGIN);
    if (bien) return (ssize_t)leido;
    if (e == ERROR_HANDLE_EOF) return 0;
    errno = error_de(e);
    return -1;
}

ssize_t kv_w_pwrite(int fd, const void *b, size_t n, int64_t pos) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    LARGE_INTEGER antes, cero = {.QuadPart = 0};
    const bool tenia = SetFilePointerEx(h, cero, &antes, FILE_CURRENT);
    OVERLAPPED o = {0};
    o.Offset = (DWORD)(uint64_t)pos;
    o.OffsetHigh = (DWORD)((uint64_t)pos >> 32);
    DWORD escrito = 0;
    const BOOL bien = WriteFile(h, b, n > 1u << 30 ? 1u << 30 : (DWORD)n, &escrito, &o);
    const DWORD e = GetLastError();
    if (tenia) SetFilePointerEx(h, antes, NULL, FILE_BEGIN);
    if (bien) return (ssize_t)escrito;
    errno = error_de(e);
    return -1;
}

ssize_t kv_w_write(int fd, const void *b, size_t n) { return _write(fd, b, n > 1u << 30 ? 1u << 30 : (unsigned)n); }
ssize_t kv_w_read(int fd, void *b, size_t n) { return _read(fd, b, n > 1u << 30 ? 1u << 30 : (unsigned)n); }

int kv_w_fsync(int fd) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (!FlushFileBuffers(h) && GetLastError() != ERROR_INVALID_FUNCTION) return mal();
    no_borrar(h); /* si era fugaz, ya no; si no lo era, falla y da igual */
    return 0;
}

/* ==================== Borrar y sustituir ==================== */

int kv_w_unlink(const char *ruta) {
    wchar_t *w = kv_w_ruta(ruta);
    const BOOL bien = w && DeleteFileW(w);
    const int r = bien ? 0 : mal();
    free(w);
    return r;
}

typedef struct renombrar {
    DWORD marcas;
    HANDLE raiz;
    DWORD largo;
    WCHAR nombre[1];
} renombrar;
enum { REN_SUSTITUIR = 1, REN_POSIX = 2 };

/* Con la semántica de POSIX (Windows 10 1709 en NTFS) el destino puede estar abierto por este u otro programa que deje
 * borrarlo: quien lo tenía sigue viendo el de antes. Donde no la hay, la sustitución corriente, que también es de una vez. */
static bool sustituir(const wchar_t *de, const wchar_t *a) {
    HANDLE h = CreateFileW(de, DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    const size_t n = wcslen(a) * sizeof(WCHAR), tam = sizeof(renombrar) + n;
    renombrar *r = calloc(1, tam);
    bool bien = false;
    DWORD e = ERROR_NOT_ENOUGH_MEMORY;
    if (r) {
        r->marcas = REN_SUSTITUIR | REN_POSIX;
        r->largo = (DWORD)n;
        memcpy(r->nombre, a, n);
        bien = SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)22 /* FileRenameInfoEx */, r, (DWORD)tam);
        e = GetLastError();
        free(r);
    }
    CloseHandle(h);
    if (bien) return true;
    if (e == ERROR_INVALID_PARAMETER || e == ERROR_NOT_SUPPORTED || e == ERROR_INVALID_FUNCTION || e == ERROR_NOT_SAME_DEVICE)
        return MoveFileExW(de, a, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    SetLastError(e);
    return false;
}

/* Si al de antes le habían puesto permisos a mano, el que lo sustituye los conserva; si no, son los de la carpeta. */
static void llevar_permisos(const wchar_t *de, const wchar_t *a) {
    PSECURITY_DESCRIPTOR s = NULL;
    PACL acl = NULL;
    SECURITY_DESCRIPTOR_CONTROL c = 0;
    DWORD rev;
    if (GetNamedSecurityInfoW(de, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &acl, NULL, &s) != ERROR_SUCCESS) return;
    bool propios = false;
    if (acl && GetSecurityDescriptorControl(s, &c, &rev)) {
        propios = (c & SE_DACL_PROTECTED) != 0;
        for (DWORD i = 0; i < acl->AceCount && !propios; i++) {
            void *ace;
            propios = GetAce(acl, i, &ace) && !(((ACE_HEADER *)ace)->AceFlags & INHERITED_ACE);
        }
    }
    if (propios) {
        const DWORD que = DACL_SECURITY_INFORMATION | (c & SE_DACL_PROTECTED ? PROTECTED_DACL_SECURITY_INFORMATION : 0);
        wchar_t *nombre = _wcsdup(a);
        if (nombre) SetNamedSecurityInfoW(nombre, SE_FILE_OBJECT, que, NULL, NULL, acl, NULL);
        free(nombre);
    }
    LocalFree(s);
}

/* Que estaba oculto, y la marca de que viene de Internet */
static void llevar_marcas(const wchar_t *de, const wchar_t *a) {
    static const wchar_t ZONA[] = L":Zone.Identifier";
    enum { TOPE = 65536 };
    const DWORD at = GetFileAttributesW(de) & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED);
    if (at) SetFileAttributesW(a, at | FILE_ATTRIBUTE_ARCHIVE);
    const size_t n = wcslen(de), m = wcslen(a);
    wchar_t *x = malloc((n + 20) * sizeof(*x)), *y = malloc((m + 20) * sizeof(*y));
    uint8_t *b = malloc(TOPE);
    if (x && y && b) {
        memcpy(x, de, n * sizeof(*x));
        memcpy(x + n, ZONA, sizeof(ZONA));
        memcpy(y, a, m * sizeof(*y));
        memcpy(y + m, ZONA, sizeof(ZONA));
        const DWORD todos = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
        HANDLE h = CreateFileW(x, GENERIC_READ, todos, NULL, OPEN_EXISTING, 0, NULL);
        DWORD son = 0, van;
        if (h != INVALID_HANDLE_VALUE && !ReadFile(h, b, TOPE, &son, NULL)) son = 0;
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = son ? CreateFileW(y, GENERIC_WRITE, todos, NULL, CREATE_ALWAYS, 0, NULL) : INVALID_HANDLE_VALUE;
        if (h != INVALID_HANDLE_VALUE) {
            WriteFile(h, b, son, &van, NULL);
            CloseHandle(h);
        }
    }
    free(x);
    free(y);
    free(b);
}

void kv_w_como(const char *este, const char *a) {
    wchar_t *x = kv_w_ruta(este), *y = kv_w_ruta(a);
    if (x && y) {
        llevar_permisos(x, y);
        llevar_marcas(x, y);
    }
    free(x);
    free(y);
}

int kv_w_rename(const char *de, const char *a) {
    wchar_t *x = kv_w_ruta(de), *y = kv_w_ruta(a);
    bool bien = false;
    if (x && y) {
        /* FileRenameInfoEx pide la ruta entera */
        const DWORD largo = GetFullPathNameW(y, 0, NULL, NULL);
        wchar_t *z = largo ? malloc((size_t)largo * sizeof(*z)) : NULL;
        if (z && GetFullPathNameW(y, largo, z, NULL)) {
            if (GetFileAttributesW(z) != INVALID_FILE_ATTRIBUTES) {
                llevar_permisos(z, x);
                llevar_marcas(z, x);
            }
            /* un antivirus o el indizador abren un momento lo recién escrito */
            for (int i = 0; !(bien = sustituir(x, z)) && i < 5; i++) {
                const DWORD e = GetLastError();
                if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) break;
                const DWORD at = GetFileAttributesW(z);
                if (at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_READONLY)) break;
                Sleep(20u << i);
                SetLastError(e);
            }
        }
        const DWORD e = GetLastError();
        free(z);
        SetLastError(e);
    }
    const int r = bien ? 0 : mal();
    free(x);
    free(y);
    return r;
}

/* ==================== Proyecciones ==================== */

/* Windows no deja truncar un fichero proyectado, pero una lectura puede fallar igual si el disco se desconecta o la red se cae:
 * sería una excepción en mitad del motor. Aquí la proyección se cambia, en la misma dirección, por memoria que se lee como
 * ceros y se va dando por trozos: la página sale en blanco o a medias, y el programa sigue. */
enum { PROYECCIONES = 64, TROZO = 1 << 20 };
typedef struct proyeccion { uint8_t *p; size_t n; bool rota; } proyeccion;
static proyeccion las[PROYECCIONES];
static SRWLOCK cerrojo = SRWLOCK_INIT;
static INIT_ONCE una = INIT_ONCE_STATIC_INIT;

static LONG CALLBACK al_fallar(PEXCEPTION_POINTERS x) {
    const EXCEPTION_RECORD *r = x->ExceptionRecord;
    if ((r->ExceptionCode != EXCEPTION_IN_PAGE_ERROR && r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) ||
        r->NumberParameters < 2 || r->ExceptionInformation[0] != 0) /* solo al leer */
        return EXCEPTION_CONTINUE_SEARCH;
    const uint8_t *d = (const uint8_t *)r->ExceptionInformation[1];
    LONG que = EXCEPTION_CONTINUE_SEARCH;
    AcquireSRWLockExclusive(&cerrojo);
    for (int i = 0; i < PROYECCIONES; i++) {
        proyeccion *q = las + i;
        if (!q->p || d < q->p || d >= q->p + q->n) continue;
        if (!q->rota && r->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) {
            UnmapViewOfFile(q->p);
            q->rota = VirtualAlloc(q->p, q->n, MEM_RESERVE, PAGE_READONLY) == q->p;
            if (!q->rota) q->p = NULL;
        }
        if (q->rota) {
            const size_t de = (size_t)(d - q->p) & ~(size_t)(TROZO - 1);
            if (VirtualAlloc(q->p + de, q->n - de < TROZO ? q->n - de : TROZO, MEM_COMMIT, PAGE_READONLY))
                que = EXCEPTION_CONTINUE_EXECUTION;
        }
        break;
    }
    ReleaseSRWLockExclusive(&cerrojo);
    return que;
}

static BOOL CALLBACK instalar(PINIT_ONCE o, void *a, void **b) {
    (void)o, (void)a, (void)b;
    return AddVectoredExceptionHandler(0, al_fallar) != NULL;
}

void *kv_w_mmap(void *donde, size_t n, int prot, int marcas, int fd, int64_t pos) {
    (void)donde;
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    LARGE_INTEGER tam;
    if (prot != PROT_READ || marcas != MAP_PRIVATE || pos != 0 || n == 0 || h == INVALID_HANDLE_VALUE ||
        !GetFileSizeEx(h, &tam) || (uint64_t)tam.QuadPart < n) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    HANDLE m = CreateFileMappingW(h, NULL, PAGE_READONLY, 0, 0, NULL);
    void *p = m ? MapViewOfFile(m, FILE_MAP_READ, 0, 0, n) : NULL;
    if (!p) mal();
    if (m) CloseHandle(m);
    if (!p) return MAP_FAILED;
    InitOnceExecuteOnce(&una, instalar, NULL, NULL);
    AcquireSRWLockExclusive(&cerrojo);
    for (int i = 0; i < PROYECCIONES; i++) {
        if (las[i].p) continue;
        las[i] = (proyeccion){p, n, false};
        break;
    }
    ReleaseSRWLockExclusive(&cerrojo);
    return p;
}

int kv_w_munmap(void *p, size_t n) {
    (void)n;
    bool rota = false;
    AcquireSRWLockExclusive(&cerrojo);
    for (int i = 0; i < PROYECCIONES; i++) {
        if (las[i].p != p) continue;
        rota = las[i].rota;
        las[i].p = NULL;
        break;
    }
    ReleaseSRWLockExclusive(&cerrojo);
    return (rota ? VirtualFree(p, 0, MEM_RELEASE) : UnmapViewOfFile(p)) ? 0 : mal();
}

/* ==================== Lo demás ==================== */

void *kv_w_memmem(const void *en, size_t n, const void *que, size_t k) {
    const uint8_t *s = en, *q = que;
    if (k == 0) return (void *)(uintptr_t)s;
    while (n >= k) {
        const uint8_t *c = memchr(s, q[0], n - k + 1);
        if (!c) return NULL;
        if (memcmp(c, q, k) == 0) return (void *)(uintptr_t)c;
        n -= (size_t)(c - s) + 1;
        s = c + 1;
    }
    return NULL;
}

ssize_t kv_w_getrandom(void *b, size_t n, unsigned marcas) {
    (void)marcas;
    if (n <= ULONG_MAX && BCRYPT_SUCCESS(BCryptGenRandom(NULL, b, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return (ssize_t)n;
    errno = EIO;
    return -1;
}

long kv_w_procesadores(void) {
    SYSTEM_INFO s;
    GetSystemInfo(&s);
    return (long)s.dwNumberOfProcessors;
}

static struct timeval tiempo(FILETIME f) {
    const uint64_t u = ((uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10u;
    return (struct timeval){(long)(u / 1000000u), (long)(u % 1000000u)};
}
int getrusage(int quien, struct rusage *r) {
    (void)quien;
    PROCESS_MEMORY_COUNTERS m = {.cb = sizeof(m)};
    FILETIME nace, muere, nucleo, usuario;
    HANDLE yo = GetCurrentProcess();
    if (!K32GetProcessMemoryInfo(yo, &m, sizeof(m)) || !GetProcessTimes(yo, &nace, &muere, &nucleo, &usuario)) return mal();
    r->ru_utime = tiempo(usuario);
    r->ru_stime = tiempo(nucleo);
    r->ru_maxrss = (long)(m.PeakWorkingSetSize / 1024u);
    return 0;
}
