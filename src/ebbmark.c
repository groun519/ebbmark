#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0600
#define _WIN32_IE 0x0600
#include <winsock2.h>
#include <windows.h>
#include <winerror.h>
#include <wininet.h>
#include <objbase.h>
#include <shellapi.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include "version.h"
#include "update_key.h"

#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif
#ifndef CREATE_BREAKAWAY_FROM_JOB
#define CREATE_BREAKAWAY_FROM_JOB 0x01000000
#endif
#ifndef PROCESS_MODE_BACKGROUND_BEGIN
#define PROCESS_MODE_BACKGROUND_BEGIN 0x00100000
#endif
#ifndef ERROR_NOTIFY_ENUM_DIR
#define ERROR_NOTIFY_ENUM_DIR 1022
#endif

typedef long long i64;
typedef unsigned long long u64;

#define PATH_CAP 1024
#define DAY_MS 86400000LL
#define HOUR_MS 3600000LL
#define LOOKBACK_MS (15 * DAY_MS)
#define BIG_FILE (1LL << 20)
#define SCAN_DELAY_MS 20000LL
#define VIEW_FILE L"view.tsv"
#define PUSH_GAP_MS 60000LL
#define SKY_POLL_MS 300000LL
#define RETRY_MS 300000LL
#define BOUNDARY "EbbmarkBoundary7f3a91"
static const wchar_t SETTINGS_FILE[] = L"settings.txt";

typedef struct { char *p; size_t n, cap; } Str;

static void s_reserve(Str *s, size_t need)
{
    if (need + 1 <= s->cap) return;
    size_t c = s->cap ? s->cap : 256;
    while (c < need + 1) c *= 2;
    s->p = (char *)realloc(s->p, c);
    s->cap = c;
}
static void s_add(Str *s, const char *d, size_t n) { s_reserve(s, s->n + n); if (n) memcpy(s->p + s->n, d, n); s->n += n; s->p[s->n] = 0; }
static void s_cat(Str *s, const char *z) { s_add(s, z, strlen(z)); }
static void s_clear(Str *s) { s->n = 0; if (s->p) s->p[0] = 0; }
static void s_free(Str *s) { free(s->p); s->p = NULL; s->n = s->cap = 0; }
static void s_fmt(Str *s, const char *f, ...)
{
    char b[1024];
    va_list a;
    va_start(a, f);
    int k = _vsnprintf(b, sizeof b - 1, f, a);
    va_end(a);
    if (k < 0 || k > (int)sizeof b - 1) k = sizeof b - 1;
    s_add(s, b, k);
}
static void s_json(Str *s, const char *z)
{
    s_cat(s, "\"");
    for (; *z; z++)
    {
        unsigned char c = (unsigned char)*z;
        if (c == '"') s_cat(s, "\\\"");
        else if (c == '\\') s_cat(s, "\\\\");
        else if (c == '\n') s_cat(s, "\\n");
        else if (c < 0x20) s_fmt(s, "\\u%04x", c);
        else s_add(s, (const char *)&c, 1);
    }
    s_cat(s, "\"");
}

static u64 fnv64(const char *s, size_t n)
{
    u64 h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 1099511628211ULL;
    return h;
}

static wchar_t g_app[PATH_CAP], g_data[PATH_CAP], g_store[PATH_CAP];
static double g_alloc = -1;
static char g_hook[512], g_registry[64], g_thread[64], g_account[64], g_name[128], g_device[128], g_mid[16];
static int g_in_thread, g_v2, g_fixed;
static char g_buf[32768];

#define DAYS_FILE L"days.tsv"
#define DAYS_KEEP 90
#define DAYS_CAP 160
#define HOURS_KEEP 48
#define HOURS_SHARE 336
#define HOURS_LONG (DAYS_KEEP * 24)
#define CYCLES_FILE L"cycles.tsv"
#define CYCLES_CAP 128
#define PLANS_FILE L"plans.tsv"
#define PLAN_TOL 600
#define PLANS_ONCE 64
#define STATS_FILE L"stats.tsv"
typedef struct { int day; double was, now, pct; } Day;
typedef struct { i64 start; int win; double used, units, pct, head; } Spent;
typedef struct { i64 start, end, at; double chat, dive, bg, sorted; } Plan;

static void wpath(wchar_t *out, const wchar_t *dir, const wchar_t *name)
{
    lstrcpyW(out, dir);
    lstrcatW(out, L"\\");
    lstrcatW(out, name);
}
static int to_wide(const char *s, wchar_t *out, int cap) { return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap) > 0; }
static int to_utf8(const wchar_t *s, char *out, int cap) { return WideCharToMultiByte(CP_UTF8, 0, s, -1, out, cap, NULL, NULL) > 0; }

static int read_file(const wchar_t *path, Str *out)
{
    HANDLE h;
    for (int i = 0;; i++)
    {
        h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) break;
        if (i == 5 || GetLastError() != ERROR_SHARING_VIOLATION) return 0;
        Sleep(40);
    }
    DWORD got;
    s_clear(out);
    s_add(out, "", 0);
    while (ReadFile(h, g_buf, sizeof g_buf, &got, NULL) && got > 0) s_add(out, g_buf, got);
    CloseHandle(h);
    return 1;
}

static int has_data(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    return GetFileAttributesExW(path, GetFileExInfoStandard, &a) && (a.nFileSizeLow | a.nFileSizeHigh);
}

