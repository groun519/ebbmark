#define UPDATE_PORT 47613
#define UPDATE_HOST "127.0.0.1:47613"
#define QUIT_EVENT L"Local\\EbbmarkQuit"
#define TRAY_MUTEX L"Local\\EbbmarkTray"
#define APPLY_MUTEX L"Local\\EbbmarkApply"
#define RELEASE_HOST "github.com"
#define RELEASE_PATH "/groun519/ebbmark/releases"
#define RELEASE_URL L"https://github.com/groun519/ebbmark/releases/tag/v"
#define UPDATE_CHECK_MS (6 * HOUR_MS)
#define UPDATE_HINT_MS 300000LL
#define SIGN_PREFIX "Ebbmark-update\n"

static int ver_num(const char *v)
{
    int n = 0;
    for (int i = 0; i < 3; i++)
    {
        n = n * 1000 + atoi(v);
        v += strcspn(v, ".");
        if (*v) v++;
    }
    return n;
}

static int ver_ok(const char *v)
{
    size_t n = strlen(v);
    return n >= 3 && n < 16 && strspn(v, "0123456789.") == n;
}

static SOCKET update_listen(HANDLE ev)
{
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w)) return INVALID_SOCKET;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(UPDATE_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (int i = 0; i < 20; i++)
    {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) break;
        SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
        if (bind(s, (struct sockaddr *)&a, sizeof a) == 0 && listen(s, 8) == 0 && WSAEventSelect(s, ev, FD_ACCEPT) == 0) return s;
        closesocket(s);
        Sleep(500);
    }
    log_to(L"update.log", "update port unavailable");
    return INVALID_SOCKET;
}

static HANDLE spawn_exe(const wchar_t *exe, const wchar_t *args, DWORD flags, BOOL inherit)
{
    wchar_t cmd[PATH_CAP + 128];
    if (lstrlenW(exe) + lstrlenW(args) + 4 >= PATH_CAP + 128) return NULL;
    lstrcpyW(cmd, L"\"");
    lstrcatW(cmd, exe);
    lstrcatW(cmd, L"\" ");
    lstrcatW(cmd, args);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(exe, cmd, NULL, NULL, inherit, flags, NULL, g_app, &si, &pi)) return NULL;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static void update_accept(SOCKET ls, HANDLE ev)
{
    static DWORD since;
    static int count;
    WSANETWORKEVENTS ne;
    WSAEnumNetworkEvents(ls, ev, &ne);
    SOCKET s = accept(ls, NULL, NULL);
    if (s == INVALID_SOCKET) return;
    if (GetTickCount() - since > 10000) { since = GetTickCount(); count = 0; }
    if (++count <= 40)
    {
        u_long blocking = 0;
        WSAEventSelect(s, NULL, 0);
        ioctlsocket(s, FIONBIO, &blocking);
        SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        wchar_t exe[PATH_CAP], args[64];
        wsprintfW(args, L"--page %u", (unsigned)s);
        HANDLE p = GetModuleFileNameW(NULL, exe, PATH_CAP) ? spawn_exe(exe, args, CREATE_NO_WINDOW, TRUE) : NULL;
        if (p) CloseHandle(p);
    }
    closesocket(s);
}

typedef struct { Str ver, notes, sig; } Update;

