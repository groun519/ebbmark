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
        qsort(p->dev, p->ndev, sizeof(Dev), by_used);
        const char *ae, *lim = j_get_raw(alloc, p->name, &ae);
        if (lim && !p->has_alloc) { p->has_alloc = 1; p->alloc = strtod(lim, NULL); }
    }
    for (int i = 0; i < np; i++)
        for (int j = i + 1; j < np; j++)
            if (pp[j].used > pp[i].used) { Person t = pp[i]; pp[i] = pp[j]; pp[j] = t; }
    tints_rank(pp, np);
}

static int write_view(const Person *pp, int np, const Acc *acc, i64 cycle_end, i64 window, i64 now, const Update *u)
{
    Str s = {0};
    s_fmt(&s, "V\t%I64d\t%I64d\t%I64d\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%d\t%I64d\t%I64d\t%g\t%g\t%u\n", now, cycle_end, window, acc->weekly, acc->plan_at ? acc->chat : -1.0, acc->bg, acc->dive, acc->plan_at ? acc->sorted : 0.0, acc->tickets, g_srv_before_reset, acc->burst.at, acc->burst.used, acc->burst.win, acc->burst.reset);
    if (u && u->ver.n)
    {
        s_cat(&s, "U\t");
        view_text(&s, u->ver.p);
        s_cat(&s, "\n");
    }
    for (int i = 0; i < np; i++)
    {
        s_cat(&s, "P\t");
        view_text(&s, pp[i].name);
        s_fmt(&s, "\t%.4f\t%.4f\t%.4f\t%u\t%.4f\t%.4f\t%d\t%.4f\t%d\n", pp[i].used, pp[i].est, pp[i].has_alloc ? pp[i].alloc : -1.0, (unsigned)pp[i].color, pp[i].burst, pp[i].dive, pp[i].dive_sec, pp[i].wait, pp[i].wait_sec);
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

static double stat_value(double v) { return v > 0 && v < 1000 ? v : 0; }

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

static void past_take(float *v, i64 base, const char *obj, const char *key)
{
    const char *end, *it = j_get_raw(obj, key, &end), *e;
    if (!it || *it != '[' || !arr_next(&it, &e)) return;
    i64 at = _atoi64(e) - base;
    for (int n = 0; n < HOURS_SHARE && arr_next(&it, &e); n++, at++)
    {
        double x = stat_value(strtod(e, NULL));
        if (at >= 0 && at < HOURS_LONG && x > 0) v[at] = (float)x;
    }
}

static void past_add(Str *s, const char *obj, const char *old, i64 now)
{
    static float v[HOURS_LONG];
    char mid[24], key[40];
    i64 base = now / HOUR_MS - HOURS_LONG + 1;
    int a = 0, z = HOURS_LONG;
    take_text(obj, "mid", mid, sizeof mid);
    if (!id_ok(mid)) return;
    memset(v, 0, sizeof v);
    sprintf(key, "\nL\t%s\t", mid);
    const char *line = old ? strstr(old, key) : NULL;
    if (line)
    {
        char *at;
        i64 k = _strtoi64(line + strlen(key), &at, 10) - base;
        for (; *at == '\t'; k++)
        {
            double x = stat_value(strtod(at + 1, &at));
            if (k >= 0 && k < HOURS_LONG) v[k] = (float)x;
        }
    }
    past_take(v, base, obj, "past");
    past_take(v, base, obj, "hours");
    while (a < z && v[a] <= 0) a++;
    while (z > a && v[z - 1] <= 0) z--;
    if (a == z) return;
    s_fmt(s, "L\t%s\t%I64d", mid, base + a);
    for (int i = a; i < z; i++) s_fmt(s, v[i] > 0 ? "\t%.2f" : "\t0", v[i]);
    s_cat(s, "\n");
}

static void cycles_take(Str *s, const char *obj)
{
    const char *end, *it = j_get_raw(obj, "cycles", &end), *e;
    if (!it || *it != '[') return;
    for (int n = 0; n < CYCLES_CAP && arr_next(&it, &e); n++)
    {
        double v[5] = {0};
        const char *in = e, *x;
        for (int i = 0; i < 5 && *e == '[' && arr_next(&in, &x); i++) v[i] = strtod(x, NULL);
        if (v[0] < 1e9 || v[0] > 4e9 || v[1] < 1440 || v[1] > 44640) continue;
        s_fmt(s, "C\t%.0f\t%.0f\t%g\t%.2f\t%.2f\n", v[0], v[1], stat_value(v[2]), stat_value(v[3]), stat_value(v[4]));
    }
}

static void stats_add(Str *s, const char *obj, const Person *pp, int np, const char *old, i64 now)
{
    Str name = {0};
    const char *end, *days = j_get_raw(obj, "days", &end), *hours = j_get_raw(obj, "hours", &end), *it = days, *e;
    if (!j_get_str(obj, "name", &name) || !name.n) { s_free(&name); return; }
    char cut[sizeof pp->name];
    lstrcpynA(cut, name.p, sizeof cut);
    int k = 0, n = 0;
    while (k < np && _stricmp(pp[k].name, cut) != 0) k++;
    s_cat(s, "P\t");
    view_text(s, k < np ? pp[k].name : cut);
    s_fmt(s, "\t%u\n", (unsigned)(k < np ? pp[k].color : C_MUTED));
    while (days && *days == '[' && n < DAYS_KEEP && arr_next(&it, &e))
    {
        double v[3] = {0, 0, -1};
        const char *in = e, *x;
        for (int i = 0; i < 3 && *e == '[' && arr_next(&in, &x); i++) v[i] = strtod(x, NULL);
        if (v[0] < 20000101 || v[0] > 21000101) continue;
        s_fmt(s, "D\t%d\t%.2f\n", (int)v[0], stat_value(v[2] < 0 ? v[1] * usage_rate() : v[2]));
        n++;
    }
    it = hours;
    if (hours && *hours == '[' && arr_next(&it, &e))
    {
        s_fmt(s, "H\t%I64d", _atoi64(e));
        for (n = 0; n < HOURS_KEEP && arr_next(&it, &e); n++) s_fmt(s, "\t%.2f", stat_value(strtod(e, NULL)));
        s_cat(s, "\n");
    }
    cycles_take(s, obj);
    past_add(s, obj, old, now);
    s_free(&name);
}

static int report_shown(const Report *r, i64 now) { return r->text.n && r->keep && strcmp(r->mid, g_mid) != 0 && now - r->at < REPORT_KEEP_MS; }

static void burst_split(const char *obj, Person *pp, int np, const Burst *b)
{
    Str name = {0};
    int k = 0;
    if (b->win > 0 && j_get_str(obj, "name", &name))
        while (k < np && _stricmp(pp[k].name, name.p) != 0) k++;
    else k = np;
    s_free(&name);
    if (k == np) return;
    const char *end, *mine = j_get_raw(obj, "burst", &end), *hours = j_get_raw(obj, "hours", &end), *it = mine, *e;
    double v[5] = {0}, start = b->reset - b->win * 60;
    if (mine && *mine == '[')
    {
        for (int i = 0; i < 5 && arr_next(&it, &e); i++) v[i] = strtod(e, NULL);
        if (fabs(v[3] - b->reset) <= 120) pp[k].burst += stat_value(v[4]);
        return;
    }
    it = hours;
    if (!hours || *hours != '[' || !arr_next(&it, &e)) return;
    double hour = strtod(e, NULL);
    for (int i = 0; i < HOURS_KEEP && arr_next(&it, &e); i++, hour++)
    {
        double part = hour + 1 - start / 3600;
        if (part > 0) pp[k].burst += stat_value(strtod(e, NULL)) * (part < 1 ? part : 1);
    }
}

static int newcomer(i64 now)
{
    int others = 0;
    if (!g_own.host[0]) return 0;
    for (int i = 0; i < g_nreports; i++)
    {
        const Report *r = &g_reports[i];
        Str name = {0};
        if (!report_shown(r, now) || strcmp(r->card, g_own.card) == 0 || !j_get_str(r->text.p, "name", &name)) continue;
        int met = tint_find(name.p) != NULL;
        s_free(&name);
        if (met) return 0;
        others = 1;
    }
    return others;
}

#include "dive_split.h"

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
        if (newcomer(now)) tints_yield();
        Str ver = {0};
        for (int i = 0; i < g_nreports; i++)
        {
            if (!report_shown(&g_reports[i], now)) continue;
            add_member(&pp, &np, g_reports[i].text.p, cycle_end, &acc);
            if (j_get_str(g_reports[i].text.p, "ver", &ver)) update_hint(ver.p);
        }
        s_free(&ver);
    }
    rank_people(pp, np, "{}");
    Update u;
    memset(&u, 0, sizeof u);
    Str stats = {0}, old = {0};
    wchar_t kept[PATH_CAP];
    wpath(kept, g_store, STATS_FILE);
    int held = !(read_file(kept, &old) && old.n) && has_data(kept);
    stats_add(&stats, payload, pp, np, old.p, now);
    burst_split(payload, pp, np, &acc.burst);
    for (int i = 0; i < g_nreports; i++)
    {
        if (!report_shown(&g_reports[i], now)) continue;
        stats_add(&stats, g_reports[i].text.p, pp, np, old.p, now);
        burst_split(g_reports[i].text.p, pp, np, &acc.burst);
    }
    if (!held) write_in(g_store, STATS_FILE, stats.p, stats.n);
    const char **objs = (const char **)malloc(sizeof(char *) * (g_nreports + 1));
    int nobjs = 0;
    objs[nobjs++] = payload;
    for (int i = 0; i < g_nreports; i++)
        if (report_shown(&g_reports[i], now)) objs[nobjs++] = g_reports[i].text.p;
    dive_split(objs, nobjs, pp, np, &acc, cycle_end - window, now);
    free(objs);
    s_free(&stats);
    s_free(&old);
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
