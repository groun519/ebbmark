#define STAT_W 960
#define STAT_MIN_W 640
#define STAT_H 342
#define STAT_LIST_Y 110
#define STAT_LIST_H 176
#define STAT_ROW_H 37
#define STAT_SUB_H 20
#define PLAN_LATE (2 * 86400)
#define STAT_PLOT_Y 84
#define STAT_PLOT_H 200
#define STAT_LEFT_W 220
#define STAT_COLORS 8
#define STAT_HITS 256
#define C_VOID 0xFF232428

#define CYC_MAX 128
#define REST_KEY "\x01rest"
#define SESS_AT 4096
enum { SPAN_DAY, SPAN_WEEK, SPAN_MONTH, SPAN_QUARTER, SPAN_CYCLE, SPAN_CYCLES, SPAN_CYCLES90, SPAN_CALENDAR, SPAN_SESSIONS, SPAN_COUNT };
enum { TAB_HOURS, TAB_DAYS, TAB_CYCLES, TAB_CALENDAR, TAB_SESSIONS };
enum { SESS_TODAY, SESS_CYCLE, SESS_WEEK, SESS_MONTH, SESS_QUARTER, SESS_SPANS };
enum { PLOT_LINE, PLOT_BAR };
enum { REST_CHAT, REST_DIVE, REST_BG, REST_WAIT, REST_LOST, REST_PARTS, REST_KNOWN = REST_WAIT };
enum { STAT_NONE, STAT_BACK, STAT_INFO, STAT_TAB, STAT_SPAN, STAT_PLOT, STAT_OLDER, STAT_NEWER, STAT_PERSON, STAT_CELL, STAT_CLEAR, STAT_FOLDER, STAT_SESSION, STAT_OTHERS, STAT_PERIOD };

typedef struct { char name[128]; DWORD color; int hourly, cycled, guess, rest; i64 seen; float day[DAYS_KEEP], hour[HOURS_KEEP], cyc[CYC_MAX], head[CYC_MAX], past[HOURS_LONG]; double sum; } Stat;
typedef struct { i64 start, end; double used, fit, part[REST_PARTS]; } Cycle;
typedef struct { const char *name; DWORD color; int person, part; float v[DAYS_KEEP]; double sum; } Series;

static const int SPANS[] = {24, 7, 30, 90, 1, 30, 90, 90, 7}, SESS_DAYS[] = {1, 1, 7, 30, 90};

static HWND g_stats;
static POINT g_stats_at;
static Stat *g_stat;
static int g_nstat, g_stat_days, g_stat_today, g_stat_span = SPAN_WEEK, g_stat_days_span = SPAN_WEEK, g_stat_cycle_span = SPAN_CYCLE, g_stat_plot, g_stat_cycle_plot = PLOT_BAR, g_stat_page, g_stat_sel, g_stat_from, g_stat_to;
static int g_stat_covered, g_stat_drag, g_stat_moved, g_stat_was, g_stat_grab, g_stat_tip = -1, g_stat_info, g_stat_over = -1, g_stat_press, g_stat_press_arg;
static i64 g_stat_hour, g_stat_hour_ms;
static char g_stat_who[128];
static int g_stat_open;
static float g_stat_w = STAT_W, g_stat_scroll;
static FILETIME g_stat_time, g_sess_time;
static int g_sess_span = SESS_WEEK, g_sess_first;
static char g_sess_open[128];
static Hit g_stat_hits[STAT_HITS];
static int g_nstat_hits;
static Series g_series[STAT_COLORS + 4];
static Cycle g_cycles[CYC_MAX];
static int g_ncycles, g_stat_cycle, g_slice_n, g_slice_step, g_slice_hours;
static i64 g_slice_from, g_axis_from, g_axis_to;
static int g_nseries;

static int stat_sess(void) { return g_stat_span == SPAN_SESSIONS; }
static int stat_hourly(void) { return g_stat_span == SPAN_DAY || (stat_sess() && g_sess_span == SESS_TODAY); }
static int stat_sliced(void) { return g_stat_span == SPAN_CYCLE || (stat_sess() && g_sess_span == SESS_CYCLE); }
static int stat_reach(void) { return stat_sess() ? SESS_DAYS[g_sess_span] : SPANS[g_stat_span]; }
static int stat_cycles(void) { return g_stat_span == SPAN_CYCLES || g_stat_span == SPAN_CYCLES90; }
static int stat_tab(void) { return stat_sess() ? TAB_SESSIONS : stat_hourly() ? TAB_HOURS : g_stat_span == SPAN_CALENDAR ? TAB_CALENDAR : stat_sliced() || stat_cycles() ? TAB_CYCLES : TAB_DAYS; }
static int stat_cyclic(void) { return stat_sliced() || stat_cycles(); }
static int *stat_plot(void)
{
    static int line;
    if (stat_sess()) return &line;
    return stat_tab() == TAB_CYCLES ? &g_stat_cycle_plot : &g_stat_plot;
}
static int stat_count(void) { return stat_hourly() ? HOURS_KEEP : stat_sliced() ? g_slice_n : stat_cycles() ? g_ncycles : g_stat_days; }
static int stat_shown(int i) { return !g_stat[i].rest || stat_cycles() || (stat_sliced() && !g_stat_sel); }
static int stat_lacks(const Stat *p)
{
    if (p->rest) return 0;
    if (stat_hourly()) return !p->hourly;
    if (stat_tab() != TAB_CYCLES || p->cycled) return 0;
    return !p->guess || (stat_sliced() && g_ncycles && g_cycles[g_stat_cycle].start / 3600 < p->seen);
}
static int cycle_live(int c) { return c == g_ncycles - 1 && g_cycles[c].end == g_stat_hour_ms / 1000; }

static double hour_part(const Stat *p, int c, i64 hour)
{
    i64 at = hour - (g_stat_hour - HOURS_LONG + 1), start = g_cycles[c].start;
    if (at < 0 || at >= HOURS_LONG) return 0;
    double v = p->past[at];
    if (hour == start / 3600) v = !p->cycled ? v * (3600 - start % 3600) / 3600 : p->head[c] < v ? p->head[c] : v;
    if (c + 1 < g_ncycles && hour == g_cycles[c + 1].start / 3600 && hour != start / 3600) v = p->cycled ? v - p->head[c + 1] : v * (g_cycles[c + 1].start % 3600) / 3600;
    return v > 0 ? v * g_cycles[c].fit : 0;
}

static float slice_at(const Stat *p, int q)
{
    double v = 0;
    for (int h = q * g_slice_step; !p->rest && h < (q + 1) * g_slice_step && h < g_slice_hours; h++) v += hour_part(p, g_stat_cycle, g_slice_from + h);
    return (float)v;
}

static void slice_set(void)
{
    if (g_stat_cycle >= g_ncycles) g_stat_cycle = g_ncycles - 1;
    if (g_stat_cycle < 0) g_stat_cycle = 0;
    g_slice_n = g_slice_hours = 0;
    if (!g_ncycles) return;
    const Cycle *c = &g_cycles[g_stat_cycle];
    g_slice_from = c->start / 3600;
    g_slice_hours = (int)((c->end + 3599) / 3600 - g_slice_from);
    if (g_slice_hours < 1) g_slice_hours = 1;
    g_slice_step = g_slice_hours <= 30 ? 1 : g_slice_hours <= 72 ? 3 : g_slice_hours <= 264 ? 6 : 24;
    g_slice_n = (g_slice_hours + g_slice_step - 1) / g_slice_step;
}

static i64 day_epoch(int serial);
static double sess_sum(int from, int to);
static double sess_spent(int c, i64 sec);
static int sess_away(const Series *s);
static i64 hour_from(void) { return stat_sess() ? day_epoch(g_stat_today - g_stat_page) / 3600 : g_stat_hour - HOURS_KEEP + 1; }

static float stat_at(const Stat *p, int q)
{
    return stat_hourly() ? p->hour[q] : stat_sliced() ? slice_at(p, q) : stat_cycles() ? p->cyc[q] : p->day[DAYS_KEEP - g_stat_days + q];
}

static int stat_who(void)
{
    for (int i = 0; !stat_sess() && g_stat_who[0] && i < g_nstat; i++)
        if (strcmp(g_stat[i].name, g_stat_who) == 0) return stat_shown(i) ? i : -1;
    return -1;
}

static double stat_part(int i, int from, int to)
{
    double v = 0;
    if (stat_sliced() && !g_stat_sel) return g_ncycles ? g_stat[i].cyc[g_stat_cycle] : 0;
    for (int q = from; q <= to; q++) v += stat_at(&g_stat[i], q);
    return v;
}

static double stat_whole(int from, int to)
{
    if (stat_sess()) return sess_sum(from, to);
    int who = stat_who();
    double v = 0;
    for (int i = 0; i < g_nstat; i++)
        if (who < 0 ? stat_shown(i) : i == who) v += stat_part(i, from, to);
    return v;
}

static double stat_weeks(int len) { return stat_sess() ? 1 : stat_cycles() ? len : !stat_hourly() && !stat_sliced() && len > 7 ? len / 7.0 : 1; }

static const char *stat_name(const Stat *p)
{
    return !p->rest ? p->name : TR("기타", "Other");
}

static const DWORD REST_COLOR[] = {C_CHAT, C_DIVE, C_BGJOB, C_WAIT, C_ALLOC};

static const char *rest_name(int k)
{
    const char *names[] = {TR("ChatGPT 대화", "ChatGPT chats"), TR("스카이다이브", "Skydive"), TR("백그라운드", "Background"), TR("집계 대기", "Not sorted yet"), TR("기록 없음", "No record")};
    return names[k];
}

static void rest_split(Cycle *c, double rest, const Plan *plan, i64 now, int live)
{
    if (!plan) { c->part[live || c->end > now - PLAN_LATE ? REST_WAIT : REST_LOST] = rest; return; }
    double known = plan->chat + plan->dive + plan->bg, fit = known > rest ? rest / known : 1, left = rest - known * fit, late = plan->at < c->end ? c->used - plan->sorted : 0;
    c->part[REST_CHAT] = plan->chat * fit;
    c->part[REST_DIVE] = plan->dive * fit;
    c->part[REST_BG] = plan->bg * fit;
    c->part[REST_WAIT] = late < 0 ? 0 : late < left ? late : left;
    c->part[REST_LOST] = left - c->part[REST_WAIT];
}

static double rest_part(int k, int from, int to)
{
    double v = 0;
    if (stat_sliced()) from = to = g_stat_cycle;
    for (int c = from; c <= to && c < g_ncycles; c++) v += g_cycles[c].part[k];
    return v;
}

