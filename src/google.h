#include <wincrypt.h>
#include "google_key.h"

#define GOOGLE_FILE L"google.bin"
#define PEERS_FILE L"peers.tsv"
#define LOGIN_WAIT_MS 300000
#define PEER_KEEP_MS (30 * DAY_MS)
#define UPLOAD_KEEP_MS HOUR_MS
#define DRIVE_BOUNDARY "ebbmark-part"

typedef struct { char refresh[512], email[96], access[2600]; i64 until; int dead; } Google;
typedef struct { char id[96], name[64], stamp[40]; Str text; int seen; } Peer;

static Google g_google;
static Peer *g_peers;
static int g_npeers;
static u64 g_sent;
static i64 g_sent_at;
static HINTERNET g_drive;

typedef BOOL(WINAPI *Protect_t)(DATA_BLOB *, LPCWSTR, DATA_BLOB *, PVOID, void *, DWORD, DATA_BLOB *);

static int seal(const char *name, const char *data, size_t n, Str *out)
{
    HMODULE m = LoadLibraryW(L"crypt32.dll");
    Protect_t f = m ? (Protect_t)GetProcAddress(m, name) : NULL;
    DATA_BLOB in = {(DWORD)n, (BYTE *)data}, res = {0, NULL};
    if (!f || !f(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &res)) return 0;
    s_clear(out);
    s_add(out, (const char *)res.pbData, res.cbData);
    LocalFree(res.pbData);
    return 1;
}

static int google_ready(void) { return GOOGLE_ID[0] != 0; }

static int google_read(void)
{
    wchar_t path[PATH_CAP];
    Str raw = {0}, s = {0};
    char *f[5];
    memset(&g_google, 0, sizeof g_google);
    wpath(path, g_data, GOOGLE_FILE);
    if (read_file(path, &raw) && raw.n && seal("CryptUnprotectData", raw.p, raw.n, &s) && split(s.p, f, 5) == 5)
    {
        lstrcpynA(g_google.refresh, f[0], sizeof g_google.refresh);
        lstrcpynA(g_google.email, f[1], sizeof g_google.email);
        lstrcpynA(g_google.access, f[2], sizeof g_google.access);
        g_google.until = _atoi64(f[3]);
        g_google.dead = atoi(f[4]);
    }
    s_free(&raw);
    s_free(&s);
    return g_google.refresh[0] != 0;
}

static int other_account(void)
{
    return strchr(g_mine.email, '@') && g_google.email[0] && _stricmp(g_mine.email, g_google.email) != 0;
}

static int google_load(void)
{
    if (google_read() && other_account()) memset(&g_google, 0, sizeof g_google);
    return g_google.refresh[0] != 0;
}

static int google_save(void)
{
    Str s = {0}, raw = {0};
    s_cat(&s, g_google.refresh);
    s_cat(&s, "\t");
    s_cat(&s, g_google.email);
    s_cat(&s, "\t");
    s_cat(&s, g_google.access);
    s_fmt(&s, "\t%I64d\t%d", g_google.until, g_google.dead);
    int ok = seal("CryptProtectData", s.p, s.n, &raw) && write_atomic(GOOGLE_FILE, raw.p, raw.n);
    s_free(&s);
    s_free(&raw);
    return ok;
}

static void url_text(Str *s, const char *z)
{
    for (; *z; z++)
    {
        unsigned char c = (unsigned char)*z;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-._~", c)) s_add(s, z, 1);
        else s_fmt(s, "%%%02X", c);
    }
}

static void form_field(Str *s, const char *key, const char *value)
{
    if (s->n) s_cat(s, "&");
    s_cat(s, key);
    s_cat(s, "=");
    url_text(s, value);
}

