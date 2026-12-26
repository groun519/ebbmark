#define NEWS_HOST "codex-resets.com"
#define NEWS_URL L"https://codex-resets.com/ko"
#define NEWS_URL_EN L"https://codex-resets.com"
#define NEWS_FILE L"news.tsv"
#define NEWS_CHECK_MS HOUR_MS
#define NEWS_FRESH_MS 300000LL
#define NEWS_KEEP_MS (3 * HOUR_MS)
#define NEWS_CHANCE 50
#define NEWS_TEXT 220
#define POST_URL "https://x.com/"
#define C_GUESS 0xFF86E0A2

enum { NEWS_NONE, NEWS_PLAN, NEWS_GUESS };

typedef struct { i64 at, since, until; int kind, chance; char by[24], url[128], text[NEWS_TEXT + 4]; } News;

static int g_news_on, g_news_ask;
static News g_news;
static HANDLE g_news_child;
static DWORD g_news_tried;

static i64 news_time(const char *obj, const char *name)
{
    Str v = {0};
    const char *end, *raw = j_get_raw(obj, name, &end);
    i64 t = raw && *raw == '"' && j_str(raw, &v) ? parse_iso(v.p) : 0;
    s_free(&v);
    return t;
}

static int post_ok(const char *url)
{
    size_t n = sizeof POST_URL - 1;
    if (strncmp(url, POST_URL, n) || !url[n]) return 0;
    for (const char *p = url + n; *p; p++)
        if (!(*p >= 'a' && *p <= 'z') && !(*p >= 'A' && *p <= 'Z') && !(*p >= '0' && *p <= '9') && *p != '_' && *p != '/') return 0;
    return 1;
}

static void news_words(const char *p, char *out)
{
    int n = 0;
    while (*p && n < NEWS_TEXT)
    {
        if (strncmp(p, "https://t.co/", 13) == 0) { while ((BYTE)*p > ' ') p++; continue; }
        if ((BYTE)*p > ' ') out[n++] = *p;
        else if (n && out[n - 1] != ' ') out[n++] = ' ';
        p++;
    }
    int cut = *p != 0;
    if (cut) while (n && ((BYTE)*p & 0xC0) == 0x80) { p--; n--; }
    while (n && out[n - 1] == ' ') n--;
    lstrcpyA(out + n, cut ? "\xE2\x80\xA6" : "");
}

static void news_post(const char *obj, News *n)
{
    const char *end, *from = j_get_raw(obj, "source", &end);
    Str s = {0};
    if (j_get_str(obj, "text", &s)) news_words(s.p, n->text);
    s_clear(&s);
    if (from && *from == '{' && j_get_str(from, "url", &s) && s.n < sizeof n->url && post_ok(s.p)) lstrcpyA(n->url, s.p);
    s_clear(&s);
    if (n->url[0] && j_get_str(from, "author", &s) && s.n < sizeof n->by && strspn(s.p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == s.n) lstrcpyA(n->by, s.p);
    s_free(&s);
}

static int news_parse(const char *text, i64 now, News *n)
{
    const char *end, *data = text && text[0] == '{' ? j_get_raw(text, "data", &end) : NULL;
    const char *plan = data && *data == '{' ? j_get_raw(data, "scheduled_reset", &end) : NULL, *guess = plan ? j_get_raw(data, "active_watch", &end) : NULL;
    Str type = {0};
    memset(n, 0, sizeof *n);
    if (!plan || !guess) return 0;
    n->at = now;
    n->chance = -1;
    if (*plan == '{' && j_get_str(plan, "reset_type", &type) && strcmp(type.p, "regular") == 0)
    {
        n->kind = NEWS_PLAN;
        n->since = news_time(plan, "announced_at");
        n->until = news_time(plan, "scheduled_for");
        news_post(plan, n);
    }
    else if (*guess == '{')
    {
        const char *chance = j_get_raw(guess, "reset_chance_percent", &end);
        n->kind = NEWS_GUESS;
        n->since = news_time(guess, "observed_at");
        n->until = news_time(guess, "expires_at");
        if (chance && *chance >= '0' && *chance <= '9') n->chance = atoi(chance);
        if (n->chance > 100) n->chance = 100;
        news_post(guess, n);
    }
    s_free(&type);
    return 1;
}

static int news_main(void)
{
    Str text = {0};
    News n;
    char line[600];
    if (!net_load()) return 1;
    HINTERNET inet = pOpen("Ebbmark/" VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    HINTERNET conn = inet ? pConnect(inet, NEWS_HOST, INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0) : NULL;
    g_http_tries = 1;
    int ok = conn && http_on(conn, "GET", "/api/v1/status", "Accept: application/json\r\n", NULL, 0, &text) == 200 && news_parse(text.p, now_ms(), &n);
    if (conn) pClose(conn);
    if (inet) pClose(inet);
    s_free(&text);
    if (!ok) return 1;
    sprintf(line, "%I64d\t%d\t%I64d\t%I64d\t%d\t%s\t%s\t%s", n.at, n.kind, n.since, n.until, n.chance, n.by, n.url, n.text);
    return !write_atomic(NEWS_FILE, line, strlen(line));
}

static void news_load(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    char *f[8];
    wpath(path, g_data, NEWS_FILE);
    memset(&g_news, 0, sizeof g_news);
    if (read_file(path, &s) && s.n && split(s.p, f, 8) == 8)
    {
        g_news.at = _atoi64(f[0]);
        g_news.kind = atoi(f[1]);
        g_news.since = _atoi64(f[2]);
        g_news.until = _atoi64(f[3]);
        g_news.chance = atoi(f[4]);
        lstrcpynA(g_news.by, f[5], sizeof g_news.by);
        lstrcpynA(g_news.url, f[6], sizeof g_news.url);
        lstrcpynA(g_news.text, f[7], sizeof g_news.text);
    }
    s_free(&s);
}

static int news_live(int kind)
{
    i64 now = now_ms();
    if (!g_news_on || g_news.kind != kind || now - g_news.at >= NEWS_KEEP_MS || now >= g_view.cycle_end) return 0;
    if (g_news.since < (g_view.before_reset || g_news.until ? g_view.before_reset : g_view.cycle_end - g_view.window)) return 0;
    return g_news.until ? g_news.until > now && g_news.until < g_view.cycle_end : kind == NEWS_PLAN;
}

static i64 planned_end(void) { return news_live(NEWS_PLAN) ? g_news.until : 0; }

static i64 view_end(void)
{
    i64 planned = planned_end();
    return planned ? planned : g_view.cycle_end;
}

static float elapsed_to(i64 end)
{
    i64 start = g_view.cycle_end - g_view.window;
    return g_view.window <= 0 || end <= start ? 0 : clamp01((double)(now_ms() - start) / (double)(end - start));
}

static int guess_marked(void) { return news_live(NEWS_GUESS) && g_news.chance >= NEWS_CHANCE; }

static int news_untimed(void) { return news_live(NEWS_PLAN) && !g_news.until; }

static DWORD news_color(void) { return news_live(NEWS_PLAN) ? C_NEW : C_GUESS; }