static double rest_known(int from, int to)
{
    double v = 0;
    for (int k = 0; k < REST_KNOWN; k++) v += rest_part(k, from, to);
    return v;
}

static double stat_total(int q)
{
    if (stat_sess()) return sess_sum(q, q);
    int who = stat_who();
    double v = 0;
    for (int i = 0; i < g_nstat; i++)
        if (who < 0 ? stat_shown(i) : i == who) v += stat_at(&g_stat[i], q);
    return v;
}

static double stat_sum(int from, int to)
{
    double v = 0;
    for (int q = from < 0 ? 0 : from; q <= to; q++) v += stat_total(q);
    return v;
}

static i64 day_epoch(int serial)
{
    time_t sec = (time_t)serial * 86400;
    struct tm *g = gmtime(&sec), t;
    if (!g) return 0;
    t = *g;
    t.tm_isdst = -1;
    return (i64)mktime(&t);
}

static int stat_first(void)
{
    int q = stat_sess() ? g_sess_first - (g_stat_today - g_stat_days + 1) : 0;
    return q > 0 ? q : 0;
}

static void stat_window(int *a, int *z)
{
    if (stat_sliced()) { *a = 0; *z = g_slice_n; return; }
    if (stat_cycles())
    {
        int last = g_stat_today + 1 - g_stat_page * SPANS[g_stat_span], first = last - SPANS[g_stat_span];
        if (first < g_stat_today + 1 - DAYS_KEEP) first = g_stat_today + 1 - DAYS_KEEP;
        g_axis_from = day_epoch(first);
        g_axis_to = day_epoch(last);
        for (*a = 0; *a < g_ncycles && g_cycles[*a].end <= g_axis_from;) ++*a;
        for (*z = g_ncycles; *z > *a && g_cycles[*z - 1].start >= g_axis_to;) --*z;
        if (*z - *a > DAYS_KEEP) *a = *z - DAYS_KEEP;
        return;
    }
    if (stat_sess() && stat_hourly()) { *a = 0; *z = g_stat_page ? 24 : (int)(g_stat_hour - hour_from()) + 1; return; }
    *z = stat_count() - g_stat_page * stat_reach();
    *a = *z - stat_reach();
    if (*a < stat_first()) *a = stat_first();
}

static struct tm *local_at(i64 sec)
{
    time_t t = (time_t)sec;
    return localtime(&t);
}

static void moment(i64 sec, char *out)
{
    struct tm *t = local_at(sec);
    out[0] = 0;
    if (t) sprintf(out, "%d/%d %02d:%02d", t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min);
}

static void moment_day(i64 sec, char *out)
{
    struct tm *t = local_at(sec);
    out[0] = 0;
    if (t) sprintf(out, "%d/%d", t->tm_mon + 1, t->tm_mday);
}

static void hour_name(i64 hour, char *out)
{
    struct tm *t = local_at(hour * 3600);
    sprintf(out, TR("%d시", "%d:00"), t ? t->tm_hour : 0);
}

static void cycle_range(int c, int brief, char *out)
{
    char to[32];
    (brief ? moment_day : moment)(g_cycles[c].start, out);
    if (cycle_live(c)) lstrcpyA(to, TR("지금", "now"));
    else (brief ? moment_day : moment)(g_cycles[c].end, to);
    lstrcatA(out, " – ");
    lstrcatA(out, to);
}

static void span_text(i64 sec, char *out)
{
    int h = (int)((sec + 1800) / 3600), d = h / 24;
    if (h < 1) lstrcpyA(out, TR("1시간 미만", "under 1 hour"));
    else if (h < 24) sprintf(out, TR("%d시간", h == 1 ? "%d hour" : "%d hours"), h);
    else if (h % 24) sprintf(out, TR("%d일 %d시간", "%dd %dh"), d, h % 24);
    else sprintf(out, TR("%d일", d == 1 ? "%d day" : "%d days"), d);
}

static void stat_date(int q, char *out)
{
    if (stat_cycles()) { moment_day(g_cycles[q].start, out); return; }
    if (stat_sliced())
    {
        char hour[16];
        hour_name(g_slice_from + q * g_slice_step, hour);
        moment_day((g_slice_from + q * g_slice_step) * 3600, out);
        if (g_slice_step == 1) lstrcpyA(out, hour);
        else if (g_slice_step < 24) { lstrcatA(out, " "); lstrcatA(out, hour); }
        return;
    }
    if (stat_hourly())
    {
        time_t sec = (time_t)((hour_from() + q) * 3600);
        struct tm *t = localtime(&sec);
        sprintf(out, TR("%d시", "%d:00"), t ? t->tm_hour : 0);
        return;
    }
    time_t sec = (time_t)(g_stat_today - g_stat_days + 1 + q) * 86400;
    struct tm *t = gmtime(&sec);
    if (t) sprintf(out, "%d/%d", t->tm_mon + 1, t->tm_mday);
}

static void stat_long_date(int q, char *out)
{
    char hour[16];
    if (stat_cycles()) { cycle_range(q, 0, out); return; }
    if (stat_sliced())
    {
        i64 from = g_slice_from + q * g_slice_step;
        moment_day(from * 3600, out);
        if (g_slice_step == 24) return;
        hour_name(from, hour);
        lstrcatA(out, " ");
        lstrcatA(out, hour);
        if (g_slice_step == 1) return;
        hour_name(from + g_slice_step, hour);
        lstrcatA(out, " – ");
        lstrcatA(out, hour);
        return;
    }
    stat_date(q, out);
    if (!stat_hourly()) return;
    time_t sec = (time_t)((hour_from() + q) * 3600);
    struct tm *t = localtime(&sec);
    lstrcpyA(hour, out);
    if (t) sprintf(out, "%d/%d %s", t->tm_mon + 1, t->tm_mday, hour);
}

