#define NOTE_KEEP 10
#define NOTE_MAX_H 196
#define NOTE_DOT "\xC2\xB7 "

typedef struct { char ver[16]; Str text; } NoteItem;

static NoteItem g_items[NOTE_KEEP];
static int g_nitems, g_note_kind;
static float g_note_scroll, g_note_over, g_note_link;

static int note_wanted(const char *ver)
{
    int v = ver_num(ver), mine = ver_num(VERSION);
    if (g_note_kind == NOTE_UPDATE) return v > mine;
    if (g_note_kind == NOTE_FRESH && ver_ok(g_seen)) return v <= mine && v > ver_num(g_seen);
    return v == mine;
}

static void note_add(const char *obj)
{
    Str ver = {0};
    if (g_nitems < NOTE_KEEP && j_get_str(obj, "ver", &ver) && ver_ok(ver.p) && note_wanted(ver.p) && j_get_str(obj, "notes", &g_items[g_nitems].text) && g_items[g_nitems].text.n)
        lstrcpynA(g_items[g_nitems++].ver, ver.p, sizeof g_items[0].ver);
    s_free(&ver);
}

static void pace_load(void)
{
    char when[32];
    Str *s = &g_items[0].text;
    g_nitems = 1;
    g_items[0].ver[0] = 0;
    s_clear(s);
    int plan = news_live(NEWS_PLAN), guess = news_live(NEWS_GUESS);
    if (plan || guess)
    {
        local_text(g_news.until, when);
        if (news_untimed()) s_cat(s, TR("초기화 예정 · 시각 미정", "Reset due · time TBA"));
        else if (plan) s_fmt(s, TR("%s까지 초기화 예정", "Reset due by %s"), when);
        else s_fmt(s, TR("%s까지 초기화 가능성", "Possible reset by %s"), when);
        if (guess && g_news.chance >= 0) s_fmt(s, " %d%%", g_news.chance);
        if (g_news.text[0]) s_fmt(s, g_news.by[0] ? "\n\"%s\"" : "\n%s", g_news.text);
        local_text(g_news.since, when);
        if (g_news.by[0]) s_fmt(s, "\n@%s · %s", g_news.by, when);
        s_cat(s, "\n\n");
    }
    s_fmt(s, TR("시간 %.0f%% 지남", "%.0f%% of the time has passed"), view_elapsed() * 100);
    if (guess_marked()) s_fmt(s, TR("\n추측대로면 %.0f%% 지남", "\n%.0f%% if the forecast is right"), elapsed_to(g_news.until) * 100);
    if (!plan && !guess) return;
    local_text(g_view.cycle_end, when);
    s_fmt(s, TR("\n정기 초기화 %s", "\nRegular reset %s"), when);
    s_cat(s, TR("\n비공식 정보 · 출처 " NEWS_HOST, "\nUnofficial · data from " NEWS_HOST));
}

