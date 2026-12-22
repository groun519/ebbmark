#include <wincrypt.h>
#include "google_key.h"

#define GOOGLE_FILE L"google.bin"
#define LOGIN_WAIT_MS 300000

typedef struct { char refresh[512], email[96], access[2600]; i64 until; int dead, old; } Google;

static Google g_google;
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

static int google_load(void)
{
    wchar_t path[PATH_CAP];
    Str raw = {0}, s = {0};
    char *f[6];
    int n = 0;
    memset(&g_google, 0, sizeof g_google);
    wpath(path, g_data, GOOGLE_FILE);
    if (read_file(path, &raw) && raw.n && seal("CryptUnprotectData", raw.p, raw.n, &s) && (n = split(s.p, f, 6)) >= 5)
    {
        lstrcpynA(g_google.refresh, f[0], sizeof g_google.refresh);
        lstrcpynA(g_google.email, f[1], sizeof g_google.email);
        lstrcpynA(g_google.access, f[2], sizeof g_google.access);
        g_google.until = _atoi64(f[3]);
        g_google.old = n < 6;
        g_google.dead = g_google.old || atoi(f[4]);
    }
    s_free(&raw);
    s_free(&s);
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
    s_fmt(&s, "\t%I64d\t%d\t2", g_google.until, g_google.dead);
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

static int google_call(const char *host, HINTERNET *conn, const char *method, const char *path, const char *body, Str *out)
{
    static HINTERNET inet;
    Str h = {0};
    if (!net_load()) return 0;
    if (!inet) inet = pOpen("Ebbmark/" VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (inet && !*conn) *conn = pConnect(inet, host, INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!*conn) return 0;
    s_cat(&h, "Authorization: Bearer ");
    s_cat(&h, g_google.access);
    s_cat(&h, body ? "\r\nContent-Type: application/json\r\n" : "\r\n");
    int st = http_on(*conn, method, path, h.p, body, body ? strlen(body) : 0, out);
    s_free(&h);
    return st;
}

static int drive(const char *method, const char *path, const char *body, Str *out) { return google_call("www.googleapis.com", &g_drive, method, path, body, out); }

#include "share.h"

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
    static Google old, next;
    old = google_load() ? g_google : next;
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
        int st = drive("GET", "/drive/v3/about?fields=user(emailAddress)", NULL, &out);
        const char *user = st == 200 ? j_get_raw(out.p, "user", &e) : NULL;
        if (user && j_get_str(user, "emailAddress", &v)) lstrcpynA(g_google.email, v.p, sizeof g_google.email);
        if (st == 403) err = TR("드라이브 권한이 없어요. 로그인할 때 권한을 허용해 주세요.", "Drive access is missing. Please allow it when signing in.");
        else if (old.refresh[0] && (old.old || (g_google.email[0] && _stricmp(old.email, g_google.email) != 0)))
        {
            next = g_google;
            g_google = old;
            google_forget();
            g_google = next;
            rooms_clear();
        }
        if (!err && !google_save()) err = TR("로그인 정보를 저장하지 못했어요.", "Could not save the sign-in.");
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

static int login_main(const char *cmd)
{
    char join[96] = "";
    const char *arg = strstr(cmd, "--join ");
    if (arg) sscanf(arg + 7, "%95s", join);
    if (arg && !id_ok(join)) return 1;
    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, L"Local\\EbbmarkLoginStop");
    SetEvent(stop);
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\EbbmarkLogin");
    DWORD held = WaitForSingleObject(mutex, 5000);
    if (held != WAIT_OBJECT_0 && held != WAIT_ABANDONED) return 1;
    ResetEvent(stop);
    load_config();
    google_load();
    if (arg && !g_account[0]) return 1;
    char verifier[65], state[33], challenge[48], redirect[64];
    unsigned char hash[32];
    wchar_t wide[2048];
    int port = 0;
    Str url = {0}, code = {0}, b = {0};
    SOCKET ls = login_listen(&port);
    if (!google_ready() || ls == INVALID_SOCKET || !random_hex(verifier) || !random_hex(verifier + 32) || !random_hex(state) || !sha256(verifier, 64, hash)) return 1;
    base64url(hash, 32, challenge);
    sprintf(redirect, "http://127.0.0.1:%d", port);
    s_cat(&url, "https://accounts.google.com/o/oauth2/v2/auth?response_type=code&access_type=offline&code_challenge_method=S256");
    form_field(&url, "client_id", GOOGLE_ID);
    form_field(&url, "redirect_uri", redirect);
    form_field(&url, "scope", "https://www.googleapis.com/auth/drive.file");
    form_field(&url, "prompt", arg ? "consent" : "select_account consent");
    if (arg)
    {
        form_field(&url, "trigger_onepick", "true");
        form_field(&url, "file_ids", join);
        if (g_google.email[0]) form_field(&url, "login_hint", g_google.email);
    }
    form_field(&url, "code_challenge", challenge);
    form_field(&url, "state", state);
    if (!to_wide(url.p, wide, 2048) || (INT_PTR)ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL) <= 32) return 1;
    SOCKET s = login_answer(ls, state, stop, &code);
    closesocket(ls);
    if (s == INVALID_SOCKET) return 1;
    const char *err = code.n ? login_finish(code.p, verifier, redirect) : TR("로그인을 취소했어요.", "Sign-in was cancelled.");
    if (!err && arg) err = share_join(join);
    page_head(&b, arg ? TR("Ebbmark 초대", "Ebbmark invitation") : TR("Ebbmark 구글 연결", "Ebbmark Google link"));
    s_cat(&b, "<p>");
    html(&b, err ? err : arg ? TR("들어갔어요. 이 창은 닫아도 돼요.", "You are in. You can close this window.")
                             : TR("연결됐어요. 이 창은 닫아도 돼요.\n다른 PC에서도 같은 구글 계정으로 로그인하면 합쳐져요.", "Connected. You can close this window.\nSign in with the same Google account on your other PCs to combine them."));
    s_cat(&b, "</p></main>");
    respond(s, 200, "text/html", &b);
    closesocket(s);
    log_to(L"google.log", err ? "sign-in failed" : "signed in");
    if (!err) ask_refresh();
    return err != NULL;
}

static int logout_main(void)
{
    wchar_t path[PATH_CAP];
    load_config();
    if (!google_load()) return 0;
    google_forget();
    wpath(path, g_data, GOOGLE_FILE);
    DeleteFileW(path);
    rooms_clear();
    ask_refresh();
    return 0;
}
