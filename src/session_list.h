#define SESS_TOP 4
#define SESS_OTHERS (1 << 20)
#define SESS_SLOTS 96

typedef struct { char name[128]; double whole, sum; DWORD color; int line, count; } Folder;

static Folder *g_folders;
static int *g_sess_order;
static int g_nfolders, g_nsess, g_sess_more, g_sess_all, g_sess_reveal;
static double g_sess_total[SESS_SLOTS];

static const char *folder_label(const char *name)
{
    return strcmp(name, NO_FOLDER) ? name : TR("폴더 없음", "No folder");
}

static const char *work_label(const Work *w)
{
    return w->name[0] ? w->name : TR("이름 없는 세션", "Untitled session");
}

static void sess_free(void)
{
    sessions_free();
    free(g_folders);
    free(g_sess_order);
    g_folders = NULL;
    g_sess_order = NULL;
    g_nfolders = g_nsess = 0;
}

static void sess_load(void)
{
    i64 last = -1;
    int day = 0;
    sessions_read();
    g_nfolders = g_nsess = 0;
    g_sess_first = g_stat_today;
    g_folders = (Folder *)realloc(g_folders, sizeof(Folder) * (g_nwork + 1));
    g_sess_order = (int *)realloc(g_sess_order, sizeof(int) * (g_nwork + 1));
    for (int i = 0; i < g_nwork; i++)
    {
        Work *w = &g_work[i];
        if (!w->folder[0]) lstrcpyA(w->folder, NO_FOLDER);
        for (w->dir = 0; w->dir < g_nfolders && _stricmp(g_folders[w->dir].name, w->folder) != 0;) w->dir++;
        if (w->dir < g_nfolders) continue;
        memset(&g_folders[g_nfolders], 0, sizeof(Folder));
        lstrcpyA(g_folders[g_nfolders++].name, w->folder);
    }
    for (int i = 0; i < g_nslices; i++)
    {
        Slice *s = &g_slices[i];
        if (s->hour != last)
        {
            struct tm *t = local_at(s->hour * 3600);
            last = s->hour;
            day = t ? (int)days_from_civil(t->tm_year + 1900, t->tm_mon + 1, t->tm_mday) : 0;
        }
        s->day = day;
        s->at = cycle_find(s->cycle);
        if (s->at >= 0) s->pct *= g_cycles[s->at].fit;
        if (day < g_sess_first) g_sess_first = day;
    }
}

static int sess_dir(void)
{
    for (int i = 0; g_sess_open[0] && i < g_nfolders; i++)
        if (_stricmp(g_folders[i].name, g_sess_open) == 0) return g_folders[i].whole > 0 ? i : -1;
    return -1;
}

static int sess_slot(const Slice *s)
{
    if (stat_sliced()) return s->at == g_stat_cycle && g_ncycles && s->hour >= g_slice_from ? (int)((s->hour - g_slice_from) / g_slice_step) : -1;
    if (stat_hourly()) return (int)(s->hour - hour_from());
    return s->day - (g_stat_today - g_stat_days + 1);
}

static double sess_spent(int c, i64 sec)
{
    int dir = sess_dir();
    i64 stop = g_cycles[c].start / 3600 + (sec + 1800) / 3600;
    double v = 0;
    for (int i = 0; i < g_nslices; i++)
        if (g_slices[i].at == c && g_slices[i].hour < stop && (dir < 0 || g_work[g_slices[i].who].dir == dir)) v += g_slices[i].pct;
    return v;
}

static int by_folder_whole(const void *a, const void *b)
{
    double x = ((const Folder *)a)->whole, y = ((const Folder *)b)->whole;
    return x < y ? 1 : x > y ? -1 : _stricmp(((const Folder *)a)->name, ((const Folder *)b)->name);
}

static int by_work_whole(const void *a, const void *b)
{
    const Work *x = &g_work[*(const int *)a], *y = &g_work[*(const int *)b];
    return x->whole < y->whole ? 1 : x->whole > y->whole ? -1 : strcmp(x->id, y->id);
}

static void sess_colors(DWORD first, DWORD *c)
{
    c[0] = first;
    for (int i = 1; i < SESS_TOP; i++) c[i] = tint_auto(c, i);
}

static DWORD my_color(void)
{
    for (int i = 0; i < g_nstat; i++)
        if (!g_stat[i].rest && _stricmp(g_stat[i].name, g_name) == 0 && g_stat[i].color != C_MUTED) return g_stat[i].color;
    return PALETTE[1];
}

static void sess_line(int k, const char *name, DWORD color, int line)
{
    Series *s = &g_series[k];
    memset(s, 0, sizeof *s);
    s->name = name;
    s->color = color;
    s->person = line;
}

