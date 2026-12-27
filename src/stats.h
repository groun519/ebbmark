#define STAT_W 960
#define STAT_MIN_W 640
#define STAT_H 342
#define STAT_LIST_Y 110
#define STAT_LIST_H 176
#define STAT_ROW_H 37
#define STAT_PLOT_Y 84
#define STAT_PLOT_H 200
#define STAT_LEFT_W 220
#define STAT_COLORS 8
#define STAT_HITS 256
#define C_VOID 0xFF232428

enum { SPAN_DAY, SPAN_WEEK, SPAN_MONTH, SPAN_QUARTER };
enum { PLOT_LINE, PLOT_BAR, PLOT_CALENDAR };
enum { STAT_NONE, STAT_BACK, STAT_INFO, STAT_SPAN, STAT_PLOT, STAT_OLDER, STAT_NEWER, STAT_PERSON, STAT_CELL, STAT_WEEK, STAT_CLEAR };

typedef struct { char name[128]; DWORD color; int hourly; float day[DAYS_KEEP], hour[HOURS_KEEP]; double sum; } Stat;
typedef struct { const char *name; DWORD color; int person; float v[DAYS_KEEP]; double sum; } Series;

static const int SPANS[] = {24, 7, 28, 90};

static HWND g_stats;
static POINT g_stats_at;
static Stat *g_stat;
static int g_nstat, g_stat_days, g_stat_today, g_stat_span = SPAN_WEEK, g_stat_plot, g_stat_page, g_stat_sel, g_stat_from, g_stat_to;
static int g_stat_covered, g_stat_drag, g_stat_moved, g_stat_was, g_stat_grab, g_stat_tip = -1, g_stat_info, g_stat_over = -1, g_stat_press, g_stat_press_arg;
static i64 g_stat_hour;
static char g_stat_who[128];
static float g_stat_w = STAT_W, g_stat_scroll;
static FILETIME g_stat_time;
static Hit g_stat_hits[STAT_HITS];
static int g_nstat_hits;
static Series g_series[STAT_COLORS + 1];
static int g_nseries;

static int stat_hourly(void) { return g_stat_span == SPAN_DAY; }
static int stat_count(void) { return stat_hourly() ? HOURS_KEEP : g_stat_days; }
static float stat_at(const Stat *p, int q) { return stat_hourly() ? p->hour[q] : p->day[DAYS_KEEP - g_stat_days + q]; }

static int stat_who(void)
{
    for (int i = 0; g_stat_who[0] && i < g_nstat; i++)
        if (strcmp(g_stat[i].name, g_stat_who) == 0) return i;
    return -1;
}

static double stat_total(int q)
{
    int who = stat_who();
    double v = 0;
    for (int i = 0; i < g_nstat; i++)
        if (who < 0 || i == who) v += stat_at(&g_stat[i], q);
    return v;
}

static double stat_sum(int from, int to)
{
    double v = 0;
    for (int q = from < 0 ? 0 : from; q <= to; q++) v += stat_total(q);
    return v;
}

static void stat_window(int *a, int *z)
{
    *z = stat_count() - g_stat_page * SPANS[g_stat_span];
    *a = *z - SPANS[g_stat_span];
    if (*a < 0) *a = 0;
}