static int google_post(const char *path, const Str *form, Str *out)
{
    if (!net_load()) return 0;
    HINTERNET inet = pOpen("Ebbmark/" VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    HINTERNET conn = inet ? pConnect(inet, "oauth2.googleapis.com", INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0) : NULL;
    int st = conn ? http_on(conn, "POST", path, "Content-Type: application/x-www-form-urlencoded\r\n", form->p, form->n, out) : 0;
    if (conn) pClose(conn);
    if (inet) pClose(inet);
    return st;
}

static int take_access(const char *body)
{
    Str v = {0};
    int ok = j_get_str(body, "access_token", &v) && v.n && v.n < sizeof g_google.access;
    if (ok)
    {
        lstrcpyA(g_google.access, v.p);
        g_google.until = now_ms() + (i64)(j_get_num(body, "expires_in") * 1000) - 120000;
        g_google.dead = 0;
    }
    s_free(&v);
    return ok;
}

static const char *google_access(void)
{
    if (g_google.dead) return "google sign-in expired";
    if (g_google.access[0] && now_ms() < g_google.until) return NULL;
    Str form = {0}, out = {0}, v = {0};
    const char *err = NULL;
    form_field(&form, "client_id", GOOGLE_ID);
    form_field(&form, "client_secret", GOOGLE_SECRET);
    form_field(&form, "refresh_token", g_google.refresh);
    form_field(&form, "grant_type", "refresh_token");
    int st = google_post("/token", &form, &out);
    if (st == 200 && take_access(out.p)) google_save();
    else if (st == 400 && j_get_str(out.p, "error", &v) && strcmp(v.p, "invalid_grant") == 0)
    {
        g_google.dead = 1;
        google_save();
        err = "google sign-in expired";
    }
    else err = "google token refresh failed";
    s_free(&form);
    s_free(&out);
    s_free(&v);
    return err;
}

static int drive(const char *method, const char *path, const char *ctype, const char *body, size_t n, Str *out)
{
    static HINTERNET inet;
    Str h = {0};
    if (!net_load()) return 0;
    if (!inet) inet = pOpen("Ebbmark/" VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (inet && !g_drive) g_drive = pConnect(inet, "www.googleapis.com", INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!g_drive) return 0;
    s_cat(&h, "Authorization: Bearer ");
    s_cat(&h, g_google.access);
    s_cat(&h, "\r\n");
    if (ctype) { s_cat(&h, "Content-Type: "); s_cat(&h, ctype); s_cat(&h, "\r\n"); }
    int st = http_on(g_drive, method, path, h.p, body, n, out);
    s_free(&h);
    return st;
}

static Peer *peer_find(const char *id)
{
    for (int i = 0; i < g_npeers; i++)
        if (strcmp(g_peers[i].id, id) == 0) return &g_peers[i];
    return NULL;
}

static Peer *peer_add(const char *id, const char *name, const char *stamp)
{
    g_peers = (Peer *)realloc(g_peers, sizeof(Peer) * (g_npeers + 1));
    Peer *p = &g_peers[g_npeers++];
    memset(p, 0, sizeof *p);
    lstrcpynA(p->id, id, sizeof p->id);
    lstrcpynA(p->name, name, sizeof p->name);
    lstrcpynA(p->stamp, stamp, sizeof p->stamp);
    return p;
}

static void peers_load(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, PEERS_FILE);
    if (read_file(path, &s))
        for (char *line = s.p, *next; line && *line; line = next)
        {
            char *f[5];
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            int n = split(line, f, 5);
            if (line[0] == 'S' && n >= 3) { g_sent = _strtoui64(f[1], NULL, 10); g_sent_at = _atoi64(f[2]); }
            else if (line[0] == 'P' && n >= 5) s_cat(&peer_add(f[1], f[2], f[3])->text, f[4]);
        }
    s_free(&s);
}

static void peers_save(void)
{
    Str s = {0};
    s_fmt(&s, "S\t%I64u\t%I64d\n", g_sent, g_sent_at);
    for (int i = 0; i < g_npeers; i++)
    {
        Peer *p = &g_peers[i];
        if (!p->text.n) continue;
        s_fmt(&s, "P\t%s\t%s\t%s\t", p->id, p->name, p->stamp);
        view_text(&s, p->text.p);
        s_cat(&s, "\n");
    }
    write_in(g_store, PEERS_FILE, s.p, s.n);
    s_free(&s);
}

static void drive_prefix(char *out) { sprintf(out, "%08x%08x-", (unsigned)(fnv64(g_account, strlen(g_account)) >> 32), (unsigned)fnv64(g_account, strlen(g_account))); }

static void drive_delete(const char *id)
{
    char path[200];
    _snprintf(path, sizeof path - 1, "/drive/v3/files/%s", id);
    path[sizeof path - 1] = 0;
    drive("DELETE", path, NULL, NULL, 0, NULL);
}

static u64 payload_mark(const char *payload)
{
    Str s = {0}, v = {0};
    static const char *TEXTS[] = {"name", "device", "ver"};
    for (int i = 0; i < 3; i++)
        if (j_get_str(payload, TEXTS[i], &v)) { s_cat(&s, v.p); s_cat(&s, "|"); }
    const char *e, *a = j_get_raw(payload, "alloc", &e);
    s_fmt(&s, "%I64d|%.0f|%.2f|%.1f|%.2f|%.2f", (i64)j_get_num(payload, "cycleEnd"), j_get_num(payload, "units"), j_get_num(payload, "pct"), j_get_num(payload, "weekly"), j_get_num(payload, "chat"), a ? strtod(a, NULL) : -1.0);
    u64 h = fnv64(s.p, s.n);
    s_free(&s);
    s_free(&v);
    return h;
}

static const char *drive_send(const char *payload, const char *name, const char *id, i64 now)
{
    char path[200];
    Str body = {0};
    u64 mark = payload_mark(payload);
    int st;
    if (id[0] && mark == g_sent && now - g_sent_at < UPLOAD_KEEP_MS) return NULL;
    if (id[0])
    {
        _snprintf(path, sizeof path - 1, "/upload/drive/v3/files/%s?uploadType=media&fields=id", id);
        path[sizeof path - 1] = 0;
        st = drive("PATCH", path, "application/json", payload, strlen(payload), NULL);
    }
    else
    {
        s_cat(&body, "--" DRIVE_BOUNDARY "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n{\"name\":\"");
        s_cat(&body, name);
        s_cat(&body, "\",\"parents\":[\"appDataFolder\"]}\r\n--" DRIVE_BOUNDARY "\r\nContent-Type: application/json\r\n\r\n");
        s_cat(&body, payload);
        s_cat(&body, "\r\n--" DRIVE_BOUNDARY "--\r\n");
        st = drive("POST", "/upload/drive/v3/files?uploadType=multipart&fields=id", "multipart/related; boundary=" DRIVE_BOUNDARY, body.p, body.n, NULL);
    }
    s_free(&body);
    if (st != 200) return "google upload failed";
    g_sent = mark;
    g_sent_at = now;
    return NULL;
}

static const char *drive_sync(const char *payload, i64 now)
{
    char prefix[24], mine[64], my_id[96] = "", path[200];
    Str out = {0}, id = {0}, name = {0}, stamp = {0};
    const char *err = google_access(), *e, *fe;
    if (err) return err;
    drive_prefix(prefix);
    _snprintf(mine, sizeof mine, "%s%s", prefix, g_mid);
    int st = drive("GET", "/drive/v3/files?spaces=appDataFolder&pageSize=1000&orderBy=modifiedTime%20desc&fields=files(id,name,modifiedTime)", NULL, NULL, 0, &out);
    if (st == 401) { g_google.access[0] = 0; google_save(); }
    const char *files = st == 200 ? j_get_raw(out.p, "files", &fe) : NULL, *it = files;
    if (!files || *files != '[') { s_free(&out); return st == 403 ? "google drive refused (is the Drive API on?)" : "google file list failed"; }
    while (arr_next(&it, &e))
    {
        if (!j_get_str(e, "id", &id) || !j_get_str(e, "name", &name) || !j_get_str(e, "modifiedTime", &stamp)) continue;
        if (!id.n || id.n >= sizeof my_id || strspn(id.p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != id.n) continue;
        if (strcmp(name.p, mine) == 0) { if (my_id[0]) drive_delete(id.p); else lstrcpyA(my_id, id.p); continue; }
        if (parse_iso(stamp.p) < now - PEER_KEEP_MS) { drive_delete(id.p); continue; }
        if (strncmp(name.p, prefix, strlen(prefix)) != 0) continue;
        Peer *p = peer_find(id.p);
        if (p && p->text.n && strcmp(p->stamp, stamp.p) == 0) { p->seen = 1; continue; }
        if (!p) p = peer_add(id.p, name.p, "");
        p->seen = 1;
        Str text = {0};
        _snprintf(path, sizeof path - 1, "/drive/v3/files/%s?alt=media", id.p);
        path[sizeof path - 1] = 0;
        if (drive("GET", path, NULL, NULL, 0, &text) == 200 && text.n && text.p[0] == '{')
        {
            s_free(&p->text);
            p->text = text;
            lstrcpynA(p->stamp, stamp.p, sizeof p->stamp);
        }
        else s_free(&text);
    }
    int w = 0;
    for (int i = 0; i < g_npeers; i++)
        if (g_peers[i].seen) g_peers[w++] = g_peers[i];
    g_npeers = w;
    err = drive_send(payload, mine, my_id, now);
    s_free(&out);
    s_free(&id);
    s_free(&name);
    s_free(&stamp);
    return err;
}

static int sha256(const char *data, size_t n, unsigned char *hash)
{
    HMODULE m = LoadLibraryW(L"bcrypt.dll");
    BCryptOpenAlgorithmProvider_t open = m ? (BCryptOpenAlgorithmProvider_t)GetProcAddress(m, "BCryptOpenAlgorithmProvider") : NULL;
    BCryptCreateHash_t create = m ? (BCryptCreateHash_t)GetProcAddress(m, "BCryptCreateHash") : NULL;
    BCryptHashData_t add = m ? (BCryptHashData_t)GetProcAddress(m, "BCryptHashData") : NULL;
    BCryptFinishHash_t finish = m ? (BCryptFinishHash_t)GetProcAddress(m, "BCryptFinishHash") : NULL;
    BCryptGetProperty_t prop = m ? (BCryptGetProperty_t)GetProcAddress(m, "BCryptGetProperty") : NULL;
    void *alg = NULL, *h = NULL;
    ULONG cb = 0, got = 0;
    if (!open || !create || !add || !finish || !prop || open(&alg, L"SHA256", NULL, 0) || prop(alg, L"ObjectLength", (PUCHAR)&cb, sizeof cb, &got, 0)) return 0;
    unsigned char *obj = (unsigned char *)malloc(cb);
    return !create(alg, &h, obj, cb, NULL, 0, 0) && !add(h, (PUCHAR)data, (ULONG)n, 0) && !finish(h, hash, 32, 0);
}

static void base64url(const unsigned char *b, int n, char *out)
{
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    unsigned v = 0;
    int bits = 0;
    for (int i = 0; i < n; i++)
        for (v = v << 8 | b[i], bits += 8; bits >= 6; bits -= 6) *out++ = T[v >> (bits - 6) & 63];
    if (bits) *out++ = T[v << (6 - bits) & 63];
    *out = 0;
}

static int query_value(const char *req, const char *key, Str *out)
{
    const char *end = strpbrk(req, "\r\n"), *q = strchr(req, '?');
    size_t k = strlen(key);
    s_clear(out);
    s_add(out, "", 0);
    if (!q || (end && q > end)) return 0;
    for (q++; *q && *q != ' '; q += *q == '&')
    {
        size_t n = strcspn(q, "& \r\n");
        if (n > k && strncmp(q, key, k) == 0 && q[k] == '=')
        {
            for (const char *p = q + k + 1; p < q + n; p++)
            {
                unsigned v;
                char c = *p == '+' ? ' ' : *p;
                if (*p == '%' && p + 2 < q + n && sscanf(p + 1, "%2x", &v) == 1) { c = (char)v; p += 2; }
                s_add(out, &c, 1);
            }
            return 1;
        }
        q += n;
        if (*q != '&') break;
    }
    return 0;
}

static SOCKET login_listen(int *port)
{
    WSADATA w;
    struct sockaddr_in a;
    int n = sizeof a;
    if (WSAStartup(MAKEWORD(2, 2), &w)) return INVALID_SOCKET;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s == INVALID_SOCKET || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4) || getsockname(s, (struct sockaddr *)&a, &n)) return INVALID_SOCKET;
    *port = ntohs(a.sin_port);
    return s;
}