static int release_get(const char *path, Str *out)
{
    if (!net_load()) return 0;
    HINTERNET inet = pOpen("Ebbmark/" VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    HINTERNET conn = inet ? pConnect(inet, RELEASE_HOST, INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0) : NULL;
    int st = conn ? http_on(conn, "GET", path, NULL, NULL, 0, out) : 0;
    if (conn) pClose(conn);
    if (inet) pClose(inet);
    return st;
}

static int update_parse(const char *text, Update *u)
{
    return text && text[0] == '{' && j_get_str(text, "ver", &u->ver) && ver_ok(u->ver.p) && j_get_str(text, "notes", &u->notes) && j_get_str(text, "sig", &u->sig);
}

static int update_fetch(Update *u)
{
    Str text = {0};
    int ok = release_get(RELEASE_PATH "/latest/download/update.json", &text) == 200 && update_parse(text.p, u);
    s_free(&text);
    return ok;
}

static void update_recheck(void)
{
    wchar_t path[PATH_CAP];
    FILETIME old = {0, 0x01000000};
    wpath(path, g_data, L"update.json");
    HANDLE f = CreateFileW(path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    SetFileTime(f, NULL, NULL, &old);
    CloseHandle(f);
}

static void update_hint(const char *seen)
{
    wchar_t path[PATH_CAP];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    Str text = {0}, ver = {0};
    if (!ver_ok(seen) || ver_num(seen) <= ver_num(VERSION)) return;
    wpath(path, g_data, L"update.json");
    int known = read_file(path, &text) && text.n && j_get_str(text.p, "ver", &ver) && ver_ok(ver.p) && ver_num(ver.p) >= ver_num(seen);
    if (!known && GetFileAttributesExW(path, GetFileExInfoStandard, &fa) && now_ms() - ft_ms(fa.ftLastWriteTime) > UPDATE_HINT_MS) update_recheck();
    s_free(&text);
    s_free(&ver);
}

static int update_known(Update *u)
{
    wchar_t path[PATH_CAP];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    Str text = {0}, now = {0};
    wpath(path, g_data, L"update.json");
    i64 age = GetFileAttributesExW(path, GetFileExInfoStandard, &fa) ? now_ms() - ft_ms(fa.ftLastWriteTime) : -1;
    read_file(path, &text);
    if (age < 0 || age > UPDATE_CHECK_MS)
    {
        int st = release_get(RELEASE_PATH "/latest/download/update.json", &now);
        if (st == 200 || st == 404) s_clear(&text);
        if (st == 200) s_add(&text, now.p, now.n);
        if (st) write_atomic(L"update.json", text.n ? text.p : "", text.n);
    }
    int ok = update_parse(text.p, u);
    s_free(&text);
    s_free(&now);
    return ok;
}

typedef LONG(WINAPI *BCryptOpenAlgorithmProvider_t)(void **, LPCWSTR, LPCWSTR, ULONG);
typedef LONG(WINAPI *BCryptCreateHash_t)(void *, void **, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef LONG(WINAPI *BCryptHashData_t)(void *, PUCHAR, ULONG, ULONG);
typedef LONG(WINAPI *BCryptFinishHash_t)(void *, PUCHAR, ULONG, ULONG);
typedef LONG(WINAPI *BCryptGetProperty_t)(void *, LPCWSTR, PUCHAR, ULONG, ULONG *, ULONG);
typedef LONG(WINAPI *BCryptImportKeyPair_t)(void *, void *, LPCWSTR, void **, PUCHAR, ULONG, ULONG);
typedef LONG(WINAPI *BCryptVerifySignature_t)(void *, void *, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef LONG(WINAPI *BCryptGenRandom_t)(void *, PUCHAR, ULONG, ULONG);

#include "lock.h"

static int unhex(const char *s, unsigned char *out, int n)
{
    if ((int)strlen(s) != n * 2) return 0;
    for (int i = 0; i < n; i++)
    {
        unsigned v;
        if (sscanf(s + i * 2, "%2x", &v) != 1) return 0;
        out[i] = (unsigned char)v;
    }
    return 1;
}

static int signature_ok(const Str *msg, const char *sig_hex)
{
    unsigned char sig[64], hash[32];
    struct { ULONG magic, cb; unsigned char xy[64]; } key = {0x31534345, 32, UPDATE_PUBLIC_KEY};
    if (!unhex(sig_hex, sig, 64)) return 0;
    HMODULE m = LoadLibraryW(L"bcrypt.dll");
    if (!m) return 0;
    BCryptOpenAlgorithmProvider_t open = (BCryptOpenAlgorithmProvider_t)GetProcAddress(m, "BCryptOpenAlgorithmProvider");
    BCryptCreateHash_t create = (BCryptCreateHash_t)GetProcAddress(m, "BCryptCreateHash");
    BCryptHashData_t data = (BCryptHashData_t)GetProcAddress(m, "BCryptHashData");
    BCryptFinishHash_t finish = (BCryptFinishHash_t)GetProcAddress(m, "BCryptFinishHash");
    BCryptGetProperty_t prop = (BCryptGetProperty_t)GetProcAddress(m, "BCryptGetProperty");
    BCryptImportKeyPair_t import = (BCryptImportKeyPair_t)GetProcAddress(m, "BCryptImportKeyPair");
    BCryptVerifySignature_t verify = (BCryptVerifySignature_t)GetProcAddress(m, "BCryptVerifySignature");
    if (!open || !create || !data || !finish || !prop || !import || !verify) return 0;
    void *sha = NULL, *ec = NULL, *h = NULL, *k = NULL;
    ULONG cb = 0, got = 0;
    if (open(&sha, L"SHA256", NULL, 0) || open(&ec, L"ECDSA_P256", NULL, 0)) return 0;
    if (prop(sha, L"ObjectLength", (PUCHAR)&cb, sizeof cb, &got, 0)) return 0;
    unsigned char *obj = (unsigned char *)malloc(cb);
    int ok = !create(sha, &h, obj, cb, NULL, 0, 0) && !data(h, (PUCHAR)msg->p, (ULONG)msg->n, 0) && !finish(h, hash, 32, 0) &&
             !import(ec, NULL, L"ECCPUBLICBLOB", &k, (PUCHAR)&key, sizeof key, 0) && !verify(k, NULL, hash, 32, sig, 64, 0);
    return ok;
}

static int random_hex(char *out)
{
    unsigned char b[16];
    if (!random_bytes(b, sizeof b)) return 0;
    for (int i = 0; i < 16; i++) sprintf(out + i * 2, "%02x", b[i]);
    return 1;
}

static const char *update_stage(const Update *u)
{
    Str exe = {0}, msg = {0};
    char path[160];
    sprintf(path, RELEASE_PATH "/download/v%s/Ebbmark.exe", u->ver.p);
    if (release_get(path, &exe) != 200 || exe.n < 2 || exe.p[0] != 'M' || exe.p[1] != 'Z') return TR("업데이트 파일 다운로드 실패", "Could not download the update.");
    s_cat(&msg, SIGN_PREFIX);
    s_cat(&msg, u->ver.p);
    s_cat(&msg, "\n");
    s_cat(&msg, u->notes.p);
    s_cat(&msg, "\n");
    s_add(&msg, exe.p, exe.n);
    if (!signature_ok(&msg, u->sig.p)) return TR("서명 불일치로 설치 중단. GitHub에 신고 필요", "Not installed: the signature does not match. Please report it on GitHub.");
    if (!write_atomic(L"update.exe", exe.p, exe.n)) return TR("업데이트 파일 저장 실패", "Could not save the update.");
    return NULL;
}

static const char *update_apply_start(const char *ver)
{
    wchar_t exe[PATH_CAP], prev[PATH_CAP], args[64];
    wpath(exe, g_app, L"Ebbmark.exe");
    wpath(prev, g_app, L"Ebbmark.prev.exe");
    if (!CopyFileW(exe, prev, FALSE)) return TR("이전 버전 백업 실패", "Could not back up the current version.");
    wsprintfW(args, L"--apply %S", ver);
    HANDLE p = spawn_exe(prev, args, DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB, FALSE);
    if (!p) p = spawn_exe(prev, args, DETACHED_PROCESS, FALSE);
    if (!p) return TR("설치 시작 실패", "Could not start the install.");
    CloseHandle(p);
    return NULL;
}

static int ping_version(char *out, int cap)
{
    static const char REQ[] = "GET /version HTTP/1.1\r\nHost: " UPDATE_HOST "\r\nConnection: close\r\n\r\n";
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(UPDATE_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    DWORD wait = 5000;
    char b[1024];
    int n = 0, got;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&wait, sizeof wait);
    if (connect(s, (struct sockaddr *)&a, sizeof a) == 0 && send(s, REQ, sizeof REQ - 1, 0) > 0)
        while (n < (int)sizeof b - 1 && (got = recv(s, b + n, sizeof b - 1 - n, 0)) > 0) n += got;
    closesocket(s);
    b[n] = 0;
    char *body = strstr(b, "\r\n\r\n");
    if (!body) return 0;
    lstrcpynA(out, body + 4, cap);
    return 1;
}

static HANDLE start_watch(const wchar_t *exe)
{
    HANDLE p = spawn_exe(exe, L"--watch --fast", IDLE_PRIORITY_CLASS | DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB, FALSE);
    return p ? p : spawn_exe(exe, L"--watch --fast", IDLE_PRIORITY_CLASS | DETACHED_PROCESS, FALSE);
}

static void stop_running(void)
{
    static const wchar_t *NAMES[] = {L"Local\\EbbmarkWatch", TRAY_MUTEX};
    HANDLE quit = CreateEventW(NULL, TRUE, FALSE, QUIT_EVENT);
    SetEvent(quit);
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 60; i++)
        {
            HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, NAMES[k]);
            if (!m) break;
            CloseHandle(m);
            Sleep(500);
        }
    ResetEvent(quit);
    CloseHandle(quit);
}

static int apply_main(const char *cmd)
{
    HANDLE one = CreateMutexW(NULL, TRUE, APPLY_MUTEX);
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    char ver[16], seen[16], msg[128];
    WSADATA w;
    const char *arg = strstr(cmd, "--apply ");
    lstrcpynA(ver, arg ? arg + 8 : "", sizeof ver);
    trim(ver);
    WSAStartup(MAKEWORD(2, 2), &w);
    wchar_t exe[PATH_CAP], next[PATH_CAP], prev[PATH_CAP];
    wpath(exe, g_app, L"Ebbmark.exe");
    wpath(next, g_data, L"update.exe");
    GetModuleFileNameW(NULL, prev, PATH_CAP);

    Sleep(1000);
    stop_running();
    int moved = 0;
    for (int i = 0; i < 60 && !moved; i++)
    {
        moved = MoveFileExW(next, exe, MOVEFILE_REPLACE_EXISTING);
        if (!moved) Sleep(500);
    }
    HANDLE p = start_watch(exe);
    if (!moved) { log_to(L"update.log", "could not replace the program; kept the previous version"); return 1; }
    DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < 120000)
    {
        if (ping_version(seen, sizeof seen) && strcmp(seen, ver) == 0)
        {
            _snprintf(msg, sizeof msg - 1, "updated from " VERSION " to %s", ver);
            msg[sizeof msg - 1] = 0;
            log_to(L"update.log", msg);
            return 0;
        }
        if (!p || WaitForSingleObject(p, 1000) == WAIT_OBJECT_0) break;
    }
    if (p) { TerminateProcess(p, 1); WaitForSingleObject(p, 5000); }
    stop_running();
    int back = 0;
    for (int i = 0; i < 60 && !back; i++)
    {
        back = CopyFileW(prev, exe, FALSE);
        if (!back) Sleep(500);
    }
    start_watch(exe);
    _snprintf(msg, sizeof msg - 1, back ? "version %s did not start; restored " VERSION : "version %s did not start; could not restore " VERSION, ver);
    msg[sizeof msg - 1] = 0;
    log_to(L"update.log", msg);
    return 1;
}

static void html(Str *s, const char *z)
{
    for (; *z; z++)
    {
        if (*z == '<') s_cat(s, "&lt;");
        else if (*z == '>') s_cat(s, "&gt;");
        else if (*z == '&') s_cat(s, "&amp;");
        else if (*z == '"') s_cat(s, "&quot;");
        else s_add(s, z, 1);
    }
}

static void respond(SOCKET s, int code, const char *type, const Str *body)
{
    Str r = {0};
    s_fmt(&r, "HTTP/1.1 %d %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %u\r\nCache-Control: no-store\r\nX-Frame-Options: DENY\r\nReferrer-Policy: same-origin\r\nConnection: close\r\n\r\n",
          code, code == 200 ? "OK" : "Error", type, (unsigned)body->n);
    s_add(&r, body->p, body->n);
    size_t at = 0;
    int n;
    while (at < r.n && (n = send(s, r.p + at, (int)(r.n - at), 0)) > 0) at += n;
    shutdown(s, SD_SEND);
    char b[256];
    while (recv(s, b, sizeof b, 0) > 0) {}
    s_free(&r);
}

static void page_head(Str *b, const char *title)
{
    s_cat(b, TR("<!doctype html><html lang=ko>", "<!doctype html><html lang=en>"));
    s_cat(b, "<meta charset=utf-8><meta name=viewport content='width=device-width'><title>Ebbmark</title><style>"
             "*{box-sizing:border-box}body{background:#1e1f22;color:#f2f3f5;font:15px/1.6 'Segoe UI','Malgun Gothic',sans-serif;display:grid;place-items:center;min-height:100vh;margin:0}"
             "main{background:#2b2d31;border-left:4px solid #248046;border-radius:8px;padding:28px;width:420px;max-width:92vw}h1{font-size:14px;font-weight:600;color:#b5bac1;margin:0 0 8px}"
             "p{margin:0;white-space:pre-line}.v{font-size:26px;font-weight:700;line-height:1.3}.v s{color:#949ba4;font-weight:400;text-decoration:none}"
             ".n{background:#232428;border-radius:8px;padding:14px 16px;margin:18px 0 12px}.m{color:#949ba4;font-size:13px}"
             "button{margin-top:20px;width:100%;padding:12px;border:0;border-radius:6px;background:#248046;color:#fff;font:600 15px 'Segoe UI','Malgun Gothic',sans-serif;cursor:pointer}button:hover{background:#1a6334}</style>"
             "<main><h1>");
    html(b, title);
    s_cat(b, "</h1>");
}

static int header(const char *req, const char *name, char *out, size_t cap)
{
    size_t n = strlen(name);
    out[0] = 0;
    for (const char *p = strstr(req, "\r\n"); p && p[2] != '\r'; p = strstr(p + 2, "\r\n"))
        if (_strnicmp(p + 2, name, n) == 0 && p[2 + n] == ':')
        {
            const char *v = p + 3 + n, *e = strstr(v, "\r\n");
            if (!e || (size_t)(e - v) >= cap) return 0;
            memcpy(out, v, e - v);
            out[e - v] = 0;
            trim(out);
            return 1;
        }
    return 0;
}

static int page_main(const char *cmd)
{
    WSADATA w;
    const char *arg = strstr(cmd, "--page ");
    SOCKET s = (SOCKET)strtoul(arg + 7, NULL, 10);
    if (WSAStartup(MAKEWORD(2, 2), &w)) return 1;
    DWORD wait = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&wait, sizeof wait);
    char req[8193], host[128], len[16];
    int n = 0, got, need = -1;
    while (n < 8192 && (got = recv(s, req + n, 8192 - n, 0)) > 0)
    {
        n += got;
        req[n] = 0;
        char *end = strstr(req, "\r\n\r\n");
        if (end && need < 0) need = (int)(end - req) + 4 + (header(req, "Content-Length", len, sizeof len) ? atoi(len) : 0);
        if (need >= 0 && n >= need) break;
    }
    if (need < 0 || n < need) { closesocket(s); return 1; }
    Str text = {0};
    if (!header(req, "Host", host, sizeof host) || strcmp(host, UPDATE_HOST) != 0) { s_cat(&text, "bad host"); respond(s, 403, "text/plain", &text); }
    else if (strncmp(req, "GET /version ", 13) == 0) { s_cat(&text, VERSION); respond(s, 200, "text/plain", &text); }
    else { s_cat(&text, "not found"); respond(s, 404, "text/plain", &text); }
    closesocket(s);
    return 0;
}