static const char *stat_weekday(int q)
{
    static const char *KO[] = {"일", "월", "화", "수", "목", "금", "토"}, *EN[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    int d = ((g_stat_today - g_stat_days + 1 + q + 4) % 7 + 7) % 7;
    return g_lang ? EN[d] : KO[d];
}

static const char *stat_num(double v, char *out)
{
    sprintf(out, v >= 9.95 ? "%.0f" : "%.1f", v);
    char *dot = strstr(out, ".0");
    if (dot) *dot = 0;
    lstrcatA(out, "%");
    return out;
}

static int by_value(const void *a, const void *b)
{
    i64 x = *(const i64 *)a, y = *(const i64 *)b;
    return x < y ? -1 : x > y;
}

static int cycle_find(i64 start)
{
    for (int i = 0; i < g_ncycles; i++)
        if (llabs(g_cycles[i].start - start) <= RESET_TOL) return i;
    return -1;
}

static void cycles_read(const char *text, i64 now)
{
    static i64 start[CYC_MAX * 8];
    int n = 0;
    g_ncycles = 0;
    for (const char *p = text; p; p = strchr(p, '\n'), p = p ? p + 1 : NULL)
    {
        if (p[0] != 'C' || p[1] != '\t') continue;
        i64 v = _atoi64(p + 2);
        if (v > 0 && v <= now && n < CYC_MAX * 8) start[n++] = v;
    }
    qsort(start, n, sizeof(i64), by_value);
    for (int i = 0; i < n; i++)
    {
        if (g_ncycles && start[i] - g_cycles[g_ncycles - 1].start <= RESET_TOL) continue;
        if (g_ncycles == CYC_MAX) { memmove(g_cycles, g_cycles + 1, sizeof(Cycle) * (CYC_MAX - 1)); g_ncycles--; }
        Cycle c = {start[i], 0, 0, 1, {0}};
        g_cycles[g_ncycles++] = c;
    }
}

static void seen_from(Stat *p, i64 hour)
{
    if (!p->seen || hour < p->seen) p->seen = hour;
}

static void cycles_guess(Stat *p)
{
    for (int c = 0; c < g_ncycles; c++)
    {
        i64 from = g_cycles[c].start / 3600;
        if (!p->seen || from < p->seen) continue;
        p->guess = 1;
        for (i64 h = from; h <= g_cycles[c].end / 3600; h++) p->cyc[c] += (float)hour_part(p, c, h);
    }
}

static void cycles_close(i64 now)
{
    double sum[CYC_MAX] = {0};
    int left = 0;
    for (int c = 0; c < g_ncycles; c++)
    {
        i64 next = c + 1 < g_ncycles ? g_cycles[c + 1].start : now;
        if (g_cycles[c].end <= g_cycles[c].start || g_cycles[c].end > next) g_cycles[c].end = next;
    }
    for (int i = 0; i < g_nstat; i++)
        if (!g_stat[i].cycled) cycles_guess(&g_stat[i]);
    for (int c = 0; c < g_ncycles; c++)
    {
        for (int i = 0; i < g_nstat; i++) sum[c] += g_stat[i].cyc[c];
        double fit = g_cycles[c].fit = g_cycles[c].used > 0 && sum[c] > g_cycles[c].used && !cycle_live(c) ? g_cycles[c].used / sum[c] : 1;
        for (int i = 0; fit < 1 && i < g_nstat; i++) g_stat[i].cyc[c] *= (float)fit;
        if (g_cycles[c].used - sum[c] >= 0.05) left = 1;
    }
    if (!left) return;
    g_stat = (Stat *)realloc(g_stat, sizeof(Stat) * (g_nstat + 1));
    Stat *p = &g_stat[g_nstat++];
    memset(p, 0, sizeof *p);
    lstrcpyA(p->name, REST_KEY);
    p->color = C_CHAT;
    p->rest = 1;
    int n = plans_read();
    for (int c = 0; c < g_ncycles; c++)
    {
        double rest = g_cycles[c].used - sum[c];
        if (rest <= 0) continue;
        p->cyc[c] = (float)rest;
        rest_split(&g_cycles[c], rest, plan_near(g_plans, n, g_cycles[c].start), now, cycle_live(c));
    }
}

static i64 stat_base(void) { return stat_hourly() ? hour_from() : g_stat_today - g_stat_days; }

static void sess_load(void);

static int stat_load(void)
{
    wchar_t path[PATH_CAP];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    Str s = {0};
    int today = today_serial(), first = today, hours = 0;
    i64 now = now_ms(), hour = now / HOUR_MS;
    wpath(path, g_store, SESSIONS_FILE);
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa)) memset(&fa, 0, sizeof fa);
    FILETIME listed = fa.ftLastWriteTime;
    wpath(path, g_store, STATS_FILE);
    int found = GetFileAttributesExW(path, GetFileExInfoStandard, &fa) != 0;
    if (!found) memset(&fa, 0, sizeof fa);
    if (g_stat_today == today && g_stat_hour == hour && CompareFileTime(&fa.ftLastWriteTime, &g_stat_time) == 0 && CompareFileTime(&listed, &g_sess_time) == 0) return 0;
    if (found && !read_file(path, &s)) { s_free(&s); return 0; }
    int cyclic = stat_cyclic(), step = g_slice_step, kept = g_stat_cycle < g_ncycles, last = !kept || g_stat_cycle == g_ncycles - 1;
    i64 base = stat_base(), seen = kept ? g_cycles[g_stat_cycle].start : 0, from_at = 0, to_at = 0;
    if (stat_cycles() && g_stat_sel && g_stat_to < g_ncycles) { from_at = g_cycles[g_stat_from].start; to_at = g_cycles[g_stat_to].start; }
    g_stat_time = fa.ftLastWriteTime;
    g_sess_time = listed;
    g_stat_today = today;
    g_stat_hour = hour;
    g_stat_hour_ms = now;
    g_nstat = 0;
    cycles_read(s.n ? s.p : NULL, now / 1000);
    g_stat_tip = g_stat_over = -1;
    Stat *p = NULL;
    for (char *line = s.n ? s.p : NULL; line && *line;)
    {
        static char *f[HOURS_LONG + 3];
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char kind = line[0];
        int n = split(line, f, HOURS_LONG + 3);
        if (kind == 'P' && n >= 3)
        {
            int k = 0;
            while (k < g_nstat && _stricmp(g_stat[k].name, f[1]) != 0) k++;
            if (k == g_nstat)
            {
                g_stat = (Stat *)realloc(g_stat, sizeof(Stat) * (g_nstat + 1));
                memset(&g_stat[g_nstat++], 0, sizeof(Stat));
                lstrcpynA(g_stat[k].name, f[1], sizeof g_stat[k].name);
                g_stat[k].color = (DWORD)strtoul(f[2], NULL, 10);
            }
            p = &g_stat[k];
        }
        else if (kind == 'D' && n >= 3 && p)
        {
            int day = day_serial(atoi(f[1])), at = DAYS_KEEP - 1 - (today - day);
            if (at >= 0 && at < DAYS_KEEP)
            {
                p->day[at] += (float)strtod(f[2], NULL);
                if (day < first) first = day;
            }
        }
        else if (kind == 'H' && n >= 3 && p)
        {
            i64 from = _atoi64(f[1]) - (hour - HOURS_KEEP + 1);
            p->hourly = hours = 1;
            seen_from(p, _atoi64(f[1]));
            for (int i = 2; i < n; i++)
                if (from + i - 2 >= 0 && from + i - 2 < HOURS_KEEP) p->hour[from + i - 2] += (float)strtod(f[i], NULL);
        }
        else if (kind == 'C' && n >= 6 && p)
        {
            int c = cycle_find(_atoi64(f[1]));
            double used = strtod(f[3], NULL);
            i64 end = _atoi64(f[1]) + _atoi64(f[2]) * 60;
            p->cycled = 1;
            if (c >= 0)
            {
                p->cyc[c] += (float)strtod(f[4], NULL);
                p->head[c] += (float)strtod(f[5], NULL);
                if (used > g_cycles[c].used) g_cycles[c].used = used;
                if (end > g_cycles[c].end) g_cycles[c].end = end;
            }
        }
        else if (kind == 'L' && n >= 4 && p)
        {
            i64 at = _atoi64(f[2]) - (hour - HOURS_LONG + 1);
            seen_from(p, _atoi64(f[2]));
            for (int i = 3; i < n; i++, at++)
                if (at >= 0 && at < HOURS_LONG) p->past[at] += (float)strtod(f[i], NULL);
        }
        line = nl ? nl + 1 : NULL;
    }
    s_free(&s);
    cycles_close(now / 1000);
    g_stat_days = today - first + 1;
    sess_load();
    g_stat_cycle = last ? g_ncycles - 1 : cycle_find(seen);
    if (g_stat_cycle < 0) g_stat_cycle = g_ncycles - 1;
    slice_set();
    if (stat_sliced() && (step != g_slice_step || (kept && (!g_ncycles || llabs(g_cycles[g_stat_cycle].start - seen) > RESET_TOL)))) g_stat_sel = g_stat_drag = 0;
    if (from_at)
    {
        int from = cycle_find(from_at), to = cycle_find(to_at);
        if (from < 0 || to < 0) g_stat_sel = g_stat_drag = 0;
        g_stat_grab += from - g_stat_from;
        g_stat_from = from;
        g_stat_to = to;
    }
    int shift = cyclic ? 0 : (int)(stat_base() - base);
    g_stat_from -= shift;
    g_stat_to -= shift;
    g_stat_grab -= shift;
    g_stat_press = 0;
    if (stat_who() < 0) g_stat_who[0] = 0;
    int a, z;
    stat_window(&a, &z);
    if (z <= a) { g_stat_page = 0; stat_window(&a, &z); }
    if (g_stat_from < a || g_stat_to >= z) g_stat_sel = g_stat_drag = 0;
    return 1;
}

static void stat_hit(float x, float y, float w, float h, int act, int arg)
{
    Hit t = {x, y, w, h, act, arg};
    if (g_nstat_hits < STAT_HITS) g_stat_hits[g_nstat_hits++] = t;
}

static DWORD faded(DWORD c, int alpha) { return (c & 0xFFFFFF) | ((DWORD)alpha << 24); }

static float stat_choice(float right, float y, const char *const *names, int n, int on, int act, int base)
{
    float w[SESS_SPANS], x = right - 2, total = 4;
    for (int i = 0; i < n; i++) total += w[i] = text_width(names[i], f_small) + 13;
    fill_round(right - total, y, total, 24, 6, C_FIELD);
    for (int i = n - 1; i >= 0; i--)
    {
        x -= w[i];
        if (i == on) fill_round(x, y + 2, w[i], 20, 4, C_ALLOC);
        draw_text(names[i], f_small, i == on ? C_TEXT1 : C_TEXT3, x - 5, y + 4, w[i] + 10, 17, 1);
        stat_hit(x, y, w[i], 24, act, base + i);
    }
    return right - total;
}

static int more_used(const void *a, const void *b)
{
    int last = g_stat[*(const int *)a].rest - g_stat[*(const int *)b].rest;
    if (last) return last;
    double x = g_stat[*(const int *)a].sum, y = g_stat[*(const int *)b].sum;
    return x < y ? 1 : x > y ? -1 : strcmp(g_stat[*(const int *)a].name, g_stat[*(const int *)b].name);
}

