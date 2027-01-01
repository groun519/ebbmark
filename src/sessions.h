#define SESSIONS_FILE L"sessions.tsv"
#define NO_FOLDER "-"

typedef struct { char id[48], root[48], folder[128], name[200]; i64 last; double whole, sum; DWORD color; int dir, line; } Work;
typedef struct { i64 cycle, hour; int who, fresh, day, at; double units, pct; } Slice;

static Work *g_work;
static Slice *g_slices;
static int g_nwork, g_capwork, g_nslices, g_capslices;

static void text_put(char *out, size_t cap, const char *z)
{
    size_t n = strlen(z);
    if (n >= cap) for (n = cap - 1; n && (z[n] & 0xC0) == 0x80;) n--;
    memcpy(out, z, n);
    out[n] = 0;
    for (char *p = out; *p; p++)
        if ((unsigned char)*p < ' ') *p = ' ';
    trim(out);
}

static int work_find(const char *id, int create)
{
    for (int i = 0; i < g_nwork; i++)
        if (strcmp(g_work[i].id, id) == 0) return i;
    if (!create) return -1;
    if (g_nwork == g_capwork)
    {
        g_capwork = g_capwork ? g_capwork * 2 : 64;
        g_work = (Work *)realloc(g_work, sizeof(Work) * g_capwork);
    }
    memset(&g_work[g_nwork], 0, sizeof(Work));
    lstrcpynA(g_work[g_nwork].id, id, sizeof g_work[0].id);
    return g_nwork++;
}

static Slice *slice_add(i64 cycle, i64 hour, int who, double units, double pct)
{
    if (g_nslices == g_capslices)
    {
        g_capslices = g_capslices ? g_capslices * 2 : 1024;
        g_slices = (Slice *)realloc(g_slices, sizeof(Slice) * g_capslices);
    }
    Slice *s = &g_slices[g_nslices++];
    memset(s, 0, sizeof *s);
    s->cycle = cycle;
    s->hour = hour;
    s->who = who;
    s->units = units;
    s->pct = pct;
    return s;
}

static void sessions_free(void)
{
    free(g_work);
    free(g_slices);
    g_work = NULL;
    g_slices = NULL;
    g_nwork = g_capwork = g_nslices = g_capslices = 0;
}

static int sessions_read(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    i64 oldest = now_ms() / HOUR_MS - (DAYS_KEEP + 1) * 24;
    g_nwork = g_nslices = 0;
    wpath(path, g_store, SESSIONS_FILE);
    if (!read_file(path, &s) || !s.n)
    {
        s_free(&s);
        return !has_data(path);
    }
    for (char *line = s.p; line && *line;)
    {
        char *nl = strchr(line, '\n'), *f[6];
        if (nl) *nl = 0;
        int n = split(line, f, 6);
        if (strcmp(f[0], "S") == 0 && n == 6 && f[1][0])
        {
            int i = work_find(f[1], 1);
            Work *w = &g_work[i];
            lstrcpynA(w->root, f[2], sizeof w->root);
            w->last = _atoi64(f[3]);
            text_put(w->folder, sizeof w->folder, f[4]);
            text_put(w->name, sizeof w->name, f[5]);
        }
        else if (strcmp(f[0], "R") == 0 && n == 6 && _atoi64(f[2]) > oldest && atoi(f[3]) >= 0 && atoi(f[3]) < g_nwork)
            slice_add(_atoi64(f[1]), _atoi64(f[2]), atoi(f[3]), strtod(f[4], NULL), strtod(f[5], NULL));
        line = nl ? nl + 1 : NULL;
    }
    s_free(&s);
    return 1;
}

static const char *base_name(char *path)
{
    size_t n = strlen(path);
    while (n && (path[n - 1] == '\\' || path[n - 1] == '/')) path[--n] = 0;
    char *a = strrchr(path, '\\'), *b = strrchr(path, '/');
    if (b > a) a = b;
    return a ? a + 1 : path;
}

static int repo_name(const char *cwd, const char *home, char *out, size_t cap)
{
    char at[PATH_CAP];
    wchar_t path[PATH_CAP];
    if (!cwd[0] || cwd[1] != ':' || strlen(cwd) >= PATH_CAP - 8) return 0;
    lstrcpyA(at, cwd);
    for (;;)
    {
        size_t n = strlen(base_name(at));
        if (strlen(at) <= 3 || _stricmp(at, home) == 0) return 0;
        lstrcatA(at, "\\.git");
        DWORD a = to_wide(at, path, PATH_CAP) ? GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
        at[strlen(at) - 5] = 0;
        if (a != INVALID_FILE_ATTRIBUTES)
        {
            Str s = {0};
            char *cut = NULL;
            if (!(a & FILE_ATTRIBUTE_DIRECTORY) && read_file(path, &s) && s.n)
            {
                for (char *p = s.p; *p; p++)
                    if (*p == '\\') *p = '/';
                cut = strstr(s.p, "/.git/worktrees/");
                if (cut) *cut = 0;
            }
            text_put(out, cap, base_name(cut ? s.p : at));
            s_free(&s);
            return out[0] != 0;
        }
        at[strlen(at) - n] = 0;
    }
}

