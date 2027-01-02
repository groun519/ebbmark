#define KNOTS_CAP 2048

typedef struct { double sum, n; int end; } Pool;

static int person_at(const Person *pp, int np, const char *obj)
{
    Str name = {0};
    int k = 0;
    char cut[sizeof pp->name];
    lstrcpynA(cut, j_get_str(obj, "name", &name) ? name.p : "", sizeof cut);
    while (k < np && _stricmp(pp[k].name, cut) != 0) k++;
    s_free(&name);
    return k;
}

static void dives_take(const char *obj, i64 base, int n, double *secs)
{
    const char *end, *it = j_get_raw(obj, "dives", &end), *e, *x;
    if (!it || *it != '[' || !arr_next(&it, &e)) return;
    i64 from = _atoi64(e) - base;
    for (int i = 0; i < SKY_SLOTS && arr_next(&it, &e) && arr_next(&it, &x); i++)
    {
        i64 k = from + _atoi64(e);
        double v = strtod(x, NULL);
        if (k >= 0 && k < n && v > 0) secs[k] += v > 600 ? 600 : v;
    }
}

static void climb_read(const char *obj, i64 base, int n, int *top)
{
    const char *end, *it = j_get_raw(obj, "climb", &end), *e;
    if (!it || *it != '[' || !arr_next(&it, &e)) return;
    i64 from = _atoi64(e) - base;
    for (int i = 0; i < KNOTS_CAP; i++)
    {
        i64 v[3];
        for (int j = 0; j < 3; j++)
        {
            if (!arr_next(&it, &e)) return;
            v[j] = _atoi64(e);
        }
        for (int j = 1; j < 3; j++)
            if (v[0] >= 0 && v[0] <= 100 && v[j] + from >= 0 && v[j] + from < n && top[v[j] + from] < v[0]) top[v[j] + from] = (int)v[0];
    }
}

static void codex_take(const char *obj, i64 cs, i64 base, int n, double *codex)
{
    static const char *KEYS[] = {"past", "hours"};
    double v[SKY_DAYS * 24 + 2] = {0}, sum = 0, pct = j_get_num(obj, "pct");
    i64 first = cs / HOUR_MS;
    for (int i = 0; i < 2; i++)
    {
        const char *end, *it = j_get_raw(obj, KEYS[i], &end), *e;
        if (!it || *it != '[' || !arr_next(&it, &e)) continue;
        i64 k = _atoi64(e) - first;
        for (int j = 0; j < HOURS_SHARE && arr_next(&it, &e); j++, k++)
            if (k >= 0 && k < SKY_DAYS * 24 + 2) v[k] = stat_value(strtod(e, NULL));
    }
    v[0] *= 1 - (double)(cs % HOUR_MS) / HOUR_MS;
    for (int i = 0; i < SKY_DAYS * 24 + 2; i++) sum += v[i];
    double fit = sum > 0.5 && pct > 0 ? pct / sum : 1;
    if (fit < 0.5) fit = 0.5;
    if (fit > 2) fit = 2;
    for (int i = 0; i < n; i++)
    {
        i64 slot = base + i, hour = slot / 6 - first;
        i64 from = hour ? slot / 6 * 6 : base, to = slot / 6 * 6 + 6 < base + n ? slot / 6 * 6 + 6 : base + n;
        double wide = (double)(to - from);
        if (hour >= 0 && hour < SKY_DAYS * 24 + 2) codex[i] += v[hour] * fit / wide;
    }
}

static void smooth(double *v, int n)
{
    Pool *p = (Pool *)malloc(sizeof(Pool) * (n + 1));
    int m = 0;
    for (int i = 0; i < n; i++)
    {
        Pool one = {v[i] * (i ? 1 : 1e6), i ? 1 : 1e6, i};
        p[m++] = one;
        for (; m > 1 && p[m - 2].sum / p[m - 2].n > p[m - 1].sum / p[m - 1].n; m--)
        {
            p[m - 2].sum += p[m - 1].sum;
            p[m - 2].n += p[m - 1].n;
            p[m - 2].end = p[m - 1].end;
        }
    }
    for (int i = 0, k = 0; i < n; i++)
    {
        if (i > p[k].end) k++;
        v[i] = p[k].sum / p[k].n;
    }
    free(p);
}

typedef struct { i64 at; double dive; } Counted;

