#define TINT_FILE L"tint.tsv"
#define MAX_TINTS 48
#define TINT_GAP 9.0
#define TINT_SAME 2.0
#define FIELD_NX 72
#define FIELD_NY 16
#define FIELD_N (FIELD_NX * FIELD_NY)

typedef struct { char name[128]; DWORD c; i64 at; int known; } Tint;

static void view_text(Str *s, const char *z)
{
    for (; *z; z++) s_add(s, *z == '\t' || *z == '\n' || *z == '\r' ? " " : z, 1);
}

static Tint g_tints[MAX_TINTS];
static int g_ntints;

static void lab_of(DWORD c, double *o)
{
    double v[3];
    for (int i = 0; i < 3; i++)
    {
        double x = (c >> (16 - 8 * i) & 255) / 255.0;
        v[i] = x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4);
    }
    double l = pow(0.4122214708 * v[0] + 0.5363325363 * v[1] + 0.0514459929 * v[2], 1 / 3.0);
    double m = pow(0.2119034982 * v[0] + 0.6806995451 * v[1] + 0.1073969566 * v[2], 1 / 3.0);
    double s = pow(0.0883024619 * v[0] + 0.2817188376 * v[1] + 0.6299787005 * v[2], 1 / 3.0);
    o[0] = 100 * (0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s);
    o[1] = 100 * (1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s);
    o[2] = 100 * (0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s);
}

static double lab_gap(const double *a, const double *b)
{
    double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}

static int color_at(double L, double c, double h, double *v)
{
    double a = c * cos(h), b = c * sin(h);
    double l = L + 0.3963377774 * a + 0.2158037573 * b, m = L - 0.1055613458 * a - 0.0638541728 * b, s = L - 0.0894841775 * a - 1.2914855480 * b;
    l *= l * l;
    m *= m * m;
    s *= s * s;
    v[0] = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
    v[1] = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
    v[2] = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
    return v[0] >= 0 && v[0] <= 1 && v[1] >= 0 && v[1] <= 1 && v[2] >= 0 && v[2] <= 1;
}

static DWORD field_color(double x, double y)
{
    const double L = 0.84 - 0.30 * y, h = x * 6.283185307179586;
    double v[3], c = 0.15;
    if (!color_at(L, c, h, v))
    {
        c = 0;
        for (double step = 0.075; step > 0.0002; step /= 2)
            if (color_at(L, c + step, h, v)) c += step;
        color_at(L, c, h, v);
    }
    DWORD out = 0xFF;
    for (int i = 0; i < 3; i++)
    {
        double q = v[i] <= 0.0031308 ? 12.92 * v[i] : 1.055 * pow(v[i], 1 / 2.4) - 0.055;
        out = out << 8 | (DWORD)(q <= 0 ? 0 : q >= 1 ? 255 : q * 255 + 0.5);
    }
    return out;
}

static DWORD field_cell(int i) { return field_color((i % FIELD_NX + 0.5) / FIELD_NX, (i / FIELD_NX + 0.5) / FIELD_NY); }

static const double *field_lab(int i)
{
    static double lab[FIELD_N][3];
    static int ready;
    for (; ready < FIELD_N; ready++) lab_of(field_cell(ready), lab[ready]);
    return lab[i];
}

static double lab_near(const double *lab, const DWORD *used, int n)
{
    double best = 999;
    for (int i = 0; i < n; i++)
    {
        double o[3];
        lab_of(used[i], o);
        double d = lab_gap(lab, o);
        if (d < best) best = d;
    }
    return best;
}

static double tint_near(DWORD c, const DWORD *used, int n)
{
    double lab[3];
    lab_of(c, lab);
    return lab_near(lab, used, n);
}

static double tint_reach(const DWORD *used, int n)
{
    int room[(int)(TINT_GAP * 2) + 1];
    double reach = TINT_GAP;
    memset(room, 0, sizeof room);
    for (int i = 0; i < FIELD_N; i++)
    {
        double d = lab_near(field_lab(i), used, n);
        room[d >= TINT_GAP ? (int)(TINT_GAP * 2) : (int)(d * 2)]++;
    }
    for (int k = (int)(TINT_GAP * 2), sum = room[k]; reach > TINT_SAME && sum < FIELD_N / 8; sum += room[--k]) reach -= 0.5;
    return reach;
}

static DWORD tint_auto(const DWORD *used, int n)
{
    double best = -1;
    int at = 0;
    for (int i = 0; i < PALETTE_N; i++)
        if (tint_near(PALETTE[i], used, n) >= TINT_GAP) return PALETTE[i];
    for (int i = 0; i < FIELD_N; i++)
    {
        double d = lab_near(field_lab(i), used, n);
        if (d > best) { best = d; at = i; }
    }
    return field_cell(at);
}

static Tint *tint_find(const char *name)
{
    for (int i = 0; i < g_ntints; i++)
        if (_stricmp(g_tints[i].name, name) == 0) return &g_tints[i];
    return NULL;
}