static int more_series(const void *a, const void *b)
{
    double x = ((const Series *)a)->sum, y = ((const Series *)b)->sum;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void stat_series(int a, int z)
{
    static char others[48];
    int who = stat_who(), rest = 0;
    Series tail;
    memset(&tail, 0, sizeof tail);
    g_nseries = 0;
    for (int i = 0; i < g_nstat; i++)
    {
        int grouped = who < 0 && (g_stat[i].color == C_MUTED || g_nseries == STAT_COLORS);
        if ((who >= 0 && i != who) || g_stat[i].rest || stat_lacks(&g_stat[i])) continue;
        Series *s = grouped ? &tail : &g_series[g_nseries++];
        if (!grouped) memset(s, 0, sizeof *s);
        else rest++;
        s->name = g_stat[i].name;
        s->color = g_stat[i].color;
        s->person = i;
        for (int q = a; q < z; q++)
        {
            s->v[q - a] += stat_at(&g_stat[i], q);
            s->sum += stat_at(&g_stat[i], q);
        }
    }
    qsort(g_series, g_nseries, sizeof(Series), more_series);
    if (rest > 1)
    {
        sprintf(others, TR("그 외 %d명", "%d others"), rest);
        tail.name = others;
        tail.person = -1;
    }
    tail.color = C_MUTED;
    if (rest) g_series[g_nseries++] = tail;
    for (int i = 0; i < g_nstat; i++)
    {
        if (!g_stat[i].rest || !stat_cycles() || (who >= 0 && who != i)) continue;
        for (int k = 0; k < REST_PARTS; k++)
        {
            Series *s = k && k < REST_KNOWN ? &g_series[g_nseries - 1] : &g_series[g_nseries++];
            if (!k || k >= REST_KNOWN)
            {
                memset(s, 0, sizeof *s);
                s->name = k ? rest_name(k) : stat_name(&g_stat[i]);
                s->color = REST_COLOR[k];
                s->person = k ? -1 : i;
                s->part = k;
            }
            for (int q = a; q < z; q++)
            {
                s->v[q - a] += g_cycles[q].part[k];
                s->sum += g_cycles[q].part[k];
            }
        }
    }
}

static int stat_dim(int q) { return g_stat_sel && (q < g_stat_from || q > g_stat_to); }

static void curve_path(const float *x, const float *y, int n, float base)
{
    float m[DAYS_KEEP], d[DAYS_KEEP];
    for (int i = 0; i < n - 1; i++) d[i] = (y[i + 1] - y[i]) / (x[i + 1] - x[i]);
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (int i = 1; i < n - 1; i++) m[i] = d[i - 1] * d[i] <= 0 ? 0 : (d[i - 1] + d[i]) / 2;
    for (int i = 0; i < n - 1; i++)
    {
        if (d[i] == 0) { m[i] = m[i + 1] = 0; continue; }
        float a = m[i] / d[i], b = m[i + 1] / d[i], len = a * a + b * b;
        if (len <= 9) continue;
        float t = 3 / (float)sqrt(len);
        m[i] = t * a * d[i];
        m[i + 1] = t * b * d[i];
    }
    p_GdipResetPath(g_path);
    for (int i = 0; i < n - 1; i++)
    {
        float h = (x[i + 1] - x[i]) / 3;
        p_GdipAddPathBezier(g_path, x[i], y[i], x[i] + h, y[i] + m[i] * h, x[i + 1] - h, y[i + 1] - m[i + 1] * h, x[i + 1], y[i + 1]);
    }
    if (base <= 0) return;
    p_GdipAddPathLine(g_path, x[n - 1], y[n - 1], x[n - 1], base);
    p_GdipAddPathLine(g_path, x[n - 1], base, x[0], base);
    p_GdipClosePathFigure(g_path);
}

static double nice_top(double v)
{
    static const int TOPS[] = {1, 2, 4, 10, 20, 30, 40, 60, 80, 100};
    for (int i = 0; i < 10; i++)
        if (v <= TOPS[i]) return TOPS[i];
    return ceil(v / 20) * 20;
}

static void rule(float x, float w, float y, DWORD c) { fill_rect(x, y - 0.5f, w, 1, c); }

static void reset_mark(float x, float top, float base)
{
    p_GdipResetPath(g_path);
    p_GdipAddPathLine(g_path, x - 4, top - 9, x + 4, top - 9);
    p_GdipAddPathLine(g_path, x + 4, top - 9, x, top - 3);
    p_GdipClosePathFigure(g_path);
    p_GdipSetSolidFillColor(g_brush, C_NEW);
    p_GdipFillPath(g_gfx, g_brush, g_path);
    for (float y = top - 2; base > 0 && y < base; y += 6) fill_rect(x - 0.5f, y, 1, y + 3 < base ? 3 : base - y, C_NEW);
}

static double stat_place(i64 sec)
{
    if (stat_hourly()) return sec / 3600.0 - hour_from();
    struct tm *t = local_at(sec);
    if (!t) return -1;
    int day = (int)days_from_civil(t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
    return day - (g_stat_today - g_stat_days + 1) + (t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec) / 86400.0;
}

static int resets_in(int from, int to, i64 *first)
{
    int n = 0;
    for (int c = 0; c < g_ncycles; c++)
    {
        double at = stat_place(g_cycles[c].start);
        if (at < from || at >= to + 1) continue;
        if (!n++ && first) *first = g_cycles[c].start;
    }
    return n;
}

static void scale(float left, float L, float W, float base, float room, double top)
{
    char t[48];
    for (int i = 0; i < 3; i++)
    {
        float y = base - room * i / 2;
        rule(L, W, y, i ? 0xFF2F3136 : C_ALLOC);
        draw_text(stat_num(top * i / 2, t), f_small, C_TEXT3, left - 14, y - 8, 44, 16, 2);
    }
}

static float axis_at(i64 sec, float L, float W)
{
    double p = (double)(sec - g_axis_from) / (double)(g_axis_to - g_axis_from);
    return L + W * (float)(p < 0 ? 0 : p > 1 ? 1 : p);
}

static void dashes(float x, float y, float w, float h, DWORD c)
{
    for (float at = 0; at < w; at += 6)
    {
        float len = w - at < 3 ? w - at : 3;
        fill_rect(x + at, y, len, 1, c);
        if (h > 2) fill_rect(x + at, y + h - 1, len, 1, c);
    }
    for (float at = 0; h > 2 && at < h; at += 6)
    {
        float len = h - at < 3 ? h - at : 3;
        fill_rect(x, y + at, 1, len, c);
        fill_rect(x + w - 1, y + at, 1, len, c);
    }
}

static void rest_chip(int k, float x, float y)
{
    if (k == REST_WAIT) hatch(x, y, 8, 8, REST_COLOR[k]);
    else if (k == REST_LOST) dashes(x, y, 8, 8, C_TEXT3);
    else fill_round(x, y, 8, 8, 2, REST_COLOR[k]);
}

static void paint_rest(int c, float x, float w, float base, float unit, int away)
{
    for (int k = 0; k < REST_PARTS; k++)
    {
        float h = (float)g_cycles[c].part[k] * unit, tall = h > 2.5f ? h - 1.5f : h > 1 ? 1 : h;
        if (h <= 0) continue;
        base -= h;
        DWORD color = away ? faded(REST_COLOR[k], 77) : REST_COLOR[k];
        if (k == REST_WAIT && tall > 2) hatch(x, base, w, tall, color);
        else if (k == REST_LOST) dashes(x, base, w, tall, color);
        else fill_rect(x, base, w, tall, color);
    }
}

static void paint_cycles(float left, float right, int a, int z)
{
    const float L = left + 34, W = right - L, base = STAT_PLOT_Y + 180, room = 166;
    int n = z - a, line = *stat_plot() == PLOT_LINE;
    float x1[DAYS_KEEP], x2[DAYS_KEEP], h1[DAYS_KEEP], h2[DAYS_KEEP];
    double top = 100;
    char t[48];
    for (int i = 0; i < n; i++)
    {
        h1[i] = x1[i] = axis_at(g_cycles[a + i].start, L, W);
        h2[i] = x2[i] = axis_at(g_cycles[a + i].end, L, W);
    }
    for (int i = n - 1; i >= 0; i--)
    {
        if (i == n - 1 && h2[i] - h1[i] < 6 && h1[i] + 6 <= L + W) h2[i] = h1[i] + 6;
        if (i < n - 1 && h2[i] > h1[i + 1]) h2[i] = h1[i + 1];
        if (h2[i] - h1[i] < 6) h1[i] = h2[i] - 6 > L ? h2[i] - 6 : L;
    }
    if (line) top = 0;
    for (int k = 0; k < g_nseries; k++)
        for (int i = 0; line && i < n; i++)
            if (!g_series[k].part && g_series[k].v[i] > top) top = g_series[k].v[i];
    if (line) top = nice_top(top);
    scale(left, L, W, base, room, top);
    if (line && g_stat_sel && g_stat_from < z && g_stat_to >= a)
    {
        float p = x1[g_stat_from > a ? g_stat_from - a : 0], q = x2[g_stat_to < z - 1 ? g_stat_to - a : n - 1];
        fill_rect(p, base - room, q - p > 2 ? q - p : 2, room, 0x24F2F3F5);
    }
    for (int pass = 0; line && pass < 2; pass++)
        for (int k = 0; k < g_nseries; k++)
        {
            const Series *s = &g_series[k];
            int away = g_stat_over >= 0 && s->person != g_stat_over;
            if (s->part || s->sum < 0.05) continue;
            p_GdipResetPath(g_path);
            if (!pass) p_GdipAddPathLine(g_path, x1[0], base, x1[0], base);
            for (int i = 0; i < n; i++)
            {
                float y = base - (float)(s->v[i] / top) * room, end = i < n - 1 ? x1[i + 1] : x2[i];
                p_GdipAddPathLine(g_path, x1[i], y, end, y);
            }
            if (!pass)
            {
                p_GdipAddPathLine(g_path, x2[n - 1], base, x2[n - 1], base);
                p_GdipClosePathFigure(g_path);
                p_GdipSetSolidFillColor(g_brush, faded(s->color, away ? 8 : g_nseries > 1 ? 31 : 51));
                p_GdipFillPath(g_gfx, g_brush, g_path);
                continue;
            }
            p_GdipSetPenColor(g_curve_pen, away ? faded(s->color, 64) : s->color);
            p_GdipDrawPath(g_gfx, g_curve_pen, g_path);
        }
    for (int i = 0; !line && i < n; i++)
    {
        float y = base, w = x2[i] - x1[i] - 1.5f;
        double all = 0;
        if (w < 2) w = 2;
        for (int k = 0; k < g_nseries; k++)
        {
            const Series *s = &g_series[k];
            float h = (float)(s->v[i] / top) * room;
            int other = s->person >= 0 && g_stat[s->person].rest;
            all += s->v[i];
            if (s->part || (h <= 0 && !other)) continue;
            y -= h;
            int away = stat_dim(a + i) || (g_stat_over >= 0 && s->person != g_stat_over);
            if (other) paint_rest(a + i, x1[i], w, y + h, room / (float)top, away);
            else fill_rect(x1[i], y, w, h > 2.5f ? h - 1.5f : h > 1 ? 1 : h, away ? faded(s->color, 77) : s->color);
        }
        y = base - (float)(all / top) * room;
        stat_num(all, t);
        float tw = text_width(t, f_small);
        if (all <= 0 || w < tw) continue;
        fill_rect(x1[i] + w / 2 - tw / 2 - 1, y - 14, tw + 2, 11, C_BG);
        draw_text(t, f_small, stat_dim(a + i) ? C_TEXT3 : C_TEXT2, x1[i] + w / 2 - 30, y - 17, 60, 16, 1);
    }
    for (int i = 0; i < n; i++) stat_hit(h1[i], base - room - 4, h2[i] - h1[i], room + 4, STAT_CELL, a + i);
    int days = (int)((g_axis_to - g_axis_from + 43200) / 86400), every = days <= 31 ? 5 : 14;
    for (int d = days - 1; d >= 0; d -= every)
    {
        float x = axis_at(g_axis_from + (i64)d * 86400 + 43200, L, W);
        moment_day(g_axis_from + (i64)d * 86400 + 43200, t);
        if (x > L + 14) draw_text(t, f_small, C_TEXT3, x > right - 18 ? right - 58 : x - 30, base + 4, 60, 16, x > right - 18 ? 2 : 1);
    }
}

static void paint_plot(float left, float right, int a, int z)
{
    const float L = left + 34, W = right - L, base = STAT_PLOT_Y + 180, room = 166;
    int n = z - a, line = *stat_plot() == PLOT_LINE;
    char t[48];
    float px[DAYS_KEEP], py[DAYS_KEEP], gap = n > 1 ? (W - 8) / (n - 1) : W, slot = W / n, bw = slot - (slot < 8 ? 1 : 3);
    double top = 0;
    if (bw > 30) bw = 30;
    for (int i = 0; i < n; i++)
    {
        double all = 0;
        for (int k = 0; k < g_nseries; k++)
        {
            all += g_series[k].v[i];
            if (line && g_series[k].v[i] > top) top = g_series[k].v[i];
        }
        if (!line && all > top) top = all;
        px[i] = !line ? L + slot * (i + 0.5f) : n > 1 ? L + 4 + gap * i : L + W / 2;
    }
    top = nice_top(top);
    scale(left, L, W, base, room, top);
    if (line && g_stat_sel && g_stat_from < z && g_stat_to >= a)
    {
        float x1 = px[g_stat_from > a ? g_stat_from - a : 0], x2 = px[g_stat_to < z - 1 ? g_stat_to - a : n - 1];
        fill_rect(x1, base - room, x2 - x1, room, 0x14F2F3F5);
        fill_rect(x1 - 0.5f, base - room, 1, room, C_TEXT3);
        fill_rect(x2 - 0.5f, base - room, 1, room, C_TEXT3);
    }
    for (int pass = 0; line && pass < 2; pass++)
        for (int k = 0; k < g_nseries; k++)
        {
            const Series *s = &g_series[k];
            int away = sess_away(s);
            for (int i = 0; i < n; i++) py[i] = base - (float)(s->v[i] / top) * room;
            if (n > 1) curve_path(px, py, n, pass ? 0 : base);
            if (!pass)
            {
                if (n < 2) continue;
                p_GdipSetSolidFillColor(g_brush, faded(s->color, away ? 8 : g_nseries > 1 ? 31 : 51));
                p_GdipFillPath(g_gfx, g_brush, g_path);
                continue;
            }
            p_GdipSetPenColor(g_curve_pen, away ? faded(s->color, 64) : s->color);
            if (n > 1) p_GdipDrawPath(g_gfx, g_curve_pen, g_path);
            for (int i = 0; i < n; i++)
            {
                int q = a + i, edge = g_stat_sel && (n < 40 ? !stat_dim(q) : q == g_stat_from || q == g_stat_to);
                if (n == 1 || edge || q == g_stat_tip) fill_round(px[i] - 3.5f, py[i] - 3.5f, 7, 7, 3.5f, away ? faded(s->color, 64) : s->color);
            }
        }
    for (int i = 0; !line && i < n; i++)
    {
        float y = base;
        for (int k = 0; k < g_nseries; k++)
        {
            const Series *s = &g_series[k];
            float h = (float)(s->v[i] / top) * room;
            if (h <= 0) continue;
            y -= h;
            int away = stat_dim(a + i) || sess_away(s);
            fill_rect(px[i] - bw / 2, y, bw, h > 2.5f ? h - 1.5f : h > 1 ? 1 : h, away ? faded(s->color, 77) : s->color);
        }
    }
    for (int c = 0; !stat_sliced() && c < g_ncycles; c++)
    {
        double at = stat_place(g_cycles[c].start) - a;
        if (at < 0 || at >= n) continue;
        float x = !line ? L + slot * (float)at : L + 4 + gap * (float)(at - 0.5);
        reset_mark(x < L + 4 && line ? L + 4 : x > right - 4 ? right - 4 : x, base - room, n > 40 ? 0 : base);
    }
    int every = stat_hourly() ? 3 : n <= 8 ? 1 : n <= 16 ? 2 : n <= 31 ? 5 : 14;
    float drawn = -99;
    for (int i = 0; i < n; i++)
    {
        float x = line ? px[i] - gap / 2 : L + slot * i, w = line ? gap : slot;
        if (x < L) { w -= L - x; x = L; }
        stat_hit(x, base - room - 4, w, room + 4, STAT_CELL, a + i);
        if (stat_sliced())
        {
            i64 at = g_slice_from + i * g_slice_step;
            struct tm *c = local_at(at * 3600);
            int hour = c ? c->tm_hour : 0;
            if (g_slice_step == 1 ? hour % 6 : g_slice_step < 24 && hour >= g_slice_step) continue;
            if (px[i] - drawn < 38 || px[i] < L + 12 || px[i] > right - 12) continue;
            drawn = px[i];
            if (g_slice_step == 1 && hour) hour_name(at, t);
            else moment_day(at * 3600, t);
            draw_text(t, f_small, C_TEXT3, px[i] - 30, base + 4, 60, 16, 1);
            continue;
        }
        if ((n - 1 - i) % every) continue;
        int last = i == n - 1 && n > 1 && (line || n > 24);
        stat_date(a + i, t);
        draw_text(t, f_small, C_TEXT3, last ? right - 58 : px[i] - 30, base + 4, 60, 16, last ? 2 : 1);
    }
}

static DWORD heat(double part, DWORD c, DWORD *ink)
{
    static const int LOW[] = {49, 45, 43};
    double t = 0.1 + 0.9 * clamp01(part), light = 0;
    DWORD out = 0xFF000000;
    for (int i = 0; i < 3; i++)
    {
        int v = (int)(LOW[i] + ((int)((c >> (8 * i)) & 255) - LOW[i]) * t + 0.5);
        light += v * (i == 0 ? 0.11 : i == 1 ? 0.59 : 0.3);
        out |= (DWORD)v << (8 * i);
    }
    *ink = light > 120 ? 0xFF0D1210 : C_TEXT1;
    return out;
}

static DWORD heat_cell(float x, float y, float w, float h, int q, double most)
{
    int who = stat_who(), dim = stat_dim(q);
    DWORD ink, back = heat(stat_total(q) / most, who < 0 ? C_NEW : g_stat[who].color, &ink);
    if (g_stat_sel && !dim)
    {
        fill_round(x, y, w, h, 5, C_TEXT1);
        fill_round(x + 2, y + 2, w - 4, h - 4, 3, back);
    }
    else fill_round(x, y, w, h, 5, dim ? faded(back, 89) : back);
    stat_hit(x, y, w, h, STAT_CELL, q);
    return dim ? faded(C_TEXT1, 110) : ink;
}

static void corner(float x, float y, DWORD c)
{
    p_GdipResetPath(g_path);
    p_GdipAddPathLine(g_path, x - 7, y, x, y);
    p_GdipAddPathLine(g_path, x, y, x, y + 7);
    p_GdipClosePathFigure(g_path);
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipFillPath(g_gfx, g_brush, g_path);
}

static void paint_calendar(float left, float right, int z)
{
    const float Y = STAT_PLOT_Y, H = STAT_PLOT_H;
    char t[48], num[24];
    double most = 5;
    for (int q = 0; q < stat_count(); q++)
        if (stat_total(q) > most) most = stat_total(q);
    float side = g_lang ? 26 : 18, w = (right - left - side - 12 * 3) / 13, h = (H - 16 - 6 * 3) / 7;
    for (int i = 0; i < 91; i++)
    {
        int q = z - 91 + i;
        float x = left + side + i / 7 * (w + 3), y = Y + i % 7 * (h + 3);
        if (i < 7) draw_text(stat_weekday(q), f_small, C_TEXT3, left - 4, y + h / 2 - 8, side + 4, 16, 0);
        if (i % 21 == 0)
        {
            stat_date(q, t);
            draw_text(t, f_small, C_TEXT3, x - 10, Y + H - 14, w + 20, 16, 1);
        }
        if (q < 0) { fill_round(x, y, w, h, 5, C_VOID); continue; }
        DWORD ink = heat_cell(x, y, w, h, q, most);
        sprintf(num, "%.0f", stat_total(q));
        draw_text(num, f_small, ink, x, y + h / 2 - 8, w, 16, 1);
        if (resets_in(q, q, NULL)) corner(x + w - 2.5f, y + 2.5f, faded(C_TEXT1, stat_dim(q) ? 110 : 255));
    }
}

static void paint_people(int from, int to, double weeks)
{
    int *order = (int *)malloc(sizeof(int) * (g_nstat + 1)), who = stat_who();
    const float L = 20, Y = STAT_LIST_Y, W = STAT_LEFT_W, H = STAT_LIST_H;
    int shown = 0, subs = 0, sub[REST_PARTS], other = 0, open = 0;
    float over;
    double all = 0;
    char num[24];
    if (!order) return;
    for (int i = 0; i < g_nstat; i++)
    {
        if (!stat_shown(i)) continue;
        g_stat[i].sum = stat_part(i, from, to);
        all += g_stat[i].sum;
        if (g_stat[i].rest)
        {
            other = 1;
            g_stat[i].sum = rest_known(from, to);
            if (g_stat[i].sum / weeks < 0.05) continue;
            open = g_stat_open;
        }
        order[shown++] = i;
    }
    for (int k = open ? 0 : REST_KNOWN; other && k < REST_PARTS; k++)
        if (rest_part(k, from, to) / weeks >= 0.05) sub[subs++] = k;
    over = shown * STAT_ROW_H + subs * STAT_SUB_H - H;
    qsort(order, shown, sizeof(int), more_used);
    if (g_stat_scroll > over) g_stat_scroll = over;
    if (g_stat_scroll < 0 || (!subs && over <= STAT_ROW_H / 4.0f)) g_stat_scroll = 0;
    p_GdipSetClipRect(g_gfx, 0, Y, L + W + 14, H + 2, 0);
    for (int k = 0; k < shown; k++)
    {
        const Stat *p = &g_stat[order[k]];
        float y = Y + k * STAT_ROW_H - g_stat_scroll;
        if (y + STAT_ROW_H <= Y || y >= Y + H) continue;
        int on = who == order[k], off = who >= 0 && !on, none = stat_lacks(p);
        DWORD c = off ? faded(p->color, 115) : p->color, ink = off ? faded(C_TEXT1, 115) : C_TEXT1;
        if (on || g_stat_over == order[k] || (p->rest && g_stat_open)) fill_round(L - 8, y, W + 16, STAT_ROW_H - 3, 6, C_FIELD);
        if (none) lstrcpyA(num, stat_hourly() ? TR("시간별 기록 없음", "No hourly data") : TR("주기별 기록 없음", "No cycle data"));
        else stat_num(p->sum / weeks, num);
        float nw = text_width(num, none ? f_small : f_bold);
        fill_round(L, y + 9, 10, 10, 3, c);
        draw_text(stat_name(p), f_text, ink, L + 13, y + 5, W - nw - 18, 18, 0);
        if (p->rest) draw_text(g_stat_open ? ICON_UP : ICON_DOWN, f_chev, C_TEXT3, L + 16 + text_width(stat_name(p), f_text), y + 10, 18, 14, 0);
        draw_text(num, none ? f_small : f_bold, none ? C_TEXT3 : ink, L + W - nw - 6, y + (none ? 6 : 5), nw + 8, 18, 2);
        fill_round(L, y + 26, W, 3, 1.5f, C_TRACK);
        if (all > 0) fill_round(L, y + 26, (float)(W * p->sum / all), 3, 1.5f, c);
        float top = y < Y ? Y : y, end = y + STAT_ROW_H > Y + H ? Y + H : y + STAT_ROW_H;
        stat_hit(L - 8, top, W + 16, end - top, STAT_PERSON, order[k]);
    }
    for (int k = 0; k < subs; k++)
    {
        float y = Y + shown * STAT_ROW_H + k * STAT_SUB_H - g_stat_scroll;
        if (y + STAT_SUB_H <= Y || y >= Y + H) continue;
        float in = sub[k] < REST_KNOWN ? 14 : 1;
        DWORD ink = sub[k] < REST_KNOWN ? C_TEXT2 : C_TEXT3;
        rest_chip(sub[k], L + in, y + 5);
        p_GdipSetClipRect(g_gfx, 0, Y, L + W + 14, H + 2, 0);
        stat_num(rest_part(sub[k], from, to) / weeks, num);
        draw_text(rest_name(sub[k]), f_small, ink, L + in + 11, y + 1, W - 56 - in, 16, 0);
        draw_text(num, f_small, ink, L + W - 54, y + 1, 56, 16, 2);
    }
    p_GdipResetClip(g_gfx);
    if (over > (subs ? 0 : STAT_ROW_H / 4.0f))
    {
        float size = H * H / (H + over);
        if (size < 20) size = 20;
        fill_round(L + W + 10, Y + (H - size) * g_stat_scroll / over, 4, size, 2, C_ALLOC);
    }
    free(order);
}

static float summary(float x, const char *label, const char *value)
{
    if (x + text_width(label, f_small) + text_width(value, f_bold) > g_stat_w - 16) return x;
    draw_text(label, f_small, C_TEXT3, x, 309, 220, 16, 0);
    x += text_width(label, f_small) + 1;
    draw_text(value, f_bold, C_TEXT1, x, 308, 220, 18, 0);
    return x + text_width(value, f_bold) + 28;
}

static void stat_length(int len, char *out)
{
    if (stat_hourly()) sprintf(out, TR("%d시간", len == 1 ? "%d hour" : "%d hours"), len);
    else sprintf(out, TR("%d일", len == 1 ? "%d day" : "%d days"), len);
}

static double spent_by(int c, i64 sec)
{
    int who = stat_who(), hours = (int)((g_cycles[c].end + 3599) / 3600 - g_cycles[c].start / 3600), stop = (int)((sec + 1800) / 3600);
    double part = 0, all = 0, total = 0;
    for (int i = 0; i < g_nstat; i++)
    {
        if (who < 0 ? !stat_shown(i) : i != who) continue;
        total += g_stat[i].cyc[c];
        for (int h = 0; !g_stat[i].rest && h < hours; h++)
        {
            double v = hour_part(&g_stat[i], c, g_cycles[c].start / 3600 + h);
            all += v;
            if (h < stop) part += v;
        }
    }
    return stop >= hours ? total : all > 0 ? total * part / all : -1;
}

static void versus(float x, const char *label, double gap, const char *form)
{
    char num[24], t[64];
    stat_num(fabs(gap), num);
    if (strcmp(num, "0%") == 0) lstrcpyA(t, TR("같음", "Same"));
    else sprintf(t, form, num, gap < 0 ? TR("덜 씀", "less") : TR("더 씀", "more"));
    summary(x, label, t);
}

static void summary_cycle(int c)
{
    char t[64];
    int live = cycle_live(c);
    i64 took = g_cycles[c].end - g_cycles[c].start;
    span_text(took, t);
    float x = summary(18, live ? TR("지난 시간", "Elapsed") : TR("기간", "Length"), t);
    if (stat_sliced())
    {
        int best = 0;
        char num[24], at[48];
        for (int q = 1; q < g_slice_n; q++)
            if (stat_total(q) > stat_total(best)) best = q;
        stat_date(best, at);
        sprintf(t, "%s · %s", at, stat_num(stat_total(best), num));
        if (stat_total(best) > 0) x = summary(x, TR("가장 바쁜 때", "Busiest time"), t);
    }
    if (!c) return;
    int who = stat_who();
    i64 reach = live ? took : g_cycles[c - 1].end - g_cycles[c - 1].start + 3600;
    double now = stat_sess() ? sess_spent(c, took + 3600) : 0, was = stat_sess() ? sess_spent(c - 1, reach) : spent_by(c - 1, reach);
    if (stat_sess() && g_cycles[c - 1].start < day_epoch(g_sess_first)) was = -1;
    for (int i = 0; !stat_sess() && i < g_nstat; i++)
        if (who < 0 ? stat_shown(i) : i == who) now += g_stat[i].cyc[c];
    if (was >= 0) versus(x, live ? TR("직전 주기 같은 때보다", "vs the last cycle by now") : TR("직전 주기보다", "vs the cycle before"), now - was, "%s %s");
}

static void summary_cycles(int from, int to)
{
    char t[96], day[32], num[32];
    int n = to - from + 1, ended = 0, best = -1;
    i64 sum = 0;
    for (int c = from; c <= to; c++)
    {
        i64 took = g_cycles[c].end - g_cycles[c].start;
        if (cycle_live(c)) continue;
        ended++;
        sum += took;
        if (best < 0 || took < g_cycles[best].end - g_cycles[best].start) best = c;
    }
    sprintf(t, TR("%d개", "%d"), n);
    float x = summary(18, TR("주기", "Cycles"), t);
    if (!ended) return;
    span_text(sum / ended, t);
    x = summary(x, TR("평균 기간", "Average length"), t);
    moment_day(g_cycles[best].start, day);
    span_text(g_cycles[best].end - g_cycles[best].start, num);
    sprintf(t, "%s · %s", day, num);
    summary(x, TR("가장 짧은 주기", "Shortest"), t);
}

static void paint_summary(int from, int to, double weeks)
{
    if (stat_cycles() && from < to) { summary_cycles(from, to); return; }
    if (stat_cycles() || (stat_sliced() && !g_stat_sel)) { summary_cycle(stat_cycles() ? from : g_stat_cycle); return; }
    int resets = stat_sliced() ? 0 : resets_in(from, to, NULL);
    i64 when = 0;
    int len = to - from + 1, best = from;
    char t[96], label[64], num[24], span[24];
    double sum = stat_sum(from, to);
    float x = 18;
    for (int q = from; q <= to; q++)
        if (stat_total(q) > stat_total(best)) best = q;
    if (len > 1)
    {
        x = summary(x, stat_hourly() ? TR("시간 평균", "Hourly average") : stat_sliced() ? TR("구간 평균", "Average") : TR("하루 평균", "Daily average"), stat_num(sum / len, num));
        stat_date(best, t);
        lstrcatA(t, " · ");
        lstrcatA(t, stat_num(stat_total(best), num));
        x = summary(x, stat_hourly() ? TR("가장 바쁜 시간", "Busiest hour") : stat_sliced() ? TR("가장 바쁜 때", "Busiest time") : TR("가장 바쁜 날", "Busiest day"), sum > 0 ? t : "-");
    }
    if (resets)
    {
        resets_in(from, to, &when);
        struct tm *c = local_at(when);
        if (resets == 1 && c) sprintf(t, stat_hourly() || len == 1 ? "%02d:%02d" : "%d/%d", len == 1 || stat_hourly() ? c->tm_hour : c->tm_mon + 1, len == 1 || stat_hourly() ? c->tm_min : c->tm_mday);
        else sprintf(t, TR("%d번", "%d"), resets);
    }
    if (from - len < stat_first()) { if (resets) summary(x, TR("초기화", "Resets"), t); return; }
    if (resets) x = summary(x, TR("초기화", "Resets"), t);
    double gap = (sum - stat_sum(from - len, from - 1)) / weeks;
    stat_length(len, span);
    if (stat_sliced()) lstrcpyA(label, len == 1 ? TR("바로 앞보다", "vs the one before") : TR("같은 길이의 앞 구간보다", "vs the same length before"));
    else if (len == 1) lstrcpyA(label, stat_hourly() ? TR("한 시간 전보다", "vs the hour before") : TR("전날보다", "vs the day before"));
    else sprintf(label, TR("직전 %s보다", "vs the previous %s"), span);
    versus(x, label, gap, weeks > 1 ? TR("주 %s %s", "%s %s a week") : "%s %s");
}

static void tip_box(float x, float y, float w, float h, float *left, float *top)
{
    if (x + w > g_stat_w - 8) x -= w + 24;
    if (x < 8) x = 8;
    if (y + h > STAT_H - 8) y = STAT_H - 8 - h;
    if (y < 8) y = 8;
    fill_round(x, y, w, h, 7, C_ALLOC);
    fill_round(x + 1, y + 1, w - 2, h - 2, 6, C_FIELD);
    *left = x;
    *top = y;
}

static void paint_tip(int a)
{
    const Hit *h = NULL;
    char t[96], num[48], line[200];
    float x, y;
    for (int i = 0; i < g_nstat_hits; i++)
        if (g_stat_hits[i].act == STAT_CELL && g_stat_hits[i].arg == g_stat_tip) h = &g_stat_hits[i];
    if (!h || g_stat_drag) return;
    stat_long_date(g_stat_tip, t);
    if (!stat_hourly() && !stat_cyclic()) sprintf(t + strlen(t), " (%s)", stat_weekday(g_stat_tip));
    char extra[4][64];
    int more = 0;
    if (stat_cycles())
    {
        span_text(g_cycles[g_stat_tip].end - g_cycles[g_stat_tip].start, num);
        sprintf(extra[more++], "%s %s", cycle_live(g_stat_tip) ? TR("지난 시간", "Elapsed") : TR("기간", "Length"), num);
    }
    for (int c = 0; !stat_cyclic() && c < g_ncycles && more < 4; c++)
    {
        double at = stat_place(g_cycles[c].start);
        struct tm *m = local_at(g_cycles[c].start);
        if (m && at >= g_stat_tip && at < g_stat_tip + 1) sprintf(extra[more++], TR("%02d:%02d 초기화", "Reset at %02d:%02d"), m->tm_hour, m->tm_min);
    }
    sprintf(line, "%s · %s", t, stat_num(stat_total(g_stat_tip), num));
    float w = text_width(line, f_bold);
    int rows = 0;
    for (int k = 0; k < g_nseries; k++)
    {
        if (g_series[k].v[g_stat_tip - a] < 0.05f) continue;
        rows++;
        float rw = text_width(g_series[k].name, f_small) + text_width(stat_num(g_series[k].v[g_stat_tip - a], num), f_small) + 22;
        if (rw > w) w = rw;
    }
    for (int i = 0; i < more; i++)
        if (text_width(extra[i], f_small) + 4 > w) w = text_width(extra[i], f_small) + 4;
    if (w > 280) w = 280;
    tip_box(h->x + h->w / 2 + 12, STAT_PLOT_Y + 8, w + 16, 28 + (rows + more) * 17, &x, &y);
    draw_text(line, f_bold, C_TEXT1, x + 7, y + 5, w + 8, 18, 0);
    y += 23;
    for (int k = 0; k < g_nseries; k++)
    {
        if (g_series[k].v[g_stat_tip - a] < 0.05f) continue;
        stat_num(g_series[k].v[g_stat_tip - a], num);
        float nw = text_width(num, f_small);
        if (g_series[k].part) rest_chip(g_series[k].part, x + 9, y + 4);
        else fill_round(x + 9, y + 4, 8, 8, 2, g_series[k].color);
        draw_text(g_series[k].name, f_small, C_TEXT1, x + 19, y, w - nw - 14, 16, 0);
        draw_text(num, f_small, C_TEXT1, x + w - nw + 4, y, nw + 6, 16, 2);
        y += 17;
    }
    for (int i = 0; i < more; i++, y += 17) draw_text(extra[i], f_small, stat_cycles() ? C_TEXT2 : C_NEW, x + 7, y, w + 6, 16, 0);
}

static void paint_info(float x)
{
    const char *lines[] = {
        TR("%는 이 앱이 계산한 추정값", "Percentages are estimates"),
        TR("PC에서 쓴 Codex만 집계, \"기타\"는 주기별에만 표시", "Codex on your PCs only, \"Other\" shows in Cycles"),
        TR("주중에 초기화되면 7일 합계가 100%를 넘기도 함", "An early reset can push 7 days over 100%"),
        TR("24시간은 최근 48시간, 나머지는 최근 90일까지", "24h covers the last 48 hours, the rest 90 days"),
        TR("지난 주기의 시간별 흐름은 기록이 있는 만큼 표시", "Past cycles show hourly data where recorded"),
        TR("세션별은 이 PC에서 쓴 것만, 세션 이름은 이 PC에만 저장", "Sessions covers this PC only, and names stay on it")};
    float w = 0, left, top;
    for (int i = 0; i < 6; i++)
        if (text_width(lines[i], f_small) > w) w = text_width(lines[i], f_small);
    tip_box(x, 40, w + 14, 118, &left, &top);
    for (int i = 0; i < 6; i++) draw_text(lines[i], f_small, C_TEXT1, left + 6, top + 6 + i * 18, w + 8, 16, 0);
}

#include "session_list.h"

static float paint_stats(float H)
{
    const char *tabs[] = {TR("24시간", "24h"), TR("일별", "Daily"), TR("주기별", "Cycles"), TR("달력", "Calendar"), TR("세션별", "Sessions")};
    const char *spans[] = {TR("7일", "7d"), TR("30일", "30d"), TR("90일", "90d")};
    const char *plots[] = {TR("선", "Line"), TR("막대", "Bars")};
    const char *ranges[] = {stat_sliced() && g_ncycles && !cycle_live(g_stat_cycle) ? TR("지난 주기", "Past") : TR("현재 주기", "Current"), spans[1], spans[2]};
    const char *periods[] = {stat_sess() && g_stat_page && stat_hourly() ? TR("하루", "Day") : TR("오늘", "Today"), ranges[0], spans[0], spans[1], spans[2]};
    int tab = stat_tab(), sess = stat_sess();
    const float left = 270, right = g_stat_w - 20;
    char t[160], from_text[32], to_text[32], num[24], span[24];
    int a, z;
    (void)H;
    g_nstat_hits = 0;
    g_paint_w = g_stat_w;
    panel(g_stat_w, STAT_H);
    draw_text(ICON_BACK, f_icon, C_TEXT2, 10, 18, 24, 20, 1);
    stat_hit(8, 12, 28, 28, STAT_BACK, 0);
    draw_text(TR("통계", "Statistics"), f_name, C_TEXT1, 36, 15, 120, 22, 0);
    float info = 36 + text_width(TR("통계", "Statistics"), f_name);
    draw_text(ICON_INFO, f_icon, C_TEXT3, info, 19, 22, 20, 1);
    stat_hit(info, 12, 24, 28, STAT_INFO, 0);
    stat_choice(right, 14, tabs, 5, tab, STAT_TAB, 0);
    stat_window(&a, &z);
    float used = right;
    if (tab == TAB_CALENDAR)
    {
        const char *mark = TR("초기화한 날", "Reset day");
        used = right - text_width(mark, f_small) - 14;
        if (g_ncycles && g_nstat)
        {
            corner(used + 9, 59, C_TEXT1);
            draw_text(mark, f_small, C_TEXT3, used + 10, 54, right - used, 16, 0);
        }
    }
    else if (sess) used = stat_choice(right, 50, periods, SESS_SPANS, g_sess_span, STAT_PERIOD, 0);
    else used = stat_choice(right, 50, plots, 2, *stat_plot(), STAT_PLOT, 0);
    if (tab == TAB_DAYS) used = stat_choice(used - 8, 50, spans, 3, g_stat_span - SPAN_WEEK, STAT_SPAN, SPAN_WEEK);
    if (tab == TAB_CYCLES) used = stat_choice(used - 8, 50, ranges, 3, g_stat_span - SPAN_CYCLE, STAT_SPAN, SPAN_CYCLE);
    if (sess ? !g_nslices : !g_nstat || z <= a)
    {
        draw_text(TR("아직 기록 없음", "Nothing recorded yet"), f_text, C_TEXT2, 0, STAT_H / 2 - 10, g_stat_w, 20, 1);
        return STAT_H;
    }
    int from = g_stat_sel ? g_stat_from : a, to = g_stat_sel ? g_stat_to : z - 1, len = to - from + 1, who = stat_who();
    double weeks = stat_weeks(len);
    if (sess) sess_series(a, z, from, to);
    else stat_series(a, z);
    draw_text(g_nseries ? stat_num(stat_whole(from, to) / weeks, num) : "-", f_big, C_TEXT1, 15, 44, STAT_LEFT_W, 46, 0);
    stat_date(from, from_text);
    stat_date(to, to_text);
    stat_length(len, span);
    t[0] = 0;
    if (!g_stat_sel && !(stat_sliced() && who < 0)) { sprintf(t, "%.*s", 100, who < 0 ? TR("모두", "Everyone") : stat_name(&g_stat[who])); lstrcatA(t, " · "); }
    if (stat_sliced() && !g_stat_sel) { cycle_range(g_stat_cycle, who >= 0, t + strlen(t)); len = 0; }
    else if (stat_cycles() && g_stat_sel && len == 1) { cycle_range(from, 0, t); len = 0; }
    else if (stat_cycles())
    {
        if (g_stat_sel) sprintf(t + strlen(t), "%s – %s · ", from_text, to_text);
        lstrcatA(t, TR("주기 평균", "cycle average"));
        len = 0;
    }
    else if (stat_sliced() && len == 1) { stat_long_date(from, t); len = 0; }
    else if (stat_sliced()) { sprintf(t, TR("%s – %s 합계", "%s – %s"), from_text, to_text); len = 0; }
    if (len == 1) lstrcatA(t, from_text);
    if (len == 1 && !stat_hourly()) sprintf(t + strlen(t), " (%s)", stat_weekday(from));
    if (len > 1 && g_stat_sel) sprintf(t + strlen(t), "%s – %s · ", from_text, to_text);
    if (len > 1 && weeks > 1) lstrcatA(t, TR("주 평균", "weekly average"));
    else if (len > 1) sprintf(t + strlen(t), TR("%s 합계", "%s"), span);
    if (sess) sess_caption(from, to, t);
    int clear = g_stat_sel || who >= 0 || (sess && sess_dir() >= 0);
    float cw = clear ? text_width(TR("선택 해제", "Clear"), f_small) : 0;
    draw_text(t, f_small, C_TEXT3, 18, 87, STAT_LEFT_W + 4 - cw, 16, 0);
    if (clear)
    {
        draw_text(TR("선택 해제", "Clear"), f_small, C_TEXT2, 24 + STAT_LEFT_W - cw - 6, 87, cw + 4, 16, 2);
        fill_rect(25 + STAT_LEFT_W - cw, 102, cw - 3, 1, C_TEXT3);
        stat_hit(16 + STAT_LEFT_W - cw, 82, cw + 10, 24, STAT_CLEAR, 0);
    }
    if (sess) paint_folders();
    else paint_people(from, to, weeks);
    int older = sess && stat_hourly() ? g_stat_today - g_stat_page > g_sess_first : a > stat_first(), newer = g_stat_page > 0;
    if (stat_cycles())
    {
        moment_day(g_axis_from, from_text);
        moment_day(g_axis_to - 43200, to_text);
        older = a > 0 && g_axis_from > day_epoch(g_stat_today + 1 - DAYS_KEEP);
    }
    else if (!stat_sliced())
    {
        stat_long_date(a, from_text);
        stat_long_date(z - 1, to_text);
    }
    else
    {
        older = g_stat_cycle > 0;
        newer = g_stat_cycle < g_ncycles - 1;
    }
    if (stat_sliced()) cycle_range(g_stat_cycle, 1, t);
    else if (sess && stat_hourly())
    {
        moment_day(hour_from() * 3600, t);
        sprintf(t + strlen(t), " (%s)", stat_weekday(g_stat_days - 1 - g_stat_page));
    }
    else if (stat_cycles() || z - a > 1) sprintf(t, "%s – %s", from_text, to_text);
    else lstrcpyA(t, from_text);
    float tw = text_width(t, f_bold);
    draw_text(ICON_LEFT, f_chev, older ? C_TEXT2 : C_ALLOC, left - 4, 57, 20, 14, 1);
    if (older) stat_hit(left - 6, 48, 24, 28, STAT_OLDER, 0);
    draw_text(t, f_bold, C_TEXT1, left + 16, 53, tw + 8, 18, 0);
    draw_text(ICON_RIGHT, f_chev, newer ? C_TEXT2 : C_ALLOC, left + 16 + tw, 57, 20, 14, 1);
    if (newer) stat_hit(left + 14 + tw, 48, 24, 28, STAT_NEWER, 0);
    if (!stat_hourly() && !stat_cyclic() && !g_stat_page && g_stat_days - stat_first() < stat_reach())
    {
        stat_date(stat_first(), from_text);
        sprintf(t, TR("%s부터 기록", "Recorded since %s"), from_text);
        if (text_width(t, f_small) < used - left - 44 - tw) draw_text(t, f_small, C_TEXT3, left + 38 + tw, 54, used - left - 40 - tw, 16, 0);
    }
    if (!g_nseries && sess) draw_text(TR("이 기간의 기록 없음", "Nothing recorded in this period"), f_text, C_TEXT2, left, STAT_PLOT_Y + STAT_PLOT_H / 2 - 10, right - left, 20, 1);
    else if (!g_nseries) draw_text(tab == TAB_CYCLES ? TR("주기별 기록 없음", "No cycle data") : TR("시간별 기록 없음", "No hourly data"), f_text, C_TEXT2, left, STAT_PLOT_Y + STAT_PLOT_H / 2 - 10, right - left, 20, 1);
    else if (tab == TAB_CALENDAR) paint_calendar(left, right, z);
    else if (stat_cycles()) paint_cycles(left, right, a, z);
    else if (stat_sliced() && stat_sum(a, z - 1) <= 0) draw_text(TR("이 주기의 시간별 기록 없음", "No hourly data for this cycle"), f_text, C_TEXT2, left, STAT_PLOT_Y + STAT_PLOT_H / 2 - 10, right - left, 20, 1);
    else paint_plot(left, right, a, z);
    rule(20, g_stat_w - 40, 298, 0xFF2F3136);
    if (g_nseries) paint_summary(from, to, weeks);
    if (g_stat_tip >= a && g_stat_tip < z) paint_tip(a);
    paint_session_tip();
    if (g_stat_info) paint_info(info + 20);
    return STAT_H;
}

static const Hit *stat_hit_at(int px, int py)
{
    float x = px / g_scale, y = py / g_scale;
    for (int i = 0; i < g_nstat_hits; i++)
        if (x >= g_stat_hits[i].x && x < g_stat_hits[i].x + g_stat_hits[i].w && y >= g_stat_hits[i].y && y < g_stat_hits[i].y + g_stat_hits[i].h) return &g_stat_hits[i];
    return NULL;
}

static int stat_near(int px, int py)
{
    float x = px / g_scale, y = py / g_scale, best = -1;
    int q = g_stat_grab;
    for (int i = 0; i < g_nstat_hits; i++)
    {
        const Hit *h = &g_stat_hits[i];
        if (h->act != STAT_CELL) continue;
        float dx = x < h->x ? h->x - x : x > h->x + h->w ? x - h->x - h->w : 0, dy = y < h->y ? h->y - y : y > h->y + h->h ? y - h->y - h->h : 0, d = dx * dx + dy * dy;
        if (best >= 0 && d >= best) continue;
        best = d;
        q = h->arg;
    }
    return q;
}

static int stat_covered(void)
{
    RECT r;
    int hidden = 0;
    GetWindowRect(g_stats, &r);
    for (int i = 0; i < 5; i++)
    {
        POINT p = {r.left + (r.right - r.left) * (i == 4 ? 5 : i % 2 ? 9 : 1) / 10, r.top + (r.bottom - r.top) * (i == 4 ? 5 : i / 2 ? 9 : 1) / 10};
        DWORD owner = 0;
        HWND top = WindowFromPoint(p);
        if (top) GetWindowThreadProcessId(top, &owner);
        hidden += owner && owner != GetCurrentProcessId();
    }
    return hidden > 2;
}

static void stats_draw(void) { if (g_stats) present(g_stats, paint_stats); }

static void stat_select(int from, int to)
{
    g_stat_sel = 1;
    g_stat_from = from < to ? from : to;
    g_stat_to = from < to ? to : from;
}

static void stats_close(void)
{
    if (!g_stats) return;
    HWND w = g_stats;
    ShowWindow(g_ghost, SW_HIDE);
    g_stats = NULL;
    g_stat_covered = g_stat_press = g_stat_drag = g_stat_sel = g_stat_page = g_stat_info = g_stat_open = 0;
    g_stat_tip = g_stat_over = -1;
    g_stat_who[0] = g_sess_open[0] = 0;
    g_stat_scroll = 0;
    g_sess_all = 0;
    sess_free();
    DestroyWindow(w);
    free(g_stat);
    g_stat = NULL;
    g_nstat = g_stat_today = g_ncycles = g_stat_cycle = g_slice_n = 0;
}

static void stats_open(void)
{
    RECT wa, r;
    int w, h;
    if (g_stats) { ShowWindow(g_stats, SW_SHOWNA); SetForegroundWindow(g_stats); return; }
    if (g_placed) g_at_mini = 1;
    if (g_placed && g_at_mini) area_at(g_right - 1, g_bottom - 1, &wa);
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    float room = (wa.right - wa.left - 2 * gap_px()) / g_scale;
    if (g_pinned && !g_folded)
    {
        GetWindowRect(g_mini, &r);
        room -= (r.right - r.left) / g_scale + 8;
    }
    g_stat_w = room > STAT_W ? STAT_W : room < STAT_MIN_W ? STAT_MIN_W : (float)(int)room;
    stat_load();
    w = (int)(g_stat_w * g_scale + 0.5f);
    h = (int)(STAT_H * g_scale + 0.5f);
    place(w, h, 0, &g_stats_at);
    g_stats = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"EbbmarkTray", L"Ebbmark statistics", WS_POPUP, g_stats_at.x, g_stats_at.y, w, h, NULL, NULL, g_inst_handle, NULL);
    if (!g_stats) return;
    stats_draw();
    ShowWindow(g_stats, SW_SHOW);
    SetTimer(g_stats, 1, 200, NULL);
    SetForegroundWindow(g_stats);
}

static void stat_action(int act, int arg)
{
    if (act == STAT_TAB && arg != stat_tab())
    {
        act = STAT_SPAN;
        arg = arg == TAB_HOURS ? SPAN_DAY : arg == TAB_DAYS ? g_stat_days_span : arg == TAB_CYCLES ? g_stat_cycle_span : arg == TAB_SESSIONS ? SPAN_SESSIONS : SPAN_CALENDAR;
    }
    if (act == STAT_SPAN && (arg != g_stat_span || arg == SPAN_CYCLE))
    {
        g_stat_cycle = stat_cycles() && g_stat_sel && arg == SPAN_CYCLE ? g_stat_to : g_ncycles - 1;
        g_stat_span = arg;
        if (stat_tab() == TAB_DAYS) g_stat_days_span = arg;
        if (stat_tab() == TAB_CYCLES) g_stat_cycle_span = arg;
        g_stat_sel = g_stat_page = 0;
        g_stat_scroll = 0;
        slice_set();
        ui_save();
    }
    if (stat_sess() && sess_action(act, arg)) act = STAT_NONE;
    if (act == STAT_PLOT) { *stat_plot() = arg; ui_save(); }
    if (act == STAT_OLDER || act == STAT_NEWER)
    {
        int back = act == STAT_OLDER ? 1 : -1;
        if (stat_sliced()) { g_stat_cycle -= back; slice_set(); }
        else g_stat_page += back;
        g_stat_sel = 0;
    }
    if (act == STAT_PERSON && arg < g_nstat && g_stat[arg].rest)
    {
        g_stat_open = !g_stat_open;
        if (g_stat_open) g_stat_scroll = 1e6f;
    }
    else if (act == STAT_PERSON && arg < g_nstat) lstrcpyA(g_stat_who, strcmp(g_stat_who, g_stat[arg].name) == 0 ? "" : g_stat[arg].name);
    if (act == STAT_CLEAR) { (stat_sess() ? g_sess_open : g_stat_who)[0] = 0; g_stat_sel = 0; }
    g_stat_tip = -1;
    stats_draw();
}

static void stat_hover(int x, int y)
{
    const Hit *h = x < 0 ? NULL : stat_hit_at(x, y);
    int tip = h && h->act == STAT_CELL ? h->arg : -1, over = !h ? -1 : h->act == STAT_PERSON || h->act == STAT_FOLDER ? h->arg : h->act == STAT_SESSION ? SESS_AT + h->arg : h->act == STAT_OTHERS ? SESS_OTHERS : -1, info = h && h->act == STAT_INFO;
    if (tip == g_stat_tip && over == g_stat_over && info == g_stat_info) return;
    g_stat_tip = tip;
    g_stat_over = over;
    g_stat_info = info;
    stats_draw();
}

static int drag(HWND win, UINT msg);

static LRESULT stats_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    const Hit *h;
    switch (msg)
    {
    case WM_TIMER:
        if (g_moving || GetCapture() == g_mini || stat_covered() == g_stat_covered) return 0;
        g_stat_covered = !g_stat_covered;
        redraw();
        return 0;
    case WM_LBUTTONDOWN:
        h = stat_hit_at(x, y);
        if (!h) { drag(w, msg); return 0; }
        g_stat_press = h->act;
        g_stat_press_arg = h->arg;
        if (h->act != STAT_CELL) return 0;
        g_stat_grab = h->arg;
        g_stat_was = g_stat_sel && g_stat_from == h->arg && g_stat_to == h->arg;
        g_stat_drag = 1;
        g_stat_moved = 0;
        stat_select(h->arg, h->arg);
        SetCapture(w);
        stats_draw();
        return 0;
    case WM_MOUSEMOVE:
        if (drag(w, msg)) return 0;
        if (g_stat_drag)
        {
            int q = stat_near(x, y), from = g_stat_from, to = g_stat_to;
            if (q != g_stat_grab) g_stat_moved = 1;
            stat_select(g_stat_grab, q);
            if (from != g_stat_from || to != g_stat_to) stats_draw();
            return 0;
        }
        if (!(wp & MK_LBUTTON)) g_stat_press = 0;
        {
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, w, 0};
            TrackMouseEvent(&t);
        }
        stat_hover(x, y);
        return 0;
    case WM_MOUSELEAVE: stat_hover(-1, 0); return 0;
    case WM_LBUTTONUP:
        if (drag(w, msg)) return 0;
        if (g_stat_drag)
        {
            g_stat_drag = 0;
            if (!g_stat_moved && g_stat_was) g_stat_sel = 0;
            ReleaseCapture();
            stats_draw();
            return 0;
        }
        if (GetCapture() == w) ReleaseCapture();
        h = stat_hit_at(x, y);
        if (!h || h->act == STAT_INFO || h->act == STAT_SESSION || h->act == STAT_CELL || h->act != g_stat_press || h->arg != g_stat_press_arg) return 0;
        g_stat_press = 0;
        if (h->act == STAT_BACK) { stats_close(); set_open(1); return 0; }
        stat_action(h->act, h->arg);
        return 0;
    case WM_CAPTURECHANGED:
        if (drag(w, msg)) return 0;
        if (g_stat_drag) { g_stat_drag = 0; stats_draw(); }
        return 0;
    case WM_MOUSEWHEEL:
    {
        float was = g_stat_scroll;
        POINT p = {x, y};
        ScreenToClient(w, &p);
        if (p.x > (STAT_LEFT_W + 40) * g_scale) return 0;
        g_stat_scroll -= (short)HIWORD(wp) * STAT_ROW_H / 120.0f;
        g_stat_over = -1;
        stats_draw();
        if (was != g_stat_scroll) stat_hover(p.x, p.y);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE && g_stat_sel)
        {
            g_stat_sel = g_stat_drag = g_stat_press = 0;
            if (GetCapture() == w) ReleaseCapture();
            stats_draw();
        }
        else if (wp == VK_ESCAPE) { stats_close(); show_windows(); }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) PostMessageW(w, WM_STAT_AWAY, 0, 0);
        break;
    case WM_STAT_AWAY: if (GetActiveWindow() == w) return 0;
    case WM_CLOSE: stats_close(); show_windows(); return 0;
    case WM_SETCURSOR:
    {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(w, &p);
        h = stat_hit_at(p.x, p.y);
        SetCursor(LoadCursorW(NULL, (LPCWSTR)(h && h->act != STAT_INFO && h->act != STAT_SESSION ? IDC_HAND : IDC_ARROW)));
        return TRUE;
    }
    case WM_MOVE:
    {
        RECT r;
        GetWindowRect(w, &r);
        g_stats_at.x = r.left;
        g_stats_at.y = r.top;
        redraw();
        return 0;
    }
    }
    return DefWindowProcW(w, msg, wp, lp);
}
