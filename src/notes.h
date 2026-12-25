#define NOTE_KEEP 10
#define NOTE_MAX_H 196
#define NOTE_DOT "\xC2\xB7 "

typedef struct { char ver[16]; Str text; } NoteItem;

static NoteItem g_items[NOTE_KEEP];
static int g_nitems, g_note_kind;
static float g_note_scroll, g_note_over;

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

static void notes_load(int kind)
{
    wchar_t path[PATH_CAP];
    Str text = {0};
    g_note_kind = kind;
    g_note_scroll = 0;
    g_nitems = 0;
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
        y += note_text(title, (int)strlen(title), f_bold, 9, y, draw, wide) + 2;
        for (const char *p = g_items[i].text.p; *p;)
        {
            int n = (int)strcspn(p, "\n"), skip = strncmp(p, NOTE_DOT, 3) == 0 ? 3 : 0;
            if (n > skip)
            {
                note_text("-", 1, f_small, 9, y, draw, wide);
                y += note_text(p + skip, n - skip, f_small, 17, y, draw, wide) + 1;
            }
            p += n + (p[n] == '\n');
        }
    }
    return y;
}

static float paint_note(float H)
{
    float wide = 0;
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