static SOCKET login_answer(SOCKET ls, const char *state, HANDLE stop, Str *code)
{
    DWORD start = GetTickCount();
    Str v = {0};
    while (GetTickCount() - start < LOGIN_WAIT_MS && WaitForSingleObject(stop, 0) != WAIT_OBJECT_0)
    {
        fd_set set;
        struct timeval tv = {0, 300000};
        FD_ZERO(&set);
        FD_SET(ls, &set);
        if (select(0, &set, NULL, NULL, &tv) <= 0) continue;
        SOCKET s = accept(ls, NULL, NULL);
        if (s == INVALID_SOCKET) continue;
        char req[8193];
        int n = 0, got;
        DWORD wait = 3000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&wait, sizeof wait);
        while (n < 8192 && (got = recv(s, req + n, 8192 - n, 0)) > 0)
        {
            n += got;
            req[n] = 0;
            if (strstr(req, "\r\n\r\n")) break;
        }
        req[n] = 0;
        if (strncmp(req, "GET /?", 6) == 0 && query_value(req, "state", &v) && strcmp(v.p, state) == 0)
        {
            query_value(req, "code", code);
            s_free(&v);
            return s;
        }
        s_clear(&v);
        s_cat(&v, "not found");
        respond(s, 404, "text/plain", &v);
        closesocket(s);
    }
    s_free(&v);
    return INVALID_SOCKET;
}