static int write_in(const wchar_t *dir, const wchar_t *name, const char *data, size_t n)
{
    wchar_t path[PATH_CAP], tmp[PATH_CAP];
    wpath(path, dir, name);
    lstrcpyW(tmp, path);
    lstrcatW(tmp, L".tmp");
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD put = 0;
    BOOL ok = WriteFile(h, data ? data : "", (DWORD)n, &put, NULL) && put == n;
    CloseHandle(h);
    return ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

static int write_atomic(const wchar_t *name, const char *data, size_t n) { return write_in(g_data, name, data, n); }

static void log_to(const wchar_t *name, const char *msg)
{
    wchar_t path[PATH_CAP];
    wpath(path, g_app, name);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char b[600];
    int n = _snprintf(b, sizeof b - 1, "%04d-%02d-%02d %02d:%02d:%02d %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, msg);
    if (n < 0) n = sizeof b - 1;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD put;
    WriteFile(h, b, n, &put, NULL);
    CloseHandle(h);
}

static i64 ft_ms(FILETIME f)
{
    ULARGE_INTEGER u;
    u.LowPart = f.dwLowDateTime;
    u.HighPart = f.dwHighDateTime;
    return (i64)((u.QuadPart - 116444736000000000ULL) / 10000ULL);
}
static i64 now_ms(void)
{
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return ft_ms(f);
}
static void iso_utc(i64 ms, char *out, size_t cap)
{
    ULARGE_INTEGER u;
    u.QuadPart = (u64)ms * 10000ULL + 116444736000000000ULL;
    FILETIME f;
    f.dwLowDateTime = u.LowPart;
    f.dwHighDateTime = u.HighPart;
    SYSTEMTIME t;
    FileTimeToSystemTime(&f, &t);
    _snprintf(out, cap - 1, "%04d-%02d-%02dT%02d:%02d:%02d.000Z", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    out[cap - 1] = 0;
}

static i64 days_from_civil(i64 y, unsigned m, unsigned d)
{
    y -= m <= 2;
    i64 era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (i64)doe - 719468;
}

static int digits(const char *p, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++)
    {
        if (p[i] < '0' || p[i] > '9') return -1;
        v = v * 10 + (p[i] - '0');
    }
    return v;
}

static i64 parse_iso(const char *p)
{
    if (!p) return 0;
    for (int i = 0; i < 19; i++)
        if (!p[i]) return 0;
    int y = digits(p, 4), mo = digits(p + 5, 2), d = digits(p + 8, 2), h = digits(p + 11, 2), mi = digits(p + 14, 2), s = digits(p + 17, 2);
    if (y < 0 || mo < 1 || d < 1 || h < 0 || mi < 0 || s < 0) return 0;
    int ms = 0;
    const char *q = p + 19;
    if (*q == '.')
    {
        int n = 0;
        for (q++; *q >= '0' && *q <= '9'; q++)
            if (n++ < 3) ms = ms * 10 + (*q - '0');
        while (n++ < 3) ms *= 10;
    }
    return (days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s) * 1000 + ms;
}

static i64 parse_ts(const char *line)
{
    const char *p = strstr(line, "\"timestamp\":\"");
    return p ? parse_iso(p + 13) : 0;
}

static int contains(const char *data, size_t len, const char *key)
{
    size_t kl = strlen(key);
    for (size_t i = 0; i + kl <= len; i++)
        if (data[i] == key[0] && memcmp(data + i, key, kl) == 0) return 1;
    return 0;
}

static int field(const char *line, const char *name, char *out, size_t cap)
{
    char key[64];
    _snprintf(key, sizeof key - 1, "\"%s\":\"", name);
    key[sizeof key - 1] = 0;
    const char *p = strstr(line, key);
    out[0] = 0;
    if (!p) return 0;
    p += strlen(key);
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < cap) out[n++] = *p++;
    out[n] = 0;
    return 1;
}

static const char *block(const char *line, const char *name, const char **end)
{
    char key[64];
    _snprintf(key, sizeof key - 1, "\"%s\":{", name);
    key[sizeof key - 1] = 0;
    const char *p = strstr(line, key);
    if (!p) return NULL;
    *end = strchr(p, '}');
    return *end ? p : NULL;
}

static double number_in(const char *start, const char *end, const char *name)
{
    char key[64];
    _snprintf(key, sizeof key - 1, "\"%s\":", name);
    key[sizeof key - 1] = 0;
    size_t kl = strlen(key);
    for (const char *p = start; p + kl <= end; p++)
        if (memcmp(p, key, kl) == 0) return strtod(p + kl, NULL);
    return 0;
}

static const char *j_ws(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }

static int hex4(const char *p)
{
    int v = 0;
    for (int i = 0; i < 4; i++)
    {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}

static void utf8_put(Str *out, unsigned cp)
{
    char b[4];
    if (cp < 0x80) { b[0] = (char)cp; s_add(out, b, 1); }
    else if (cp < 0x800) { b[0] = (char)(0xC0 | (cp >> 6)); b[1] = (char)(0x80 | (cp & 0x3F)); s_add(out, b, 2); }
    else if (cp < 0x10000) { b[0] = (char)(0xE0 | (cp >> 12)); b[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[2] = (char)(0x80 | (cp & 0x3F)); s_add(out, b, 3); }
    else { b[0] = (char)(0xF0 | (cp >> 18)); b[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); b[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[3] = (char)(0x80 | (cp & 0x3F)); s_add(out, b, 4); }
}

static const char *j_str(const char *p, Str *out)
{
    if (*p != '"') return NULL;
    p++;
    if (out) { s_clear(out); s_add(out, "", 0); }
    while (*p && *p != '"')
    {
        if (*p != '\\') { if (out) s_add(out, p, 1); p++; continue; }
        if (!p[1]) break;
        char c = p[1];
        p += 2;
        if (c == 'u')
        {
            int cp = hex4(p);
            if (cp < 0) break;
            p += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && p[0] == '\\' && p[1] == 'u')
            {
                int lo = hex4(p + 2);
                if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
            }
            if (out) utf8_put(out, (unsigned)cp);
            continue;
        }
        if (!out) continue;
        char r = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
        s_add(out, &r, 1);
    }
    return *p == '"' ? p + 1 : p;
}

static const char *j_skip(const char *p)
{
    p = j_ws(p);
    if (*p == '"') return j_str(p, NULL);
    if (*p == '{' || *p == '[')
    {
        int depth = 0;
        while (*p)
        {
            if (*p == '"') { p = j_str(p, NULL); continue; }
            if (*p == '{' || *p == '[') depth++;
            else if ((*p == '}' || *p == ']') && --depth == 0) return p + 1;
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}

static const char *j_next(const char *p, Str *key, const char **val)
{
    p = j_ws(p);
    if (*p == '{' || *p == ',') p = j_ws(p + 1);
    if (*p != '"') return NULL;
    p = j_str(p, key);
    if (!p) return NULL;
    p = j_ws(p);
    if (*p != ':') return NULL;
    *val = j_ws(p + 1);
    return j_skip(*val);
}

static int j_get_str(const char *obj, const char *name, Str *out)
{
    Str key = {0};
    const char *val, *p = obj;
    int found = 0;
    while ((p = j_next(p, &key, &val)) != NULL)
        if (strcmp(key.p, name) == 0) { found = j_str(val, out) != NULL; break; }
    s_free(&key);
    return found;
}

static double j_get_num(const char *obj, const char *name)
{
    Str key = {0};
    const char *val, *p = obj;
    double v = 0;
    while ((p = j_next(p, &key, &val)) != NULL)
        if (strcmp(key.p, name) == 0) { v = strtod(val, NULL); break; }
    s_free(&key);
    return v;
}

static const char *j_get_raw(const char *obj, const char *name, const char **end)
{
    Str key = {0};
    const char *val, *p = obj, *found = NULL;
    while ((p = j_next(p, &key, &val)) != NULL)
        if (strcmp(key.p, name) == 0) { found = val; *end = p; break; }
    s_free(&key);
    return found;
}

static void trim(char *s)
{
    size_t n = strlen(s), i = 0;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) s[--n] = 0;
    while (s[i] == ' ' || s[i] == '\t') i++;
    if (i) memmove(s, s + i, n - i + 1);
}

static void text_to_utf8(const char *p, size_t n, Str *out)
{
    UINT cp = CP_UTF8;
    int wl;
    wchar_t *w;
    if (n >= 2 && (unsigned char)p[0] == 0xFF && (unsigned char)p[1] == 0xFE)
    {
        w = (wchar_t *)(p + 2);
        wl = (int)((n - 2) / 2);
    }
    else
    {
        if (n >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) { p += 3; n -= 3; }
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, (int)n, NULL, 0) > 0 || !n) { s_add(out, p, n); return; }
        cp = CP_ACP;
        wl = MultiByteToWideChar(cp, 0, p, (int)n, NULL, 0);
        w = (wchar_t *)malloc(sizeof(wchar_t) * (wl + 1));
        MultiByteToWideChar(cp, 0, p, (int)n, w, wl);
    }
    int ul = WideCharToMultiByte(CP_UTF8, 0, w, wl, NULL, 0, NULL, NULL);
    s_reserve(out, out->n + ul);
    WideCharToMultiByte(CP_UTF8, 0, w, wl, out->p + out->n, ul, NULL, NULL);
    out->n += ul;
    out->p[out->n] = 0;
    if (cp == CP_ACP) free(w);
}

static void load_settings(void)
{
    wchar_t path[PATH_CAP];
    wpath(path, g_app, SETTINGS_FILE);
    Str raw = {0}, s = {0};
    if (!read_file(path, &raw)) return;
    s_add(&s, "", 0);
    text_to_utf8(raw.p, raw.n, &s);
    char *line = s.p;
    while (line && *line)
    {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *eq = strchr(line, '=');
        if (eq && line[0] != '#' && line[0] != ';')
        {
            *eq = 0;
            char *k = line, *v = eq + 1;
            trim(k);
            trim(v);
            if (_stricmp(k, "name") == 0 && *v) lstrcpynA(g_name, v, sizeof g_name);
            else if (_stricmp(k, "device") == 0 && *v) lstrcpynA(g_device, v, sizeof g_device);
            else if (_stricmp(k, "allocation") == 0)
            {
                char *e;
                double a = strtod(v, &e);
                g_alloc = *v && e != v && a >= 0 && a <= 100 ? a : -1;
            }
        }
        line = next;
    }
    s_free(&raw);
    s_free(&s);
}

static void account_load(void);

static void load_config(void)
{
    char pc[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD pl = sizeof pc;
    if (!GetComputerNameA(pc, &pl)) lstrcpyA(pc, "PC");
    lstrcpynA(g_device, pc, sizeof g_device);
    lstrcpynA(g_name, pc, sizeof g_name);

    wchar_t path[PATH_CAP];
    wpath(path, g_app, L"config.json");
    Str s = {0}, v = {0};
    if (read_file(path, &s))
    {
        const char *obj = s.p;
        if ((unsigned char)obj[0] == 0xEF) obj += 3;
        if (j_get_str(obj, "webhook", &v)) lstrcpynA(g_hook, v.p, sizeof g_hook);
        if (j_get_str(obj, "registry", &v)) lstrcpynA(g_registry, v.p, sizeof g_registry);
        if (j_get_str(obj, "account", &v) && v.n) { lstrcpynA(g_account, v.p, sizeof g_account); g_fixed = 1; }
        if (j_get_str(obj, "thread", &v)) lstrcpynA(g_thread, v.p, sizeof g_thread);
        if (j_get_str(obj, "name", &v) && v.n) lstrcpynA(g_name, v.p, sizeof g_name);
        if (j_get_str(obj, "device", &v) && v.n) lstrcpynA(g_device, v.p, sizeof g_device);
    }
    s_free(&s);
    s_free(&v);
    if (!g_fixed) account_load();
    load_settings();
    trim(g_name);
    trim(g_device);
    for (char *c = g_name; *c; c++)
        if (*c == '|') *c = '/';
    size_t hl = strlen(g_hook);
    while (hl && g_hook[hl - 1] == '/') g_hook[--hl] = 0;

    char guid[64] = "";
    DWORD n = sizeof guid, type;
    HKEY k;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", 0, KEY_READ | KEY_WOW64_64KEY, &k) == ERROR_SUCCESS)
    {
        if (RegQueryValueExA(k, "MachineGuid", NULL, &type, (BYTE *)guid, &n) != ERROR_SUCCESS) guid[0] = 0;
        RegCloseKey(k);
    }
    int j = 0;
    for (int i = 0; guid[i] && j < 8; i++)
        if (guid[i] != '-') g_mid[j++] = guid[i];
    g_mid[j] = 0;
    if (!j) _snprintf(g_mid, sizeof g_mid - 1, "%08x", (unsigned)fnv64(pc, strlen(pc)));
}

static int solo(void) { return !g_hook[0] || !g_registry[0]; }

typedef struct { char *path; i64 offset, mtime; u64 pend; int mine, fast; } FileState;
static FileState *g_files;
static int g_nfiles, g_capfiles;

typedef struct { u64 h; unsigned sec; float units; unsigned tid, reset; } Rec;
static Rec *g_recs;
static int g_nrecs, g_caprecs;

typedef struct { char id[48]; i64 created; } Thread;
static Thread *g_threads;
static int g_nthreads, g_capthreads;

static int thread_index(const char *id)
{
    for (int i = 0; i < g_nthreads; i++)
        if (strcmp(g_threads[i].id, id) == 0) return i;
    if (g_nthreads == g_capthreads)
    {
        g_capthreads = g_capthreads ? g_capthreads * 2 : 16;
        g_threads = (Thread *)realloc(g_threads, sizeof(Thread) * g_capthreads);
    }
    lstrcpynA(g_threads[g_nthreads].id, id, sizeof g_threads[0].id);
    g_threads[g_nthreads].created = 0;
    return g_nthreads++;
}

static void rates(const char *m, double *ri, double *rc, double *ro)
{
    static const struct { const char *k; double i, c, o; } T[] = {
        {"gpt-6.3-astra", 200, 10, 1000}, {"gpt-6.2-astra", 200, 10, 1000}, {"gpt-6-astra", 250, 25, 1250},
        {"gpt-6.2-sol", 50, 2.5, 250}, {"gpt-6.1-sol", 50, 2.5, 250}, {"gpt-6-sol", 50, 5, 250},
        {"gpt-6.1-terra", 25, 1.25, 125}, {"gpt-6-luna", 2.5, 0.25, 12.5},
        {"gpt-5.6-sol", 125, 12.5, 750}, {"gpt-5.6-terra", 50, 5, 300}, {"gpt-5.6-luna", 5, 0.5, 30},
        {"gpt-5.3-codex", 43.75, 4.375, 350}, {"gpt-5.2", 43.75, 4.375, 350}};
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (strncmp(m, T[i].k, strlen(T[i].k)) == 0) { *ri = T[i].i; *rc = T[i].c; *ro = T[i].o; return; }
    *ri = 200;
    *rc = 10;
    *ro = 1000;
}

static i64 g_rate_at;
static double g_weekly, g_window_min, g_resets;
static int g_has_rate;

#define RESET_TOL 120u
typedef struct { i64 at; double used, win; unsigned reset; } Burst;
typedef struct { unsigned reset; int votes, team; i64 first, at; double used, win; Burst burst; } Cyc;
static Cyc g_cyc[32];
static int g_ncyc;
static unsigned g_team;

static int same_reset(unsigned a, unsigned b) { return (a > b ? a - b : b - a) <= RESET_TOL; }

static Cyc *cyc_find(unsigned reset, int create)
{
    for (int i = 0; i < g_ncyc; i++)
        if (same_reset(g_cyc[i].reset, reset)) return &g_cyc[i];
    if (!create) return NULL;
    if (g_ncyc == 32)
    {
        int o = 0;
        for (int i = 1; i < g_ncyc; i++)
            if (g_cyc[i].reset < g_cyc[o].reset) o = i;
        g_cyc[o] = g_cyc[--g_ncyc];
    }
    Cyc *c = &g_cyc[g_ncyc++];
    memset(c, 0, sizeof *c);
    c->reset = reset;
    return c;
}

static unsigned g_srv_team;
static i64 g_srv_team_at;
static double g_srv_used, g_srv_win;
static Burst g_burst, g_srv_burst;
static i64 g_srv_before_reset;
static int g_tickets;

#include "climb.h"

#define LATE_MS (60 * 60000LL)

static int spans_overlap(const Cyc *a, const Cyc *b)
{
    i64 from = a->first > b->first ? a->first : b->first, to = a->at < b->at ? a->at : b->at;
    i64 la = a->at - a->first, lb = b->at - b->first, shorter = la < lb ? la : lb;
    return to >= from && (to - from > LATE_MS || (to - from) * 2 >= shorter);
}

static void choose_team(i64 now)
{
    Cyc *srv = NULL;
    if (g_srv_team && (i64)g_srv_team * 1000 > now)
    {
        srv = cyc_find(g_srv_team, 1);
        if (g_srv_team_at > srv->at) { srv->at = g_srv_team_at; srv->used = g_srv_used; srv->win = g_srv_win; }
        if (g_srv_burst.at > srv->burst.at) srv->burst = g_srv_burst;
        i64 start = (i64)g_srv_team * 1000 - (i64)(g_srv_win * 60000.0);
        if (!srv->first || start < srv->first) srv->first = start;
    }
    for (int i = 0; i < g_ncyc; i++) g_cyc[i].team = &g_cyc[i] == srv;
    for (;;)
    {
        Cyc *best = NULL;
        for (int i = 0; i < g_ncyc; i++)
        {
            Cyc *c = &g_cyc[i];
            if (c->team || c->votes <= 0 || !c->first || (best && c->votes <= best->votes)) continue;
            int clash = 0;
            for (int j = 0; j < g_ncyc && !clash; j++) clash = g_cyc[j].team && g_cyc[j].first && spans_overlap(c, &g_cyc[j]);
            if (!clash) best = c;
        }
        if (!best) break;
        best->team = 1;
    }
    Cyc *pick = srv;
    for (int i = 0; !pick && i < g_ncyc; i++)
    {
        Cyc *c = &g_cyc[i];
        if (!c->team || (i64)c->reset * 1000 <= now) continue;
        for (int j = i; j < g_ncyc; j++)
            if (g_cyc[j].team && (i64)g_cyc[j].reset * 1000 > now && g_cyc[j].at > c->at) c = &g_cyc[j];
        pick = c;
    }
    if (!pick && g_team) { pick = cyc_find(g_team, 0); if (pick) pick->team = 1; }
    if (!pick) return;
    g_team = pick->reset;
    g_burst = pick->burst;
    if (pick->at && pick->win > 0)
    {
        g_rate_at = pick->at;
        g_weekly = pick->used;
        g_window_min = pick->win;
        g_resets = pick->reset;
        g_has_rate = 1;
    }
}

static int rec_team(const Rec *r)
{
    if (r->reset == 1) return 1;
    if (r->reset < 2) return 0;
    Cyc *c = cyc_find(r->reset, 0);
    return c && c->team;
}

static FileState *file_find(const char *path)
{
    for (int i = 0; i < g_nfiles; i++)
        if (_stricmp(g_files[i].path, path) == 0) return &g_files[i];
    return NULL;
}

static FileState *file_add(const char *path, i64 offset, i64 mtime, int mine)
{
    if (g_nfiles == g_capfiles)
    {
        g_capfiles = g_capfiles ? g_capfiles * 2 : 64;
        g_files = (FileState *)realloc(g_files, sizeof(FileState) * g_capfiles);
    }
    FileState *f = &g_files[g_nfiles++];
    f->path = _strdup(path);
    f->offset = offset;
    f->mtime = mtime;
    f->mine = mine;
    f->fast = 0;
    f->pend = 0;
    return f;
}

static int rec_add(u64 h, unsigned sec, float units, unsigned tid, unsigned reset)
{
    int lo = 0, hi = g_nrecs;
    while (lo < hi)
    {
        int m = (lo + hi) / 2;
        if (g_recs[m].h < h) lo = m + 1; else hi = m;
    }
    if (lo < g_nrecs && g_recs[lo].h == h) return 0;
    if (g_nrecs == g_caprecs)
    {
        g_caprecs = g_caprecs ? g_caprecs * 2 : 1024;
        g_recs = (Rec *)realloc(g_recs, sizeof(Rec) * g_caprecs);
    }
    memmove(&g_recs[lo + 1], &g_recs[lo], sizeof(Rec) * (g_nrecs - lo));
    g_recs[lo].h = h;
    g_recs[lo].sec = sec;
    g_recs[lo].units = units;
    g_recs[lo].tid = tid;
    g_recs[lo].reset = reset;
    g_nrecs++;
    return 1;
}

static Rec *rec_find(u64 h)
{
    int lo = 0, hi = g_nrecs;
    while (lo < hi)
    {
        int m = (lo + hi) / 2;
        if (g_recs[m].h < h) lo = m + 1; else hi = m;
    }
    return lo < g_nrecs && g_recs[lo].h == h ? &g_recs[lo] : NULL;
}

static int split(char *line, char **out, int max)
{
    int n = 0;
    out[n++] = line;
    for (char *p = line; *p && n < max; p++)
        if (*p == '\t') { *p = 0; out[n++] = p + 1; }
    size_t l = strlen(out[n - 1]);
    if (l && out[n - 1][l - 1] == '\r') out[n - 1][l - 1] = 0;
    return n;
}

static void burst_read(Burst *b, char **f)
{
    b->at = _atoi64(f[0]);
    b->used = strtod(f[1], NULL);
    b->win = strtod(f[2], NULL);
    b->reset = (unsigned)strtoul(f[3], NULL, 10);
}

static void load_state(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, L"state.tsv");
    int v3 = 0;
    if (read_file(path, &s))
    {
        v3 = strncmp(s.p, "V\t3", 3) == 0;
        char *line = s.p;
        while (line && *line)
        {
            char *next = strchr(line, '\n');
            if (next) *next++ = 0;
            char *f[12];
            int n = split(line, f, 12);
            if (line[0] == 'F' && n >= 5 && v3)
            {
                FileState *fs = file_add(f[1], _atoi64(f[2]), _atoi64(f[3]), atoi(f[4]));
                if (n >= 6) fs->pend = _strtoui64(f[5], NULL, 10);
                if (n >= 7) fs->fast = atoi(f[6]) == 1;
            }
            else if (line[0] == 'Y' && n >= 8)
            {
                Cyc *c = cyc_find((unsigned)strtoul(f[1], NULL, 10), 1);
                c->votes = atoi(f[2]);
                c->team = atoi(f[3]);
                c->at = _atoi64(f[4]);
                c->used = strtod(f[5], NULL);
                c->win = strtod(f[6], NULL);
                c->first = _atoi64(f[7]);
                if (n >= 12) burst_read(&c->burst, f + 8);
            }
            else if (line[0] == 'K') climb_take(f, n);
            else if (line[0] == 'Z' && n >= 2) g_team = (unsigned)strtoul(f[1], NULL, 10);
            else if (line[0] == 'T' && n >= 3)
            {
                int t = thread_index(f[1]);
                g_threads[t].created = _atoi64(f[2]);
            }
            line = next;
        }
    }
    wpath(path, g_store, L"rec3.bin");
    if (v3 && read_file(path, &s) && s.n && s.n % sizeof(Rec) == 0)
    {
        g_nrecs = g_caprecs = (int)(s.n / sizeof(Rec));
        g_recs = (Rec *)malloc(s.n);
        memcpy(g_recs, s.p, s.n);
        int w = 0;
        for (int i = 0; i < g_nrecs; i++)
            if (g_recs[i].tid < (unsigned)g_nthreads) g_recs[w++] = g_recs[i];
        g_nrecs = w;
    }
    s_free(&s);
}

static void save_state(i64 now, i64 keep_from)
{
    unsigned keep = keep_from > 0 ? (unsigned)(keep_from / 1000) : 0;
    int w = 0;
    for (int i = 0; i < g_nrecs; i++)
        if (g_recs[i].sec >= keep) g_recs[w++] = g_recs[i];
    g_nrecs = w;

    int *map = (int *)calloc(g_nthreads + 1, sizeof(int));
    for (int i = 0; i < g_nrecs; i++) map[g_recs[i].tid] = 1;
    w = 0;
    for (int i = 0; i < g_nthreads; i++)
    {
        if (!map[i] && g_threads[i].created < keep_from) { map[i] = -1; continue; }
        g_threads[w] = g_threads[i];
        map[i] = w++;
    }
    g_nthreads = w;
    for (int i = 0; i < g_nrecs; i++) g_recs[i].tid = (unsigned)map[g_recs[i].tid];
    free(map);

    Str s = {0};
    s_cat(&s, "V\t3\n");
    w = 0;
    for (int i = 0; i < g_nfiles; i++)
    {
        if (g_files[i].mtime < now - LOOKBACK_MS) { free(g_files[i].path); continue; }
        g_files[w++] = g_files[i];
    }
    g_nfiles = w;
    for (int i = 0; i < g_nfiles; i++)
    {
        s_cat(&s, "F\t");
        s_cat(&s, g_files[i].path);
        s_fmt(&s, "\t%I64d\t%I64d\t%d\t%I64u\t%d\n", g_files[i].offset, g_files[i].mtime, g_files[i].mine, g_files[i].pend, g_files[i].fast);
    }
    for (int i = 0; i < g_nthreads; i++) s_fmt(&s, "T\t%s\t%I64d\n", g_threads[i].id, g_threads[i].created);
    for (int i = 0; i < g_ncyc; i++)
    {
        Cyc *c = &g_cyc[i];
        if ((i64)c->reset * 1000 < now - LOOKBACK_MS) continue;
        s_fmt(&s, "Y\t%u\t%d\t%d\t%I64d\t%.17g\t%.17g\t%I64d\t%I64d\t%g\t%g\t%u\n", c->reset, c->votes, c->team, c->at, c->used, c->win, c->first, c->burst.at, c->burst.used, c->burst.win, c->burst.reset);
    }
    if (g_team) s_fmt(&s, "Z\t%u\n", g_team);
    climb_save(&s, now);
    write_in(g_store, L"state.tsv", s.p, s.n);
    s_free(&s);
    write_in(g_store, L"rec3.bin", (const char *)g_recs, sizeof(Rec) * g_nrecs);
}

static int wanted(const char *data, size_t len)
{
    if (len > 160) len = 160;
    if (g_backfill) return contains(data, len, "\"type\":\"token_count\"");
    return contains(data, len, "\"type\":\"token_usage_record\"") || contains(data, len, "\"type\":\"token_count\"") || contains(data, len, "\"type\":\"session_meta\"") || contains(data, len, "\"type\":\"thread_settings_applied\"");
}

static int handle_line(const char *s, size_t n, FileState *st)
{
    size_t head = n < 160 ? n : 160;
    if (contains(s, head, "\"type\":\"session_meta\""))
    {
        char acc[64];
        if (field(s, "creator_account_id", acc, sizeof acc)) st->mine = strcmp(acc, g_account) == 0 ? 1 : 2;
        char tid[64];
        if (field(s, "id", tid, sizeof tid) && tid[0])
        {
            int t = thread_index(tid);
            if (!g_threads[t].created) g_threads[t].created = parse_ts(s);
        }
        return 0;
    }
    if (contains(s, head, "\"type\":\"thread_settings_applied\""))
    {
        char tier[32];
        if (field(s, "service_tier", tier, sizeof tier)) st->fast = strcmp(tier, "priority") == 0 || strcmp(tier, "fast") == 0;
        return 0;
    }
    if (contains(s, head, "\"type\":\"token_usage_record\""))
    {
        char id[128], tid[64], model[64];
        const char *end, *u = block(s, "usage", &end);
        if (!field(s, "response_id", id, sizeof id) || !id[0] || !u) return 0;
        field(s, "thread_id", tid, sizeof tid);
        field(s, "model", model, sizeof model);
        double in = number_in(u, end, "input_tokens"), cached = number_in(u, end, "cached_input_tokens"), out = number_in(u, end, "output_tokens"), ri, rc, ro;
        rates(model, &ri, &rc, &ro);
        float credits = (float)(((in - cached) * ri + cached * rc + out * ro) / 1e6 * (st->fast ? 2 : 1));
        u64 h = fnv64(id, strlen(id));
        st->pend = h;
        return rec_add(h, (unsigned)(parse_ts(s) / 1000), credits, (unsigned)thread_index(tid[0] ? tid : "-"), st->mine == 1 ? 1 : 0);
    }
    const char *pe = NULL, *se = NULL;
    const char *pri = block(s, "primary", &pe), *sec = block(s, "secondary", &se);
    double pw = pri ? number_in(pri, pe, "window_minutes") : 0, sw = sec ? number_in(sec, se, "window_minutes") : 0;
    const char *b = sw >= pw ? sec : pri, *be = sw >= pw ? se : pe;
    Rec *r = st->pend ? rec_find(st->pend) : NULL;
    st->pend = 0;
    if (!b || (sw >= pw ? sw : pw) < 1440) return 0;
    i64 at = parse_ts(s);
    double used = number_in(b, be, "used_percent"), win = number_in(b, be, "window_minutes"), resets = number_in(b, be, "resets_at");
    if (win <= 0 || resets <= 2) return 0;
    climb_note(resets, at, used);
    if (g_backfill) return 0;
    Cyc *c = cyc_find((unsigned)resets, 1);
    if (r) { r->reset = (unsigned)resets; if (st->mine == 1) c->votes++; }
    if (!c->first || at < c->first) c->first = at;
    if (at < c->at) return r != NULL;
    int changed = used != c->used || r;
    c->at = at;
    c->used = used;
    c->win = win;
    const char *o = b == sec ? pri : sec, *oe = b == sec ? pe : se;
    double span = b == sec ? pw : sw;
    memset(&c->burst, 0, sizeof c->burst);
    c->burst.at = at;
    if (o && span > 0 && span < 1440)
    {
        c->burst.used = number_in(o, oe, "used_percent");
        c->burst.win = span;
        c->burst.reset = (unsigned)number_in(o, oe, "resets_at");
    }
    return changed;
}

static i64 window_ms(void) { return (i64)(g_window_min * 60000.0); }

static i64 cycle_end_at(i64 now)
{
    i64 win = window_ms(), end = (i64)(g_resets * 1000.0);
    if (!g_has_rate || win <= 0 || end <= 0) return 0;
    if (end <= now) end += ((now - end) / win + 1) * win;
    return end;
}

static i64 seek_cutoff(i64 now)
{
    i64 end = cycle_end_at(now);
    return end ? end - 2 * window_ms() - DAY_MS : now - 15 * DAY_MS;
}

static i64 fill_cutoff(i64 now)
{
    i64 end = cycle_end_at(now), week = now - 7 * DAY_MS, start = end - window_ms();
    return end && start > week ? start : week;
}

static int first_line(HANDLE h, Str *line, i64 *pos)
{
    DWORD got;
    *pos = 0;
    s_clear(line);
    while (line->n < (16u << 20) && ReadFile(h, g_buf, sizeof g_buf, &got, NULL) && got > 0)
    {
        char *nl = (char *)memchr(g_buf, '\n', got);
        size_t take = nl ? (size_t)(nl - g_buf) : got;
        s_add(line, g_buf, take);
        *pos += take;
        if (nl) { (*pos)++; return 1; }
    }
    return 0;
}

static void peek_rate(const wchar_t *wp)
{
    HANDLE h = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    FileState tmp;
    memset(&tmp, 0, sizeof tmp);
    Str line = {0};
    i64 pos;
    LARGE_INTEGER size;
    if (first_line(h, &line, &pos) && GetFileSizeEx(h, &size))
    {
        handle_line(line.p, line.n, &tmp);
        {
            LARGE_INTEGER at;
            at.QuadPart = size.QuadPart - 262144 > pos ? size.QuadPart - 262144 : pos;
            SetFilePointerEx(h, at, NULL, FILE_BEGIN);
            Str tail = {0};
            DWORD got;
            while (ReadFile(h, g_buf, sizeof g_buf, &got, NULL) && got > 0) s_add(&tail, g_buf, got);
            char *p = tail.n ? tail.p : NULL;
            while (p && *p)
            {
                char *nl = strchr(p, '\n');
                if (!nl) break;
                *nl = 0;
                size_t n = nl - p;
                if (contains(p, n < 160 ? n : 160, "\"type\":\"token_count\"")) handle_line(p, n, &tmp);
                p = nl + 1;
            }
            s_free(&tail);
        }
    }
    s_free(&line);
    CloseHandle(h);
}

static i64 line_ts_after(HANDLE h, i64 pos, i64 hi, i64 *start)
{
    LARGE_INTEGER li;
    li.QuadPart = pos;
    if (!SetFilePointerEx(h, li, NULL, FILE_BEGIN)) return 0;
    char b[4097];
    DWORD got;
    while (pos < hi && ReadFile(h, b, 4096, &got, NULL) && got > 0)
    {
        char *nl = (char *)memchr(b, '\n', got);
        if (!nl) { pos += got; continue; }
        *start = pos + (nl - b) + 1;
        if (*start >= hi) return 0;
        li.QuadPart = *start;
        if (!SetFilePointerEx(h, li, NULL, FILE_BEGIN) || !ReadFile(h, b, 160, &got, NULL)) return 0;
        b[got] = 0;
        return parse_ts(b);
    }
    return 0;
}

static void seek_start(HANDLE h, FileState *st, i64 size)
{
    Str line = {0};
    i64 pos;
    int done = first_line(h, &line, &pos);
    if (done) handle_line(line.p, line.n, st);
    s_free(&line);
    if (!done) return;
    i64 cutoff = g_backfill ? fill_cutoff(now_ms()) : seek_cutoff(now_ms()), lo = pos, hi = size;
    while (hi - lo > 65536)
    {
        i64 mid = lo + (hi - lo) / 2, start = 0;
        i64 ts = line_ts_after(h, mid, hi, &start);
        if (ts && ts < cutoff) lo = start; else hi = mid;
    }
    st->offset = lo;
}

static int scan(FileState *st)
{
    wchar_t wp[PATH_CAP];
    if (!to_wide(st->path, wp, PATH_CAP)) return 0;
    HANDLE h = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size)) { CloseHandle(h); return 0; }
    if (st->offset > size.QuadPart) { st->offset = 0; st->mine = 0; }
    if (st->offset == 0 && size.QuadPart > BIG_FILE) seek_start(h, st, size.QuadPart);
    LARGE_INTEGER pos;
    pos.QuadPart = st->offset;
    SetFilePointerEx(h, pos, NULL, FILE_BEGIN);
    Str line = {0};
    int skip = 0, changed = 0;
    i64 at = st->offset;
    DWORD got;
    while (!fill_stopped() && ReadFile(h, g_buf, sizeof g_buf, &got, NULL) && got > 0)
    {
        DWORD start = 0;
        for (DWORD i = 0; i < got; i++)
        {
            if (g_buf[i] != '\n') continue;
            if (!skip)
            {
                s_add(&line, g_buf + start, i - start);
                if (line.n && wanted(line.p, line.n)) changed |= handle_line(line.p, line.n, st);
            }
            s_clear(&line);
            skip = 0;
            start = i + 1;
            st->offset = at + i + 1;
        }
        if (!skip && start < got)
        {
            s_add(&line, g_buf + start, got - start);
            if (line.n >= 160 && !wanted(line.p, 160)) { skip = 1; s_clear(&line); }
        }
        at += got;
    }
    s_free(&line);
    CloseHandle(h);
    return changed;
}