static void folder_of(const char *cwd, const char *url, char *out, size_t cap)
{
    char home[PATH_CAP] = "", at[PATH_CAP];
    wchar_t w[PATH_CAP];
    if (GetEnvironmentVariableW(L"USERPROFILE", w, PATH_CAP)) to_utf8(w, home, PATH_CAP);
    lstrcpynA(at, cwd, PATH_CAP);
    base_name(at);
    lstrcpyA(out, NO_FOLDER);
    if (!at[0] || _stricmp(at, home) == 0 || strstr(at, "\\.t3\\scratch\\") || strstr(at, "\\Documents\\Codex\\")) return;
    if (repo_name(at, home, out, cap)) return;
    if (url[0])
    {
        lstrcpynA(at, url, PATH_CAP);
        base_name(at);
        size_t n = strlen(at);
        if (n > 4 && strcmp(at + n - 4, ".git") == 0) at[n - 4] = 0;
    }
    text_put(out, cap, base_name(at));
    if (!out[0]) lstrcpyA(out, NO_FOLDER);
}

static void work_meta(int i)
{
    wchar_t path[PATH_CAP];
    Str line = {0}, v = {0}, cwd = {0};
    const char *end, *meta, *git;
    i64 pos;
    HANDLE h = INVALID_HANDLE_VALUE;
    if (g_work[i].folder[0] || strlen(g_work[i].id) < 16) return;
    for (int f = 0; f < g_nfiles && h == INVALID_HANDLE_VALUE; f++)
        if (strstr(g_files[f].path, g_work[i].id) && to_wide(g_files[f].path, path, PATH_CAP))
            h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    if (first_line(h, &line, &pos) && line.n && (meta = j_get_raw(line.p, "payload", &end)) != NULL)
    {
        char url[512] = "";
        if ((j_get_str(meta, "session_id", &v) && v.n) || (j_get_str(meta, "parent_thread_id", &v) && v.n))
            if (strcmp(v.p, g_work[i].id) != 0) lstrcpynA(g_work[i].root, v.p, sizeof g_work[i].root);
        if ((git = j_get_raw(meta, "git", &end)) != NULL && *git == '{' && j_get_str(git, "repository_url", &v)) lstrcpynA(url, v.p, sizeof url);
        folder_of(j_get_str(meta, "cwd", &cwd) ? cwd.p : "", url, g_work[i].folder, sizeof g_work[i].folder);
    }
    CloseHandle(h);
    s_free(&line);
    s_free(&v);
    s_free(&cwd);
}

static int work_root(const char *id)
{
    int i = work_find(id, 1);
    for (int hop = 0; hop < 8; hop++)
    {
        work_meta(i);
        if (!g_work[i].root[0]) break;
        char root[48], folder[128];
        lstrcpyA(root, g_work[i].root);
        lstrcpyA(folder, g_work[i].folder);
        i = work_find(root, 1);
        work_meta(i);
        if (!g_work[i].folder[0]) lstrcpyA(g_work[i].folder, folder);
    }
    return i;
}

static void names_read(void)
{
    for (int d = 0; d < g_ndirs; d++)
    {
        wchar_t path[PATH_CAP];
        Str s = {0}, v = {0};
        lstrcpyW(path, g_dirs[d].path);
        wchar_t *cut = wcsrchr(path, L'\\');
        if (!cut || lstrcmpiW(cut + 1, L"sessions") != 0) continue;
        lstrcpyW(cut + 1, L"session_index.jsonl");
        if (read_file(path, &s))
            for (char *line = s.p; line && *line;)
            {
                char *nl = strchr(line, '\n'), id[64];
                if (nl) *nl = 0;
                int i = field(line, "id", id, sizeof id) ? work_find(id, 0) : -1;
                if (i >= 0 && j_get_str(line, "thread_name", &v) && v.n) text_put(g_work[i].name, sizeof g_work[i].name, v.p);
                line = nl ? nl + 1 : NULL;
            }
        s_free(&s);
        s_free(&v);
    }
}

static int by_slice(const void *a, const void *b)
{
    const Slice *x = (const Slice *)a, *y = (const Slice *)b;
    if (x->cycle != y->cycle) return x->cycle < y->cycle ? -1 : 1;
    if (x->hour != y->hour) return x->hour < y->hour ? -1 : 1;
    return x->who != y->who ? x->who - y->who : x->fresh - y->fresh;
}

static int spent_at(const Spent *c, int n, i64 sec)
{
    while (--n >= 0)
        if (sec >= c[n].start) return sec < c[n].start + (i64)c[n].win * 60 ? n : -1;
    return -1;
}