static int dives_counted(i64 start, const Acc *acc, Counted *out)
{
    Str s = {0}, t = {0};
    int n = 0, known = 0;
    store_read(DIVES_FILE, &s);
    for (char *line = s.n ? s.p : NULL, *next; line && *line; line = next)
    {
        char *f[3];
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (split(line, f, 3) < 3 || llabs(_atoi64(f[0]) - start) > PLAN_TOL || n == DIVES_CAP) continue;
        Counted c = {_atoi64(f[1]), strtod(f[2], NULL)};
        if (c.at == acc->plan_at) { c.dive = acc->dive; known = 1; }
        if (c.at > 0 && (!n || c.at > out[n - 1].at)) out[n++] = c;
    }
    if (acc->plan_at && !known && (!n || acc->plan_at > out[n - 1].at))
    {
        if (n == DIVES_CAP) memmove(out, out + 1, sizeof *out * --n);
        out[n].at = acc->plan_at;
        out[n++].dive = acc->dive;
    }
    for (int i = 0; i < n; i++) s_fmt(&t, "%I64d\t%I64d\t%.4f\n", start, out[i].at, out[i].dive);
    write_in(g_store, DIVES_FILE, t.n ? t.p : "", t.n);
    s_free(&s);
    s_free(&t);
    return n;
}

static double still_waiting(const Person *pp, int np, const Acc *acc)
{
    double known = acc->plan_at ? acc->chat + (acc->bg > 0 ? acc->bg : 0) : 0, late = !acc->plan_at ? acc->weekly : acc->sorted < 0 ? 0 : acc->weekly - acc->sorted;
    for (int i = 0; i < np; i++) known += pp[i].used;
    double left = acc->weekly - known;
    if (late < left) left = late;
    return left > 0 ? left : 0;
}

static void dive_split(const char **objs, int nobjs, Person *pp, int np, const Acc *acc, i64 cs, i64 now)
{
    i64 base = cs / SLOT_MS;
    int n = (int)(now / SLOT_MS - base) + 1, nk = 1, seen = 0;
    if (n < 1 || n > SKY_SLOTS + 1 || !np) return;
    double *secs = (double *)calloc(np * n, sizeof(double)), *est = (double *)calloc(np * n, sizeof(double)), *codex = (double *)calloc(n, sizeof(double)), *level = (double *)calloc(n + 1, sizeof(double));
    int *top = (int *)malloc(sizeof(int) * n), *at = (int *)calloc(n + 1, sizeof(int));
    for (int i = 0; i < n; i++) top[i] = -1;
    for (int i = 0; i < nobjs; i++)
    {
        int k = person_at(pp, np, objs[i]);
        if (k == np) continue;
        dives_take(objs[i], base, n, secs + (size_t)k * n);
        if (llabs((i64)j_get_num(objs[i], "cycleEnd") - (i64)j_get_num(objs[0], "cycleEnd")) > 600000) continue;
        climb_read(objs[i], base, n, top);
        codex_take(objs[i], cs, base, n, codex);
    }
    double spent = 0;
    for (int i = 0; i < n; i++)
    {
        spent += codex[i];
        if (top[i] < 0) continue;
        if (top[i] > seen) seen = top[i];
        at[nk] = i;
        level[nk++] = seen - spent;
    }
    smooth(level, nk);
    for (int i = 1; i < nk; i++)
    {
        double rise = level[i] - level[i - 1], room = 0;
        for (int j = at[i - 1]; j <= at[i]; j++)
            for (int k = 0; k < np; k++) room += secs[k * n + j] * SKY_FASTEST - est[k * n + j];
        if (rise <= 0 || room <= 1e-9) continue;
        if (rise > room) rise = room;
        for (int j = at[i - 1]; j <= at[i]; j++)
            for (int k = 0; k < np; k++) est[k * n + j] += (secs[k * n + j] * SKY_FASTEST - est[k * n + j]) * rise / room;
    }
    Counted counted[DIVES_CAP];
    int nc = dives_counted(cs / 1000, acc, counted), from = 0;
    for (int c = 0; c <= nc; c++)
    {
        i64 until = c < nc ? counted[c].at / SLOT_MS - base : n;
        int to = until < from ? from : until > n ? n : (int)until;
        double guess = 0, used = 0, goal, weight = 0;
        for (int k = 0; k < np; k++)
            for (int j = from; j < to; j++) { guess += est[k * n + j]; used += secs[k * n + j]; }
        weight = guess + used * SKY_USUAL * 0.1;
        if (c < nc)
        {
            goal = counted[c].dive - (c ? counted[c - 1].dive : 0);
            double most = guess * 1.5 > used * SKY_USUAL ? guess * 1.5 : used * SKY_USUAL;
            if (goal > most) goal = most;
            if (goal < 0) goal = 0;
        }
        else
        {
            goal = still_waiting(pp, np, acc);
            if (goal > guess) goal = guess;
        }
        for (int k = 0; k < np; k++)
        {
            double mine = 0, busy = 0;
            for (int j = from; j < to; j++) { mine += est[k * n + j]; busy += secs[k * n + j]; }
            double part = weight > 0 ? goal * (mine + busy * SKY_USUAL * 0.1) / weight : 0;
            if (c < nc) { pp[k].dive += part; pp[k].dive_sec += (int)(busy + 0.5); }
            else { pp[k].wait += part; pp[k].wait_sec += (int)(busy + 0.5); }
        }
        from = to;
    }
    free(secs);
    free(est);
    free(codex);
    free(level);
    free(top);
    free(at);
}