static int stat_file(const wchar_t *wp, i64 *size, i64 *mtime)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(wp, GetFileExInfoStandard, &a)) return 0;
    *size = ((i64)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    *mtime = ft_ms(a.ftLastWriteTime);
    return 1;
}

static int process_file(const char *path, i64 size, i64 mtime)
{
    FileState *st = file_find(path);
    if (!st)
    {
        if (mtime < seek_cutoff(now_ms())) return 0;
        st = file_add(path, 0, mtime, 0);
    }
    st->mtime = mtime;
    if (st->offset == size) return 0;
    return scan(st);
}

typedef DWORD(WINAPI *GetFinalPathNameByHandleW_t)(HANDLE, LPWSTR, DWORD, DWORD);
typedef struct { wchar_t path[PATH_CAP]; int live, own; } Dir;
static Dir g_dirs[16];
static int g_ndirs, g_prepass;

static void add_dir(const wchar_t *root, const wchar_t *name, int live)
{
    static GetFinalPathNameByHandleW_t final_path;
    if (!final_path) final_path = (GetFinalPathNameByHandleW_t)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetFinalPathNameByHandleW");
    wchar_t d[PATH_CAP], fin[PATH_CAP];
    if (lstrlenW(root) + lstrlenW(name) + 2 >= PATH_CAP) return;
    wpath(d, root, name);
    HANDLE h = CreateFileW(d, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD n = final_path ? final_path(h, fin, PATH_CAP, 0) : 0;
    CloseHandle(h);
    const wchar_t *p = d;
    if (n && n < PATH_CAP)
    {
        p = fin;
        if (wcsncmp(p, L"\\\\?\\UNC\\", 8) != 0 && wcsncmp(p, L"\\\\?\\", 4) == 0) p += 4;
    }
    if (lstrlenW(p) >= PATH_CAP - 300) return;
    for (int i = 0; i < g_ndirs; i++)
        if (lstrcmpiW(g_dirs[i].path, p) == 0) return;
    if (g_ndirs == 16) return;
    lstrcpyW(g_dirs[g_ndirs].path, p);
    g_dirs[g_ndirs].own = 0;
    g_dirs[g_ndirs++].live = live;
}

static void add_root(const wchar_t *root)
{
    add_dir(root, L"sessions", 1);
    add_dir(root, L"archived_sessions", 0);
}

static void collect_roots(void);

#include "accounts.h"

static void add_homes(const wchar_t *base, const wchar_t *tail, int own)
{
    wchar_t p[PATH_CAP], pattern[PATH_CAP];
    WIN32_FIND_DATAW fd;
    wpath(pattern, base, L"*");
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        wpath(p, base, fd.cFileName);
        lstrcatW(p, tail);
        if (!own) { add_root(p); continue; }
        int n = g_ndirs;
        add_dir(p, L"sessions", 0);
        if (g_ndirs > n) g_dirs[n].own = 1;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void collect_roots(void)
{
    wchar_t v[PATH_CAP], p[PATH_CAP];
    g_ndirs = 0;
    if (GetEnvironmentVariableW(L"CODEX_HOME", v, PATH_CAP)) add_root(v);
    if (GetEnvironmentVariableW(L"USERPROFILE", v, PATH_CAP)) { wpath(p, v, L".codex"); add_root(p); }
    if (GetEnvironmentVariableW(L"APPDATA", v, PATH_CAP)) { wpath(p, v, L"orca\\codex-accounts"); add_homes(p, L"\\home", 0); }
    wpath(p, g_data, CODEX_HOMES);
    add_homes(p, L"", 1);
}

static int walk(const wchar_t *dir, i64 cutoff)
{
    wchar_t pattern[PATH_CAP];
    int dl = lstrlenW(dir);
    if (dl + 3 >= PATH_CAP) return 0;
    wpath(pattern, dir, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int changed = 0;
    do
    {
        const wchar_t *n = fd.cFileName;
        if (n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0))) continue;
        int nl = lstrlenW(n);
        if (dl + nl + 2 >= PATH_CAP) continue;
        wchar_t full[PATH_CAP];
        wpath(full, dir, n);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { changed |= walk(full, cutoff); continue; }
        if (nl <= 6 || lstrcmpiW(n + nl - 6, L".jsonl") != 0) continue;
        if (g_prepass) { if (ft_ms(fd.ftLastWriteTime) >= cutoff) peek_rate(full); continue; }
        char path[PATH_CAP];
        if (!to_utf8(full, path, PATH_CAP)) continue;
        if (g_backfill)
        {
            FileState once = {0};
            once.path = path;
            if (ft_ms(fd.ftLastWriteTime) >= cutoff) scan(&once);
            continue;
        }
        if (ft_ms(fd.ftLastWriteTime) < cutoff && !file_find(path)) continue;
        i64 size, mtime;
        if (stat_file(full, &size, &mtime)) changed |= process_file(path, size, mtime);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return changed;
}

static int full_walk(void)
{
    int changed = 0;
    if (!g_ncyc)
    {
        g_prepass = 1;
        for (int i = 0; i < g_ndirs; i++) walk(g_dirs[i].path, now_ms() - 8 * DAY_MS);
        g_prepass = 0;
    }
    i64 cutoff = seek_cutoff(now_ms());
    for (int i = 0; i < g_ndirs; i++) changed |= walk(g_dirs[i].path, cutoff);
    return changed;
}

static void climb_fill(HANDLE stop)
{
    g_fill_stop = stop;
    g_backfill = 1;
    for (int i = 0; i < g_ndirs; i++) walk(g_dirs[i].path, fill_cutoff(now_ms()));
    g_climb_full = !fill_stopped();
    g_backfill = 0;
}

typedef struct { HANDLE dir, ev; OVERLAPPED ov; int settings; wchar_t path[PATH_CAP]; DWORD buf[4096]; } Watch;
static Watch *g_watch[9];
static int g_nwatch, g_settings_hit;

static int arm(Watch *w)
{
    ResetEvent(w->ev);
    memset(&w->ov, 0, sizeof w->ov);
    w->ov.hEvent = w->ev;
    return ReadDirectoryChangesW(w->dir, w->buf, sizeof w->buf, !w->settings, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE, NULL, &w->ov, NULL);
}

static void drop_watch(int i)
{
    Watch *w = g_watch[i];
    DWORD bytes;
    CancelIo(w->dir);
    GetOverlappedResult(w->dir, &w->ov, &bytes, TRUE);
    CloseHandle(w->dir);
    CloseHandle(w->ev);
    free(w);
    memmove(&g_watch[i], &g_watch[i + 1], sizeof(Watch *) * (g_nwatch - i - 1));
    g_nwatch--;
}

static void add_watch(const wchar_t *d, int settings)
{
    for (int j = 0; j < g_nwatch; j++)
        if (lstrcmpiW(g_watch[j]->path, d) == 0) return;
    if (g_nwatch >= 9) return;
    HANDLE h = CreateFileW(d, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    Watch *w = (Watch *)calloc(1, sizeof(Watch));
    w->dir = h;
    w->ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    w->settings = settings;
    lstrcpyW(w->path, d);
    if (!w->ev || !arm(w)) { CloseHandle(h); if (w->ev) CloseHandle(w->ev); free(w); return; }
    g_watch[g_nwatch++] = w;
}

static void setup_watches(void)
{
    add_watch(g_app, 1);
    for (int i = 0; i < g_ndirs; i++)
        if (g_dirs[i].live) add_watch(g_dirs[i].path, 0);
}

static char **g_pend;
static int g_npend, g_cappend, g_need_walk;

static void pend_add(const char *p)
{
    for (int i = 0; i < g_npend; i++)
        if (_stricmp(g_pend[i], p) == 0) return;
    if (g_npend == g_cappend)
    {
        g_cappend = g_cappend ? g_cappend * 2 : 16;
        g_pend = (char **)realloc(g_pend, sizeof(char *) * g_cappend);
    }
    g_pend[g_npend++] = _strdup(p);
}

static int collect(Watch *w)
{
    DWORD bytes = 0;
    if (!GetOverlappedResult(w->dir, &w->ov, &bytes, FALSE))
    {
        if (GetLastError() != ERROR_NOTIFY_ENUM_DIR) return 0;
        bytes = 0;
    }
    if (!bytes)
    {
        if (w->settings) g_settings_hit = 1;
        else g_need_walk = 1;
    }
    else
    {
        FILE_NOTIFY_INFORMATION *fi = (FILE_NOTIFY_INFORMATION *)w->buf;
        int base = lstrlenW(w->path), slen = lstrlenW(SETTINGS_FILE);
        for (;;)
        {
            int len = (int)(fi->FileNameLength / sizeof(WCHAR));
            if (w->settings)
            {
                if (len == slen && _wcsnicmp(fi->FileName, SETTINGS_FILE, slen) == 0) g_settings_hit = 1;
            }
            else if (len > 6 && base + len + 2 < PATH_CAP && _wcsnicmp(fi->FileName + len - 6, L".jsonl", 6) == 0 && fi->Action != FILE_ACTION_REMOVED && fi->Action != FILE_ACTION_RENAMED_OLD_NAME)
            {
                wchar_t full[PATH_CAP];
                char path[PATH_CAP];
                lstrcpyW(full, w->path);
                full[base] = L'\\';
                memcpy(full + base + 1, fi->FileName, len * sizeof(WCHAR));
                full[base + 1 + len] = 0;
                if (to_utf8(full, path, PATH_CAP)) pend_add(path);
            }
            if (!fi->NextEntryOffset) break;
            fi = (FILE_NOTIFY_INFORMATION *)((char *)fi + fi->NextEntryOffset);
        }
    }
    return arm(w);
}

static int scan_pending(void)
{
    int changed = 0;
    if (g_need_walk) { g_need_walk = 0; changed |= full_walk(); }
    for (int i = 0; i < g_npend; i++)
    {
        wchar_t wp[PATH_CAP];
        i64 size, mtime;
        if (to_wide(g_pend[i], wp, PATH_CAP) && stat_file(wp, &size, &mtime)) changed |= process_file(g_pend[i], size, mtime);
        free(g_pend[i]);
    }
    g_npend = 0;
    return changed;
}

static void load_team_srv(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, L"server.tsv");
    if (read_file(path, &s))
    {
        char *z = strstr(s.p, "\nZ\t"), *b = strstr(s.p, "\nB\t"), *f[6];
        if (b) sscanf(b, "\nB\t%I64d\t%lf\t%lf\t%u", &g_srv_burst.at, &g_srv_burst.used, &g_srv_burst.win, &g_srv_burst.reset);
        if (z && split(z + 1, f, 6) >= 5)
        {
            char *nl = strchr(f[4], '\n');
            if (nl) *nl = 0;
            g_srv_team = (unsigned)strtoul(f[1], NULL, 10);
            g_srv_team_at = _atoi64(f[2]);
            g_srv_used = strtod(f[3], NULL);
            g_srv_win = strtod(f[4], NULL);
        }
    }
    s_free(&s);
}

static int write_payload(i64 now)
{
    load_team_srv();
    choose_team(now);
    i64 end = solo() && !g_srv_team ? 0 : cycle_end_at(now);
    if (!end)
    {
        save_state(now, now - LOOKBACK_MS);
        log_to(L"watch.log", "no rate data for this account yet");
        return 0;
    }
    i64 win = window_ms(), start = end - win;
    double units = 0;
    int responses = 0;
    for (int i = 0; i < g_nrecs; i++)
    {
        i64 ms = (i64)g_recs[i].sec * 1000;
        if (ms < start || ms >= end || !rec_team(&g_recs[i])) continue;
        units += g_recs[i].units;
        responses++;
    }
    int fresh = g_rate_at >= start;
    Str p = {0};
    s_cat(&p, "{\"v\":5,\"name\":");
    s_json(&p, g_name);
    s_cat(&p, ",\"device\":");
    s_json(&p, g_device);
    s_cat(&p, ",\"mid\":");
    s_json(&p, g_mid);
    s_fmt(&p, ",\"cycleEnd\":%I64d,\"window\":%I64d,\"units\":%.0f,\"responses\":%d,\"updated\":%I64d,\"weekly\":%g,\"weeklyAt\":%I64d",
          end, win, units, responses, now, fresh ? g_weekly : 0.0, fresh ? g_rate_at : start);
    s_cat(&p, "}");
    int ok = write_in(g_store, L"payload.json", p.p, p.n);
    s_free(&p);
    save_state(now, start - win - DAY_MS);
    char msg[128];
    _snprintf(msg, sizeof msg - 1, "payload units=%.0f responses=%d files=%d records=%d", units, responses, g_nfiles, g_nrecs);
    msg[sizeof msg - 1] = 0;
    log_to(L"watch.log", msg);
    return ok;
}

static HANDLE spawn(const wchar_t *args, DWORD flags)
{
    wchar_t exe[PATH_CAP], cmd[PATH_CAP + 64];
    if (!GetModuleFileNameW(NULL, exe, PATH_CAP)) return NULL;
    lstrcpyW(cmd, L"\"");
    lstrcatW(cmd, exe);
    lstrcatW(cmd, L"\" ");
    lstrcatW(cmd, args);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, flags, NULL, g_app, &si, &pi)) return NULL;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static void request_push(i64 *due, i64 last, i64 now)
{
    i64 t = last + PUSH_GAP_MS;
    if (t < now) t = now;
    if (!*due || *due > t) *due = t;
}

static SOCKET update_listen(HANDLE ev);
static i64 sky_homes(i64 base);
static void update_accept(SOCKET ls, HANDLE ev);

#define REFRESH_EVENT L"Local\\EbbmarkRefresh"
#define ASK_SERVER_EVENT L"Local\\EbbmarkAskServer"

static int relaunch(HANDLE mutex, SOCKET ls)
{
    if (ls != INVALID_SOCKET) closesocket(ls);
    CloseHandle(mutex);
    HANDLE next = spawn(L"--watch --fast", IDLE_PRIORITY_CLASS | DETACHED_PROCESS);
    if (next) CloseHandle(next);
    return 0;
}

static void update_recheck(void);

static int watch_main(int fast)
{
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\EbbmarkWatch");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    HANDLE quit = CreateEventW(NULL, TRUE, FALSE, L"Local\\EbbmarkQuit"), knock = WSACreateEvent();
    ResetEvent(quit);
    HANDLE refresh = CreateEventW(NULL, FALSE, FALSE, REFRESH_EVENT);
    SetEvent(CreateEventW(NULL, FALSE, FALSE, ASK_SERVER_EVENT));
    SOCKET ls = update_listen(knock);
    HANDLE tray = spawn(L"--tray", NORMAL_PRIORITY_CLASS | DETACHED_PROCESS);
    if (tray) CloseHandle(tray);
    if (!fast && GetTickCount() < 300000) Sleep(90000);
    for (load_config(); !g_account[0]; load_config())
    {
        HANDLE hs[] = {quit, refresh, knock};
        SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
        DWORD r = WaitForMultipleObjects(ls != INVALID_SOCKET ? 3 : 2, hs, FALSE, INFINITE);
        if (r == WAIT_OBJECT_0) return 0;
        if (r == WAIT_OBJECT_0 + 2) update_accept(ls, knock);
    }
    char watched[sizeof g_account];
    lstrcpyA(watched, g_account);
    collect_roots();
    load_state();
    int first_run = !g_nfiles;
    if (!first_run) SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN);
    load_team_srv();
    choose_team(now_ms());
    update_recheck();
    setup_watches();
    full_walk();
    if (first_run) { g_climb_full = 1; SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN); }
    i64 now = now_ms(), push_due = now, scan_due = 0, walk_due = now + HOUR_MS, last_push = 0, rollover = 0, settings_due = 0, sky_due = now + SKY_POLL_MS, sky_seen = sky_homes(0);
    i64 jitter = (i64)(fnv64(g_mid, strlen(g_mid)) % 120000ULL);
    HANDLE child = NULL;
    for (;;)
    {
        if (push_due && !child && now >= push_due)
        {
            push_due = 0;
            if (write_payload(now) || solo())
            {
                child = spawn(L"--push", IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW);
                last_push = now;
                rollover = cycle_end_at(now);
                if (rollover) rollover += jitter;
                if (!child) push_due = now + RETRY_MS;
            }
        }
        if (!g_climb_full && last_push)
        {
            climb_fill(quit);
            now = now_ms();
            request_push(&push_due, last_push, now);
        }
        SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);

        i64 next = walk_due;
        if (sky_due < next) next = sky_due;
        if (scan_due && scan_due < next) next = scan_due;
        if (push_due && !child && push_due < next) next = push_due;
        if (rollover && rollover < next) next = rollover;
        if (settings_due && settings_due < next) next = settings_due;
        DWORD timeout = next <= now ? 0 : (DWORD)(next - now);
        HANDLE hs[16];
        int n = 0;
        for (int i = 0; i < g_nwatch; i++) hs[n++] = g_watch[i]->ev;
        int iquit = n;
        hs[n++] = quit;
        int irefresh = n;
        hs[n++] = refresh;
        int iknock = n;
        if (ls != INVALID_SOCKET) hs[n++] = knock; else iknock = -1;
        if (child) hs[n++] = child;
        DWORD r = WaitForMultipleObjects(n, hs, FALSE, timeout);
        now = now_ms();

        if (r < WAIT_OBJECT_0 + (DWORD)n)
        {
            int i = (int)(r - WAIT_OBJECT_0);
            if (i < g_nwatch)
            {
                int settings = g_watch[i]->settings;
                if (!collect(g_watch[i])) { drop_watch(i); if (!settings) g_need_walk = 1; }
                if (settings) { if (g_settings_hit) { g_settings_hit = 0; settings_due = now + 2000; } }
                else if (!scan_due) scan_due = now + SCAN_DELAY_MS;
            }
            else if (i == iquit) return 0;
            else if (i == irefresh)
            {
                load_config();
                if (strcmp(watched, g_account) != 0) return relaunch(mutex, ls);
                scan_due = 0;
                scan_pending();
                push_due = now - last_push < 5000 ? last_push + 5000 : now;
            }
            else if (i == iknock) update_accept(ls, knock);
            else
            {
                DWORD code = 1;
                GetExitCodeProcess(child, &code);
                CloseHandle(child);
                child = NULL;
                if (code && !push_due) push_due = now + RETRY_MS;
            }
        }
        if (scan_due && now >= scan_due)
        {
            scan_due = 0;
            if (scan_pending()) request_push(&push_due, last_push, now);
        }
        if (now >= walk_due)
        {
            walk_due = now + HOUR_MS;
            HANDLE others = solo() ? spawn(L"--others", IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW) : NULL;
            if (others) CloseHandle(others);
            collect_roots();
            setup_watches();
            int recent = 0;
            for (int i = 0; i < g_nrecs && !recent; i++) recent = (i64)g_recs[i].sec * 1000 >= now - 36 * HOUR_MS;
            if (full_walk() || recent) request_push(&push_due, last_push, now);
        }
        if (now >= sky_due)
        {
            i64 at = sky_homes(0);
            sky_due = now + SKY_POLL_MS;
            if (at > sky_seen) { sky_seen = at; request_push(&push_due, last_push, now); }
        }
        if (rollover && now >= rollover)
        {
            rollover = 0;
            if (!push_due) push_due = now;
        }
        if (settings_due && now >= settings_due)
        {
            char old_name[128], old_device[128];
            settings_due = 0;
            lstrcpyA(old_name, g_name);
            lstrcpyA(old_device, g_device);
            double old_alloc = g_alloc;
            load_config();
            if (strcmp(watched, g_account) != 0) return relaunch(mutex, ls);
            if (old_alloc != g_alloc || strcmp(old_name, g_name) != 0 || strcmp(old_device, g_device) != 0) push_due = now;
        }
    }
}

