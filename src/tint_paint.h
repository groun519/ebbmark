#define TINT_H 46
#define MAP_W 262
#define MAP_H 80
#define TINT_MORE_H (TINT_H + MAP_H + 10)
#define CHIP 22
#define CHIP_STEP 26.7f

static const int TINT_ROW[PALETTE_N] = {0, 7, 1, 4, 2, 8, 6, 3, 5};
static int g_tint_row = -1, g_tint_more, g_tint_moved;
static float g_tint_low;
static char g_tint_name[128];

static const Person *seen_person(const char *name)
{
    for (int i = 0; i < g_view.np; i++)
        if (_stricmp(g_view.pp[i].name, name) == 0) return &g_view.pp[i];
    return NULL;
}

static int tint_used(DWORD *used)
{
    int n = 0;
    for (int i = 0; i < g_view.np && n < MAX_TINTS; i++)
        if (_stricmp(g_view.pp[i].name, g_tint_name) != 0) used[n++] = g_view.pp[i].color;
    return n;
}

static const char *tint_holder(DWORD c)
{
    const Person *best = NULL;
    double least = 999;
    for (int i = 0; i < g_view.np; i++)
    {
        double d = tint_near(c, &g_view.pp[i].color, 1);
        if (_stricmp(g_view.pp[i].name, g_tint_name) == 0 || d >= least) continue;
        least = d;
        best = &g_view.pp[i];
    }
    return best ? best->name : NULL;
}

static float edge_cover(int px, int py, int w, int h, float r)
{
    float x = px + 0.5f, y = py + 0.5f, dx = x < r ? r - x : x > w - r ? x - (w - r) : 0, dy = y < r ? r - y : y > h - r ? y - (h - r) : 0;
    return dx <= 0 || dy <= 0 ? 1 : clamp01(r + 0.5f - sqrtf(dx * dx + dy * dy));
}

static DWORD blend(DWORD a, DWORD b, double t)
{
    DWORD out = 0xFF;
    for (int i = 16; i >= 0; i -= 8) out = out << 8 | (DWORD)((a >> i & 255) * (1 - t) + (b >> i & 255) * t + 0.5);
    return out;
}

static void draw_pixels(const DWORD *px, int w, int h, float x, float y, float dw, float dh)
{
    void *bmp;
    if (p_GdipCreateBitmapFromScan0(w, h, w * 4, 0x26200A, (BYTE *)px, &bmp)) return;
    p_GdipDrawImageRect(g_gfx, bmp, x, y, dw, dh);
    p_GdipDisposeImage(bmp);
}

static void paint_wheel(float x, float y)
{
    int w = (int)(CHIP * g_scale + 0.5f);
    DWORD *px = (DWORD *)malloc(sizeof(DWORD) * w * w);
    for (int i = 0; px && i < w * w; i++)
    {
        double turn = atan2(i / w + 0.5 - w / 2.0, i % w + 0.5 - w / 2.0) / 6.283185307179586;
        DWORD c = field_color(turn < 0 ? turn + 1 : turn, 0.3);
        px[i] = (c & 0xFFFFFF) | (DWORD)(255 * edge_cover(i % w, i / w, w, w, 5 * g_scale)) << 24;
    }
    if (px) draw_pixels(px, w, w, x, y, CHIP, CHIP);
    free(px);
}

static void paint_field_map(float x, float y, const DWORD *used, int n, double reach)
{
    DWORD cell[FIELD_N];
    int w = (int)(MAP_W * g_scale + 0.5f), h = (int)(MAP_H * g_scale + 0.5f);
    DWORD *px = (DWORD *)malloc(sizeof(DWORD) * w * h);
    if (!px) return;
    for (int i = 0; i < FIELD_N; i++) cell[i] = lab_near(field_lab(i), used, n) < reach ? blend(field_cell(i), C_CODE, 0.8) : field_cell(i);
    for (int i = 0; i < w * h; i++)
    {
        int at = i / w * FIELD_NY / h * FIELD_NX + i % w * FIELD_NX / w;
        px[i] = (cell[at] & 0xFFFFFF) | (DWORD)(255 * edge_cover(i % w, i / w, w, h, 5 * g_scale)) << 24;
    }
    draw_pixels(px, w, h, x, y, MAP_W, MAP_H);
    free(px);
}