static void sess_series(int a, int z, int from, int to)
{
    static char others[48];
    DWORD c[SESS_TOP];
    int *map = (int *)malloc(sizeof(int) * (g_nfolders + 1));
    Folder *was = (Folder *)malloc(sizeof(Folder) * (g_nfolders + 1));
    memset(g_sess_total, 0, sizeof g_sess_total);
    for (int i = 0; i < g_nwork; i++) g_work[i].whole = g_work[i].sum = 0;
    for (int i = 0; i < g_nfolders; i++) g_folders[i].whole = g_folders[i].sum = g_folders[i].count = 0;
    for (int i = 0; i < g_nslices; i++)
    {
        int q = sess_slot(&g_slices[i]);
        Work *w = &g_work[g_slices[i].who];
        if (q < a || q >= z) continue;
        w->whole += g_slices[i].pct;
        g_folders[w->dir].whole += g_slices[i].pct;
        if (q < from || q > to) continue;
        w->sum += g_slices[i].pct;
        g_folders[w->dir].sum += g_slices[i].pct;
    }
    for (int i = 0; i < g_nwork; i++)
        if (g_work[i].sum > 0) g_folders[g_work[i].dir].count++;
    memcpy(was, g_folders, sizeof(Folder) * g_nfolders);
    qsort(g_folders, g_nfolders, sizeof(Folder), by_folder_whole);
    for (int i = 0; i < g_nfolders; i++)
        for (int k = 0; k < g_nfolders; k++)
            if (strcmp(was[i].name, g_folders[k].name) == 0) map[i] = k;
    for (int i = 0; i < g_nwork; i++) g_work[i].dir = map[g_work[i].dir];
    free(map);
    free(was);
    sess_colors(my_color(), c);
    for (int i = 0; i < g_nfolders; i++)
    {
        g_folders[i].color = i < SESS_TOP ? c[i] : C_MUTED;
        g_folders[i].line = i < SESS_TOP ? i : SESS_OTHERS;
    }
    int dir = sess_dir(), n = 0;
    g_nsess = 0;
    for (int i = 0; i < g_nwork; i++)
        if (dir >= 0 && g_work[i].dir == dir && g_work[i].whole > 0) g_sess_order[g_nsess++] = i;
    qsort(g_sess_order, g_nsess, sizeof(int), by_work_whole);
    if (dir >= 0 && dir < SESS_TOP) sess_colors(g_folders[dir].color, c);
    for (int k = 0; k < g_nsess; k++)
    {
        g_work[g_sess_order[k]].color = k < SESS_TOP ? c[k] : C_MUTED;
        g_work[g_sess_order[k]].line = k < SESS_TOP ? k : SESS_OTHERS;
    }
    if (dir >= 0) n = g_nsess;
    else
        while (n < g_nfolders && g_folders[n].whole > 0) n++;
    g_nseries = n > SESS_TOP ? SESS_TOP + 1 : n;
    g_sess_more = n - SESS_TOP;
    for (int k = 0; k < g_nseries; k++)
    {
        const Work *w = dir >= 0 ? &g_work[g_sess_order[k]] : NULL;
        sess_line(k, w ? work_label(w) : folder_label(g_folders[k].name), w ? w->color : g_folders[k].color, w ? w->line : g_folders[k].line);
    }
    if (g_sess_more > 1)
    {
        sprintf(others, TR("그 외 %d개", "%d others"), g_sess_more);
        g_series[SESS_TOP].name = others;
    }
    for (int i = 0; i < g_nslices; i++)
    {
        int q = sess_slot(&g_slices[i]);
        const Work *w = &g_work[g_slices[i].who];
        if (q < 0 || q >= SESS_SLOTS || (dir >= 0 && w->dir != dir)) continue;
        g_sess_total[q] += g_slices[i].pct;
        if (q < a || q >= z) continue;
        int line = dir >= 0 ? w->line : g_folders[w->dir].line, k = line == SESS_OTHERS ? SESS_TOP : line;
        g_series[k].v[q - a] += (float)g_slices[i].pct;
        g_series[k].sum += g_slices[i].pct;
    }
}

static double sess_sum(int from, int to)
{
    double v = 0;
    for (int q = from < 0 ? 0 : from; q <= to && q < SESS_SLOTS; q++) v += g_sess_total[q];
    return v;
}

static int sess_more_used(const void *a, const void *b)
{
    double x = g_folders[*(const int *)a].sum, y = g_folders[*(const int *)b].sum;
    return x < y ? 1 : x > y ? -1 : *(const int *)a - *(const int *)b;
}

static int sess_more_work(const void *a, const void *b)
{
    const Work *x = &g_work[*(const int *)a], *y = &g_work[*(const int *)b];
    if ((x->line == SESS_OTHERS) != (y->line == SESS_OTHERS)) return x->line == SESS_OTHERS ? 1 : -1;
    return x->sum < y->sum ? 1 : x->sum > y->sum ? -1 : by_work_whole(a, b);
}