typedef HINTERNET(WINAPI *InternetOpenA_t)(LPCSTR, DWORD, LPCSTR, LPCSTR, DWORD);
typedef HINTERNET(WINAPI *InternetConnectA_t)(HINTERNET, LPCSTR, INTERNET_PORT, LPCSTR, LPCSTR, DWORD, DWORD, DWORD_PTR);
typedef HINTERNET(WINAPI *HttpOpenRequestA_t)(HINTERNET, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR *, DWORD, DWORD_PTR);
typedef BOOL(WINAPI *HttpSendRequestA_t)(HINTERNET, LPCSTR, DWORD, LPVOID, DWORD);
typedef BOOL(WINAPI *HttpQueryInfoA_t)(HINTERNET, DWORD, LPVOID, LPDWORD, LPDWORD);
typedef BOOL(WINAPI *InternetReadFile_t)(HINTERNET, LPVOID, DWORD, LPDWORD);
typedef BOOL(WINAPI *InternetCloseHandle_t)(HINTERNET);

static InternetOpenA_t pOpen;
static InternetConnectA_t pConnect;
static HttpOpenRequestA_t pOpenRequest;
static HttpSendRequestA_t pSend;
static HttpQueryInfoA_t pQuery;
static InternetReadFile_t pRead;
static InternetCloseHandle_t pClose;
static HINTERNET g_inet, g_conn;
static char g_host[128], g_base[384];

static int net_load(void)
{
    if (pOpen) return 1;
    HMODULE m = LoadLibraryW(L"wininet.dll");
    if (!m) return 0;
    pOpen = (InternetOpenA_t)GetProcAddress(m, "InternetOpenA");
    pConnect = (InternetConnectA_t)GetProcAddress(m, "InternetConnectA");
    pOpenRequest = (HttpOpenRequestA_t)GetProcAddress(m, "HttpOpenRequestA");
    pSend = (HttpSendRequestA_t)GetProcAddress(m, "HttpSendRequestA");
    pQuery = (HttpQueryInfoA_t)GetProcAddress(m, "HttpQueryInfoA");
    pRead = (InternetReadFile_t)GetProcAddress(m, "InternetReadFile");
    pClose = (InternetCloseHandle_t)GetProcAddress(m, "InternetCloseHandle");
    if (!pOpen || !pConnect || !pOpenRequest || !pSend || !pQuery || !pRead || !pClose) { pOpen = NULL; return 0; }
    return 1;
}

static int net_init(void)
{
    if (!net_load()) return 0;
    const char *p = strstr(g_hook, "://");
    p = p ? p + 3 : g_hook;
    const char *slash = strchr(p, '/');
    if (!slash || slash - p >= (int)sizeof g_host) return 0;
    lstrcpynA(g_host, p, (int)(slash - p + 1));
    lstrcpynA(g_base, slash, sizeof g_base);
    g_inet = pOpen("Ebbmark/1", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!g_inet) return 0;
    g_conn = pConnect(g_inet, g_host, INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    return g_conn != NULL;
}

static int g_http_tries = 4;

static int http_on(HINTERNET conn, const char *method, const char *path, const char *headers, const char *body, size_t blen, Str *out)
{
    Str tmp = {0};
    Str *o = out ? out : &tmp;
    DWORD status = 0;
    for (int attempt = 0; attempt < g_http_tries; attempt++)
    {
        HINTERNET req = pOpenRequest(conn, method, path, NULL, NULL, NULL,
                                     INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI | INTERNET_FLAG_KEEP_CONNECTION, 0);
        if (!req) break;
        BOOL ok = pSend(req, headers, headers ? (DWORD)-1L : 0, (LPVOID)body, (DWORD)blen);
        DWORD len = sizeof status;
        status = 0;
        if (ok) pQuery(req, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &len, NULL);
        s_clear(o);
        s_add(o, "", 0);
        DWORD got;
        while (ok && pRead(req, g_buf, sizeof g_buf, &got) && got > 0) s_add(o, g_buf, got);
        pClose(req);
        if (status != 429 || attempt + 1 == g_http_tries) break;
        double wait = j_get_num(o->p, "retry_after");
        Sleep((DWORD)((wait > 0 && wait < 30 ? wait : 2.0) * 1000) + 250);
    }
    s_free(&tmp);
    return (int)status;
}

static int http(const char *method, const char *suffix, const char *ctype, const char *body, size_t blen, Str *out)
{
    char path[512], headers[160] = "";
    _snprintf(path, sizeof path - 1, "%s%s", g_base, suffix);
    path[sizeof path - 1] = 0;
    if (g_in_thread && g_thread[0])
    {
        size_t n = strlen(path);
        _snprintf(path + n, sizeof path - 1 - n, "%cthread_id=%s", strchr(path, '?') ? '&' : '?', g_thread);
    }
    if (g_v2)
    {
        size_t n = strlen(path);
        _snprintf(path + n, sizeof path - 1 - n, "%cwith_components=true", strchr(path, '?') ? '&' : '?');
    }
    if (ctype) { _snprintf(headers, sizeof headers - 1, "Content-Type: %s\r\n", ctype); headers[sizeof headers - 1] = 0; }
    return http_on(g_conn, method, path, ctype ? headers : NULL, body, blen, out);
}

typedef struct { char id[48]; i64 base_at, at; double base, val; } Snap;
static Snap *g_snaps;
static int g_nsnaps;
static i64 g_srv_cycle, g_fetched, g_plan_at, g_plan_end, g_plan_start;
#define K_MIN 0.0001
#define K_MAX 1.0
#define K_PRO (1.0 / 300.0)
#define PLUS_SHARE 5
#define SETTLE_MS (12 * 3600000LL)
static double g_k, g_chat, g_bg, g_dive, g_sorted;
static int g_ask_server;

static Snap *snap_find(const char *id, int create)
{
    for (int i = 0; i < g_nsnaps; i++)
        if (strcmp(g_snaps[i].id, id) == 0) return &g_snaps[i];
    if (!create) return NULL;
    g_snaps = (Snap *)realloc(g_snaps, sizeof(Snap) * (g_nsnaps + 1));
    Snap *s = &g_snaps[g_nsnaps++];
    memset(s, 0, sizeof *s);
    lstrcpynA(s->id, id, sizeof s->id);
    return s;
}

static void load_server(i64 cs)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, L"server.tsv");
    if (read_file(path, &s))
    {
        char *line = s.p;
        while (line && *line)
        {
            char *next = strchr(line, '\n');
            if (next) *next++ = 0;
            char *f[8];
            int n = split(line, f, 8);
            if (line[0] == 'C' && n >= 4) { g_srv_cycle = _atoi64(f[1]); g_k = strtod(f[2], NULL); g_fetched = _atoi64(f[3]); }
            else if (line[0] == 'Z' && n >= 5) { g_srv_team = (unsigned)strtoul(f[1], NULL, 10); g_srv_team_at = _atoi64(f[2]); g_srv_used = strtod(f[3], NULL); g_srv_win = strtod(f[4], NULL); g_tickets = n >= 6 ? atoi(f[5]) : 0; g_srv_before_reset = n >= 7 ? _atoi64(f[6]) : 0; }
            else if (line[0] == 'P' && n >= 8) { g_plan_at = _atoi64(f[1]); g_plan_end = _atoi64(f[2]); g_plan_start = _atoi64(f[3]); g_chat = strtod(f[4], NULL); g_bg = strtod(f[5], NULL); g_dive = strtod(f[6], NULL); g_sorted = strtod(f[7], NULL); }
            else if (line[0] == 'P') g_fetched = 0;
            else if (line[0] == 'K' && n >= 5) climb_take(f, n);
            else if (line[0] == 'B' && n >= 5) burst_read(&g_srv_burst, f + 1);
            else if (line[0] == 'S' && n >= 6)
            {
                Snap *sn = snap_find(f[1], 1);
                sn->base_at = _atoi64(f[2]);
                sn->base = strtod(f[3], NULL);
                sn->at = _atoi64(f[4]);
                sn->val = strtod(f[5], NULL);
            }
            line = next;
        }
    }
    s_free(&s);
    if (g_srv_cycle && g_srv_cycle != cs)
        for (int i = 0; i < g_nsnaps; i++) { g_snaps[i].base_at = g_snaps[i].at; g_snaps[i].base = g_snaps[i].val; }
    g_srv_cycle = cs;
}

static int thread_active(int t, i64 cs)
{
    if (strlen(g_threads[t].id) < 16) return 0;
    for (int i = 0; i < g_nrecs; i++)
        if ((int)g_recs[i].tid == t && (i64)g_recs[i].sec * 1000 >= cs && rec_team(&g_recs[i])) return 1;
    return 0;
}

