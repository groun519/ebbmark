#define SLOT_MS 600000LL

typedef struct { unsigned reset; int used; i64 first, last; } Climb;
static Climb *g_climb;
static int g_nclimb, g_climb_full, g_backfill;
static i64 g_sky_last;
static HANDLE g_fill_stop;

static int fill_stopped(void) { return g_backfill && WaitForSingleObject(g_fill_stop, 0) == WAIT_OBJECT_0; }

static void climb_add(unsigned reset, int used, i64 first, i64 last)
{
    int i = g_nclimb - 1;
    if (reset < 2 || used < 0 || used > 1000 || first <= 0 || last < first) return;
    while (i >= 0 && !(g_climb[i].used == used && same_reset(g_climb[i].reset, reset))) i--;
    if (i < 0)
    {
        Climb fresh = {reset, used, first, last};
        g_climb = (Climb *)realloc(g_climb, sizeof(Climb) * (g_nclimb + 1));
        g_climb[g_nclimb++] = fresh;
        return;
    }
    if (first < g_climb[i].first) g_climb[i].first = first;
    if (last > g_climb[i].last) g_climb[i].last = last;
}

static void climb_note(double reset, i64 at, double used) { climb_add((unsigned)reset, (int)(used + 0.5), at / SLOT_MS, at / SLOT_MS); }

static void climb_take(char **f, int n)
{
    if (n >= 5) climb_add((unsigned)strtoul(f[1], NULL, 10), atoi(f[2]), _atoi64(f[3]), _atoi64(f[4]));
    else g_climb_full = 1;
}

static void climb_save(Str *s, i64 now)
{
    if (g_climb_full) s_cat(s, "K\n");
    for (int i = 0; i < g_nclimb; i++)
        if ((i64)g_climb[i].reset * 1000 > now) s_fmt(s, "K\t%u\t%d\t%I64d\t%I64d\n", g_climb[i].reset, g_climb[i].used, g_climb[i].first, g_climb[i].last);
}

static void climb_json(Str *s, i64 cycle_end, i64 cs)
{
    i64 base = cs / SLOT_MS;
    s_fmt(s, ",\"climb\":[%I64d", base);
    for (int i = 0; i < g_nclimb; i++)
        if (same_reset(g_climb[i].reset, (unsigned)(cycle_end / 1000)) && g_climb[i].last >= base)
            s_fmt(s, ",%d,%I64d,%I64d", g_climb[i].used, g_climb[i].first > base ? g_climb[i].first - base : 0, g_climb[i].last - base);
    s_cat(s, "]");
}