static int by_burst(const void *a, const void *b)
{
    double x = g_view.pp[*(const int *)a].burst, y = g_view.pp[*(const int *)b].burst;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void burst_load(void)
{
    char name[24];
    double sum = burst_sum(), used = burst_used();
    int *order = (int *)malloc(sizeof(int) * (g_view.np + 1));
    Str *s = &g_items[0].text;
    g_nitems = 1;
    g_items[0].ver[0] = 0;
    s_clear(s);
    s_fmt(s, TR("이번 %s · %.0f%% 사용", "This %s · %.0f%% used"), burst_name(name), used);
    for (int i = 0; order && i < g_view.np; i++) order[i] = i;
    if (order) qsort(order, g_view.np, sizeof(int), by_burst);
    for (int i = 0; order && used > 0 && sum > 0 && i < g_view.np; i++)
    {
        const Person *p = &g_view.pp[order[i]];
        if (p->burst > 0) s_fmt(s, "\n%s %.0f%%", p->name, used * p->burst / sum);
    }
    if (used > 0) s_cat(s, sum > 0 ? TR("\n사람별 값은 추정", "\nPer-person values are estimates") : TR("\n사람별 기록 없음", "\nNo per-person data"));
    free(order);
}

static const char *tint_holder(DWORD c);

static void tint_load(int k)
{
    const char *who = tint_holder(PALETTE[k]);
    g_nitems = who != NULL;
    g_items[0].ver[0] = 0;
    s_clear(&g_items[0].text);
    if (who) s_fmt(&g_items[0].text, TR("%s 사용 중", "Used by %s"), who);
}

static void notes_load(int kind)
{
    wchar_t path[PATH_CAP];
    Str text = {0};
    g_note_kind = kind;
    g_note_scroll = 0;
    g_nitems = 0;
    if (kind == NOTE_PACE) { pace_load(); return; }
    if (kind == NOTE_BURST) { burst_load(); return; }
    if (kind >= NOTE_TINT) { tint_load(kind - NOTE_TINT); return; }
    wpath(path, g_data, L"update.json");
    if (read_file(path, &text) && text.n && text.p[0] == '{')
    {
        const char *end, *log = j_get_raw(text.p, "log", &end), *it = log, *e;
        while (log && *log == '[' && arr_next(&it, &e)) note_add(e);
        if (!g_nitems) note_add(text.p);
    }
    s_free(&text);
}

static float note_text(const char *t, int n, void *font, float x, float y, int draw, float *wide)
{
    wchar_t ws[500];
    RectF_ r = {x, y, FULL_W - 40 - x, 400}, box = {0, 0, 0, 0};
    int len = MultiByteToWideChar(CP_UTF8, 0, t, n, ws, 500);
    if (len <= 0) return 0;
    p_GdipMeasureString(g_gfx, ws, len, font, &r, NULL, &box, NULL, NULL);
    if (x + box.Width > *wide) *wide = x + box.Width;
    if (draw) p_GdipDrawString(g_gfx, ws, len, font, &r, NULL, g_brush);
    return box.Height;
}

static float note_rows(float y, int draw, float *wide)
{
    char title[48];
    for (int i = 0; i < g_nitems; i++)
    {
        if (i) y += 7;
        sprintf(title, i ? "v%s" : TR("v%s 업데이트", "v%s update"), g_items[i].ver);
        int listed = g_items[i].ver[0] != 0;
        if (listed) y += note_text(title, (int)strlen(title), f_bold, 9, y, draw, wide) + 2;
        for (const char *p = g_items[i].text.p; *p;)
        {
            int n = (int)strcspn(p, "\n"), skip = strncmp(p, NOTE_DOT, 3) == 0 ? 3 : 0;
            if (n > skip)
            {
                if (listed) note_text("-", 1, f_small, 9, y, draw, wide);
                int news = g_note_kind == NOTE_PACE && (news_live(NEWS_PLAN) || news_live(NEWS_GUESS));
                if (news && draw) p_GdipSetSolidFillColor(g_brush, p == g_items[i].text.p ? news_color() : C_TEXT1);
                if (news) g_note_link = y;
                y += note_text(p + skip, n - skip, f_small, listed ? 17 : 9, y, draw, wide) + 1;
            }
            else y += 5;
            p += n + (p[n] == '\n');
        }
    }
    return y;
}

static float paint_note(float H)
{
    float wide = 0;
    g_note_link = 0;
    if (!g_nitems) return 0;
    float total = note_rows(8, 0, &wide) + 7, h = total > NOTE_MAX_H ? NOTE_MAX_H : total;
    g_note_over = total - h;
    if (g_note_scroll > g_note_over) g_note_scroll = g_note_over;
    if (g_note_scroll < 0) g_note_scroll = 0;
    g_paint_w = wide + (g_note_over > 0 ? 16 : 9);
    fill_round(0, 0, g_paint_w, h, 7, C_ALLOC);
    fill_round(1, 1, g_paint_w - 2, h - 2, 6, C_FIELD);
    p_GdipSetClipRect(g_gfx, 1, 4, g_paint_w - 2, h - 8, 0);
    p_GdipSetSolidFillColor(g_brush, C_TEXT1);
    note_rows(8 - g_note_scroll, 1, &wide);
    p_GdipResetClip(g_gfx);
    if (g_note_over > 0)
    {
        float room = h - 12, size = room * h / total;
        fill_round(g_paint_w - 8, 6 + (room - size) * g_note_scroll / g_note_over, 4, size, 2, C_ALLOC);
    }
    return h;
}
