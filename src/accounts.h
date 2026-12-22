#define MAX_LOGINS 8

typedef struct { char id[64], email[96]; } Account;
static Account g_mine, g_logins[MAX_LOGINS];
static int g_nlogins;

static void account_store(const char *id, wchar_t *out)
{
    wchar_t name[32];
    wsprintfW(name, L"%08x%08x", (unsigned)(fnv64(id, strlen(id)) >> 32), (unsigned)fnv64(id, strlen(id)));
    wpath(out, g_data, name);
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

static void account_set(const Account *a)
{
    static const wchar_t *OWN[] = {L"state.tsv", L"rec3.bin", L"server.tsv", L"payload.json", VIEW_FILE, L"peers.tsv"};
    wchar_t path[PATH_CAP], store[PATH_CAP];
    Str s = {0};
    if (strcmp(a->id, g_account) == 0) return;
    account_store(g_account, store);
    int had = g_account[0] != 0;
    s_fmt(&s, "%s	%s", a->id, a->email);
    int ok = write_atomic(L"account.tsv", s.p, s.n);
    s_free(&s);
    if (!ok) return;
    account_load();
    for (int i = 0; had && i < 6; i++) { wpath(path, store, OWN[i]); DeleteFileW(path); }
    if (had) RemoveDirectoryW(store);
}

static int login_index(const char *id)
{
    for (int i = 0; i < g_nlogins; i++)
        if (strcmp(g_logins[i].id, id) == 0) return i;
    return -1;
}

static int login_file(int i, Str *raw)
{
    wchar_t p[PATH_CAP];
    lstrcpyW(p, g_dirs[i].path);
    wchar_t *slash = wcsrchr(p, L'\\');
    if (!slash) return 0;
    lstrcpyW(slash + 1, L"auth.json");
    return read_file(p, raw) && raw->n;
}

static void token_email(const char *token, char *out, size_t cap)
{
    const char *p = strchr(token, '.');
    Str json = {0}, v = {0};
    unsigned bits = 0;
    int have = 0;
    for (p = p ? p + 1 : ""; *p && *p != '.'; p++)
    {
        int c = *p, d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
        if (d < 0) break;
        bits = bits << 6 | (unsigned)d;
        have += 6;
        if (have < 8) continue;
        have -= 8;
        char b = (char)(bits >> have);
        s_add(&json, &b, 1);
    }
    out[0] = 0;
    if (json.n && j_get_str(json.p, "email", &v)) lstrcpynA(out, v.p, (int)cap);
    for (char *c = out; *c; c++)
        if (*c == '\t' || *c == '\n' || *c == '\r') *c = ' ';
    s_free(&json);
    s_free(&v);
}

static void find_logins(void)
{
    Str raw = {0}, v = {0};
    collect_roots();
    g_nlogins = 0;
    for (int i = 0; i < g_ndirs && g_nlogins < MAX_LOGINS; i++)
    {
        const char *te, *tok = login_file(i, &raw) ? j_get_raw(raw.p, "tokens", &te) : NULL;
        if (!tok || *tok != '{' || !j_get_str(tok, "account_id", &v) || !v.n || v.n >= sizeof g_logins[0].id) continue;
        if (login_index(v.p) >= 0) continue;
        Account *a = &g_logins[g_nlogins++];
        lstrcpyA(a->id, v.p);
        a->email[0] = 0;
        if (j_get_str(tok, "id_token", &v)) token_email(v.p, a->email, sizeof a->email);
        if (!a->email[0]) _snprintf(a->email, sizeof a->email, "Codex %.8s", a->id);
    }
    s_free(&raw);
    s_free(&v);
}
