#define MAX_LOGINS 8
#define CODEX_HOMES L"codex"
#define HIDDEN_FILE L"hidden.tsv"

typedef struct { char id[64], email[96]; int own; } Account;
static Account g_mine, g_logins[MAX_LOGINS];
static int g_nlogins;

static void codex_refresh(const wchar_t *home);

static void hash_name(const char *id, wchar_t *out)
{
    wsprintfW(out, L"%08x%08x", (unsigned)(fnv64(id, strlen(id)) >> 32), (unsigned)fnv64(id, strlen(id)));
}

static void account_store(const char *id, wchar_t *out)
{
    wchar_t name[32];
    hash_name(id, name);
    wpath(out, g_data, name);
}

static void account_home(const char *id, wchar_t *out)
{
    wchar_t name[32], root[PATH_CAP];
    hash_name(id, name);
    wpath(root, g_data, CODEX_HOMES);
    wpath(out, root, name);
}

static void tree_delete(const wchar_t *dir)
{
    wchar_t p[PATH_CAP];
    WIN32_FIND_DATAW fd;
    DWORD a = GetFileAttributesW(dir);
    if (a == INVALID_FILE_ATTRIBUTES || lstrlenW(dir) + MAX_PATH >= PATH_CAP) return;
    wpath(p, dir, L"*");
    HANDLE h = a & FILE_ATTRIBUTE_REPARSE_POINT ? INVALID_HANDLE_VALUE : FindFirstFileW(p, &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (lstrcmpW(fd.cFileName, L".") == 0 || lstrcmpW(fd.cFileName, L"..") == 0) continue;
            wpath(p, dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { tree_delete(p); continue; }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

static void account_load(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    char *f[2];
    memset(&g_mine, 0, sizeof g_mine);
    wpath(path, g_data, L"account.tsv");
    if (read_file(path, &s) && split(s.p, f, 2) == 2)
    {
        lstrcpynA(g_mine.id, f[0], sizeof g_mine.id);
        lstrcpynA(g_mine.email, f[1], sizeof g_mine.email);
    }
    s_free(&s);
    lstrcpyA(g_account, g_mine.id);
    lstrcpyW(g_store, g_data);
    if (!g_account[0]) return;
    account_store(g_account, g_store);
    CreateDirectoryW(g_store, NULL);
}

static int hidden_at(const Str *s, const char *id)
{
    size_t n = strlen(id);
    for (const char *p = s->n ? s->p : ""; *p; p += strcspn(p, "\n"), p += *p == '\n')
        if (strncmp(p, id, n) == 0 && p[n] == '\n') return (int)(p - s->p) + 1;
    return 0;
}

static void account_hide(const char *id, int hide)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_data, HIDDEN_FILE);
    read_file(path, &s);
    int at = hidden_at(&s, id);
    if (!at == !hide) { s_free(&s); return; }
    if (hide) { s_cat(&s, id); s_cat(&s, "\n"); }
    else
    {
        char *p = s.p + at - 1;
        size_t n = strlen(id) + 1;
        memmove(p, p + n, s.n - (p - s.p) - n + 1);
        s.n -= n;
    }
    write_atomic(HIDDEN_FILE, s.p, s.n);
    s_free(&s);
}

static void account_set(const Account *a)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    if (a) account_hide(a->id, 0);
    if (a && strcmp(a->id, g_account) == 0) return;
    if (a) s_fmt(&s, "%s	%s", a->id, a->email);
    wpath(path, g_data, L"account.tsv");
    int ok = a ? write_atomic(L"account.tsv", s.p, s.n) : DeleteFileW(path);
    s_free(&s);
    if (ok) account_load();
}

static int login_index(const char *id)
{
    for (int i = 0; i < g_nlogins; i++)
        if (strcmp(g_logins[i].id, id) == 0) return i;
    return -1;
}

static int login_home(int i, wchar_t *out)
{
    lstrcpyW(out, g_dirs[i].path);
    wchar_t *slash = wcsrchr(out, L'\\');
    if (slash) *slash = 0;
    return slash != NULL;
}

static int login_file(int i, Str *raw)
{
    wchar_t home[PATH_CAP], p[PATH_CAP];
    if (!login_home(i, home)) return 0;
    wpath(p, home, L"auth.json");
    return read_file(p, raw) && raw->n;
}

static int token_json(const char *token, Str *json)
{
    const char *p = strchr(token, '.');
    unsigned bits = 0;
    int have = 0;
    s_clear(json);
    for (p = p ? p + 1 : ""; *p && *p != '.'; p++)
    {
        int c = *p, d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
        if (d < 0) break;
        bits = bits << 6 | (unsigned)d;
        have += 6;
        if (have < 8) continue;
        have -= 8;
        char b = (char)(bits >> have);
        s_add(json, &b, 1);
    }
    return json->n != 0;
}

static i64 token_end(const char *token)
{
    Str json = {0};
    i64 end = token_json(token, &json) ? (i64)(j_get_num(json.p, "exp") * 1000.0) : 0;
    s_free(&json);
    return end;
}

static int login_parse(const char *text, Account *a, i64 *end)
{
    Str v = {0}, json = {0};
    const char *te, *tok = j_get_raw(text, "tokens", &te);
    memset(a, 0, sizeof *a);
    if (tok && *tok == '{' && j_get_str(tok, "account_id", &v) && v.n && v.n < sizeof a->id)
    {
        lstrcpyA(a->id, v.p);
        if (j_get_str(tok, "id_token", &v) && token_json(v.p, &json) && j_get_str(json.p, "email", &v)) lstrcpynA(a->email, v.p, sizeof a->email);
        for (char *c = a->email; *c; c++)
            if (*c == '\t' || *c == '\n' || *c == '\r') *c = ' ';
        if (!a->email[0]) _snprintf(a->email, sizeof a->email, "Codex %.8s", a->id);
        if (end) *end = j_get_str(tok, "access_token", &v) ? token_end(v.p) : 0;
    }
    s_free(&v);
    s_free(&json);
    return a->id[0] != 0;
}

static void find_logins(void)
{
    Str raw = {0};
    collect_roots();
    g_nlogins = 0;
    for (int i = 0; i < g_ndirs && g_nlogins < MAX_LOGINS; i++)
    {
        Account a;
        i64 end = 0;
        if (!login_file(i, &raw) || !login_parse(raw.p, &a, &end) || login_index(a.id) >= 0) continue;
        a.own = g_dirs[i].own;
        if (a.own && end && end < now_ms()) continue;
        g_logins[g_nlogins++] = a;
    }
    s_free(&raw);
}

static void list_logins(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    int n = 0;
    find_logins();
    wpath(path, g_data, HIDDEN_FILE);
    if (read_file(path, &s))
    {
        for (int i = 0; i < g_nlogins; i++)
            if (!hidden_at(&s, g_logins[i].id)) g_logins[n++] = g_logins[i];
        g_nlogins = n;
    }
    s_free(&s);
}

static int account_pick(const char *hash)
{
    wchar_t name[32];
    char text[64];
    list_logins();
    for (int i = 0; i < g_nlogins; i++)
    {
        hash_name(g_logins[i].id, name);
        if (!to_utf8(name, text, sizeof text) || strcmp(text, hash) != 0) continue;
        lstrcpyA(g_account, g_logins[i].id);
        account_store(g_account, g_store);
        CreateDirectoryW(g_store, NULL);
        return 1;
    }
    return 0;
}
