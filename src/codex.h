#define CODEX_PAGE L"https://openai.com/codex/"
#define CODEX_LOGIN_HOST "https://auth.openai.com/"
#define CODEX_ADDED L"added.tsv"
#define CODEX_START_MS 60000
#define CODEX_LOGIN_MS 600000

enum { ADD_DONE, ADD_FAILED, ADD_STOPPED };

typedef struct { HANDLE proc, in, out; Str buf; } Codex;

static int is_file(const wchar_t *path)
{
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int env_file(const wchar_t *env, const wchar_t *rest, wchar_t *out)
{
    wchar_t v[PATH_CAP];
    DWORD n = GetEnvironmentVariableW(env, v, PATH_CAP);
    if (!n || n + lstrlenW(rest) + 2 >= PATH_CAP) return 0;
    wpath(out, v, rest);
    return is_file(out);
}

static int codex_exe(wchar_t *out)
{
    static const wchar_t *LOCAL[] = {L"OpenAI\\Codex\\bin\\codex.exe", L"Microsoft\\WinGet\\Links\\codex.exe"};
    static const wchar_t *NPM[] = {
        L"npm\\node_modules\\@openai\\codex\\node_modules\\@openai\\codex-win32-x64\\vendor\\x86_64-pc-windows-msvc\\codex\\codex.exe",
        L"npm\\node_modules\\@openai\\codex\\vendor\\x86_64-pc-windows-msvc\\codex\\codex.exe"};
    for (int i = 0; i < 2; i++)
        if (env_file(L"LOCALAPPDATA", LOCAL[i], out)) return 1;
    DWORD n = SearchPathW(NULL, L"codex.exe", NULL, PATH_CAP, out, NULL);
    if (n && n < PATH_CAP) return 1;
    for (int i = 0; i < 2; i++)
        if (env_file(L"APPDATA", NPM[i], out)) return 1;
    return 0;
}

static void codex_close(Codex *c)
{
    if (c->in) CloseHandle(c->in);
    if (c->proc && WaitForSingleObject(c->proc, 5000) != WAIT_OBJECT_0)
    {
        TerminateProcess(c->proc, 1);
        WaitForSingleObject(c->proc, 5000);
    }
    if (c->proc) CloseHandle(c->proc);
    if (c->out) CloseHandle(c->out);
    s_free(&c->buf);
    memset(c, 0, sizeof *c);
}

static int codex_send(Codex *c, const char *line)
{
    Str s = {0};
    DWORD put = 0;
    s_cat(&s, line);
    s_cat(&s, "\n");
    int ok = WriteFile(c->in, s.p, (DWORD)s.n, &put, NULL) && put == s.n;
    s_free(&s);
    return ok;
}

static int codex_line(Codex *c, DWORD wait, HANDLE stop, Str *line)
{
    DWORD start = GetTickCount(), avail, got;
    for (;;)
    {
        char *nl = c->buf.n ? memchr(c->buf.p, '\n', c->buf.n) : NULL;
        if (nl)
        {
            size_t n = nl - c->buf.p;
            s_clear(line);
            s_add(line, c->buf.p, n);
            memmove(c->buf.p, nl + 1, c->buf.n - n);
            c->buf.n -= n + 1;
            return 1;
        }
        if (!PeekNamedPipe(c->out, NULL, 0, NULL, &avail, NULL)) return 0;
        if (avail)
        {
            if (!ReadFile(c->out, g_buf, sizeof g_buf, &got, NULL) || !got) return 0;
            s_add(&c->buf, g_buf, got);
            continue;
        }
        if (GetTickCount() - start > wait || (stop && WaitForSingleObject(stop, 0) == WAIT_OBJECT_0)) return 0;
        Sleep(50);
    }
}

static int codex_call(Codex *c, int id, const char *method, const char *params, HANDLE stop, Str *line)
{
    char req[400];
    const char *e;
    DWORD start = GetTickCount();
    _snprintf(req, sizeof req - 1, "{\"id\":%d,\"method\":\"%s\",\"params\":%s}", id, method, params);
    req[sizeof req - 1] = 0;
    if (!codex_send(c, req)) return 0;
    while (GetTickCount() - start < CODEX_START_MS && codex_line(c, CODEX_START_MS, stop, line))
        if (!j_get_raw(line->p, "method", &e) && (int)j_get_num(line->p, "id") == id) return j_get_raw(line->p, "result", &e) != NULL;
    return 0;
}

static int codex_open(Codex *c, const wchar_t *home, HANDLE stop)
{
    static const wchar_t *KEYS[] = {L"CODEX_HOME", L"OPENAI_API_KEY", L"CODEX_API_KEY", L"CODEX_ACCESS_TOKEN"};
    wchar_t exe[PATH_CAP], cmd[PATH_CAP + 128], old[PATH_CAP];
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE in = NULL, out = NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(c, 0, sizeof *c);
    if (!codex_exe(exe) || !CreatePipe(&in, &c->in, &sa, 0) || !CreatePipe(&c->out, &out, &sa, 0)) return 0;
    SetHandleInformation(c->in, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(c->out, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = out;
    si.hStdError = nul;
    lstrcpyW(cmd, L"\"");
    lstrcatW(cmd, exe);
    lstrcatW(cmd, L"\" app-server -c cli_auth_credentials_store=file");
    DWORD had = GetEnvironmentVariableW(KEYS[0], old, PATH_CAP);
    for (int i = 1; i < 4; i++) SetEnvironmentVariableW(KEYS[i], NULL);
    SetEnvironmentVariableW(KEYS[0], home);
    int ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, home, &si, &pi);
    SetEnvironmentVariableW(KEYS[0], had && had < PATH_CAP ? old : NULL);
    CloseHandle(in);
    CloseHandle(out);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { codex_close(c); return 0; }
    CloseHandle(pi.hThread);
    c->proc = pi.hProcess;
    Str line = {0};
    ok = codex_call(c, 1, "initialize", "{\"clientInfo\":{\"name\":\"ebbmark\",\"title\":\"Ebbmark\",\"version\":\"" VERSION "\"}}", stop, &line) && codex_send(c, "{\"method\":\"initialized\"}");
    s_free(&line);
    if (!ok) codex_close(c);
    return ok;
}

static void home_trim(const wchar_t *home)
{
    wchar_t p[PATH_CAP];
    WIN32_FIND_DATAW fd;
    wpath(p, home, L"*");
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if (lstrcmpW(fd.cFileName, L".") == 0 || lstrcmpW(fd.cFileName, L"..") == 0) continue;
        if (lstrcmpiW(fd.cFileName, L"auth.json") == 0 || lstrcmpiW(fd.cFileName, L"sessions") == 0) continue;
        wpath(p, home, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) tree_delete(p); else DeleteFileW(p);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void codex_refresh(const wchar_t *home)
{
    Codex c;
    Str line = {0};
    int ok = codex_open(&c, home, NULL) && codex_call(&c, 2, "account/read", "{\"refreshToken\":true}", NULL, &line);
    codex_close(&c);
    home_trim(home);
    log_to(L"codex.log", ok ? "sign-in renewed" : "could not renew the sign-in");
    s_free(&line);
}

static int codex_sign_in(const wchar_t *home, HANDLE stop)
{
    Codex c;
    Str line = {0}, url = {0}, id = {0}, v = {0};
    wchar_t wide[4096];
    const char *e;
    int done = 0;
    if (codex_open(&c, home, stop) && codex_call(&c, 2, "account/login/start", "{\"type\":\"chatgpt\"}", stop, &line))
    {
        const char *r = j_get_raw(line.p, "result", &e);
        int ok = r && j_get_str(r, "authUrl", &url) && j_get_str(r, "loginId", &id) && strncmp(url.p, CODEX_LOGIN_HOST, sizeof CODEX_LOGIN_HOST - 1) == 0;
        ok = ok && to_wide(url.p, wide, 4096) && (INT_PTR)ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL) > 32;
        DWORD start = GetTickCount();
        while (ok && GetTickCount() - start < CODEX_LOGIN_MS && codex_line(&c, CODEX_LOGIN_MS, stop, &line))
        {
            if (!j_get_str(line.p, "method", &v) || strcmp(v.p, "account/login/completed") != 0) continue;
            const char *p = j_get_raw(line.p, "params", &e);
            if (!p || !j_get_str(p, "loginId", &v) || strcmp(v.p, id.p) != 0) continue;
            const char *yes = j_get_raw(p, "success", &e);
            done = yes && *yes == 't';
            break;
        }
    }
    codex_close(&c);
    s_free(&line);
    s_free(&url);
    s_free(&id);
    s_free(&v);
    return done;
}

static int codex_login_main(void)
{
    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, L"Local\\EbbmarkCodexStop");
    SetEvent(stop);
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\EbbmarkCodex");
    DWORD held = WaitForSingleObject(mutex, 15000);
    if (held != WAIT_OBJECT_0 && held != WAIT_ABANDONED) return ADD_FAILED;
    ResetEvent(stop);
    load_config();
    wchar_t root[PATH_CAP], fresh[PATH_CAP], home[PATH_CAP], from[PATH_CAP], to[PATH_CAP];
    Str raw = {0}, s = {0};
    Account a;
    wpath(root, g_data, CODEX_HOMES);
    wpath(fresh, root, L"new");
    CreateDirectoryW(root, NULL);
    tree_delete(fresh);
    CreateDirectoryW(fresh, NULL);
    int res = ADD_FAILED;
    if (codex_sign_in(fresh, stop))
    {
        wpath(from, fresh, L"auth.json");
        if (read_file(from, &raw) && login_parse(raw.p, &a, NULL))
        {
            find_logins();
            int at = login_index(a.id);
            if (at < 0 || g_logins[at].own)
            {
                account_home(a.id, home);
                CreateDirectoryW(home, NULL);
                wpath(to, home, L"sessions");
                CreateDirectoryW(to, NULL);
                wpath(to, home, L"auth.json");
                if (MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING)) res = ADD_DONE;
            }
            else res = ADD_DONE;
            s_fmt(&s, "%s\t%s", a.id, a.email);
            if (res == ADD_DONE && !write_atomic(CODEX_ADDED, s.p, s.n)) res = ADD_FAILED;
        }
    }
    else if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) res = ADD_STOPPED;
    tree_delete(fresh);
    log_to(L"codex.log", res == ADD_DONE ? "signed in" : res == ADD_STOPPED ? "sign-in restarted" : "sign-in failed");
    s_free(&raw);
    s_free(&s);
    ReleaseMutex(mutex);
    return res;
}