static void tint_put(const char *name, DWORD c, i64 at, int force)
{
    Tint *t = tint_find(name);
    c |= 0xFF000000;
    if (!name[0] || at <= 0 || at > now_ms() + DAY_MS) return;
    if (!t)
    {
        if (g_ntints == MAX_TINTS) return;
        t = &g_tints[g_ntints++];
        memset(t, 0, sizeof *t);
        lstrcpynA(t->name, name, sizeof t->name);
    }
    else if (!force && (at < t->at || (at == t->at && c <= t->c))) return;
    t->c = c;
    t->at = at;
}

static void tints_read(int known)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, TINT_FILE);
    if (!read_file(path, &s)) s_clear(&s);
    for (char *line = s.n ? s.p : NULL, *next; line && *line; line = next)
    {
        char *f[3];
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (split(line, f, 3) != 3) continue;
        tint_put(f[0], (DWORD)strtoul(f[1], NULL, 16), _atoi64(f[2]), 0);
        Tint *t = tint_find(f[0]);
        if (t && known) t->known = 1;
    }
    s_free(&s);
}

static void tints_load(void)
{
    g_ntints = 0;
    tints_read(1);
}

static int tints_save(void)
{
    Str s = {0};
    for (int i = 0; i < g_ntints; i++)
    {
        view_text(&s, g_tints[i].name);
        s_fmt(&s, "\t%06x\t%I64d\n", (unsigned)(g_tints[i].c & 0xFFFFFF), g_tints[i].at);
    }
    int ok = write_in(g_store, TINT_FILE, s.n ? s.p : "", s.n);
    s_free(&s);
    return ok;
}

static void tints_add(Str *payload)
{
    int n = 0;
    for (int i = 0; i < g_ntints; i++)
    {
        const Tint *t = &g_tints[i];
        if (!solo() && _stricmp(t->name, g_name) != 0) continue;
        s_cat(payload, n++ ? ",[" : ",\"tints\":[[");
        s_json(payload, t->name);
        s_fmt(payload, ",%u,%I64d]", (unsigned)(t->c & 0xFFFFFF), t->at);
    }
    if (n) s_cat(payload, "]");
}

static void tints_take(const char *obj, const char *owner)
{
    const char *end, *list = j_get_raw(obj, "tints", &end), *it = list, *e;
    Str name = {0};
    for (int i = 0; list && *list == '[' && i < MAX_TINTS && arr_next(&it, &e); i++)
    {
        const char *in = e, *v;
        if (*e != '[' || !arr_next(&in, &v) || !j_str(v, &name) || !name.n || !arr_next(&in, &v)) continue;
        double c = strtod(v, NULL);
        if (c < 0 || c > 0xFFFFFF || !arr_next(&in, &v)) continue;
        char cut[sizeof g_tints[0].name];
        lstrcpynA(cut, name.p, sizeof cut);
        int own = _stricmp(cut, owner) == 0;
        if (solo() || own) tint_put(cut, (DWORD)c, _atoi64(v), !solo());
    }
    s_free(&name);
}

static void tints_yield(void)
{
    i64 now = now_ms();
    for (int i = 0; i < g_ntints; i++)
    {
        g_tints[i].at = now;
        g_tints[i].known = 0;
    }
}

static int by_claim(const void *a, const void *b)
{
    const Tint *x = *(Tint *const *)a, *y = *(Tint *const *)b;
    if (x->known != y->known) return y->known - x->known;
    return x->at != y->at ? x->at < y->at ? -1 : 1 : _stricmp(x->name, y->name);
}

static void tints_rank(Person *pp, int np)
{
    Tint *claims[MAX_TINTS];
    DWORD used[MAX_TINTS];
    int n = 0, nused = 0;
    i64 now = now_ms();
    tints_read(0);
    for (int i = 0; i < g_ntints; i++)
    {
        int here = 0;
        for (int k = 0; k < np && !here; k++) here = _stricmp(pp[k].name, g_tints[i].name) == 0;
        if (!here) g_tints[i--] = g_tints[--g_ntints];
    }
    for (int i = 0; i < g_ntints; i++) claims[n++] = &g_tints[i];
    qsort(claims, n, sizeof claims[0], by_claim);
    for (int i = 0; i < n; i++)
    {
        if (tint_near(claims[i]->c, used, nused) < TINT_SAME) claims[i]->at = 0;
        else used[nused++] = claims[i]->c;
    }
    for (int i = 0; i < np; i++)
    {
        Tint *t = tint_find(pp[i].name);
        if (!t || !t->at)
        {
            DWORD c = tint_auto(used, nused);
            if (t) { t->c = c; t->at = now; }
            else tint_put(pp[i].name, c, now, 0);
            if (nused < MAX_TINTS) used[nused++] = c;
            t = tint_find(pp[i].name);
        }
        pp[i].color = t ? t->c : C_MUTED;
    }
    tints_save();
}

static int tint_pick(const char *name, DWORD c)
{
    tints_load();
    const Tint *t = tint_find(name);
    i64 at = now_ms();
    if (t && t->at >= at) at = t->at + 1;
    tint_put(name, c, at, 0);
    return tints_save();
}

static void tint_rename(const char *from, const char *to)
{
    tints_load();
    const Tint *t = tint_find(from);
    if (!t || tint_find(to)) return;
    tint_put(to, t->c, t->at, 0);
    tints_save();
}
