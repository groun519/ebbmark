#define SKY_DAYS 7
#define SKY_SLOTS (SKY_DAYS * 144 + 1)
#define SKY_GAP 30
#define SKY_FASTEST (0.8 / 60)
#define SKY_USUAL (0.2 / 60)
#define DIVES_FILE L"dives.tsv"
#define DIVES_CAP 16

typedef int(WINAPI *sql_open_t)(const char *, void **, int, const char *);
typedef int(WINAPI *sql_wait_t)(void *, int);
typedef int(WINAPI *sql_prepare_t)(void *, const char *, int, void **, const char **);
typedef int(WINAPI *sql_bind_t)(void *, int, double);
typedef int(WINAPI *sql_call_t)(void *);
typedef double(WINAPI *sql_real_t)(void *, int);

static int g_sky_ok;
static double g_sky[SKY_SLOTS];

static void sky_file(const wchar_t *path, i64 base)
{
    static HMODULE m;
    static sql_open_t open;
    static sql_wait_t wait;
    static sql_prepare_t prepare;
    static sql_bind_t bind;
    static sql_call_t step, finalize, close;
    static sql_real_t real;
    void *db = NULL, *q = NULL;
    char name[PATH_CAP];
    if (!m)
    {
        m = LoadLibraryW(L"winsqlite3.dll");
        if (!m) return;
        open = (sql_open_t)GetProcAddress(m, "sqlite3_open_v2");
        wait = (sql_wait_t)GetProcAddress(m, "sqlite3_busy_timeout");
        prepare = (sql_prepare_t)GetProcAddress(m, "sqlite3_prepare_v2");
        bind = (sql_bind_t)GetProcAddress(m, "sqlite3_bind_double");
        step = (sql_call_t)GetProcAddress(m, "sqlite3_step");
        finalize = (sql_call_t)GetProcAddress(m, "sqlite3_finalize");
        close = (sql_call_t)GetProcAddress(m, "sqlite3_close");
        real = (sql_real_t)GetProcAddress(m, "sqlite3_column_double");
    }
    if (!open || !wait || !prepare || !bind || !step || !finalize || !close || !real || !to_utf8(path, name, PATH_CAP)) return;
    if (open(name, &db, 1, NULL) == 0)
    {
        wait(db, 1000);
        if (prepare(db, "select created from history_items where created >= ? order by created", -1, &q, NULL) == 0)
        {
            double was = 0;
            int r;
            bind(q, 1, (double)base * (SLOT_MS / 1000));
            while ((r = step(q)) == 100)
            {
                double at = real(q, 0), gap = at - was;
                i64 k = (i64)(was * 1000) / SLOT_MS - base;
                if (was > 0 && gap <= SKY_GAP && k >= 0 && k < SKY_SLOTS) g_sky[k] += gap;
                was = at;
            }
            if (r == 101) g_sky_ok = 1;
            if ((i64)(was * 1000) > g_sky_last) g_sky_last = (i64)(was * 1000);
            finalize(q);
        }
    }
    if (db) close(db);
}

static i64 sky_walk(const wchar_t *dir, int depth, i64 base)
{
    wchar_t p[PATH_CAP];
    WIN32_FIND_DATAW fd;
    i64 newest = 0;
    if (lstrlenW(dir) + MAX_PATH >= PATH_CAP) return 0;
    wpath(p, dir, L"*");
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do
    {
        i64 at = 0;
        if (fd.cFileName[0] == L'.') continue;
        wpath(p, dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) at = sky_walk(p, depth - 1, base); }
        else if (!depth && (lstrcmpiW(fd.cFileName, L"primary.sqlite3") == 0 || lstrcmpiW(fd.cFileName, L"primary.sqlite3-wal") == 0))
        {
            at = ft_ms(fd.ftLastWriteTime);
            if (base && !fd.cFileName[15]) sky_file(p, base);
        }
        if (at > newest) newest = at;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return newest;
}

static i64 sky_homes(i64 base)
{
    i64 newest = 0;
    Str token = {0};
    for (int i = 0; i < g_ndirs; i++)
    {
        wchar_t p[PATH_CAP];
        int n = lstrlenW(g_dirs[i].path) - 8;
        if (!g_dirs[i].live || n <= 0 || lstrcmpiW(g_dirs[i].path + n, L"sessions") != 0 || !take_token(i, &token)) continue;
        lstrcpynW(p, g_dirs[i].path, n + 1);
        lstrcatW(p, L"skydive\\tasks");
        i64 at = sky_walk(p, 2, base);
        if (at > newest) newest = at;
    }
    s_free(&token);
    return newest;
}

static i64 sky_base(i64 now) { return now / SLOT_MS - SKY_SLOTS + 1; }

static void sky_read(i64 now)
{
    memset(g_sky, 0, sizeof g_sky);
    g_sky_ok = 0;
    sky_homes(sky_base(now));
}

static void sky_json(Str *s, i64 now)
{
    int first = 0;
    if (!g_sky_ok) return;
    while (first < SKY_SLOTS && g_sky[first] < 1) first++;
    s_cat(s, ",\"dives\":[");
    if (first < SKY_SLOTS) s_fmt(s, "%I64d", sky_base(now) + first);
    for (int i = first; i < SKY_SLOTS; i++)
        if (g_sky[i] >= 1) s_fmt(s, ",%d,%.0f", i - first, g_sky[i] > 600 ? 600 : g_sky[i]);
    s_cat(s, "]");
}