static void stat_date(int q, char *out)
{
    if (stat_hourly())
    {
        time_t sec = (time_t)((g_stat_hour - HOURS_KEEP + 1 + q) * 3600);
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
    stat_date(q, out);
    if (!stat_hourly()) return;
    time_t sec = (time_t)((g_stat_hour - HOURS_KEEP + 1 + q) * 3600);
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

static int stat_load(void)
{
    wchar_t path[PATH_CAP];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    Str s = {0};
    int today = today_serial(), first = today, hours = 0;
    i64 hour = now_ms() / HOUR_MS;
    wpath(path, g_store, STATS_FILE);
    int found = GetFileAttributesExW(path, GetFileExInfoStandard, &fa) != 0;
    if (!found) memset(&fa, 0, sizeof fa);
    if (g_stat_today == today && g_stat_hour == hour && CompareFileTime(&fa.ftLastWriteTime, &g_stat_time) == 0) return 0;
    if (found && !read_file(path, &s)) { s_free(&s); return 0; }
    i64 base = stat_hourly() ? g_stat_hour : g_stat_today - g_stat_days;
    g_stat_time = fa.ftLastWriteTime;
    g_stat_today = today;
    g_stat_hour = hour;
    g_nstat = 0;
    g_stat_tip = g_stat_over = -1;
    Stat *p = NULL;
    for (char *line = s.n ? s.p : NULL; line && *line;)
    {
        char *nl = strchr(line, '\n'), *f[HOURS_KEEP + 2];
        if (nl) *nl = 0;
        char kind = line[0];
        int n = split(line, f, HOURS_KEEP + 2);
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
            for (int i = 2; i < n; i++)
                if (from + i - 2 >= 0 && from + i - 2 < HOURS_KEEP) p->hour[from + i - 2] += (float)strtod(f[i], NULL);
        }
        line = nl ? nl + 1 : NULL;
    }
    s_free(&s);
    g_stat_days = today - first + 1;
    int shift = (int)((stat_hourly() ? hour : today - g_stat_days) - base);
    g_stat_from -= shift;
    g_stat_to -= shift;
    g_stat_grab -= shift;
    g_stat_press = 0;
    if (stat_who() < 0) g_stat_who[0] = 0;
    int a, z;
    stat_window(&a, &z);
    if (z < 1) { g_stat_page = 0; stat_window(&a, &z); }
    if (g_stat_from < a || g_stat_to >= z) g_stat_sel = g_stat_drag = 0;
    return 1;
}

static void stat_hit(float x, float y, float w, float h, int act, int arg)
{
    Hit t = {x, y, w, h, act, arg};
    if (g_nstat_hits < STAT_HITS) g_stat_hits[g_nstat_hits++] = t;
}

static DWORD faded(DWORD c, int alpha) { return (c & 0xFFFFFF) | ((DWORD)alpha << 24); }

static float stat_choice(float right, float y, const char *const *names, int n, int on, int act)
{
    float w[4], x = right - 2, total = 4;
    for (int i = 0; i < n; i++) total += w[i] = text_width(names[i], f_small) + 13;
    fill_round(right - total, y, total, 24, 6, C_FIELD);
    for (int i = n - 1; i >= 0; i--)
    {
        x -= w[i];
        if (i == on) fill_round(x, y + 2, w[i], 20, 4, C_ALLOC);
        draw_text(names[i], f_small, i == on ? C_TEXT1 : C_TEXT3, x - 5, y + 4, w[i] + 10, 17, 1);
        stat_hit(x, y, w[i], 24, act, i);
    }
    return right - total;
}

static int more_used(const void *a, const void *b)
{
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
        if ((who >= 0 && i != who) || (stat_hourly() && !g_stat[i].hourly)) continue;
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
    if (!rest) return;
    if (rest > 1)
    {
        sprintf(others, TR("그 외 %d명", "%d others"), rest);
        tail.name = others;
        tail.person = -1;
    }
    tail.color = C_MUTED;
    g_series[g_nseries++] = tail;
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

static void paint_plot(float left, float right, int a, int z)
{
    const float L = left + 34, W = right - L, base = STAT_PLOT_Y + 180, room = 166;
    int n = z - a, line = g_stat_plot == PLOT_LINE;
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
    for (int i = 0; i < 3; i++)
    {
        float y = base - room * i / 2;
        rule(L, W, y, i ? 0xFF2F3136 : C_ALLOC);
        draw_text(stat_num(top * i / 2, t), f_small, C_TEXT3, left - 14, y - 8, 44, 16, 2);
    }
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
            int away = g_stat_over >= 0 && s->person != g_stat_over;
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
            int away = stat_dim(a + i) || (g_stat_over >= 0 && s->person != g_stat_over);
            fill_rect(px[i] - bw / 2, y, bw, h > 2.5f ? h - 1.5f : h > 1 ? 1 : h, away ? faded(s->color, 77) : s->color);
        }
    }
    int every = stat_hourly() ? 3 : n <= 8 ? 1 : n <= 16 ? 2 : n <= 31 ? 7 : 14;
    for (int i = 0; i < n; i++)
    {
        float x = line ? px[i] - gap / 2 : L + slot * i, w = line ? gap : slot;
        if (x < L) { w -= L - x; x = L; }
        stat_hit(x, base - room - 4, w, room + 4, STAT_CELL, a + i);
        if ((n - 1 - i) % every) continue;
        int last = i == n - 1 && n > 1 && (line || n > 40);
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

static void paint_calendar(float left, float right, int a, int z)
{
    const float Y = STAT_PLOT_Y, H = STAT_PLOT_H, G = 4;
    char t[48], num[24];
    double most = stat_hourly() ? 1 : 5;
    for (int q = 0; q < stat_count(); q++)
        if (stat_total(q) > most) most = stat_total(q);
    if (g_stat_span == SPAN_DAY)
    {
        float w = (right - left - 7 * G) / 8, h = (H - 2 * G) / 3;
        for (int q = a; q < z; q++)
        {
            float x = left + (q - a) % 8 * (w + G), y = Y + (q - a) / 8 * (h + G);
            DWORD ink = heat_cell(x, y, w, h, q, most);
            stat_date(q, t);
            draw_text(t, f_small, ink, x, y + h / 2 - 17, w, 16, 1);
            draw_text(stat_num(stat_total(q), num), f_bold, ink, x, y + h / 2, w, 18, 1);
        }
        return;
    }
    if (g_stat_span == SPAN_WEEK)
    {
        float w = (right - left - 6 * G) / 7;
        int stacked = 0;
        for (int q = a; q < z; q++)
        {
            stat_date(q, t);
            lstrcatA(t, " ");
            lstrcatA(t, stat_weekday(q));
            if (text_width(t, f_small) > w) stacked = 1;
        }
        for (int q = a; q < z; q++)
        {
            int rows = g_nseries > 1 ? g_nseries > 7 ? 7 : g_nseries : 0;
            float x = left + (q - a) * (w + G), y = Y + (H - 48 - rows * 17 + stacked * 16) / 2;
            DWORD ink = heat_cell(x, Y, w, H, q, most);
            stat_date(q, t);
            if (stacked) draw_text(stat_weekday(q), f_small, ink, x, y - 16, w, 16, 1);
            else
            {
                lstrcatA(t, " ");
                lstrcatA(t, stat_weekday(q));
            }
            draw_text(t, f_small, ink, x, y, w, 16, 1);
            draw_text(stat_num(stat_total(q), num), f_name, ink, x, y + 17, w, 22, 1);
            for (int k = 0; k < rows; k++)
            {
                stat_num(g_series[k].v[q - a], num);
                float tw = text_width(num, f_small) + 9, rx = x + (w - tw) / 2, ry = y + 46 + k * 17;
                fill_round(rx - 1, ry + 3, 9, 9, 2, faded(0, stat_dim(q) ? 30 : 90));
                fill_round(rx, ry + 4, 7, 7, 2, stat_dim(q) ? faded(g_series[k].color, 89) : g_series[k].color);
                draw_text(num, f_small, ink, rx + 9, ry, tw, 16, 0);
            }
        }
        return;
    }
    if (g_stat_span == SPAN_MONTH)
    {
        float w = (right - left - 44 - 6 * G) / 7, h = (H - 18 - 3 * G) / 4;
        for (int i = 0; i < 28; i++)
        {
            int q = z - 28 + i;
            float x = left + i % 7 * (w + G), y = Y + 18 + i / 7 * (h + G);
            if (i < 7) draw_text(stat_weekday(q), f_small, C_TEXT3, x, Y - 1, w, 16, 1);
            stat_date(q, t);
            DWORD ink = q < 0 ? C_MUTED : heat_cell(x, y, w, h, q, most);
            if (q < 0) fill_round(x, y, w, h, 5, C_VOID);
            draw_text(t, f_small, q < 0 ? 0xFF5C6068 : ink, x, y + h / 2 - 17, w, 16, 1);
            if (q >= 0) draw_text(stat_num(stat_total(q), num), f_bold, ink, x, y + h / 2 - 1, w, 18, 1);
            if (i % 7 < 6 || q < 0) continue;
            draw_text(stat_num(stat_sum(q - 6, q), num), f_small, C_TEXT1, right - 42, y + h / 2 - 8, 44, 16, 1);
            stat_hit(right - 40, y, 40, h, STAT_WEEK, q);
        }
        draw_text(TR("합계", "Total"), f_small, C_TEXT3, right - 42, Y - 1, 44, 16, 1);
        return;
    }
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
    }
}

static void paint_people(int from, int to, double weeks)
{
    int *order = (int *)malloc(sizeof(int) * (g_nstat + 1)), who = stat_who();
    const float L = 20, Y = STAT_LIST_Y, W = STAT_LEFT_W, H = STAT_LIST_H;
    float over = g_nstat * STAT_ROW_H - H;
    double all = 0;
    char num[24];
    if (!order) return;
    for (int i = 0; i < g_nstat; i++)
    {
        order[i] = i;
        g_stat[i].sum = 0;
        for (int q = from; q <= to; q++) g_stat[i].sum += stat_at(&g_stat[i], q);
        all += g_stat[i].sum;
    }
    qsort(order, g_nstat, sizeof(int), more_used);
    if (g_stat_scroll > over) g_stat_scroll = over;
    if (g_stat_scroll < 0 || g_nstat < 5) g_stat_scroll = 0;
    p_GdipSetClipRect(g_gfx, 0, Y, L + W + 14, H, 0);
    for (int k = 0; k < g_nstat; k++)
    {
        const Stat *p = &g_stat[order[k]];
        float y = Y + k * STAT_ROW_H - g_stat_scroll;
        if (y + STAT_ROW_H <= Y || y >= Y + H) continue;
        int on = who == order[k], off = who >= 0 && !on, none = stat_hourly() && !p->hourly;
        DWORD c = off ? faded(p->color, 115) : p->color, ink = off ? faded(C_TEXT1, 115) : C_TEXT1;
        if (on || (g_stat_over == order[k])) fill_round(L - 8, y, W + 16, STAT_ROW_H - 3, 6, C_FIELD);
        if (none) lstrcpyA(num, TR("시간별 기록 없음", "No hourly data"));
        else stat_num(p->sum / weeks, num);
        float nw = text_width(num, none ? f_small : f_bold);
        fill_round(L, y + 9, 10, 10, 3, c);
        draw_text(p->name, f_text, ink, L + 13, y + 5, W - nw - 18, 18, 0);
        draw_text(num, none ? f_small : f_bold, none ? C_TEXT3 : ink, L + W - nw - 6, y + (none ? 6 : 5), nw + 8, 18, 2);
        fill_round(L, y + 26, W, 3, 1.5f, C_TRACK);
        if (all > 0) fill_round(L, y + 26, (float)(W * p->sum / all), 3, 1.5f, c);
        float top = y < Y ? Y : y, end = y + STAT_ROW_H > Y + H ? Y + H : y + STAT_ROW_H;
        stat_hit(L - 8, top, W + 16, end - top, STAT_PERSON, order[k]);
    }
    p_GdipResetClip(g_gfx);
    if (g_nstat > 4 && over > 0)
    {
        float size = H * H / (g_nstat * STAT_ROW_H);
        if (size < 20) size = 20;
        fill_round(L + W + 10, Y + (H - size) * g_stat_scroll / over, 4, size, 2, C_ALLOC);
    }
    free(order);
}

static float summary(float x, const char *label, const char *value)
{
    draw_text(label, f_small, C_TEXT3, x, 309, 220, 16, 0);
    x += text_width(label, f_small) + 1;
    draw_text(value, f_bold, C_TEXT1, x, 308, 220, 18, 0);
    return x + text_width(value, f_bold) + 28;
}

static void stat_length(int len, char *out)
{
    if (stat_hourly()) sprintf(out, TR("%d시간", len == 1 ? "%d hour" : "%d hours"), len);
    else if (len == 28) lstrcpyA(out, TR("4주", "4 weeks"));
    else sprintf(out, TR("%d일", len == 1 ? "%d day" : "%d days"), len);
}

static void paint_summary(int from, int to, double weeks)
{
    int len = to - from + 1, best = from;
    char t[96], label[64], num[24], span[24];
    double sum = stat_sum(from, to);
    float x = 18;
    for (int q = from; q <= to; q++)
        if (stat_total(q) > stat_total(best)) best = q;
    if (len > 1)
    {
        x = summary(x, stat_hourly() ? TR("시간 평균", "Hourly average") : TR("하루 평균", "Daily average"), stat_num(sum / len, num));
        stat_date(best, t);
        lstrcatA(t, " · ");
        lstrcatA(t, stat_num(stat_total(best), num));
        x = summary(x, stat_hourly() ? TR("가장 바쁜 시간", "Busiest hour") : TR("가장 바쁜 날", "Busiest day"), sum > 0 ? t : "-");
    }
    if (from - len < 0) return;
    double gap = (sum - stat_sum(from - len, from - 1)) / weeks;
    stat_num(fabs(gap), num);
    stat_length(len, span);
    if (len == 1) lstrcpyA(label, stat_hourly() ? TR("한 시간 전보다", "vs the hour before") : TR("전날보다", "vs the day before"));
    else sprintf(label, TR("직전 %s보다", "vs the previous %s"), span);
    if (strcmp(num, "0%") == 0) lstrcpyA(t, TR("같음", "Same"));
    else sprintf(t, weeks > 1 ? TR("주 %s %s", "%s %s a week") : "%s %s", num, gap < 0 ? TR("덜 씀", "less") : TR("더 씀", "more"));
    summary(x, label, t);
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
    char t[96], num[24], line[200];
    float x, y;
    for (int i = 0; i < g_nstat_hits; i++)
        if (g_stat_hits[i].act == STAT_CELL && g_stat_hits[i].arg == g_stat_tip) h = &g_stat_hits[i];
    if (!h || g_stat_drag) return;
    stat_long_date(g_stat_tip, t);
    if (!stat_hourly()) sprintf(t + strlen(t), " (%s)", stat_weekday(g_stat_tip));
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
    if (w > 260) w = 260;
    tip_box(h->x + h->w / 2 + 12, STAT_PLOT_Y + 8, w + 16, 28 + rows * 17, &x, &y);
    draw_text(line, f_bold, C_TEXT1, x + 7, y + 5, w + 8, 18, 0);
    y += 23;
    for (int k = 0; k < g_nseries; k++)
    {
        if (g_series[k].v[g_stat_tip - a] < 0.05f) continue;
        stat_num(g_series[k].v[g_stat_tip - a], num);
        float nw = text_width(num, f_small);
        fill_round(x + 9, y + 4, 8, 8, 2, g_series[k].color);
        draw_text(g_series[k].name, f_small, C_TEXT1, x + 19, y, w - nw - 14, 16, 0);
        draw_text(num, f_small, C_TEXT1, x + w - nw + 4, y, nw + 6, 16, 2);
        y += 17;
    }
}

static void paint_info(float x)
{
    const char *lines[] = {
        TR("%는 이 앱이 계산한 추정값", "Percentages are estimates"),
        TR("PC에서 쓴 Codex만 집계, \"기타\"는 제외", "Codex on your PCs only, without \"Other\""),
        TR("주중에 초기화되면 7일 합계가 100%를 넘기도 함", "An early reset can push 7 days over 100%"),
        TR("시간별 기록은 최근 48시간", "Hourly data covers the last 48 hours")};
    float w = 0, left, top;
    for (int i = 0; i < 4; i++)
        if (text_width(lines[i], f_small) > w) w = text_width(lines[i], f_small);
    tip_box(x, 40, w + 14, 82, &left, &top);
    for (int i = 0; i < 4; i++) draw_text(lines[i], f_small, C_TEXT1, left + 6, top + 6 + i * 18, w + 8, 16, 0);
}

static float paint_stats(float H)
{
    const char *spans[] = {TR("24시간", "24h"), TR("7일", "7d"), TR("4주", "4w"), TR("90일", "90d")};
    const char *plots[] = {TR("선", "Line"), TR("막대", "Bars"), TR("달력", "Calendar")};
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
    stat_choice(right, 14, spans, 4, g_stat_span, STAT_SPAN);
    stat_window(&a, &z);
    if (!g_nstat || z <= a)
    {
        draw_text(TR("아직 기록 없음", "Nothing recorded yet"), f_text, C_TEXT2, 0, STAT_H / 2 - 10, g_stat_w, 20, 1);
        return STAT_H;
    }
    int from = g_stat_sel ? g_stat_from : a, to = g_stat_sel ? g_stat_to : z - 1, len = to - from + 1, who = stat_who();
    double weeks = !stat_hourly() && len > 7 ? len / 7.0 : 1;
    stat_series(a, z);
    draw_text(g_nseries ? stat_num(stat_sum(from, to) / weeks, num) : "-", f_big, C_TEXT1, 15, 44, STAT_LEFT_W, 46, 0);
    stat_date(from, from_text);
    stat_date(to, to_text);
    stat_length(len, span);
    t[0] = 0;
    if (!g_stat_sel) { sprintf(t, "%.*s", 100, who < 0 ? TR("모두", "Everyone") : g_stat[who].name); lstrcatA(t, " · "); }
    if (len == 1) lstrcatA(t, from_text);
    if (len == 1 && !stat_hourly()) sprintf(t + strlen(t), " (%s)", stat_weekday(from));
    if (len > 1 && g_stat_sel) sprintf(t + strlen(t), "%s – %s · ", from_text, to_text);
    if (len > 1 && weeks > 1) lstrcatA(t, TR("주 평균", "weekly average"));
    else if (len > 1) sprintf(t + strlen(t), TR("%s 합계", "%s"), span);
    int clear = g_stat_sel || who >= 0;
    float cw = clear ? text_width(TR("선택 해제", "Clear"), f_small) : 0;
    draw_text(t, f_small, C_TEXT3, 18, 87, STAT_LEFT_W + 4 - cw, 16, 0);
    if (clear)
    {
        draw_text(TR("선택 해제", "Clear"), f_small, C_TEXT2, 24 + STAT_LEFT_W - cw - 6, 87, cw + 4, 16, 2);
        fill_rect(25 + STAT_LEFT_W - cw, 102, cw - 3, 1, C_TEXT3);
        stat_hit(16 + STAT_LEFT_W - cw, 82, cw + 10, 24, STAT_CLEAR, 0);
    }
    paint_people(from, to, weeks);
    stat_long_date(a, from_text);
    stat_long_date(z - 1, to_text);
    if (z - a > 1) sprintf(t, "%s – %s", from_text, to_text);
    else lstrcpyA(t, from_text);
    float tw = text_width(t, f_bold);
    draw_text(ICON_LEFT, f_chev, a > 0 ? C_TEXT2 : C_ALLOC, left - 4, 57, 20, 14, 1);
    if (a > 0) stat_hit(left - 6, 48, 24, 28, STAT_OLDER, 0);
    draw_text(t, f_bold, C_TEXT1, left + 16, 53, tw + 8, 18, 0);
    draw_text(ICON_RIGHT, f_chev, g_stat_page ? C_TEXT2 : C_ALLOC, left + 16 + tw, 57, 20, 14, 1);
    if (g_stat_page) stat_hit(left + 14 + tw, 48, 24, 28, STAT_NEWER, 0);
    float used = stat_choice(right, 50, plots, 3, g_stat_plot, STAT_PLOT);
    if (!stat_hourly() && !g_stat_page && g_stat_days < SPANS[g_stat_span])
    {
        stat_date(0, from_text);
        sprintf(t, TR("%s부터 기록", "Recorded since %s"), from_text);
        draw_text(t, f_small, C_TEXT3, left + 38 + tw, 54, used - left - 40 - tw, 16, 0);
    }
    if (!g_nseries) draw_text(TR("시간별 기록 없음", "No hourly data"), f_text, C_TEXT2, left, STAT_PLOT_Y + STAT_PLOT_H / 2 - 10, right - left, 20, 1);
    else if (g_stat_plot == PLOT_CALENDAR) paint_calendar(left, right, a, z);
    else paint_plot(left, right, a, z);
    rule(20, g_stat_w - 40, 298, 0xFF2F3136);
    if (g_nseries) paint_summary(from, to, weeks);
    if (g_stat_tip >= a && g_stat_tip < z) paint_tip(a);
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
    g_stat_covered = g_stat_press = g_stat_drag = g_stat_sel = g_stat_page = g_stat_info = 0;
    g_stat_tip = g_stat_over = -1;
    g_stat_who[0] = 0;
    g_stat_scroll = 0;
    DestroyWindow(w);
    free(g_stat);
    g_stat = NULL;
    g_nstat = g_stat_today = 0;
}

static void stats_open(void)
{
    RECT wa, r;
    int w, h;
    if (g_stats) { ShowWindow(g_stats, SW_SHOWNA); SetForegroundWindow(g_stats); return; }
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
    if (act == STAT_SPAN && arg != g_stat_span)
    {
        g_stat_span = arg;
        g_stat_sel = g_stat_page = 0;
        ui_save();
    }
    if (act == STAT_PLOT) { g_stat_plot = arg; ui_save(); }
    if (act == STAT_OLDER || act == STAT_NEWER) { g_stat_page += act == STAT_OLDER ? 1 : -1; g_stat_sel = 0; }
    if (act == STAT_PERSON && arg < g_nstat) lstrcpyA(g_stat_who, strcmp(g_stat_who, g_stat[arg].name) == 0 ? "" : g_stat[arg].name);
    if (act == STAT_CLEAR) { g_stat_who[0] = 0; g_stat_sel = 0; }
    if (act == STAT_WEEK)
    {
        int from = arg < 6 ? 0 : arg - 6;
        if (g_stat_sel && g_stat_from == from && g_stat_to == arg) g_stat_sel = 0;
        else stat_select(from, arg);
    }
    g_stat_tip = -1;
    stats_draw();
}

static void stat_hover(int x, int y)
{
    const Hit *h = x < 0 ? NULL : stat_hit_at(x, y);
    int tip = h && h->act == STAT_CELL ? h->arg : -1, over = h && h->act == STAT_PERSON ? h->arg : -1, info = h && h->act == STAT_INFO;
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
        if (!h || h->act == STAT_INFO || h->act == STAT_CELL || h->act != g_stat_press || h->arg != g_stat_press_arg) return 0;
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
    case WM_CLOSE: stats_close(); show_windows(); return 0;
    case WM_SETCURSOR:
    {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(w, &p);
        h = stat_hit_at(p.x, p.y);
        SetCursor(LoadCursorW(NULL, (LPCWSTR)(h && h->act != STAT_INFO ? IDC_HAND : IDC_ARROW)));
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