static void paint_spot(float x, float y, DWORD c, int mine)
{
    double lab[3], best = 999;
    int at = 0;
    float r = mine ? 6 : 4, edge = mine ? 2 : 1.2f;
    lab_of(c, lab);
    for (int i = 0; i < FIELD_N; i++)
    {
        double d = lab_gap(lab, field_lab(i));
        if (d < best) { best = d; at = i; }
    }
    float cx = (at % FIELD_NX + 0.5f) * MAP_W / FIELD_NX, cy = (at / FIELD_NX + 0.5f) * MAP_H / FIELD_NY, m = r + edge;
    cx = x + (cx < m ? m : cx > MAP_W - m ? MAP_W - m : cx);
    cy = y + (cy < m ? m : cy > MAP_H - m ? MAP_H - m : cy);
    fill_round(cx - m, cy - m, m * 2, m * 2, m, mine ? 0xFFFFFFFF : C_TEXT2);
    fill_round(cx - r, cy - r, r * 2, r * 2, r, c);
}

static void ring_around(float x, float y, float size, float r, DWORD back)
{
    fill_round(x - 4, y - 4, size + 8, size + 8, r + 4, C_TEXT1);
    fill_round(x - 2, y - 2, size + 4, size + 4, r + 2, back);
}

static float paint_tint(float x, float y, const char *name, int me, int row)
{
    const Person *p = seen_person(name);
    if (me && p)
    {
        if (g_tint_row == row)
        {
            fill_round(x - 3.5f, y + 5, 18, 18, 6, C_TEXT1);
            fill_round(x - 2, y + 6.5f, 15, 15, 4.5f, C_FIELD);
        }
        add_hit(x - 6, y + 2, 24, 24, ACT_TINT, row);
    }
    fill_round(x, y + 8.5f, 11, 11, 3, p ? p->color : C_TRACK);
    return x + 19;
}

static float paint_tints(float y, const char *name)
{
    const Person *me = seen_person(name);
    float h = g_tint_more ? TINT_MORE_H : TINT_H, L = 16 + ROOM_IN * 2;
    if (!me) return y;
    lstrcpynA(g_tint_name, name, sizeof g_tint_name);
    if (g_tint_moved && y + h > ROOM_END) g_tint_low = y + h - ROOM_END;
    if (y < ROOM_TOP - 1 || y + h > ROOM_END + 1) return y + h;
    DWORD used[MAX_TINTS];
    int n = tint_used(used), preset = 0;
    double reach = tint_reach(used, n);
    fill_rect(L, y, FULL_W - 16 - L, h, C_CODE);
    float x = L + 11, t = y + 12;
    for (int i = 0; i < PALETTE_N; i++, x += CHIP_STEP)
    {
        int k = TINT_ROW[i], on = me->color == PALETTE[k], taken = !on && tint_near(PALETTE[k], used, n) < reach;
        preset |= on;
        if (on) ring_around(x, t, CHIP, 5, C_CODE);
        fill_round(x, t, CHIP, CHIP, 5, PALETTE[k]);
        if (taken) fill_round(x + 7, t + 7, 8, 8, 4, C_BG);
        add_hit(x - 2, t - 4, CHIP_STEP, 30, taken ? ACT_TINT_USED : ACT_TINT_SET, taken ? NOTE_TINT + k : k);
    }
    if (!preset) ring_around(x, t, CHIP, 5, C_CODE);
    paint_wheel(x, t);
    add_hit(x - 2, t - 4, CHIP_STEP, 30, ACT_TINT_MORE, 0);
    if (g_tint_more)
    {
        x = L + 11;
        t = y + TINT_H - 2;
        paint_field_map(x, t, used, n, reach);
        for (int i = 0; i < n; i++) paint_spot(x, t, used[i], 0);
        paint_spot(x, t, me->color, 1);
        add_hit(x, t, MAP_W, MAP_H, ACT_TINT_FIELD, 0);
    }
    return y + h;
}

static int tint_spot(const Hit *h, int px, int py)
{
    int x = (int)((px / g_scale - h->x) / h->w * 1000), y = (int)((py / g_scale - h->y) / h->h * 1000);
    x = x < 0 ? 0 : x > 999 ? 999 : x;
    y = y < 0 ? 0 : y > 999 ? 999 : y;
    return y * 1000 + x;
}