static int sess_away(const Series *s)
{
    int over = g_stat_over, line = over;
    if (!stat_sess()) return over >= 0 && s->person != over;
    if (over < 0) return 0;
    if (over == SESS_OTHERS) line = SESS_OTHERS;
    else if (over >= SESS_AT) line = over - SESS_AT < g_nwork ? g_work[over - SESS_AT].line : -1;
    else if (sess_dir() >= 0 || over >= g_nfolders) return 0;
    else line = g_folders[over].line;
    return s->person != line;
}

static void clip_hit(float x, float y, float w, float h, int act, int arg)
{
    float top = y < STAT_LIST_Y ? STAT_LIST_Y : y, end = y + h > STAT_LIST_Y + STAT_LIST_H ? STAT_LIST_Y + STAT_LIST_H : y + h;
    if (end > top) stat_hit(x, top, w, end - top, act, arg);
}

static void sess_row(const char *name, double v, DWORD c, int more, int act, int arg, int over, float y)
{
    const float L = 20, W = STAT_LEFT_W;
    char num[24];
    if (g_stat_over == over) fill_round(L + 6, y, W + 2, STAT_SUB_H - 1, 5, C_FIELD);
    stat_num(v, num);
    float nw = text_width(num, f_small), room = W - nw - 32 - (more ? 14 : 0);
    fill_round(L + 14, y + 5, 8, 8, 2, c);
    draw_text(name, f_small, C_TEXT2, L + 25, y + 1, room, 16, 0);
    if (more) draw_text(g_sess_all ? ICON_UP : ICON_DOWN, f_chev, C_TEXT3, L + 27 + text_width(name, f_small), y + 5, 18, 14, 0);
    draw_text(num, f_small, C_TEXT2, L + W - nw - 6, y + 1, nw + 8, 16, 2);
    clip_hit(L + 6, y, W + 2, STAT_SUB_H, act, arg);
}

static void paint_folders(void)
{
    const float L = 20, Y = STAT_LIST_Y, W = STAT_LEFT_W, H = STAT_LIST_H;
    int *order = (int *)malloc(sizeof(int) * (g_nfolders + 1)), shown = 0, dir = sess_dir(), subs = 0;
    int *work = (int *)malloc(sizeof(int) * (g_nwork + 1)), fold = g_sess_more > 1;
    double all = 0, rest = 0;
    float high = 0, top = 0;
    char num[24];
    for (int i = 0; i < g_nfolders; i++)
    {
        all += g_folders[i].sum;
        if (g_folders[i].whole > 0) order[shown++] = i;
    }
    qsort(order, shown, sizeof(int), sess_more_used);
    memcpy(work, g_sess_order, sizeof(int) * g_nsess);
    qsort(work, g_nsess, sizeof(int), sess_more_work);
    for (int k = SESS_TOP; k < g_nsess; k++) rest += g_work[work[k]].sum;
    if (dir >= 0) subs = fold ? SESS_TOP + 1 + (g_sess_all ? g_nsess - SESS_TOP : 0) : g_nsess;
    high = shown * STAT_ROW_H + subs * STAT_SUB_H + (subs ? 4 : 0);
    for (int k = 0; k < shown && order[k] != dir; k++) top += STAT_ROW_H;
    if (g_sess_reveal && dir >= 0 && top + STAT_ROW_H + subs * STAT_SUB_H > g_stat_scroll + H) g_stat_scroll = top;
    g_sess_reveal = 0;
    float over = high - H;
    if (g_stat_scroll > over) g_stat_scroll = over;
    if (g_stat_scroll < 0) g_stat_scroll = 0;
    p_GdipSetClipRect(g_gfx, 0, Y, L + W + 14, H + 2, 0);
    float y = Y - g_stat_scroll;
    for (int k = 0; k < shown; k++)
    {
        const Folder *f = &g_folders[order[k]];
        int on = order[k] == dir, off = dir >= 0 && !on;
        if (y + STAT_ROW_H > Y && y < Y + H)
        {
            DWORD c = off ? faded(f->color, 115) : f->color, ink = off ? faded(C_TEXT1, 115) : C_TEXT1;
            const char *name = folder_label(f->name);
            if (on || g_stat_over == order[k]) fill_round(L - 8, y, W + 16, STAT_ROW_H - 3, 6, C_FIELD);
            stat_num(f->sum, num);
            float nw = text_width(num, f_bold), room = W - nw - 36, tw = text_width(name, f_text);
            fill_round(L, y + 9, 10, 10, 3, c);
            draw_text(name, f_text, ink, L + 13, y + 5, room + 4, 18, 0);
            draw_text(on ? ICON_UP : ICON_DOWN, f_chev, off ? faded(C_TEXT3, 115) : C_TEXT3, L + 16 + (tw < room ? tw : room), y + 10, 18, 14, 0);
            draw_text(num, f_bold, ink, L + W - nw - 6, y + 5, nw + 8, 18, 2);
            fill_round(L, y + 26, W, 3, 1.5f, C_TRACK);
            if (all > 0 && f->sum > 0) fill_round(L, y + 26, (float)(W * f->sum / all), 3, 1.5f, c);
            clip_hit(L - 8, y, W + 16, STAT_ROW_H, STAT_FOLDER, order[k]);
        }
        y += STAT_ROW_H;
        for (int i = 0; on && i < subs; i++, y += STAT_SUB_H)
        {
            int group = fold && i == SESS_TOP, at = work[fold && i > SESS_TOP ? i - 1 : i];
            if (y + STAT_SUB_H <= Y || y >= Y + H) continue;
            if (group) sess_row(g_series[SESS_TOP].name, rest, C_MUTED, 1, STAT_OTHERS, 0, SESS_OTHERS, y);
            else sess_row(work_label(&g_work[at]), g_work[at].sum, g_work[at].color, 0, STAT_SESSION, at, SESS_AT + at, y);
        }
        if (on) y += 4;
    }
    p_GdipResetClip(g_gfx);
    if (over > 0)
    {
        float size = H * H / (H + over);
        if (size < 20) size = 20;
        fill_round(L + W + 10, Y + (H - size) * g_stat_scroll / over, 4, size, 2, C_ALLOC);
    }
    free(order);
    free(work);
}

