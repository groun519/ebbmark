#define ICON_LEFT "\xEE\x9D\xAB"
#define ICON_RIGHT "\xEE\x9D\xAC"
#define FOLD_MS 180
#define LEAVE_MS 300
#define TAB_LONG 48
#define TAB_SHORT 16

enum { SIDE_LEFT, SIDE_RIGHT, SIDE_TOP, SIDE_BOTTOM };

static int g_folded, g_fold_big, g_fold_side, g_rest_side, g_tab_in, g_hover, g_hovering, g_brief;
static double g_fold_pos, g_fold_from, g_fold_to;
static DWORD g_fold_start, g_left_at;
static HWND g_tab;
static POINT g_tab_at, g_rest_at;

static HWND widget(void) { return g_fold_big ? g_full : g_mini; }

static int near_side(const RECT *r)
{
    RECT wa;
    area_at((r->left + r->right) / 2, (r->top + r->bottom) / 2, &wa);
    int gaps[] = {r->left - wa.left, wa.right - r->right, r->top - wa.top, wa.bottom - r->bottom}, best = 0;
    for (int i = 1; i < 4; i++)
        if (gaps[i] < gaps[best]) best = i;
    return best;
}

static void fold_clip(POINT *at, SIZE *size, POINT *from)
{
    RECT wa, r;
    area_at(at->x + size->cx / 2, at->y + size->cy / 2, &wa);
    int x = at->x, y = at->y;
    if (g_fold_side == SIDE_LEFT) x -= (int)((x + size->cx - wa.left) * g_fold_pos);
    if (g_fold_side == SIDE_RIGHT) x += (int)((wa.right - x) * g_fold_pos);
    if (g_fold_side == SIDE_TOP) y -= (int)((y + size->cy - wa.top) * g_fold_pos);
    if (g_fold_side == SIDE_BOTTOM) y += (int)((wa.bottom - y) * g_fold_pos);
    r.left = x < wa.left ? wa.left : x > wa.right - 1 ? wa.right - 1 : x;
    r.top = y < wa.top ? wa.top : y > wa.bottom - 1 ? wa.bottom - 1 : y;
    r.right = x + size->cx > wa.right ? wa.right : x + size->cx;
    r.bottom = y + size->cy > wa.bottom ? wa.bottom : y + size->cy;
    if (r.right <= r.left) r.right = r.left + 1;
    if (r.bottom <= r.top) r.bottom = r.top + 1;
    from->x = r.left - x < size->cx ? r.left - x : size->cx - 1;
    from->y = r.top - y < size->cy ? r.top - y : size->cy - 1;
    at->x = r.left;
    at->y = r.top;
    size->cx = r.right - r.left;
    size->cy = r.bottom - r.top;
}

static float paint_tab(float H)
{
    static const char *TOWARD[] = {ICON_LEFT, ICON_RIGHT, ICON_UP, ICON_DOWN};
    int flat = g_fold_side >= SIDE_TOP, icon = g_tab_in ? g_fold_side ^ 1 : g_fold_side;
    float w = flat ? TAB_LONG : TAB_SHORT, h = flat ? TAB_SHORT : TAB_LONG;
    float x = g_fold_side == SIDE_LEFT ? -12 : 0, y = g_fold_side == SIDE_TOP ? -12 : 0;
    float pw = flat ? w : w + 12, ph = flat ? h + 12 : h;
    g_paint_w = w;
    fill_round(x, y, pw, ph, 7, C_LINE);
    fill_round(x + 1, y + 1, pw - 2, ph - 2, 6, C_FIELD);
    draw_text(TOWARD[icon], f_chev, C_TEXT1, w / 2 - 10, h / 2 - 6, 20, 14, 1);
    return h;
}

static void put_tab(HWND win)
{
    RECT r;
    GetWindowRect(win, &r);
    int flat = g_fold_side >= SIDE_TOP, w = (int)((flat ? TAB_LONG : TAB_SHORT) * g_scale + 0.5f), h = (int)((flat ? TAB_SHORT : TAB_LONG) * g_scale + 0.5f);
    g_tab_at.x = g_fold_side == SIDE_LEFT ? r.right - 1 : g_fold_side == SIDE_RIGHT ? r.left - w + 1 : (r.left + r.right - w) / 2;
    g_tab_at.y = g_fold_side == SIDE_TOP ? r.bottom - 1 : g_fold_side == SIDE_BOTTOM ? r.top - h + 1 : (r.top + r.bottom - h) / 2;
}