static void save_server(i64 cs)
{
    Str s = {0};
    s_fmt(&s, "C\t%I64d\t%.12g\t%I64d\n", g_srv_cycle, g_k, g_fetched);
    if (g_plan_at) s_fmt(&s, "P\t%I64d\t%I64d\t%I64d\t%.6f\t%.6f\t%.6f\t%.6f\n", g_plan_at, g_plan_end, g_plan_start, g_chat, g_bg, g_dive, g_sorted);
    if (g_srv_team) s_fmt(&s, "Z\t%u\t%I64d\t%.6f\t%.6f\t%d\t%I64d\n", g_srv_team, g_srv_team_at, g_srv_used, g_srv_win, g_tickets, g_srv_before_reset);
    if (g_srv_burst.at) s_fmt(&s, "B\t%I64d\t%g\t%g\t%u\n", g_srv_burst.at, g_srv_burst.used, g_srv_burst.win, g_srv_burst.reset);
    climb_save(&s, now_ms());
    for (int i = 0; i < g_nsnaps; i++)
    {
        Snap *sn = &g_snaps[i];
        int keep = sn->at >= cs - 2 * DAY_MS;
        for (int t = 0; t < g_nthreads && !keep; t++) keep = strcmp(g_threads[t].id, sn->id) == 0 && thread_active(t, cs);
        if (keep) s_fmt(&s, "S\t%s\t%I64d\t%.9f\t%I64d\t%.9f\n", sn->id, sn->base_at, sn->base, sn->at, sn->val);
    }
    write_in(g_store, L"server.tsv", s.p, s.n);
    s_free(&s);
}

static int take_token(int i, Str *token)
{
    Str raw = {0}, v = {0};
    const char *te, *tok = login_file(i, &raw) ? j_get_raw(raw.p, "tokens", &te) : NULL;
    int ok = tok && *tok == '{' && j_get_str(tok, "account_id", &v) && strcmp(v.p, g_account) == 0 && j_get_str(tok, "access_token", token) && token->n;
    s_free(&raw);
    s_free(&v);
    return ok;
}

static int load_token(Str *token, Str *account)
{
    wchar_t home[PATH_CAP];
    for (int i = 0; i < g_ndirs; i++)
    {
        if (!take_token(i, token)) continue;
        if (g_dirs[i].own && token_end(token->p) < now_ms() + DAY_MS && login_home(i, home))
        {
            codex_refresh(home);
            if (!take_token(i, token)) continue;
        }
        s_clear(account);
        s_cat(account, g_account);
        return 1;
    }
    return 0;
}

static int arr_next(const char **p, const char **elem)
{
    const char *q = j_ws(*p);
    if (*q == '[' || *q == ',') q = j_ws(q + 1);
    if (!*q || *q == ']') return 0;
    *elem = q;
    *p = j_skip(q);
    return 1;
}

static Plan g_plans[CYCLES_CAP];

static Plan *plan_near(Plan *list, int n, i64 start)
{
    Plan *best = NULL;
    for (int i = 0; i < n; i++)
        if (llabs(list[i].start - start) <= PLAN_TOL && (!best || llabs(list[i].start - start) < llabs(best->start - start))) best = &list[i];
    return best;
}

static int plans_read(void)
{
    Plan *list = g_plans;
    wchar_t path[PATH_CAP];
    Str s = {0};
    int n = 0;
    wpath(path, g_store, PLANS_FILE);
    if (!read_file(path, &s)) { s_free(&s); return has_data(path) ? -1 : 0; }
    for (char *line = s.p; line && *line && n < CYCLES_CAP;)
    {
        char *f[8], *next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (split(line, f, 8) >= 7)
        {
            Plan p = {_atoi64(f[0]), _atoi64(f[1]), _atoi64(f[2]), strtod(f[3], NULL), strtod(f[4], NULL), strtod(f[5], NULL), strtod(f[6], NULL)};
            if (p.start > 0) list[n++] = p;
        }
        line = next;
    }
    s_free(&s);
    return n;
}

static void plans_merge(const Plan *fresh, int count)
{
    Plan *list = g_plans;
    int n = plans_read();
    Str s = {0};
    if (n < 0 || !count) return;
    for (int i = 0; i < count; i++)
    {
        Plan *old = plan_near(list, n, fresh[i].start);
        if (old) { if (fresh[i].at >= old->at) *old = fresh[i]; continue; }
        if (n == CYCLES_CAP)
        {
            int first = 0;
            for (int k = 1; k < n; k++) if (list[k].start < list[first].start) first = k;
            if (list[first].start < fresh[i].start) list[first] = fresh[i];
        }
        else list[n++] = fresh[i];
    }
    for (int i = 0; i < n; i++) s_fmt(&s, "%I64d\t%I64d\t%I64d\t%.4f\t%.4f\t%.4f\t%.4f\n", list[i].start, list[i].end, list[i].at, list[i].chat, list[i].dive, list[i].bg, list[i].sorted);
    write_in(g_store, PLANS_FILE, s.p, s.n);
    s_free(&s);
}

static int on_pc(const char *source)
{
    return strcmp(source, "user") == 0 || strcmp(source, "subagent") == 0 || strncmp(source, "agent_", 6) == 0 || strcmp(source, "chatgpt_handoff") == 0;
}

static int plan_in_week(i64 start, i64 cs) { return start >= cs - HOUR_MS; }

static void parse_plan(const char *body, i64 cs, i64 window)
{
    const char *pe, *periods = j_get_raw(body, "periods", &pe), *it = periods, *e;
    if (!periods || *periods != '[') return;
    Str v = {0}, key = {0};
    i64 best = 0;
    Plan found[PLANS_ONCE];
    int count = 0;
    i64 at = j_get_str(body, "data_as_of", &v) ? parse_iso(v.p) : 0, covered = j_get_str(body, "coverage_start", &v) ? parse_iso(v.p) : 0;
    while (arr_next(&it, &e))
    {
        double chat = 0, bg = 0, dive = 0;
        if ((i64)(j_get_num(e, "window_minutes") * 60000.0) != window) continue;
        if (!j_get_str(e, "ends_at", &v)) continue;
        i64 end = parse_iso(v.p);
        if (!j_get_str(e, "starts_at", &v)) continue;
        i64 from = parse_iso(v.p);
        double sorted = j_get_num(e, "used_basis_points") / 100.0;
        const char *be, *bd = j_get_raw(e, "breakdowns", &be), *bi = bd, *b;
        while (bd && *bd == '[' && arr_next(&bi, &b))
        {
            if (!j_get_str(b, "dimension", &v)) continue;
            int surface = strcmp(v.p, "surface") == 0, source = strcmp(v.p, "thread_source") == 0;
            const char *re, *rows = j_get_raw(b, "rows", &re), *ri = rows, *r;
            if (!rows || *rows != '[') continue;
            while (arr_next(&ri, &r))
            {
                if (!j_get_str(r, "key", &key)) continue;
                double pct = j_get_num(r, "basis_points") / 100.0;
                if (surface && strncmp(key.p, "work_", 5) == 0) chat += pct;
                if (source && !on_pc(key.p) && strcmp(key.p, "unknown") != 0) bg += pct;
                if (source && strcmp(key.p, "skydive") == 0) dive += pct;
            }
        }
        if (at && from >= covered && bd && count < PLANS_ONCE)
        {
            Plan p = {from / 1000, end / 1000, at / 1000, chat, dive, bg - dive, sorted};
            found[count++] = p;
        }
        if (!at || !plan_in_week(from, cs) || end <= best) continue;
        best = end;
        g_plan_at = at;
        g_plan_end = end;
        g_plan_start = from;
        g_chat = chat;
        g_bg = bg;
        g_dive = dive;
        g_sorted = sorted;
    }
    plans_merge(found, count);
    s_free(&v);
    s_free(&key);
}

static double credits_between(int t, i64 a, i64 b);

static const char *server_sync(i64 cs, i64 window, i64 now)
{
    load_server(cs);
    int nact = 0, missing = 0, behind = 0;
    for (int t = 0; t < g_nthreads; t++)
    {
        if (!thread_active(t, cs)) continue;
        nact++;
        Snap *sn = snap_find(g_threads[t].id, 0);
        if (!sn || !sn->at) missing = 1;
        else if (credits_between(t, sn->at, now) > 0) behind = 1;
    }
    i64 since = now - g_fetched;
    int due = (g_ask_server && since >= 30000) || since >= 50 * 60000LL || (behind && since >= 15 * 60000LL) || (missing && since >= 5 * 60000LL) || (g_sky_last > g_fetched && since >= 10 * 60000LL);
    if (!due) return NULL;
    Str token = {0}, account = {0}, headers = {0}, body = {0}, out = {0}, v = {0};
    const char *err = NULL;
    if (!load_token(&token, &account)) { err = "no codex login for this account"; goto done; }
    if (!net_load()) { err = "network init failed"; goto done; }
    HINTERNET inet = pOpen("codex_cli_rs", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    HINTERNET conn = inet ? pConnect(inet, "chatgpt.com", INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0) : NULL;
    if (!conn) { err = "server connect failed"; if (inet) pClose(inet); goto done; }
    s_cat(&headers, "Authorization: Bearer ");
    s_cat(&headers, token.p);
    s_cat(&headers, "\r\nChatGPT-Account-Id: ");
    s_cat(&headers, account.p);
    s_cat(&headers, "\r\noriginator: codex_cli_rs\r\nContent-Type: application/json\r\n");
    g_fetched = now;
    if (nact)
    {
        s_cat(&body, "{\"threads\":[");
        int first = 1;
        for (int t = 0; t < g_nthreads; t++)
        {
            if (!thread_active(t, cs)) continue;
            s_cat(&body, first ? "{\"thread_id\":" : ",{\"thread_id\":");
            first = 0;
            s_json(&body, g_threads[t].id);
            if (g_threads[t].created)
            {
                char iso[40];
                iso_utc(g_threads[t].created, iso, sizeof iso);
                s_cat(&body, ",\"created_at\":");
                s_json(&body, iso);
            }
            s_cat(&body, ",\"descendant_thread_ids\":[]}");
        }
        s_cat(&body, "]}");
        int st = http_on(conn, "POST", "/backend-api/wham/usage/thread_usage/query_v2", headers.p, body.p, body.n, &out);
        if (st != 200) err = "thread usage query failed";
        else
        {
            i64 at = j_get_str(out.p, "data_as_of", &v) ? parse_iso(v.p) : 0;
            const char *te, *arr = j_get_raw(out.p, "threads", &te), *it = arr, *e;
            while (at && arr && *arr == '[' && arr_next(&it, &e))
            {
                if (!j_get_str(e, "thread_id", &v) || !v.n) continue;
                char id[48];
                lstrcpynA(id, v.p, sizeof id);
                if (j_get_str(e, "data_status", &v) && strcmp(v.p, "unavailable") == 0) continue;
                const char *ve, *val = j_get_raw(e, "weekly_limit_percent", &ve);
                if (!val || *val == 'n') continue;
                Snap *sn = snap_find(id, 1);
                double pct = strtod(val, NULL);
                sn->at = at;
                sn->val = pct;
            }
        }
    }
    int st = http_on(conn, "GET", "/backend-api/wham/usage/plan_limit_history?days=30", headers.p, NULL, 0, &out);
    if (st == 200) parse_plan(out.p, cs, window);
    else if (!err) err = "plan history query failed";
    st = http_on(conn, "GET", "/backend-api/wham/usage", headers.p, NULL, 0, &out);
    const char *rle, *rl = st == 200 ? j_get_raw(out.p, "rate_limit", &rle) : NULL, *pwe, *pw = rl ? j_get_raw(rl, "primary_window", &pwe) : NULL;
    const char *swe, *sw = rl ? j_get_raw(rl, "secondary_window", &swe) : NULL;
    if (sw && *sw == '{' && (!pw || *pw != '{' || j_get_num(sw, "limit_window_seconds") > j_get_num(pw, "limit_window_seconds")))
    {
        const char *other = pw;
        pw = sw;
        sw = other;
    }
    if (pw && *pw == '{')
    {
        double reset = j_get_num(pw, "reset_at"), secs = j_get_num(pw, "limit_window_seconds");
        if (reset > 0 && secs >= 86400)
        {
            if (g_srv_team && g_srv_used > 0 && reset > g_srv_team && !same_reset((unsigned)reset, g_srv_team)) g_srv_before_reset = g_srv_team_at;
            g_srv_team = (unsigned)reset;
            g_srv_team_at = now;
            g_srv_used = j_get_num(pw, "used_percent");
            g_srv_win = secs / 60.0;
            climb_note(reset, now, g_srv_used);
            memset(&g_srv_burst, 0, sizeof g_srv_burst);
            g_srv_burst.at = now;
            double span = sw && *sw == '{' ? j_get_num(sw, "limit_window_seconds") / 60.0 : 0;
            if (span > 0 && span < 1440)
            {
                g_srv_burst.used = j_get_num(sw, "used_percent");
                g_srv_burst.win = span;
                g_srv_burst.reset = (unsigned)j_get_num(sw, "reset_at");
            }
        }
    }
    const char *te, *tickets = st == 200 ? j_get_raw(out.p, "rate_limit_reset_credits", &te) : NULL;
    if (st == 200) g_tickets = tickets && *tickets == '{' ? (int)j_get_num(tickets, "available_count") : 0;
    if (st == 200 && g_k <= K_MIN && j_get_str(out.p, "plan_type", &v) && strcmp(v.p, "plus") == 0) g_k = K_PRO * PLUS_SHARE;
    pClose(conn);
    pClose(inet);
done:
    save_server(cs);
    s_free(&token);
    s_free(&account);
    s_free(&headers);
    s_free(&body);
    s_free(&out);
    s_free(&v);
    return err;
}

static double credits_between(int t, i64 a, i64 b)
{
    double s = 0;
    for (int i = 0; i < g_nrecs; i++)
    {
        i64 ms = (i64)g_recs[i].sec * 1000;
        if ((int)g_recs[i].tid == t && ms > a && ms <= b && rec_team(&g_recs[i])) s += g_recs[i].units;
    }
    return s;
}


static double usage_rate(void) { return g_k > K_MIN && g_k < K_MAX ? g_k : K_PRO; }

static void learn_rate(double val, double all, double old, double done_val, double done_all)
{
    double k = usage_rate();
    if (done_all >= 1000 || done_val >= 2) k = done_val / done_all;
    else if (all >= 1000 || val >= 2)
    {
        if (k < val / all) k = val / all;
        if (old >= 1000 && k > val / old) k = val / old;
    }
    else return;
    if (k > K_MIN && k < K_MAX) g_k = k;
}

static double *g_share;
static int g_nshare;

static void my_usage(i64 cs, i64 now, double *pct, double *est, i64 *asof)
{
    i64 win = window_ms();
    double sum_val = 0, sum_all = 0, sum_old = 0, done_val = 0, done_all = 0;
    *pct = *est = 0;
    *asof = 0;
    free(g_share);
    g_nshare = g_nthreads;
    g_share = (double *)calloc(g_nshare + 1, sizeof(double));
    for (int pass = 0; pass < 2; pass++)
    {
        double k = usage_rate();
        for (int t = 0; t < g_nthreads; t++)
        {
            if (!thread_active(t, cs)) continue;
            Snap *sn = snap_find(g_threads[t].id, 0);
            if (!sn || !sn->at)
            {
                if (pass) { double e = k * credits_between(t, cs, now); *pct += e; *est += e; g_share[t] = e; }
                continue;
            }
            i64 at = sn->at, from = at - win;
            double all = credits_between(t, from, at), mine = credits_between(t, from > cs ? from : cs, at), srv = 0, e = 0;
            double fresh = credits_between(t, at - SETTLE_MS, at);
            if (!pass)
            {
                if (all > 0) { sum_val += sn->val; sum_all += all; sum_old += all - fresh; }
                if (all > 0 && fresh <= 0) { done_val += sn->val; done_all += all; }
                continue;
            }
            if (all > 0)
            {
                double late = k * all - sn->val, most = k * fresh;
                if (late > most) late = most;
                if (late < 0) late = 0;
                double share = (sn->val + late) * mine / all;
                if (fresh > 0) e = late * credits_between(t, at - SETTLE_MS > cs ? at - SETTLE_MS : cs, at) / fresh;
                if (e > share) e = share;
                srv = share - e;
            }
            else if (g_threads[t].created >= cs) srv = sn->val;
            else e = k * mine;
            e += k * credits_between(t, at > cs ? at : cs, now);
            *pct += srv + e;
            *est += e;
            g_share[t] = srv + e;
            if (at > *asof) *asof = at;
        }
        if (!pass) learn_rate(sum_val, sum_all, sum_old, done_val, done_all);
    }
}

static int by_day(const void *a, const void *b) { return ((const Day *)b)->day - ((const Day *)a)->day; }

static int day_serial(int day) { return (int)days_from_civil(day / 10000, day / 100 % 100, day % 100); }

static int today_serial(void)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    return (int)days_from_civil(t.wYear, t.wMonth, t.wDay);
}

static int day_kept(int day)
{
    return today_serial() - day_serial(day) < DAYS_KEEP;
}

