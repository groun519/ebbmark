#define SLIDE_MS 220
#define THROW_MS 250
#define HOLD_MS 80
#define THROW_SPEED 0.8
#define SLIDE_TIMER 2

enum { SHAPE_WIDE, SHAPE_TALL, SHAPE_AUTO };

static int g_shape, g_ghost_w, g_ghost_h, g_other_w, g_other_h;
static int g_placed, g_right, g_bottom, g_free, g_spot_x = 2, g_spot_y = 2, g_at_mini, g_moving;
static int g_drag_x, g_drag_y;
static POINT g_grab, g_ghost_at, g_slide_from, g_slide_to;
static DWORD g_slide_start;

static int tall_at(int sx, int sy) { return g_shape == SHAPE_TALL || (g_shape == SHAPE_AUTO && sx != 1 && sy == 1); }

static void size_at(int sx, int sy, int *w, int *h)
{
    if (tall_at(sx, sy) == g_vertical) return;
    *w = g_other_w;
    *h = g_other_h;
}

static int gap_px(void) { return (int)(12 * g_scale); }

static void area_at(int x, int y, RECT *wa)
{
    MONITORINFO mi;
    POINT p = {x, y};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    *wa = mi.rcWork;
}

static void spot_pos(const RECT *wa, int sx, int sy, int w, int h, POINT *at)
{
    int gap = gap_px();
    at->x = sx == 0 ? wa->left + gap : sx == 2 ? wa->right - w - gap : (wa->left + wa->right - w) / 2;
    at->y = sy == 0 ? wa->top + gap : sy == 2 ? wa->bottom - h - gap : (wa->top + wa->bottom - h) / 2;
}

static void nearest_spot(const RECT *wa, double x, double y, int w, int h, int *sx, int *sy)
{
    double best = -1;
    int now = *sx + *sy * 3;
    for (int i = 0; i < 9; i++)
    {
        POINT p;
        int cw = w, ch = h;
        if (i == 4 || (g_shape == SHAPE_TALL && i % 3 == 1)) continue;
        size_at(i % 3, i / 3, &cw, &ch);
        spot_pos(wa, i % 3, i / 3, cw, ch, &p);
        double dx = p.x + cw / 2.0 - x, dy = p.y + ch / 2.0 - y, d = dx * dx + dy * dy;
        if (i == now) d *= 0.8;
        if (best >= 0 && d >= best) continue;
        best = d;
        *sx = i % 3;
        *sy = i / 3;
    }
}

static void free_spot(const RECT *wa, const RECT *r, int *sx, int *sy)
{
    int snap = gap_px() * 2, reach_x = snap, reach_y = snap;
    if (g_shape == SHAPE_AUTO && g_vertical) reach_x += g_other_w - (r->right - r->left);
    if (g_shape == SHAPE_AUTO && !g_vertical) reach_y += g_other_h - (r->bottom - r->top);
    *sx = r->left - wa->left < reach_x ? 0 : wa->right - r->right < reach_x ? 2 : 1;
    *sy = r->top - wa->top < reach_y ? 0 : wa->bottom - r->bottom < reach_y ? 2 : 1;
}

static void place(int w, int h, int mini, POINT *at)
{
    RECT wa;
    if (g_placed && (mini || g_at_mini))
    {
        area_at(g_right - 1, g_bottom - 1, &wa);
        if (!g_free) spot_pos(&wa, g_spot_x, g_spot_y, w, h, at);
        else if (mini)
        {
            at->x = g_right - w;
            at->y = g_bottom - h;
        }
        else
        {
            RECT r;
            GetWindowRect(g_mini, &r);
            int mw = r.right - r.left, mh = r.bottom - r.top;
            at->x = g_right - mw / 2 < (wa.left + wa.right) / 2 ? g_right - mw : g_right - w;
            at->y = g_bottom - mh / 2 < (wa.top + wa.bottom) / 2 ? g_bottom - mh : g_bottom - h;
        }
    }
    else
    {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        spot_pos(&wa, 2, 2, w, h, at);
    }
    if (at->x > wa.right - w) at->x = wa.right - w;
    if (at->y > wa.bottom - h) at->y = wa.bottom - h;
    if (at->x < wa.left) at->x = wa.left;
    if (at->y < wa.top) at->y = wa.top;
}

static void find_room(void)
{
    RECT wa;
    if (g_placed && g_at_mini) area_at(g_right - 1, g_bottom - 1, &wa);
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    g_room = (wa.bottom - wa.top) / g_scale - 24;
    if (g_room > 720) g_room = 720;
}

static float paint_ghost(float H)
{
    float h = g_ghost_h / g_scale;
    g_paint_w = g_ghost_w / g_scale;
    fill_round(0, 0, g_paint_w, h, 10, 0x50FFFFFF);
    return h;
}