static void sess_when(i64 sec, char *out)
{
    struct tm *t = local_at(sec);
    out[0] = 0;
    if (!t) return;
    int ago = g_stat_today - (int)days_from_civil(t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
    if (ago == 0 || ago == 1) sprintf(out, "%s %02d:%02d", ago ? TR("어제", "Yesterday") : TR("오늘", "Today"), t->tm_hour, t->tm_min);
    else moment(sec, out);
}

static void paint_session_tip(void)
{
    int i = g_stat_over - SESS_AT;
    const Hit *h = NULL;
    char when[48], t[96];
    float x, y, w, tw;
    if (!stat_sess() || g_stat_over == SESS_OTHERS || i < 0 || i >= g_nwork) return;
    for (int k = 0; k < g_nstat_hits; k++)
        if (g_stat_hits[k].act == STAT_SESSION && g_stat_hits[k].arg == i) h = &g_stat_hits[k];
    if (!h) return;
    sess_when(g_work[i].last, when);
    sprintf(t, TR("마지막 사용 %s", "Last used %s"), when);
    w = text_width(work_label(&g_work[i]), f_bold) + 4;
    tw = text_width(t, f_small) + 4;
    if (w < tw) w = tw;
    if (w > 360) w = 360;
    tip_box(h->x + h->w + 18, h->y - 12, w + 16, 46, &x, &y);
    draw_text(work_label(&g_work[i]), f_bold, C_TEXT1, x + 7, y + 5, w + 6, 18, 0);
    draw_text(t, f_small, C_TEXT2, x + 7, y + 24, w + 6, 16, 0);
}

static void sess_caption(int from, int to, char *out)
{
    char a[32], b[32];
    int dir = sess_dir(), n = 0;
    for (int i = 0; i < g_nfolders; i++)
        if (dir < 0 || i == dir) n += g_folders[i].count;
    stat_date(from, a);
    stat_date(to, b);
    if (!g_stat_sel && dir < 0)
    {
        sprintf(out, TR("이 PC에서 쓴 세션 %d개", n == 1 ? "%d session on this PC" : "%d sessions on this PC"), n);
        return;
    }
    if (g_stat_sel && from == to) stat_long_date(from, out);
    else if (g_stat_sel) sprintf(out, "%s – %s", a, b);
    else sprintf(out, "%.100s", folder_label(g_folders[dir].name));
    sprintf(out + strlen(out), TR(" · 세션 %d개", n == 1 ? " · %d session" : " · %d sessions"), n);
}

static int sess_action(int act, int arg)
{
    if (act == STAT_FOLDER && arg < g_nfolders)
    {
        int shut = sess_dir() == arg;
        lstrcpyA(g_sess_open, shut ? "" : g_folders[arg].name);
        g_sess_all = 0;
        g_sess_reveal = !shut;
        return 1;
    }
    if (act == STAT_OTHERS) { g_sess_all = !g_sess_all; return 1; }
    if (act != STAT_PERIOD) return 0;
    g_sess_span = arg;
    g_stat_sel = g_stat_page = 0;
    g_stat_cycle = g_ncycles - 1;
    slice_set();
    ui_save();
    return 1;
}