static void days_add(Str *p, int recount)
{
    static Day days[DAYS_CAP];
    wchar_t path[PATH_CAP];
    Str s = {0};
    int n = 0, had = 0;
    wpath(path, g_store, DAYS_FILE);
    int held = !(read_file(path, &s) && s.n) && has_data(path);
    if ((had = s.n > 0))
        for (char *line = s.p; line && *line && n < DAYS_KEEP; line = strchr(line, '\n'), line = line ? line + 1 : NULL)
        {
            Day d = {atoi(line), 0, 0, -1};
            char *at = line + strcspn(line, "\t\n");
            if (d.day <= 0 || *at != '\t' || !day_kept(d.day)) continue;
            d.was = strtod(at + 1, &at);
            if (*at == '\t') d.pct = strtod(at + 1, NULL);
            days[n++] = d;
        }
    for (int i = 0; i < g_nrecs; i++)
    {
        if (!rec_team(&g_recs[i])) continue;
        time_t sec = (time_t)g_recs[i].sec;
        struct tm *t = localtime(&sec);
        int day = t ? (t->tm_year + 1900) * 10000 + (t->tm_mon + 1) * 100 + t->tm_mday : 0, k = 0;
        while (k < n && days[k].day != day) k++;
        if (!day || k == DAYS_CAP || !day_kept(day)) continue;
        if (k == n) { days[n].day = day; days[n].was = days[n].now = days[n].pct = 0; n++; }
        days[k].now += g_recs[i].units;
    }
    qsort(days, n, sizeof(Day), by_day);
    if (n > DAYS_KEEP) n = DAYS_KEEP;
    s_clear(&s);
    s_cat(p, ",\"days\":[");
    for (int i = 0; i < n; i++)
    {
        Day *d = &days[i];
        double units = d->now > d->was ? d->now : d->was;
        if (recount && d->now > 0 && d->now >= d->was * 0.99 && d->pct > d->now * usage_rate() * 1.15) d->pct = -1;
        double pct = d->pct < 0 ? units * usage_rate() : d->pct + (units - d->was) * usage_rate();
        s_fmt(&s, "%d\t%.2f\t%.4f\n", d->day, units, pct);
        s_fmt(p, "%s[%d,%.0f,%.2f]", i ? "," : "", d->day, units, pct);
    }
    s_cat(p, "]");
    if (!held && (n || had)) write_in(g_store, DAYS_FILE, n ? s.p : "", s.n);
    s_free(&s);
}

static void hours_row(Str *p, const char *key, i64 from, int n)
{
    double v[HOURS_SHARE] = {0};
    for (int i = 0; i < g_nrecs; i++)
    {
        i64 k = (i64)g_recs[i].sec * 1000 / HOUR_MS - from;
        if (k >= 0 && k < n && rec_team(&g_recs[i])) v[k] += g_recs[i].units * usage_rate();
    }
    s_fmt(p, ",\"%s\":[%I64d", key, from);
    for (int i = 0; i < n; i++) s_fmt(p, v[i] >= 0.005 ? ",%.2f" : ",0", v[i]);
    s_cat(p, "]");
}

static void hours_add(Str *p, i64 now)
{
    i64 end = now / HOUR_MS + 1;
    hours_row(p, "hours", end - HOURS_KEEP, HOURS_KEEP);
    hours_row(p, "past", end - HOURS_SHARE, HOURS_SHARE - HOURS_KEEP);
}

static int by_start(const void *a, const void *b)
{
    i64 x = ((const Spent *)a)->start, y = ((const Spent *)b)->start;
    return x < y ? -1 : x > y;
}

static double units_in(i64 a, i64 b)
{
    double v = 0;
    for (int i = 0; i < g_nrecs; i++)
        if ((i64)g_recs[i].sec >= a && (i64)g_recs[i].sec < b && rec_team(&g_recs[i])) v += g_recs[i].units;
    return v;
}

static int spent_load(Spent *c, i64 oldest)
{
    Str s = {0};
    int n = 0;
    wchar_t path[PATH_CAP];
    wpath(path, g_store, CYCLES_FILE);
    if (!read_file(path, &s) || !s.n)
    {
        s_free(&s);
        return has_data(path) ? -1 : 0;
    }
    for (char *line = s.p; line && *line && n < CYCLES_CAP;)
    {
        char *nl = strchr(line, '\n'), *f[8];
        if (nl) *nl = 0;
        if (split(line, f, 8) >= 6 && _atoi64(f[0]) > oldest && atoi(f[1]) > 0)
        {
            Spent t = {_atoi64(f[0]), atoi(f[1]), strtod(f[2], NULL), strtod(f[3], NULL), strtod(f[4], NULL), strtod(f[5], NULL)};
            c[n++] = t;
        }
        line = nl ? nl + 1 : NULL;
    }
    s_free(&s);
    return n;
}

static void cycles_add(Str *p, i64 cs, double pct, i64 now)
{
    static Spent c[CYCLES_CAP + 32];
    i64 oldest = now / 1000 - (i64)(DAYS_KEEP + 7) * 86400;
    int n = spent_load(c, oldest), held = n < 0;
    if (held) n = 0;
    for (int i = 0; i < g_ncyc; i++)
    {
        const Cyc *g = &g_cyc[i];
        i64 start = (i64)g->reset - (i64)(g->win * 60);
        int k = 0;
        if (!g->team || g->win <= 0 || start <= oldest || start > now / 1000) continue;
        while (k < n && llabs(c[k].start - start) > RESET_TOL) k++;
        if (k == n)
        {
            memset(&c[n], 0, sizeof c[n]);
            c[n].start = start;
            c[n++].win = (int)g->win;
        }
        if (g->used > c[k].used) c[k].used = g->used;
    }
    qsort(c, n, sizeof(Spent), by_start);
    for (int i = 0; i < n; i++)
    {
        i64 end = c[i].start + (i64)c[i].win * 60, hour = (c[i].start / 3600 + 1) * 3600;
        if (i + 1 < n && c[i + 1].start < end) end = c[i + 1].start;
        double units = units_in(c[i].start, end);
        int live = llabs(c[i].start - cs / 1000) <= RESET_TOL;
        if (units > 0 && units >= c[i].units) c[i].head = units_in(c[i].start, hour < end ? hour : end) * usage_rate();
        if (live) c[i].pct = pct;
        else if (units > c[i].units + 0.5) c[i].pct += (units - c[i].units) * usage_rate();
        if (live || units > c[i].units) c[i].units = units;
    }
    Str s = {0};
    s_cat(p, ",\"cycles\":[");
    for (int i = n > CYCLES_CAP ? n - CYCLES_CAP : 0, first = 1; i < n; i++, first = 0)
    {
        s_fmt(&s, "%I64d\t%d\t%g\t%.2f\t%.4f\t%.4f\n", c[i].start, c[i].win, c[i].used, c[i].units, c[i].pct, c[i].head);
        s_fmt(p, "%s[%I64d,%d,%g,%.2f,%.2f]", first ? "" : ",", c[i].start, c[i].win, c[i].used, c[i].pct, c[i].head);
    }
    s_cat(p, "]");
    if (!held && n) write_in(g_store, CYCLES_FILE, s.p, s.n);
    s_free(&s);
}

#include "sessions.h"
#include "skydive.h"

static void json_content(Str *body, const char *content)
{
    s_clear(body);
    s_cat(body, "{\"content\":");
    s_json(body, content);
    s_cat(body, "}");
}

static int upsert(char *id, size_t cap, const char *ctype, const Str *body)
{
    Str out = {0}, v = {0};
    char suffix[128] = "";
    int st = 0, replace = 0;
    if (id[0])
    {
        _snprintf(suffix, sizeof suffix - 1, "/messages/%s", id);
        suffix[sizeof suffix - 1] = 0;
        st = http("PATCH", suffix, ctype, body->p, body->n, NULL);
        replace = g_v2 && st == 400;
        if (st != 404 && !replace) goto done;
    }
    st = http("POST", "?wait=true", ctype, body->p, body->n, &out);
    if (st == 200 && j_get_str(out.p, "id", &v) && v.n)
    {
        lstrcpynA(id, v.p, (int)cap);
        if (replace) http("DELETE", suffix, NULL, NULL, 0, NULL);
    }
    else if (st == 200) st = 0;
done:
    s_free(&out);
    s_free(&v);
    return st == 200;
}

static int get_content(const char *id, Str *content)
{
    char suffix[128];
    _snprintf(suffix, sizeof suffix - 1, "/messages/%s", id);
    suffix[sizeof suffix - 1] = 0;
    Str out = {0};
    int st = http("GET", suffix, NULL, NULL, 0, &out);
    if (st == 404 && g_in_thread && g_thread[0])
    {
        g_in_thread = 0;
        st = http("GET", suffix, NULL, NULL, 0, &out);
        g_in_thread = 1;
    }
    int r = st == 200 && j_get_str(out.p, "content", content) ? 1 : (st == 404 ? 0 : -1);
    s_free(&out);
    return r;
}

static const char *code_block(const char *content, const char **end)
{
    const char *a = strstr(content, "```json\n");
    if (!a) return NULL;
    a += 8;
    *end = strstr(a, "\n```");
    return *end ? a : NULL;
}

#define MAX_DEV 64

typedef struct { char label[64]; double units, used; } Dev;
typedef struct { char name[128]; double units, used, est, alloc, burst, dive, wait; i64 updated; Dev dev[MAX_DEV]; int ndev, has_alloc, dive_sec, wait_sec; DWORD color; } Person;
typedef struct { char key[256]; char id[64]; } Member;
typedef struct { double weekly, chat, bg, dive, sorted; i64 weekly_at, plan_at, tickets_at; int tickets; Burst burst; } Acc;

static void tints_take(const char *obj, const char *owner);

static void add_member(Person **pp, int *np, const char *obj, i64 cycle_end, Acc *acc)
{
    Str name = {0}, dev = {0};
    if (!j_get_str(obj, "name", &name) || !name.n) { s_free(&name); return; }
    if (!j_get_str(obj, "device", &dev) || !dev.n) j_get_str(obj, "pc", &dev);
    i64 ce = (i64)j_get_num(obj, "cycleEnd");
    int current = ce - cycle_end <= 600000 && cycle_end - ce <= 600000;
    double units = current ? j_get_num(obj, "units") : 0, used = current ? j_get_num(obj, "pct") : 0, est = current ? j_get_num(obj, "est") : 0;
    i64 updated = (i64)j_get_num(obj, "updated");
    int k = 0;
    while (k < *np && _stricmp((*pp)[k].name, name.p) != 0) k++;
    if (k == *np)
    {
        *pp = (Person *)realloc(*pp, sizeof(Person) * (*np + 1));
        memset(&(*pp)[k], 0, sizeof(Person));
        lstrcpynA((*pp)[k].name, name.p, sizeof (*pp)[k].name);
        (*np)++;
    }
    Person *p = &(*pp)[k];
    p->units += units;
    p->used += used;
    p->est += est;
    const char *ae, *ar = j_get_raw(obj, "alloc", &ae);
    if (ar && updated >= p->updated) { p->has_alloc = 1; p->alloc = strtod(ar, NULL); }
    if (updated > p->updated) p->updated = updated;
    tints_take(obj, p->name);
    char label[64];
    lstrcpynA(label, dev.n ? dev.p : "?", sizeof label);
    int d = 0;
    while (d < p->ndev && strcmp(p->dev[d].label, label) != 0) d++;
    if (d == p->ndev && d < MAX_DEV) { lstrcpyA(p->dev[d].label, label); p->ndev++; }
    if (d < MAX_DEV) { p->dev[d].units += units; p->dev[d].used += used; }
    if (current)
    {
        i64 at = (i64)j_get_num(obj, "weeklyAt"), plan = (i64)j_get_num(obj, "planAt");
        if (at > acc->weekly_at) { acc->weekly_at = at; acc->weekly = j_get_num(obj, "weekly"); }
        const char *se, *sorted = j_get_raw(obj, "sorted", &se);
        if (plan >= ce - (i64)j_get_num(obj, "window") && (plan > acc->plan_at || (plan == acc->plan_at && sorted && acc->sorted < 0)))
        {
            acc->plan_at = plan;
            acc->chat = j_get_num(obj, "chat");
            acc->bg = j_get_num(obj, "bg");
            acc->dive = j_get_num(obj, "dive");
            acc->sorted = sorted ? strtod(sorted, NULL) : -1;
        }
        const char *be, *burst = j_get_raw(obj, "burst", &be), *it = burst, *e;
        double b[4] = {0};
        for (int i = 0; burst && *burst == '[' && i < 4 && arr_next(&it, &e); i++) b[i] = strtod(e, NULL);
        if (b[0] > acc->burst.at && b[1] >= 0 && b[1] <= 1000 && b[2] >= 0 && b[2] < 1440 && b[3] >= 0 && b[3] < 4e9)
        {
            Burst got = {(i64)b[0], b[1], b[2], (unsigned)b[3]};
            acc->burst = got;
        }
        i64 ticket = (i64)j_get_num(obj, "ticketsAt");
        if (ticket > acc->tickets_at) { acc->tickets_at = ticket; acc->tickets = (int)j_get_num(obj, "tickets"); }
    }
    s_free(&name);
    s_free(&dev);
}

typedef struct { float X, Y, Width, Height; } RectF_;
typedef struct { UINT32 version; void *callback; BOOL noThread, noCodecs; } GdipInput;

#define GDIP_FUNCS(X) \
    X(GdiplusStartup, (ULONG_PTR *, const GdipInput *, void *)) \
    X(GdipCreateBitmapFromScan0, (INT, INT, INT, INT, BYTE *, void **)) \
    X(GdipGetImageGraphicsContext, (void *, void **)) \
    X(GdipSetSmoothingMode, (void *, INT)) \
    X(GdipSetTextRenderingHint, (void *, INT)) \
    X(GdipScaleWorldTransform, (void *, float, float, INT)) \
    X(GdipTranslateWorldTransform, (void *, float, float, INT)) \
    X(GdipRotateWorldTransform, (void *, float, INT)) \
    X(GdipGraphicsClear, (void *, DWORD)) \
    X(GdipCreateSolidFill, (DWORD, void **)) \
    X(GdipSetSolidFillColor, (void *, DWORD)) \
    X(GdipCreatePath, (INT, void **)) \
    X(GdipResetPath, (void *)) \
    X(GdipAddPathString, (void *, const WCHAR *, INT, const void *, INT, float, const RectF_ *, const void *)) \
    X(GdipAddPathArc, (void *, float, float, float, float, float, float)) \
    X(GdipAddPathBezier, (void *, float, float, float, float, float, float, float, float)) \
    X(GdipAddPathLine, (void *, float, float, float, float)) \
    X(GdipClosePathFigure, (void *)) \
    X(GdipDrawPath, (void *, void *, void *)) \
    X(GdipFillPath, (void *, void *, void *)) \
    X(GdipFillRectangle, (void *, void *, float, float, float, float)) \
    X(GdipSetClipPath, (void *, void *, INT)) \
    X(GdipResetClip, (void *)) \
    X(GdipCreatePen1, (DWORD, float, INT, void **)) \
    X(GdipSetPenDashStyle, (void *, INT)) \
    X(GdipSetPenColor, (void *, DWORD)) \
    X(GdipSetClipRect, (void *, float, float, float, float, INT)) \
    X(GdipDrawLine, (void *, void *, float, float, float, float)) \
    X(GdipCreateFontFamilyFromName, (const WCHAR *, void *, void **)) \
    X(GdipCreateFont, (void *, float, INT, INT, void **)) \
    X(GdipCreateStringFormat, (INT, LANGID, void **)) \
    X(GdipSetStringFormatAlign, (void *, INT)) \
    X(GdipSetStringFormatTrimming, (void *, INT)) \
    X(GdipDrawString, (void *, const WCHAR *, INT, void *, const RectF_ *, void *, void *)) \
    X(GdipMeasureString, (void *, const WCHAR *, INT, void *, const RectF_ *, void *, RectF_ *, INT *, INT *)) \
    X(GdipCreateHICONFromBitmap, (void *, HICON *)) \
    X(GdipDrawImageRect, (void *, void *, float, float, float, float)) \
    X(GdipSaveImageToFile, (void *, const WCHAR *, const GUID *, const void *)) \
    X(GdipDeleteGraphics, (void *)) \
    X(GdipDisposeImage, (void *))

#define GDIP_DECL(n, a) typedef int(WINAPI *n##_t) a; static n##_t p_##n;
GDIP_FUNCS(GDIP_DECL)
#define GDIP_LOAD(n, a) if (!(p_##n = (n##_t)GetProcAddress(m, #n))) return 0;

static const GUID PNG_CLSID = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
#define PALETTE_N 9
static const DWORD PALETTE[PALETTE_N] = {0xFF4B93F5, 0xFFF5923E, 0xFF58C46C, 0xFF9C78F0, 0xFFEFC53F, 0xFFEF76B5, 0xFF58C7F0, 0xFFF0605D, 0xFF2DB8A6};

#define C_BG 0xFF1E1F22
#define C_TRACK 0xFF383A40
#define C_ALLOC 0xFF4E5058
#define C_TEXT1 0xFFF2F3F5
#define C_TEXT2 0xFFB5BAC1
#define C_TEXT3 0xFF949BA4
#define C_MUTED 0xFF80848E
#define C_OVER 0xFFDC3C3D
#define C_CHAT 0xFFA9AEB6
#define C_BGJOB 0xFF7D838D
#define C_UNK 0xFF5C616B
#define C_WAIT 0xFF8F959E
#define C_DIVE 0xFF949AA3

static void *g_gfx, *g_brush, *g_path, *g_fmt;

static void fill_rect(float x, float y, float w, float h, DWORD c)
{
    if (w <= 0 || h <= 0) return;
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipFillRectangle(g_gfx, g_brush, x, y, w, h);
}

#define JOIN_R 1.5f