static const char *login_finish(const char *code, const char *verifier, const char *redirect)
{
    Str form = {0}, out = {0}, v = {0};
    const char *err = NULL, *e;
    form_field(&form, "code", code);
    form_field(&form, "client_id", GOOGLE_ID);
    form_field(&form, "client_secret", GOOGLE_SECRET);
    form_field(&form, "redirect_uri", redirect);
    form_field(&form, "grant_type", "authorization_code");
    form_field(&form, "code_verifier", verifier);
    memset(&g_google, 0, sizeof g_google);
    if (google_post("/token", &form, &out) != 200 || !take_access(out.p) || !j_get_str(out.p, "refresh_token", &v) || !v.n || v.n >= sizeof g_google.refresh)
        err = TR("구글 로그인을 마치지 못했어요. 다시 시도해 주세요.", "Could not finish signing in to Google. Please try again.");
    else
    {
        lstrcpyA(g_google.refresh, v.p);
        int st = drive("GET", "/drive/v3/about?fields=user(emailAddress)", NULL, NULL, 0, &out);
        const char *user = st == 200 ? j_get_raw(out.p, "user", &e) : NULL;
        if (user && j_get_str(user, "emailAddress", &v)) lstrcpynA(g_google.email, v.p, sizeof g_google.email);
        if (st == 403) err = TR("드라이브 권한이 없어요. 로그인할 때 권한을 허용해 주세요.", "Drive access is missing. Please allow it when signing in.");
        else if (other_account()) err = TR("Codex 계정과 다른 구글 계정이에요. Codex와 같은 계정으로 로그인해 주세요.", "This is not the account you use for Codex. Please sign in with the same account.");
        else if (!google_save()) err = TR("로그인 정보를 저장하지 못했어요.", "Could not save the sign-in.");
        if (st != 200)
        {
            char msg[64];
            sprintf(msg, "drive about status %d", st);
            log_to(L"google.log", msg);
        }
    }
    s_free(&form);
    s_free(&out);
    s_free(&v);
    return err;
}