static int spent_near(const Spent *c, int n, i64 start)
{
    while (--n >= 0)
        if (llabs(c[n].start - start) <= RESET_TOL) return n;
    return -1;
}

static void sessions_join(const Spent *c, int n, int live)
{
    static double had[CYCLES_CAP], got[CYCLES_CAP];
    int w = 0;
    memset(had, 0, sizeof had);
    memset(got, 0, sizeof got);
    for (int i = 0; i < g_nslices; i++)
    {
        int k = spent_near(c, n, g_slices[i].cycle);
        if (k >= 0) (g_slices[i].fresh ? got : had)[k] += g_slices[i].units;
    }
    for (int i = 0; i < g_nslices; i++)
    {
        Slice s = g_slices[i];
        int k = spent_near(c, n, s.cycle);
        if (k >= 0) s.cycle = c[k].start;
        if (k >= 0 && k != live && s.fresh)
        {
            if (got[k] <= had[k] + 0.5) continue;
            s.pct = s.units * (had[k] <= 0 && c[k].units > 0 ? c[k].pct / c[k].units : usage_rate());
        }
        g_slices[w++] = s;
    }
    g_nslices = w;
    qsort(g_slices, g_nslices, sizeof(Slice), by_slice);
    w = 0;
    for (int i = 0; i < g_nslices;)
    {
        Slice s = g_slices[i];
        double units = 0, pct = 0;
        int j = i;
        if (s.fresh) s.units = s.pct = 0;
        else j++;
        for (; j < g_nslices && g_slices[j].cycle == s.cycle && g_slices[j].hour == s.hour && g_slices[j].who == s.who; j++) { units += g_slices[j].units; pct += g_slices[j].pct; }
        if (units > s.units)
        {
            s.pct += pct * (units - s.units) / units;
            s.units = units;
        }
        g_slices[w++] = s;
        i = j;
    }
    g_nslices = w;
}

static void sessions_write(void)
{
    Str s = {0};
    int *map = (int *)calloc(g_nwork + 1, sizeof(int)), n = 0;
    for (int i = 0; i < g_nslices; i++) map[g_slices[i].who] = 1;
    for (int t = 0; t < g_nthreads; t++)
    {
        int i = work_find(g_threads[t].id, 0);
        if (i >= 0) map[i] = 1;
    }
    for (int i = 0; i < g_nwork; i++)
    {
        const Work *w = &g_work[i];
        if (!map[i]) continue;
        map[i] = n++;
        s_fmt(&s, "S\t%s\t%s\t%I64d\t", w->id, w->root, w->last);
        s_cat(&s, w->folder);
        s_cat(&s, "\t");
        s_cat(&s, w->name);
        s_cat(&s, "\n");
    }
    for (int i = 0; i < g_nslices; i++) s_fmt(&s, "R\t%I64d\t%I64d\t%d\t%.2f\t%.4f\n", g_slices[i].cycle, g_slices[i].hour, map[g_slices[i].who], g_slices[i].units, g_slices[i].pct);
    if (n) write_in(g_store, SESSIONS_FILE, s.p, s.n);
    free(map);
    s_free(&s);
}

static void sessions_save(i64 cs, double pct, i64 now)
{
    static Spent c[CYCLES_CAP];
    int n = spent_load(c, now / 1000 - (i64)(DAYS_KEEP + 7) * 86400), kept = 0;
    if (n <= 0 || !sessions_read()) return;
    int live = spent_near(c, n, cs / 1000);
    for (int i = 0; i < g_nslices; i++)
        if (live < 0 || llabs(g_slices[i].cycle - c[live].start) > RESET_TOL) g_slices[kept++] = g_slices[i];
    g_nslices = kept;
    int *who = (int *)malloc(sizeof(int) * (g_nthreads + 1));
    double *units = (double *)calloc(g_nthreads + 1, sizeof(double)), all = 0;
    for (int t = 0; t < g_nthreads; t++) who[t] = -1;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < g_nrecs; i++)
        {
            const Rec *r = &g_recs[i];
            int k = rec_team(r) ? spent_at(c, n, r->sec) : -1;
            if (k < 0) continue;
            if (!pass)
            {
                if (k != live || r->units <= 0) continue;
                if (units[r->tid] <= 0 && r->tid < (unsigned)g_nshare) all += g_share[r->tid];
                units[r->tid] += r->units;
                continue;
            }
            if (who[r->tid] < 0) who[r->tid] = work_root(g_threads[r->tid].id);
            Work *w = &g_work[who[r->tid]];
            if (r->sec > w->last) w->last = r->sec;
            double part = k == live && units[r->tid] > 0 && all > 0 && r->tid < (unsigned)g_nshare ? r->units / units[r->tid] * g_share[r->tid] * pct / all : 0;
            slice_add(c[k].start, r->sec / 3600, who[r->tid], r->units, part)->fresh = 1;
        }
    free(who);
    free(units);
    sessions_join(c, n, live);
    names_read();
    sessions_write();
    sessions_free();
}