static void round_path2(float x, float y, float w, float h, float top, float bottom)
{
    float a = top * 2, b = bottom * 2;
    p_GdipResetPath(g_path);
    p_GdipAddPathArc(g_path, x, y, a, a, 180, 90);
    p_GdipAddPathArc(g_path, x + w - a, y, a, a, 270, 90);
    p_GdipAddPathArc(g_path, x + w - b, y + h - b, b, b, 0, 90);
    p_GdipAddPathArc(g_path, x, y + h - b, b, b, 90, 90);
    p_GdipClosePathFigure(g_path);
}

static void round_path(float x, float y, float w, float h, float r)
{
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    round_path2(x, y, w, h, r, r);
}

static void fill_round(float x, float y, float w, float h, float r, DWORD c)
{
    if (w <= 0 || h <= 0) return;
    if (w < 2) { fill_rect(x, y, w, h, c); return; }
    round_path(x, y, w, h, r);
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipFillPath(g_gfx, g_brush, g_path);
}

static void draw_text(const char *s, void *font, DWORD c, float x, float y, float w, float h, int align)
{
    wchar_t ws[256];
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, 256);
    if (n <= 1) return;
    RectF_ r = {x, y, w, h};
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipSetStringFormatAlign(g_fmt, align);
    p_GdipDrawString(g_gfx, ws, n - 1, font, &r, g_fmt, g_brush);
}

static float clamp01(double v) { return v < 0 ? 0.0f : v > 1 ? 1.0f : (float)v; }

static void *g_hatch_pen;

static void hatch(float x, float y, float w, float h, DWORD c)
{
    if (w <= 0 || h <= 0) return;
    p_GdipSetClipRect(g_gfx, x, y, w, h, 1);
    fill_rect(x, y, w, h, (c & 0x00FFFFFF) | 0x55000000);
    p_GdipSetPenColor(g_hatch_pen, c);
    for (float s = x - h; s < x + w; s += 7) p_GdipDrawLine(g_gfx, g_hatch_pen, s, y + h, s + h, y);
    p_GdipResetClip(g_gfx);
}

static void swatch(float x, float y, DWORD c, double share_est)
{
    const float s = 13;
    round_path(x, y, s, s, 3);
    p_GdipSetClipPath(g_gfx, g_path, 0);
    float ew = s * clamp01(share_est);
    fill_rect(x, y, s - ew, s, c);
    if (ew > 0) hatch(x + s - ew, y, ew, s, c);
    p_GdipResetClip(g_gfx);
}

typedef struct { DWORD c, tc; double share; float w; char t[160]; } Item;

static float text_width(const char *s, void *font)
{
    wchar_t ws[256];
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, ws, 256);
    if (n <= 1) return 0;
    RectF_ r = {0, 0, 10000, 100}, box = {0, 0, 0, 0};
    p_GdipMeasureString(g_gfx, ws, n - 1, font, &r, g_fmt, &box, NULL, NULL);
    return box.Width;
}

static int g_joined;

static void stack_bar(const Person *pp, int np, double chat, double dive, double bg, double unk, double wait, float x, float by, float tw, float bh, float r)
{
    round_path2(x, by, tw, bh, r, g_joined ? JOIN_R : r);
    p_GdipSetSolidFillColor(g_brush, C_TRACK);
    p_GdipFillPath(g_gfx, g_brush, g_path);
    p_GdipSetClipPath(g_gfx, g_path, 0);
    const double rest[] = {chat, chat >= 0 ? dive : 0, chat >= 0 ? bg - dive : 0, unk - wait, wait};
    static const DWORD shade[] = {C_CHAT, C_DIVE, C_BGJOB, C_UNK, C_WAIT};
    for (int i = 0; i < np + 5; i++)
    {
        double v = i < np ? pp[i].used : rest[i - np];
        DWORD c = i < np ? pp[i].color : shade[i - np];
        if (i >= np && v < 0.5) continue;
        float w = tw * clamp01(v / 100.0);
        if (w < 0.5f) continue;
        float fw = w > 4 ? w - 2 : w, ew = i < np ? tw * clamp01(pp[i].est / 100.0) : i == np + 4 ? fw : 0;
        if (ew > fw) ew = fw;
        fill_rect(x, by, fw - ew, bh, c);
        if (ew > 0)
        {
            hatch(x + fw - ew, by, ew, bh, c);
            p_GdipSetClipPath(g_gfx, g_path, 0);
        }
        x += w;
    }
    p_GdipResetClip(g_gfx);
}

static double person_dive(const Person *p) { return p->dive + p->wait >= 0.5 ? p->dive + p->wait : 0; }

static void person_bar(const Person *p, float x, float y, float w, float h)
{
    float uw = w * clamp01(p->used / 100.0), ew = w * clamp01(p->est / 100.0), all = w * clamp01((p->used + person_dive(p)) / 100.0);
    if (ew > uw) ew = uw;
    fill_round(x, y, w, h, 4, C_TRACK);
    if (p->has_alloc) fill_round(x, y, w * clamp01(p->alloc / 100.0), h, 4, C_ALLOC);
    round_path(x, y, all, h, 4);
    p_GdipSetClipPath(g_gfx, g_path, 0);
    fill_rect(x, y, uw - ew, h, p->color);
    if (all > uw)
    {
        float gap = uw > 0 ? 1.0f : 0;
        fill_rect(x + uw, y, gap, h, C_BG);
        fill_rect(x + uw + gap, y, all - uw - gap, h, C_DIVE);
    }
    if (ew > 0) hatch(x + uw - ew, y, ew, h, p->color);
    p_GdipResetClip(g_gfx);
    if (p->has_alloc) fill_rect(x + w * clamp01(p->alloc / 100.0) - 1, y - 4, 2, h + 8, C_TEXT2);
}

static int gdip_start(void)
{
    HMODULE m = LoadLibraryW(L"gdiplus.dll");
    if (!m) return 0;
    GDIP_FUNCS(GDIP_LOAD)
    ULONG_PTR token;
    GdipInput in = {1, NULL, FALSE, FALSE};
    return p_GdiplusStartup(&token, &in, NULL) == 0;
}

static int draw_png(Person *pp, int np, double weekly, double elapsed, double chat, double bg, i64 cycle_end, i64 now, Str *png)
{
    if (!gdip_start()) return 0;

    double known = 0;
    for (int i = 0; i < np; i++) known += pp[i].used;
    if (chat > 0) known += chat;
    if (chat >= 0 && bg > 0) known += bg;
    double unk = weekly - known;
    if (unk < 0) unk = 0;
    int any_est = 0;
    for (int i = 0; i < np; i++) any_est |= pp[i].est >= 0.05;

    void *bmp, *fam, *f13, *f14, *f16, *pen;
    p_GdipCreateStringFormat(0x1000, 0, &g_fmt);
    p_GdipSetStringFormatTrimming(g_fmt, 3);
    if (p_GdipCreateFontFamilyFromName(L"Malgun Gothic", NULL, &fam) && p_GdipCreateFontFamilyFromName(L"Segoe UI", NULL, &fam)) return 0;
    p_GdipCreateFont(fam, 13, 0, 2, &f13);
    p_GdipCreateFont(fam, 14, 0, 2, &f14);
    p_GdipCreateFont(fam, 16, 1, 2, &f16);

    Item it[4];
    memset(it, 0, sizeof it);
    int ni = 0;
    for (int i = np; i < np + 4; i++)
    {
        Item *q = &it[ni];
        q->tc = C_TEXT2;
        if (i == np && chat >= 0.5) { q->c = C_CHAT; _snprintf(q->t, sizeof q->t - 1, "ChatGPT \xEB\x8C\x80\xED\x99\x94 %.1f%%", chat); }
        else if (i == np + 1 && chat >= 0 && bg >= 0.5) { q->c = C_BGJOB; _snprintf(q->t, sizeof q->t - 1, "\xEB\xB0\xB1\xEA\xB7\xB8\xEB\x9D\xBC\xEC\x9A\xB4\xEB\x93\x9C %.1f%%", bg); }
        else if (i == np + 2 && unk >= 0.5) { q->c = C_UNK; _snprintf(q->t, sizeof q->t - 1, "\xEB\xAF\xB8\xEB\xB6\x84\xEB\xA5\x98 %.1f%%", unk); }
        else if (i == np + 3 && any_est) { q->c = C_TEXT3; q->tc = C_TEXT3; q->share = 1; lstrcpyA(q->t, "\xEC\xB6\x94\xEC\xA0\x95 (\xEC\x84\x9C\xEB\xB2\x84 \xEB\xB0\x98\xEC\x98\x81 \xEC\xA0\x84)"); }
        else continue;
        ni++;
    }

    const float W = 560, pad = 16, tw = W - pad * 2, rowh = 26, igap = 22, sw = 19;
    if (p_GdipCreateBitmapFromScan0(8, 8, 0, 0x21808, NULL, &bmp)) return 0;
    p_GdipGetImageGraphicsContext(bmp, &g_gfx);
    p_GdipSetTextRenderingHint(g_gfx, 4);
    for (int i = 0; i < ni; i++) it[i].w = sw + text_width(it[i].t, f14) + 2;
    p_GdipDeleteGraphics(g_gfx);
    p_GdipDisposeImage(bmp);
    int rows = ni ? 1 : 0;
    float lx = 0;
    for (int i = 0; i < ni; i++)
    {
        float w = it[i].w > tw ? tw : it[i].w;
        if (lx > 0 && lx + w > tw) { rows++; lx = 0; }
        lx += w + igap;
    }
    int cols = np > 2 ? 2 : 1;
    float cw = (tw - (cols - 1) * igap) / cols, ph = 0;
    for (int i = 0; i < np; i += cols)
    {
        int sub = pp[i].has_alloc || (cols == 2 && i + 1 < np && pp[i + 1].has_alloc);
        ph += sub ? 62 : 44;
    }
    float by = 14, bh = 40, H = by + bh + 30 + rows * rowh + (np ? 8 + ph : 0) + 6;

    if (p_GdipCreateBitmapFromScan0((int)(W * 2), (int)(H * 2), 0, 0x21808, NULL, &bmp)) return 0;
    p_GdipGetImageGraphicsContext(bmp, &g_gfx);
    p_GdipSetSmoothingMode(g_gfx, 4);
    p_GdipSetTextRenderingHint(g_gfx, 4);
    p_GdipScaleWorldTransform(g_gfx, 2, 2, 0);
    p_GdipGraphicsClear(g_gfx, C_BG);
    p_GdipCreateSolidFill(C_TEXT1, &g_brush);
    p_GdipCreatePath(0, &g_path);
    p_GdipCreatePen1(C_TEXT1, 2.6f, 0, &g_hatch_pen);

    char t[64];
    stack_bar(pp, np, chat, 0, bg, unk, 0, pad, by, tw, bh, 9);

    float px = pad + tw * clamp01(elapsed);
    p_GdipCreatePen1(C_TEXT1, 2.0f, 0, &pen);
    p_GdipSetPenDashStyle(pen, 1);
    p_GdipDrawLine(g_gfx, pen, px, by - 6, px, by + bh + 6);
    float sy = by + bh + 8;
    _snprintf(t, sizeof t - 1, "\xEC\x8B\x9C\xEA\xB0\x84 %.0f%%", clamp01(elapsed) * 100.0);
    t[sizeof t - 1] = 0;
    float tx = px - 40;
    if (tx < pad) tx = pad;
    if (tx > W - pad - 80) tx = W - pad - 80;
    draw_text(t, f13, C_TEXT3, tx, sy, 80, 18, px - 40 < pad ? 0 : px + 40 > W - pad ? 2 : 1);

    float y = sy + 24, x = 0;
    for (int i = 0; i < ni; i++)
    {
        Item *q = &it[i];
        float w = q->w > tw ? tw : q->w;
        if (x > 0 && x + w > tw) { y += rowh; x = 0; }
        swatch(pad + x, y + 4, q->c, q->share);
        draw_text(q->t, f14, q->tc, pad + x + sw, y, w - sw + 4, 22, 0);
        x += w + igap;
    }
    if (ni) y += rowh;
    y += 8;
    for (int i = 0; i < np; i += cols)
    {
        int sub = 0;
        for (int c = 0; c < cols && i + c < np; c++)
        {
            Person *p = &pp[i + c];
            float cx = pad + c * (cw + igap);
            sub |= p->has_alloc;
            fill_round(cx, y + 6, 11, 11, 3, p->color);
            _snprintf(t, sizeof t - 1, "%.1f%%", p->used);
            t[sizeof t - 1] = 0;
            float pw = text_width(t, f16) + 4;
            draw_text(p->name, f16, C_TEXT1, cx + 18, y, cw - 18 - pw - 6, 24, 0);
            draw_text(t, f16, C_TEXT1, cx + cw - pw, y, pw, 24, 2);
            float ty = y + 28;
            person_bar(p, cx, ty, cw, 10);
            if (!p->has_alloc) continue;
            int over = p->used > p->alloc;
            _snprintf(t, sizeof t - 1, over ? "\xEB\xB0\xB0\xEC\xA0\x95 %.0f%% \xC2\xB7 %.1f \xEC\xB4\x88\xEA\xB3\xBC" : "\xEB\xB0\xB0\xEC\xA0\x95 %.0f%% \xC2\xB7 %.1f \xEB\x82\xA8\xEC\x9D\x8C", p->alloc, over ? p->used - p->alloc : p->alloc - p->used);
            t[sizeof t - 1] = 0;
            draw_text(t, f13, over ? C_OVER : C_TEXT3, cx, y + 42, cw, 18, 0);
        }
        y += sub ? 62 : 44;
    }

    p_GdipDeleteGraphics(g_gfx);
    wchar_t out[PATH_CAP];
    wpath(out, g_data, L"usage.png");
    int ok = p_GdipSaveImageToFile(bmp, out, &PNG_CLSID, NULL) == 0;
    p_GdipDisposeImage(bmp);
    return ok && read_file(out, png) && png->n > 0;
}

static void load_net_id(char *id, size_t cap)
{
    wchar_t p[PATH_CAP];
    Str s = {0};
    id[0] = 0;
    wpath(p, g_data, L"net.tsv");
    if (read_file(p, &s) && strncmp(s.p, "message\t", 8) == 0)
    {
        lstrcpynA(id, s.p + 8, (int)cap);
        trim(id);
    }
    s_free(&s);
}

static void save_net_id(const char *id)
{
    Str s = {0};
    s_cat(&s, "message\t");
    s_cat(&s, id);
    s_cat(&s, "\t");
    s_cat(&s, g_thread);
    s_cat(&s, "\n");
    write_atomic(L"net.tsv", s.p, s.n);
    s_free(&s);
}

#include "lang.h"
#include "update.h"
#include "tint.h"
#include "view.h"
#include "codex.h"

