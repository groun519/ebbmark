static int by_used(const void *a, const void *b)
{
    double x = ((const Dev *)a)->used, y = ((const Dev *)b)->used;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void rank_people(Person *pp, int np, const char *alloc)
{
    for (int i = 0; i < np; i++)
    {
        Person *p = &pp[i];
        int order = 0;
        qsort(p->dev, p->ndev, sizeof(Dev), by_used);
        for (int j = 0; j < np; j++)
            if (strcmp(pp[j].name, p->name) < 0) order++;
        p->color = order < 8 ? PALETTE[order] : C_MUTED;
        const char *ae, *lim = j_get_raw(alloc, p->name, &ae);
        if (lim && !p->has_alloc) { p->has_alloc = 1; p->alloc = strtod(lim, NULL); }
    }
    for (int i = 0; i < np; i++)
        for (int j = i + 1; j < np; j++)
            if (pp[j].used > pp[i].used) { Person t = pp[i]; pp[i] = pp[j]; pp[j] = t; }
}

static void view_text(Str *s, const char *z)
{
    for (; *z; z++) s_add(s, *z == '\t' || *z == '\n' || *z == '\r' ? " " : z, 1);
}

static int write_view(const Person *pp, int np, const Acc *acc, i64 cycle_end, i64 window, i64 now, const Update *u)
{
    Str s = {0};
    s_fmt(&s, "V\t%I64d\t%I64d\t%I64d\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%d\n", now, cycle_end, window, acc->weekly, acc->plan_at ? acc->chat : -1.0, acc->bg, acc->dive, acc->plan_at ? acc->sorted : 0.0, acc->tickets);
    if (u && u->ver.n)
    {
        s_cat(&s, "U\t");
        view_text(&s, u->ver.p);
        for (const char *p = u->notes.p; *p;)
        {
            size_t n = strcspn(p, "\n");
            s_cat(&s, "\nN\t");
            s_add(&s, p, n);
            p += n + (p[n] == '\n');
        }
        s_cat(&s, "\n");
    }
    for (int i = 0; i < np; i++)
    {
        s_cat(&s, "P\t");
        view_text(&s, pp[i].name);
        s_fmt(&s, "\t%.4f\t%.4f\t%.4f\t%u\n", pp[i].used, pp[i].est, pp[i].has_alloc ? pp[i].alloc : -1.0, (unsigned)pp[i].color);
        for (int d = 0; d < pp[i].ndev; d++)
        {
            s_cat(&s, "D\t");
            view_text(&s, pp[i].dev[d].label);
            s_fmt(&s, "\t%.4f\n", pp[i].dev[d].used);
        }
    }
    int ok = write_in(g_store, VIEW_FILE, s.p, s.n);
    s_free(&s);
    return ok;
}

static int signal_event(const wchar_t *name)
{
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (!ev) return 0;
    SetEvent(ev);
    CloseHandle(ev);
    return 1;
}

static int ask_refresh(void) { return signal_event(REFRESH_EVENT); }

#include "google.h"

static const char *solo_view(const char *payload, i64 cycle_end, i64 window, i64 now)
{
    Person *pp = NULL;
    int np = 0;
    Acc acc;
    memset(&acc, 0, sizeof acc);
    add_member(&pp, &np, payload, cycle_end, &acc);
    const char *err = NULL;
    if (google_load())
    {
        err = share_sync(payload, now);
        for (int i = 0; i < g_nreports; i++)
            if (g_reports[i].text.n && g_reports[i].keep && strcmp(g_reports[i].mid, g_mid) != 0 && now - g_reports[i].at < REPORT_KEEP_MS) add_member(&pp, &np, g_reports[i].text.p, cycle_end, &acc);
    }
    rank_people(pp, np, "{}");
    Update u;
    memset(&u, 0, sizeof u);
    int ok = write_view(pp, np, &acc, cycle_end, window, now, update_known(&u) ? &u : NULL);
    free(pp);
    return ok ? err : "view write failed";
}

static int pull_main(void)
{
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\EbbmarkPull");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    load_config();
    if (solo()) return !ask_refresh();
    if (!net_init()) return 1;
    Str reg = {0}, regjson = {0}, key = {0}, id = {0}, payload = {0}, alloc = {0}, *objs = NULL;
    wchar_t path[PATH_CAP];
    const char *end, *obj, *val;
    int n = 0;
    g_in_thread = 1;
    if (get_content(g_registry, &reg) != 1 || !(obj = code_block(reg.p, &end))) return 1;
    s_add(&regjson, obj, end - obj);
    const char *p = j_get_raw(regjson.p, "members", &end);
    if (!p || *p != '{') return 1;
    while ((p = j_next(p, &key, &val)) != NULL)
    {
        Str text = {0};
        if (!j_str(val, &id) || !id.n) continue;
        g_in_thread = 1;
        int r = get_content(id.p, &text);
        if (r < 0) return 1;
        if (r == 0 || !(obj = code_block(text.p, &end))) continue;
        objs = (Str *)realloc(objs, sizeof(Str) * (n + 1));
        memset(&objs[n], 0, sizeof(Str));
        s_add(&objs[n++], obj, end - obj);
    }
    i64 now = now_ms(), cycle_end = 0, window = 0;
    wpath(path, g_store, L"payload.json");
    if (read_file(path, &payload) && payload.n)
    {
        cycle_end = (i64)j_get_num(payload.p, "cycleEnd");
        window = (i64)j_get_num(payload.p, "window");
    }
    for (int i = 0; cycle_end <= now && i < n; i++)
    {
        i64 e = (i64)j_get_num(objs[i].p, "cycleEnd");
        if (e > now) { cycle_end = e; window = (i64)j_get_num(objs[i].p, "window"); }
    }
    if (window <= 0) window = 7 * DAY_MS;
    Person *pp = NULL;
    int np = 0;
    Acc acc;
    Update u;
    memset(&acc, 0, sizeof acc);
    memset(&u, 0, sizeof u);
    for (int i = 0; i < n; i++) add_member(&pp, &np, objs[i].p, cycle_end, &acc);
    obj = j_get_raw(regjson.p, "alloc", &end);
    if (obj && *obj == '{') s_add(&alloc, obj, end - obj); else s_cat(&alloc, "{}");
    rank_people(pp, np, alloc.p);
    int has = update_known(&u);
    return write_view(pp, np, &acc, cycle_end, window, now, has ? &u : NULL) ? 0 : 1;
}

static int update_main(void)
{
    Update u;
    const char *err = NULL;
    memset(&u, 0, sizeof u);
    load_config();
    if (!update_fetch(&u)) err = TR("새 버전 정보 확인 실패", "Could not get the new version.");
    else if (ver_num(u.ver.p) <= ver_num(VERSION)) err = TR("이미 최신 버전", "Already up to date.");
    if (!err) err = update_stage(&u);
    if (!err) err = update_apply_start(u.ver.p);
    if (err) log_to(L"update.log", err);
    return err != NULL;
}