static int login_main(void)
{
    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, L"Local\\EbbmarkLoginStop");
    SetEvent(stop);
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\EbbmarkLogin");
    DWORD held = WaitForSingleObject(mutex, 5000);
    if (held != WAIT_OBJECT_0 && held != WAIT_ABANDONED) return 1;
    ResetEvent(stop);
    load_config();
    char verifier[65], state[33], challenge[48], redirect[64];
    unsigned char hash[32];
    wchar_t wide[2048];
    int port = 0;
    Str url = {0}, code = {0}, b = {0};
    SOCKET ls = login_listen(&port);
    if (!google_ready() || ls == INVALID_SOCKET || !random_hex(verifier) || !random_hex(verifier + 32) || !random_hex(state) || !sha256(verifier, 64, hash)) return 1;
    base64url(hash, 32, challenge);
    sprintf(redirect, "http://127.0.0.1:%d", port);
    s_cat(&url, "https://accounts.google.com/o/oauth2/v2/auth?response_type=code&access_type=offline&prompt=consent&code_challenge_method=S256");
    form_field(&url, "client_id", GOOGLE_ID);
    form_field(&url, "redirect_uri", redirect);
    form_field(&url, "scope", "https://www.googleapis.com/auth/drive.appdata");
    form_field(&url, "code_challenge", challenge);
    form_field(&url, "state", state);
    if (strchr(g_mine.email, '@')) form_field(&url, "login_hint", g_mine.email);
    if (!to_wide(url.p, wide, 2048) || (INT_PTR)ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL) <= 32) return 1;
    SOCKET s = login_answer(ls, state, stop, &code);
    closesocket(ls);
    if (s == INVALID_SOCKET) return 1;
    const char *err = code.n ? login_finish(code.p, verifier, redirect) : TR("로그인을 취소했어요.", "Sign-in was cancelled.");
    page_head(&b, TR("Ebbmark 구글 연결", "Ebbmark Google sync"));
    s_cat(&b, "<p>");
    html(&b, err ? err : TR("연결됐어요. 이 창은 닫아도 돼요.\n다른 PC에서도 같은 구글 계정으로 로그인하면 합쳐져요.", "Connected. You can close this window.\nSign in with the same Google account on your other PCs to combine them."));
    s_cat(&b, "</p></main>");
    respond(s, 200, "text/html", &b);
    closesocket(s);
    log_to(L"google.log", err ? "sign-in failed" : "signed in");
    if (!err) ask_refresh();
    return err != NULL;
}

static int own_file(const char *name)
{
    const char *dash = strrchr(name, '-');
    return dash && strcmp(dash + 1, g_mid) == 0;
}

static int logout_main(void)
{
    wchar_t path[PATH_CAP];
    Str out = {0}, id = {0}, name = {0};
    const char *e, *fe;
    load_config();
    if (!google_read()) return 0;
    if (!google_access() && drive("GET", "/drive/v3/files?spaces=appDataFolder&pageSize=1000&fields=files(id,name)", NULL, NULL, 0, &out) == 200)
    {
        const char *it = j_get_raw(out.p, "files", &fe);
        while (it && arr_next(&it, &e))
            if (j_get_str(e, "id", &id) && j_get_str(e, "name", &name) && own_file(name.p)) drive_delete(id.p);
    }
    wpath(path, g_data, GOOGLE_FILE);
    DeleteFileW(path);
    wpath(path, g_store, PEERS_FILE);
    DeleteFileW(path);
    ask_refresh();
    return 0;
}