static const char *push(const char *payload)
{
    char my_id[64], summary_id[64] = "", member_key[300], suffix[128];
    Str body = {0}, text = {0}, reg = {0}, regjson = {0}, v = {0}, key = {0}, other = {0}, alloc = {0}, png = {0}, pj = {0}, desc = {0};

    load_net_id(my_id, sizeof my_id);
    char *tab = strchr(my_id, '\t');
    if (tab) *tab++ = 0;
    if (my_id[0] && strcmp(tab ? tab : "", g_thread) != 0)
    {
        char keep[64];
        lstrcpyA(keep, g_thread);
        lstrcpynA(g_thread, tab ? tab : "", sizeof g_thread);
        g_in_thread = 1;
        _snprintf(suffix, sizeof suffix - 1, "/messages/%s", my_id);
        suffix[sizeof suffix - 1] = 0;
        http("DELETE", suffix, NULL, NULL, 0, NULL);
        lstrcpyA(g_thread, keep);
        my_id[0] = 0;
    }
    g_in_thread = 1;
    s_fmt(&text, "CU1 %s @ %s\n```json\n", g_name, g_device);
    s_cat(&text, payload);
    s_cat(&text, "\n```");
    json_content(&body, text.p);
    if (!upsert(my_id, sizeof my_id, "application/json", &body)) return "data upload failed";
    save_net_id(my_id);

    i64 now = now_ms(), cycle_end = (i64)j_get_num(payload, "cycleEnd"), window = (i64)j_get_num(payload, "window");
    if (window <= 0) window = 7 * DAY_MS;
    i64 cycle_start = cycle_end - window;

    int rr = get_content(g_registry, &reg);
    if (rr < 0) return "registry read failed";
    if (rr == 0) return "registry message missing (deleted in Discord?)";
    const char *rend = NULL, *robj = rr > 0 ? code_block(reg.p, &rend) : NULL;
    if (robj) s_add(&regjson, robj, rend - robj); else s_cat(&regjson, "{}");
    if (j_get_str(regjson.p, "summary", &v)) lstrcpynA(summary_id, v.p, sizeof summary_id);

    Member *mem = NULL;
    int nm = 0;
    const char *mend, *mobj = j_get_raw(regjson.p, "members", &mend);
    if (mobj && *mobj == '{')
    {
        const char *val, *p = mobj;
        while ((p = j_next(p, &key, &val)) != NULL)
        {
            mem = (Member *)realloc(mem, sizeof(Member) * (nm + 1));
            lstrcpynA(mem[nm].key, key.p, sizeof mem[0].key);
            mem[nm].id[0] = 0;
            if (j_str(val, &v) && v.n) lstrcpynA(mem[nm].id, v.p, sizeof mem[0].id);
            nm++;
        }
    }
    const char *aend = NULL, *aobj = j_get_raw(regjson.p, "alloc", &aend);
    if (aobj && *aobj == '{') s_add(&alloc, aobj, aend - aobj); else s_cat(&alloc, "{}");

    _snprintf(member_key, sizeof member_key - 1, "%s|%s", g_name, g_mid);
    member_key[sizeof member_key - 1] = 0;
    int dirty = 0, mine = -1;
    for (int i = 0; i < nm; i++)
    {
        if (strcmp(mem[i].key, member_key) == 0) mine = i;
        else if (strcmp(mem[i].id, my_id) == 0) { mem[i].id[0] = 0; dirty = 1; }
    }
    if (mine < 0)
    {
        mem = (Member *)realloc(mem, sizeof(Member) * (nm + 1));
        lstrcpynA(mem[nm].key, member_key, sizeof mem[0].key);
        lstrcpynA(mem[nm].id, my_id, sizeof mem[0].id);
        nm++;
        dirty = 1;
    }
    else if (strcmp(mem[mine].id, my_id) != 0) { lstrcpynA(mem[mine].id, my_id, sizeof mem[0].id); dirty = 1; }

    Person *pp = NULL;
    int np = 0;
    Acc acc;
    memset(&acc, 0, sizeof acc);
    for (int i = 0; i < nm; i++)
    {
        if (!mem[i].id[0]) continue;
        if (strcmp(mem[i].id, my_id) == 0) { add_member(&pp, &np, payload, cycle_end, &acc); continue; }
        int r = get_content(mem[i].id, &other);
        if (r == 0) { mem[i].id[0] = 0; dirty = 1; continue; }
        if (r < 0) continue;
        const char *oe, *obj = code_block(other.p, &oe);
        if (!obj) continue;
        ((char *)oe)[0] = 0;
        add_member(&pp, &np, obj, cycle_end, &acc);
    }

    double weekly = acc.weekly;
    rank_people(pp, np, alloc.p);
    Update upd;
    memset(&upd, 0, sizeof upd);
    int has_upd = update_known(&upd);
    write_view(pp, np, &acc, cycle_end, window, now, has_upd ? &upd : NULL);

    double elapsed = (double)(now - cycle_start) / (double)window;
    if (elapsed < 0) elapsed = 0;
    if (elapsed > 1) elapsed = 1;
    int drawn = draw_png(pp, np, weekly, elapsed, acc.plan_at ? acc.chat : -1, acc.bg, cycle_end, now, &png);

    i64 end_s = cycle_end / 1000, el = now - cycle_start;
    double remain = 100.0 - weekly;
    if (remain < 0) remain = 0;
    s_fmt(&desc, "# \xEB\x82\xA8\xEC\x9D\x80 \xEC\x82\xAC\xEC\x9A\xA9\xEB\x9F\x89 %.0f%%\n\xEB\xA6\xAC\xEC\x85\x8B <t:%I64d:R> \xC2\xB7 <t:%I64d:f>\n-# ", remain, end_s, end_s);
    if (weekly >= 1 && weekly < 100 && el > 6 * HOUR_MS)
    {
        double left = (100.0 - weekly) / weekly * (double)el, proj = 100.0 - weekly * (double)window / (double)el;
        if ((double)now + left < (double)cycle_end) s_fmt(&desc, "\xE2\x9A\xA0\xEF\xB8\x8F \xEC\x9D\xB4 \xEC\x86\x8D\xEB\x8F\x84\xEB\xA9\xB4 <t:%I64d:f> \xEC\x86\x8C\xEC\xA7\x84 \xEC\x98\x88\xEC\x83\x81 \xC2\xB7 ", (i64)(((double)now + left) / 1000.0));
        else s_fmt(&desc, "\xEC\x9D\xB4 \xEC\x86\x8D\xEB\x8F\x84\xEB\xA9\xB4 \xEB\xA6\xAC\xEC\x85\x8B \xEB\x95\x8C \xEC\x95\xBD %.0f%% \xEB\x82\xA8\xEC\x9D\x8C \xC2\xB7 ", proj < 0 ? 0 : proj);
    }
    s_fmt(&desc, "\xEA\xB0\xB1\xEC\x8B\xA0 <t:%I64d:R>", now / 1000);
    for (int i = 0; np > 1 && i < np; i++) s_fmt(&desc, " \xC2\xB7 %s <t:%I64d:R>", pp[i].name, pp[i].updated / 1000);
    if (!drawn)
    {
        s_cat(&desc, "\n```\n");
        for (int i = 0; i < np; i++) { s_cat(&desc, pp[i].name); s_fmt(&desc, "  %.1f%%\n", pp[i].used); }
        s_cat(&desc, "```");
    }
    s_cat(&pj, "{\"flags\":32768,\"components\":[{\"type\":17,");
    s_fmt(&pj, "\"accent_color\":%d,\"components\":[{\"type\":10,\"content\":", remain > 30 ? 0x23A55A : remain > 10 ? 0xF0B232 : 0xF23F43);
    s_json(&pj, desc.p);
    s_cat(&pj, "}");
    if (drawn) s_cat(&pj, ",{\"type\":12,\"items\":[{\"media\":{\"url\":\"attachment://usage.png\"}}]}");
    s_cat(&pj, drawn ? "]}],\"attachments\":[{\"id\":0,\"filename\":\"usage.png\"}]}" : "]}],\"attachments\":[]}");

    g_in_thread = 0;
    g_v2 = 1;
    char old_summary[64];
    lstrcpyA(old_summary, summary_id);
    int sent;
    if (drawn)
    {
        s_clear(&body);
        s_cat(&body, "--" BOUNDARY "\r\nContent-Disposition: form-data; name=\"payload_json\"\r\nContent-Type: application/json\r\n\r\n");
        s_add(&body, pj.p, pj.n);
        s_cat(&body, "\r\n--" BOUNDARY "\r\nContent-Disposition: form-data; name=\"files[0]\"; filename=\"usage.png\"\r\nContent-Type: image/png\r\n\r\n");
        s_add(&body, png.p, png.n);
        s_cat(&body, "\r\n--" BOUNDARY "--\r\n");
        sent = upsert(summary_id, sizeof summary_id, "multipart/form-data; boundary=" BOUNDARY, &body);
    }
    else sent = upsert(summary_id, sizeof summary_id, "application/json", &pj);
    g_v2 = 0;
    if (!sent) return "summary upload failed";
    g_in_thread = 1;
    if (strcmp(old_summary, summary_id) != 0) dirty = 1;

    for (int attempt = 0; dirty && attempt < 4; attempt++)
    {
        Str rj = {0}, rc = {0};
        s_cat(&rj, "{\"summary\":");
        s_json(&rj, summary_id);
        s_cat(&rj, ",\"members\":{");
        int first = 1;
        for (int i = 0; i < nm; i++)
        {
            if (!mem[i].id[0]) continue;
            if (!first) s_cat(&rj, ",");
            first = 0;
            s_json(&rj, mem[i].key);
            s_cat(&rj, ":");
            s_json(&rj, mem[i].id);
        }
        s_cat(&rj, "},\"alloc\":");
        s_add(&rj, alloc.p, alloc.n);
        s_cat(&rj, "}");
        s_cat(&rc, "CU-REGISTRY (do not delete)\n```json\n");
        s_add(&rc, rj.p, rj.n);
        s_cat(&rc, "\n```");
        json_content(&body, rc.p);
        _snprintf(suffix, sizeof suffix - 1, "/messages/%s", g_registry);
        suffix[sizeof suffix - 1] = 0;
        int st = http("PATCH", suffix, "application/json", body.p, body.n, NULL);
        s_free(&rj);
        s_free(&rc);
        if (st != 200) return "registry update failed";

        Sleep(5000 + (GetTickCount() ^ GetCurrentProcessId()) % 10000);
        if (get_content(g_registry, &reg) <= 0) return NULL;
        const char *e2, *o2 = code_block(reg.p, &e2);
        if (!o2) return NULL;
        s_clear(&regjson);
        s_add(&regjson, o2, e2 - o2);
        const char *val, *p = j_get_raw(regjson.p, "members", &e2);
        dirty = 1;
        if (!p || *p != '{') p = NULL;
        while (p && (p = j_next(p, &key, &val)) != NULL)
        {
            if (!j_str(val, &v)) continue;
            if (strcmp(key.p, member_key) == 0) { if (strcmp(v.p, my_id) == 0) dirty = 0; continue; }
            int k = 0;
            while (k < nm && strcmp(mem[k].key, key.p) != 0) k++;
            if (k < nm) continue;
            mem = (Member *)realloc(mem, sizeof(Member) * (nm + 1));
            lstrcpynA(mem[nm].key, key.p, sizeof mem[0].key);
            lstrcpynA(mem[nm].id, v.p, sizeof mem[0].id);
            nm++;
        }
    }
    return NULL;
}

static int first_limit(i64 now)
{
    const char *err = server_sync(now - 7 * DAY_MS, 7 * DAY_MS, now);
    if ((i64)g_srv_team * 1000 <= now) { log_to(L"push.log", err ? err : "no weekly limit yet"); return 1; }
    g_fetched = 0;
    save_server(g_srv_cycle);
    ask_refresh();
    return 0;
}

static int arg_account(const char *cmd, const char *key)
{
    char hash[24] = "";
    const char *p = strstr(cmd, key);
    return p && sscanf(p + strlen(key), " %23s", hash) == 1 && account_pick(hash);
}

static int collect_main(const char *cmd)
{
    SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN);
    load_config();
    if (g_fixed || !arg_account(cmd, "--collect")) return 1;
    collect_roots();
    load_state();
    load_team_srv();
    choose_team(now_ms());
    full_walk();
    return !write_payload(now_ms());
}

static int run_other(const wchar_t *what, const wchar_t *hash)
{
    wchar_t args[64];
    DWORD code = 1;
    wsprintfW(args, L"%s %s", what, hash);
    HANDLE p = spawn(args, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW);
    if (!p) return 1;
    if (WaitForSingleObject(p, 1800000) != WAIT_OBJECT_0) TerminateProcess(p, 1);
    GetExitCodeProcess(p, &code);
    CloseHandle(p);
    return (int)code;
}

static int others_main(void)
{
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\EbbmarkOthers");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    load_config();
    if (!solo() || g_fixed || !google_load()) return 0;
    list_logins();
    for (int i = 0; i < g_nlogins; i++)
    {
        wchar_t hash[32], store[PATH_CAP], room[PATH_CAP];
        if (strcmp(g_logins[i].id, g_account) == 0) continue;
        hash_name(g_logins[i].id, hash);
        account_store(g_logins[i].id, store);
        wpath(room, store, PARTY_FILE);
        if (GetFileAttributesW(room) == INVALID_FILE_ATTRIBUTES) continue;
        for (int t = 0, missing = 1; t < 2 && missing; t++)
        {
            missing = run_other(L"--collect", hash);
            run_other(L"--push", hash);
        }
    }
    return 0;
}

static int server_asked(void)
{
    HANDLE ev = OpenEventW(SYNCHRONIZE, FALSE, ASK_SERVER_EVENT);
    int asked = ev && WaitForSingleObject(ev, 0) == WAIT_OBJECT_0;
    if (ev) CloseHandle(ev);
    return asked;
}

static double burst_mine(i64 now)
{
    double units = 0;
    i64 from = (i64)g_burst.reset - (i64)(g_burst.win * 60) - 60;
    for (int i = 0; g_burst.win > 0 && i < g_nrecs; i++)
        if (g_recs[i].sec >= from && g_recs[i].sec < g_burst.reset && (i64)g_recs[i].sec * 1000 <= now && rec_team(&g_recs[i])) units += g_recs[i].units;
    return units * usage_rate();
}

static int push_main(const char *cmd)
{
    int other = strstr(cmd, "--push ") != NULL;
    HANDLE mutex = CreateMutexW(NULL, TRUE, other ? L"Local\\EbbmarkPushOther" : L"Local\\EbbmarkPush");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN);
    load_config();
    if (other && (g_fixed || !arg_account(cmd, "--push"))) return 1;
    collect_roots();
    if (!g_account[0]) return 0;
    wchar_t path[PATH_CAP];
    Str payload = {0};
    wpath(path, g_store, L"payload.json");
    i64 now = now_ms();
    if (!read_file(path, &payload) || !payload.n) return first_limit(now);
    i64 end = (i64)j_get_num(payload.p, "cycleEnd"), window = (i64)j_get_num(payload.p, "window");
    if (window <= 0) window = 7 * DAY_MS;
    i64 cs = end - window, asof;
    double pct, est;
    load_state();
    g_ask_server = !other && server_asked();
    if (solo()) sky_read(now);
    const char *serr = server_sync(cs, window, now);
    if (solo() && (i64)g_srv_team * 1000 > now && !same_reset((unsigned)(end / 1000), g_srv_team))
    {
        g_fetched = 0;
        save_server(cs);
        ask_refresh();
        return 0;
    }
    choose_team(now);
    my_usage(cs, now, &pct, &est, &asof);
    save_server(cs);
    if (solo() && g_has_rate && pct > g_weekly) { pct = g_weekly; if (est > pct) est = pct; }
    while (payload.n && payload.p[payload.n - 1] != '}') payload.n--;
    if (payload.n) payload.n--;
    payload.p[payload.n] = 0;
    char *weekly = strstr(payload.p, ",\"weekly\":");
    if (weekly && g_has_rate && g_rate_at >= cs && g_rate_at > (i64)j_get_num(weekly + 1, "weeklyAt"))
    {
        payload.n = weekly - payload.p;
        *weekly = 0;
        s_fmt(&payload, ",\"weekly\":%g,\"weeklyAt\":%I64d", g_weekly, g_rate_at);
    }
    int plan = g_plan_at >= cs && plan_in_week(g_plan_start, cs);
    s_fmt(&payload, ",\"pct\":%.4f,\"est\":%.4f,\"asOf\":%I64d,\"chat\":%.4f,\"bg\":%.4f,\"planAt\":%I64d", pct, est, asof, plan ? g_chat : 0.0, plan ? g_bg : 0.0, plan ? g_plan_at : 0);
    if (plan) s_fmt(&payload, ",\"dive\":%.4f,\"sorted\":%.4f", g_dive, g_sorted);
    if (g_srv_team_at) s_fmt(&payload, ",\"tickets\":%d,\"ticketsAt\":%I64d", g_tickets, g_srv_team_at);
    if (g_burst.at) s_fmt(&payload, ",\"burst\":[%I64d,%g,%g,%u,%.3f]", g_burst.at, g_burst.used, g_burst.win, g_burst.reset, burst_mine(now));
    if (g_alloc >= 0) s_fmt(&payload, ",\"alloc\":%.2f", g_alloc);
    if (solo())
    {
        wchar_t cycles[PATH_CAP];
        wpath(cycles, g_store, CYCLES_FILE);
        days_add(&payload, !has_data(cycles));
        hours_add(&payload, now);
        cycles_add(&payload, cs, pct, now);
        sessions_save(cs, pct, now);
        climb_json(&payload, end, cs);
        sky_json(&payload, now);
    }
    tints_load();
    tints_add(&payload);
    s_cat(&payload, ",\"ver\":\"" VERSION "\"}");
    if (!solo() && !net_init()) { log_to(L"push.log", "network init failed"); return 1; }
    const char *err = solo() ? solo_view(payload.p, end, window, now) : push(payload.p);
    char msg[200];
    _snprintf(msg, sizeof msg - 1, "%s pct=%.2f est=%.2f k=%.5f%s%s", err ? err : "ok", pct, est, g_k, serr ? " server: " : "", serr ? serr : "");
    msg[sizeof msg - 1] = 0;
    log_to(L"push.log", msg);
    return err ? 1 : 0;
}

#include "tray.h"
#include "install.h"

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)prev;
    (void)show;
    wchar_t local[PATH_CAP];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, PATH_CAP)) return 1;
    wpath(g_app, local, L"Ebbmark");
    wpath(g_data, g_app, L"data");
    lstrcpyW(g_store, g_data);
    CreateDirectoryW(g_app, NULL);
    CreateDirectoryW(g_data, NULL);
    lang_load();
    if (strstr(cmd, "--page ")) return page_main(cmd);
    if (strstr(cmd, "--apply ")) return apply_main(cmd);
    if (strstr(cmd, "--watch")) return watch_main(strstr(cmd, "--fast") != NULL);
    if (strstr(cmd, "--push")) return push_main(cmd);
    if (strstr(cmd, "--collect")) return collect_main(cmd);
    if (strstr(cmd, "--others")) return others_main();
    if (strstr(cmd, "--share ")) return share_main(cmd);
    if (strstr(cmd, "--pull")) return pull_main();
    if (strstr(cmd, "--update")) return update_main();
    if (strstr(cmd, "--news")) return news_main();
    if (strstr(cmd, "--codex-login")) return codex_login_main();
    if (strstr(cmd, "--uninstall")) return uninstall_main();
    if (strstr(cmd, "--remove")) return remove_main();
    if (strstr(cmd, "--login")) return login_main();
    if (strstr(cmd, "--join ")) return join_main(cmd);
    if (strstr(cmd, "--invite")) return invite_main();
    if (strstr(cmd, "--logout")) return logout_main();
    if (strstr(cmd, "--tray")) return tray_main(inst);
    if (!installed()) return install_main();
    HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\EbbmarkWatch");
    if (m) { CloseHandle(m); return 0; }
    HANDLE p = spawn(L"--watch", IDLE_PRIORITY_CLASS | DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB);
    if (!p) p = spawn(L"--watch", IDLE_PRIORITY_CLASS | DETACHED_PROCESS);
    if (!p) return 1;
    CloseHandle(p);
    return 0;
}
