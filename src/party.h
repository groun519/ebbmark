#define PARTY_FILE L"party.tsv"
#define CREW_FILE L"crew.tsv"
#define OWN_FILE L"own.tsv"
#define CARD_FILE L"card.tsv"
#define LOST_FILE L"lost.tsv"
#define FILE_NAME "Ebbmark "
#define PUBLIC_PERM "anyoneWithLink"
#define PUBLIC_HOST "drive.usercontent.google.com"
#define EMPTY_MD5 "d41d8cd98f00b204e9800998ecf8427e"
#define MAX_CREW 16
#define MAX_FILES 16
#define ID_CAP 64
#define REPORT_KEEP_MS (30 * DAY_MS)
#define UPLOAD_KEEP_MS HOUR_MS

enum { SHARE_DONE, SHARE_FAILED, SHARE_SIGN_IN };
enum { CARD_OK, CARD_END, CARD_LOCKED, CARD_LOST, CARD_FAILED };
enum { FOLLOW_OK, FOLLOW_WAIT, FOLLOW_OUT, FOLLOW_HOST };

typedef struct { char id[ID_CAP], mid[24], md5[40]; int open; } OwnFile;
typedef struct { char key[ID_CAP], card[ID_CAP], pc[ID_CAP], host[ID_CAP], hpub[PUB_CAP], sec[SEC_CAP], pub[PUB_CAP], md5[40], turn[33]; Key k; int shared, card_open, nfiles; OwnFile files[MAX_FILES]; } Own;
typedef struct { char id[ID_CAP], pub[PUB_CAP], name[64]; } Crew;
typedef struct { char to[ID_CAP], to_pub[PUB_CAP], next[ID_CAP], files[MAX_FILES][ID_CAP]; int nfiles, roster, ncrew, rekeyed; Crew crew[MAX_CREW]; Str plain; } Card;
typedef struct { char file[ID_CAP], card[ID_CAP], mid[24], tag[48]; i64 at; int keep; Str text; } Report;

static Own g_own;
static Report *g_reports;
static int g_nreports;

static void invite_expire(void);

static int id_ok(const char *id) { return id[0] && strlen(id) < ID_CAP && strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == strlen(id); }

static void store_delete(const wchar_t *name)
{
    wchar_t path[PATH_CAP];
    wpath(path, g_store, name);
    DeleteFileW(path);
}

static int store_read(const wchar_t *name, Str *out)
{
    wchar_t path[PATH_CAP];
    wpath(path, g_store, name);
    return read_file(path, out) && out->n;
}

static void account_hash(const char *id, char *out)
{
    u64 h = fnv64(id, strlen(id));
    sprintf(out, "%08x%08x", (unsigned)(h >> 32), (unsigned)h);
}

static void take_text(const char *obj, const char *name, char *out, int cap)
{
    Str v = {0};
    out[0] = 0;
    if (j_get_str(obj, name, &v) && v.n && v.n < (size_t)cap) lstrcpyA(out, v.p);
    s_free(&v);
}

static void take_id(const char *obj, const char *name, char *out)
{
    take_text(obj, name, out, ID_CAP);
    if (!id_ok(out)) out[0] = 0;
}

static void take_pub(const char *obj, const char *name, char *out)
{
    unsigned char raw[64];
    take_text(obj, name, out, PUB_CAP);
    if (unbase64(out, raw, 64) != 64) out[0] = 0;
}

static int file_make(const char *type, const char *props, char *id)
{
    char hash[24];
    Str b = {0}, out = {0};
    account_hash(g_account, hash);
    s_cat(&b, "{\"name\":\"" FILE_NAME);
    s_cat(&b, type);
    s_cat(&b, " ");
    s_cat(&b, hash);
    s_cat(&b, "\",\"mimeType\":\"text/plain\",\"appProperties\":{\"h\":\"");
    s_cat(&b, hash);
    s_cat(&b, "\",\"t\":\"");
    s_cat(&b, type);
    s_cat(&b, "\"");
    s_cat(&b, props);
    s_cat(&b, "}}");
    id[0] = 0;
    if (drive("POST", "/drive/v3/files?fields=id", b.p, &out) == 200) take_id(out.p, "id", id);
    s_free(&b);
    s_free(&out);
    return id[0] != 0;
}

static int file_put(const char *id, const char *text, char *md5)
{
    char path[200];
    Str out = {0};
    sprintf(path, "/upload/drive/v3/files/%s?uploadType=media&fields=md5Checksum", id);
    int ok = drive("PATCH", path, text, &out) == 200;
    if (ok && md5) take_text(out.p, "md5Checksum", md5, 40);
    s_free(&out);
    return ok;
}

static int file_props(const char *id, const char *props)
{
    char path[160];
    Str b = {0};
    sprintf(path, "/drive/v3/files/%s?fields=id", id);
    s_cat(&b, "{\"appProperties\":{");
    s_cat(&b, props);
    s_cat(&b, "}}");
    int ok = drive("PATCH", path, b.p, NULL) == 200;
    s_free(&b);
    return ok;
}

static int file_drop(const char *id)
{
    char path[160];
    sprintf(path, "/drive/v3/files/%s", id);
    int st = drive("DELETE", path, NULL, NULL);
    return st == 204 || st == 200 || st == 404;
}

static int file_open(const char *id, int open)
{
    char path[200];
    sprintf(path, "/drive/v3/files/%s/permissions%s", id, open ? "?fields=id" : "/" PUBLIC_PERM);
    int st = drive(open ? "POST" : "DELETE", path, open ? "{\"type\":\"anyone\",\"role\":\"reader\",\"allowFileDiscovery\":false}" : NULL, NULL);
    return st == 200 || st == 204 || (!open && st == 404);
}

static int file_there(const char *id)
{
    char path[160];
    Str out = {0};
    sprintf(path, "/drive/v3/files/%s?fields=trashed", id);
    int st = drive("GET", path, NULL, &out);
    const char *e, *gone = st == 200 ? j_get_raw(out.p, "trashed", &e) : NULL;
    int there = gone && *gone == 'f';
    s_free(&out);
    return there;
}

static int file_read(const char *id, Str *out)
{
    char path[160];
    sprintf(path, "/drive/v3/files/%s?alt=media", id);
    return drive("GET", path, NULL, out);
}

static int public_read(const char *id, Str *out)
{
    char path[160];
    sprintf(path, "/download?id=%s&export=download", id);
    int st = net_call(PUBLIC_HOST, "GET", path, NULL, NULL, out);
    return st == 200 && (!out->n || out->p[0] != '{') ? 0 : st;
}

static int key_save(void)
{
    char k[SEC_CAP];
    Str p = {0};
    base64url(g_own.k, 32, k);
    s_fmt(&p, "\"k\":\"%s\",\"x\":\"%s\",\"p\":\"%s\",\"s\":\"%d\"", k, g_own.sec, g_own.pub, g_own.shared);
    if (g_own.host[0]) s_fmt(&p, ",\"o\":\"%s\",\"q\":\"%s\"", g_own.host, g_own.hpub);
    else s_cat(&p, ",\"o\":null,\"q\":null");
    int ok = file_props(g_own.key, p.p);
    s_free(&p);
    return ok;
}

static int turn_new(void)
{
    char p[48];
    if (!random_hex(g_own.turn)) return 0;
    sprintf(p, "\"z\":\"%s\"", g_own.turn);
    return file_props(g_own.key, p);
}

static void own_note(void)
{
    char t[ID_CAP * 3];
    int n = sprintf(t, "%s\t%s\t%s", g_own.key, g_own.card, g_own.pc);
    write_in(g_store, OWN_FILE, t, n);
}

static void own_take(const char *file)
{
    char id[ID_CAP], type[8], md5[40], v[64];
    const char *e, *p = j_get_raw(file, "appProperties", &e), *open = j_get_raw(file, "shared", &e);
    if (!p || *p != '{') return;
    take_id(file, "id", id);
    take_text(file, "md5Checksum", md5, sizeof md5);
    take_text(p, "t", type, sizeof type);
    if (!id[0]) return;
    if (strcmp(type, "key") == 0 && !g_own.key[0])
    {
        take_text(p, "k", v, sizeof v);
        take_text(p, "x", g_own.sec, sizeof g_own.sec);
        take_pub(p, "p", g_own.pub);
        if (unbase64(v, g_own.k, 32) != 32 || !g_own.sec[0] || !g_own.pub[0]) return;
        lstrcpyA(g_own.key, id);
        take_id(p, "o", g_own.host);
        take_pub(p, "q", g_own.hpub);
        take_text(p, "s", v, sizeof v);
        g_own.shared = v[0] == '1';
        take_text(p, "z", g_own.turn, sizeof g_own.turn);
        if (!id_ok(g_own.turn)) lstrcpyA(g_own.turn, "-");
    }
    else if (strcmp(type, "card") == 0 && !g_own.card[0])
    {
        lstrcpyA(g_own.card, id);
        lstrcpyA(g_own.md5, md5);
        g_own.card_open = open && *open == 't';
    }
    else if (strcmp(type, "pc") == 0 && g_own.nfiles < MAX_FILES)
    {
        OwnFile *f = &g_own.files[g_own.nfiles];
        take_text(p, "m", f->mid, sizeof f->mid);
        if (strcmp(f->mid, g_mid) == 0 && g_own.pc[0]) return;
        lstrcpyA(f->id, id);
        lstrcpyA(f->md5, md5);
        f->open = open && *open == 't';
        if (strcmp(f->mid, g_mid) == 0) lstrcpyA(g_own.pc, id);
        g_own.nfiles++;
    }
}

static const char *own_load(void)
{
    char hash[24], q[160], *was[3];
    const char *e, *fe, *err = NULL;
    Str path = {0}, out = {0}, old = {0};
    memset(&g_own, 0, sizeof g_own);
    account_hash(g_account, hash);
    sprintf(q, "appProperties has { key='h' and value='%s' } and trashed=false", hash);
    s_cat(&path, "/drive/v3/files?orderBy=createdTime&pageSize=200&spaces=drive");
    form_field(&path, "q", q);
    form_field(&path, "fields", "files(id,shared,md5Checksum,appProperties)");
    int st = drive("GET", path.p, NULL, &out);
    const char *it = st == 200 ? j_get_raw(out.p, "files", &fe) : NULL;
    if (st == 401) { g_google.access[0] = 0; google_save(); }
    if (!it) err = "google file list failed";
    while (it && arr_next(&it, &e)) own_take(e);
    if (!err && store_read(OWN_FILE, &old) && split(old.p, was, 3) == 3)
    {
        const char *now[] = {g_own.key, g_own.card, g_own.pc};
        for (int i = 0; i < 3 && !err; i++)
            if (!now[i][0] && id_ok(was[i]) && file_there(was[i])) err = "google file list is behind";
    }
    s_free(&path);
    s_free(&out);
    s_free(&old);
    return err;
}

static const char *own_ready(void)
{
    const char *err = own_load();
    if (err) return err;
    if (!g_own.key[0])
    {
        char k[SEC_CAP];
        Str p = {0};
        if (!random_bytes(g_own.k, 32) || !pair_make(g_own.sec, g_own.pub)) return "encryption is not available";
        base64url(g_own.k, 32, k);
        s_fmt(&p, ",\"k\":\"%s\",\"x\":\"%s\",\"p\":\"%s\",\"s\":\"0\"", k, g_own.sec, g_own.pub);
        int ok = file_make("key", p.p, g_own.key);
        s_free(&p);
        if (!ok) return "google file create failed";
    }
    if (!g_own.card[0] && !file_make("card", "", g_own.card)) return "google file create failed";
    if (!g_own.pc[0] && g_own.nfiles < MAX_FILES)
    {
        char p[64];
        OwnFile *f = &g_own.files[g_own.nfiles];
        sprintf(p, ",\"m\":\"%s\"", g_mid);
        if (!file_make("pc", p, g_own.pc)) return "google file create failed";
        lstrcpyA(f->id, g_own.pc);
        lstrcpyA(f->mid, g_mid);
        g_own.nfiles++;
    }
    if (!g_own.turn[0]) lstrcpyA(g_own.turn, "-");
    own_note();
    return NULL;
}

static void card_free(Card *c) { s_free(&c->plain); }

static int card_find(const Card *c, const char *id)
{
    for (int i = 0; i < c->ncrew; i++)
        if (strcmp(c->crew[i].id, id) == 0) return i;
    return -1;
}

static void card_remove(Card *c, int i)
{
    if (strcmp(c->next, c->crew[i].id) == 0) c->next[0] = 0;
    c->ncrew--;
    memmove(&c->crew[i], &c->crew[i + 1], sizeof(Crew) * (c->ncrew - i));
}

static void card_fill(Card *c)
{
    c->nfiles = 0;
    for (int i = 0; i < g_own.nfiles; i++) lstrcpyA(c->files[c->nfiles++], g_own.files[i].id);
    c->roster = !g_own.host[0];
    if (!c->roster) c->ncrew = c->next[0] = 0;
}

static void card_plain(const Card *c, Str *s)
{
    s_clear(s);
    s_cat(s, "{\"f\":[");
    for (int i = 0; i < c->nfiles; i++) s_fmt(s, "%s\"%s\"", i ? "," : "", c->files[i]);
    s_cat(s, "]");
    if (c->next[0]) s_fmt(s, ",\"n\":\"%s\"", c->next);
    if (c->roster)
    {
        s_cat(s, ",\"r\":[");
        for (int i = 0; i < c->ncrew; i++)
        {
            s_fmt(s, "%s{\"c\":\"%s\",\"p\":\"%s\",\"n\":", i ? "," : "", c->crew[i].id, c->crew[i].pub);
            s_json(s, c->crew[i].name);
            s_cat(s, "}");
        }
        s_cat(s, "]");
    }
    s_cat(s, "}");
}

static void card_take(Card *c, const char *plain)
{
    const char *e, *it = j_get_raw(plain, "f", &e);
    Str v = {0};
    while (it && c->nfiles < MAX_FILES && arr_next(&it, &e))
        if (j_str(e, &v) && id_ok(v.p)) lstrcpyA(c->files[c->nfiles++], v.p);
    take_id(plain, "n", c->next);
    it = j_get_raw(plain, "r", &e);
    c->roster = it != NULL;
    while (it && c->ncrew < MAX_CREW && arr_next(&it, &e))
    {
        Crew *m = &c->crew[c->ncrew];
        take_id(e, "c", m->id);
        take_pub(e, "p", m->pub);
        take_text(e, "n", m->name, sizeof m->name);
        if (m->id[0] && m->pub[0]) c->ncrew++;
    }
    s_free(&v);
}

static int wrap_open(const char *text, const char *hpub, const char *aad, const char *locked, Str *plain)
{
    Key kek, k;
    char mine[ID_CAP + 8];
    const char *e, *it = j_get_raw(text, "w", &e);
    Str v = {0}, raw = {0};
    int ok = 0;
    sprintf(mine, "key:%s", g_own.card);
    if (!it || !hpub[0] || !pair_key(g_own.sec, g_own.pub, hpub, kek)) return 0;
    while (!ok && arr_next(&it, &e))
    {
        if (!j_str(e, &v) || !unbox(kek, mine, v.p, &raw) || raw.n != 32) continue;
        memcpy(k, raw.p, 32);
        ok = unbox(k, aad, locked, plain);
    }
    if (ok) memcpy(g_own.k, k, 32);
    s_free(&v);
    s_free(&raw);
    return ok;
}

static int card_parse(const char *id, const Str *text, const char *hpub, Card *c)
{
    char aad[ID_CAP + 8];
    const char *e;
    Str locked = {0};
    memset(c, 0, sizeof *c);
    if (!text->n || text->p[0] != '{') return CARD_FAILED;
    if (j_get_raw(text->p, "end", &e)) return CARD_END;
    take_id(text->p, "to", c->to);
    take_pub(text->p, "p", c->to_pub);
    if (!j_get_str(text->p, "d", &locked)) { s_free(&locked); return CARD_FAILED; }
    sprintf(aad, "card:%s", id);
    int ok = unbox(g_own.k, aad, locked.p, &c->plain);
    if (!ok && hpub) ok = c->rekeyed = wrap_open(text->p, hpub, aad, locked.p, &c->plain);
    if (ok) card_take(c, c->plain.p);
    s_free(&locked);
    return ok ? CARD_OK : CARD_LOCKED;
}

static int card_get(const char *id, const char *hpub, Card *c)
{
    Str text = {0};
    memset(c, 0, sizeof *c);
    int st = public_read(id, &text), res = st == 200 ? card_parse(id, &text, hpub, c) : st == 404 ? CARD_LOST : CARD_FAILED;
    s_free(&text);
    return res;
}

static int wrap_add(Str *out, const char *card, const char *pub)
{
    Key kek;
    char aad[ID_CAP + 8];
    sprintf(aad, "key:%s", card);
    s_cat(out, out->p[out->n - 1] == '[' ? "\"" : ",\"");
    int ok = pair_key(g_own.sec, g_own.pub, pub, kek) && box(kek, aad, g_own.k, 32, out);
    s_cat(out, "\"");
    return ok;
}

static int card_put(Card *c)
{
    char aad[ID_CAP + 8];
    Str t = {0}, keep = {0};
    int ok = 1;
    card_fill(c);
    card_plain(c, &c->plain);
    lstrcpyA(c->to, g_own.host);
    lstrcpyA(c->to_pub, g_own.hpub);
    s_cat(&t, "{\"v\":1");
    if (g_own.host[0]) s_fmt(&t, ",\"to\":\"%s\",\"p\":\"%s\"", g_own.host, g_own.hpub);
    else
    {
        s_cat(&t, ",\"w\":[");
        ok = wrap_add(&t, g_own.card, g_own.pub);
        for (int i = 0; i < c->ncrew; i++) ok = wrap_add(&t, c->crew[i].id, c->crew[i].pub) && ok;
        s_cat(&t, "]");
    }
    s_cat(&t, ",\"d\":\"");
    sprintf(aad, "card:%s", g_own.card);
    ok = ok && box(g_own.k, aad, c->plain.p, (int)c->plain.n, &t);
    s_cat(&t, "\"}");
    ok = ok && file_put(g_own.card, t.p, g_own.md5);
    if (ok)
    {
        s_cat(&keep, g_own.md5);
        s_cat(&keep, "\t");
        s_cat(&keep, t.p);
        write_in(g_store, CARD_FILE, keep.p, keep.n);
    }
    s_free(&keep);
    s_free(&t);
    return ok;
}

static const char *card_mine(Card *c)
{
    Str text = {0}, old = {0};
    char *f[2];
    const char *err = NULL;
    memset(c, 0, sizeof *c);
    if (!g_own.md5[0] || strcmp(g_own.md5, EMPTY_MD5) == 0) return NULL;
    if (store_read(CARD_FILE, &old) && split(old.p, f, 2) == 2 && strcmp(f[0], g_own.md5) == 0) s_cat(&text, f[1]);
    else if (file_read(g_own.card, &text) != 200) err = "google file read failed";
    if (!err && card_parse(g_own.card, &text, g_own.pub, c) == CARD_OK && c->rekeyed && !key_save()) err = "google file write failed";
    if (err) card_free(c);
    s_free(&text);
    s_free(&old);
    return err;
}

static int card_stale(const Card *c)
{
    Str now = {0};
    Card want = *c;
    card_fill(&want);
    card_plain(&want, &now);
    int stale = !c->plain.n || strcmp(now.p, c->plain.p) != 0 || strcmp(c->to, g_own.host) != 0;
    s_free(&now);
    return stale;
}

static void reports_clear(void)
{
    for (int i = 0; i < g_nreports; i++) s_free(&g_reports[i].text);
    g_nreports = 0;
}

static Report *report_at(const char *file)
{
    for (int i = 0; i < g_nreports; i++)
        if (strcmp(g_reports[i].file, file) == 0) return &g_reports[i];
    g_reports = (Report *)realloc(g_reports, sizeof(Report) * (g_nreports + 1));
    Report *r = &g_reports[g_nreports++];
    memset(r, 0, sizeof *r);
    lstrcpynA(r->file, file, sizeof r->file);
    return r;
}

static void reports_keep(int keep)
{
    for (int i = 0; i < g_nreports; i++) g_reports[i].keep = keep;
}

static void crew_load(void)
{
    Str s = {0};
    reports_clear();
    if (store_read(CREW_FILE, &s))
        for (char *line = s.p, *next; line && *line; line = next)
        {
            char *f[6];
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            if (split(line, f, 6) != 6 || !id_ok(f[0])) continue;
            Report *r = report_at(f[0]);
            lstrcpynA(r->card, f[1], sizeof r->card);
            lstrcpynA(r->mid, f[2], sizeof r->mid);
            lstrcpynA(r->tag, f[3], sizeof r->tag);
            r->at = _atoi64(f[4]);
            s_cat(&r->text, f[5]);
        }
    reports_keep(1);
    s_free(&s);
}

static void crew_save(void)
{
    Str s = {0};
    for (int i = 0; i < g_nreports; i++)
    {
        Report *r = &g_reports[i];
        if (!r->text.n || !r->keep) continue;
        s_fmt(&s, "%s\t%s\t%s\t%s\t%I64d\t", r->file, r->card, r->mid, r->tag, r->at);
        s_cat(&s, r->text.p);
        s_cat(&s, "\n");
    }
    write_in(g_store, CREW_FILE, s.n ? s.p : "", s.n);
    s_free(&s);
}

static u64 payload_mark(const char *payload)
{
    Str s = {0}, v = {0};
    static const char *TEXTS[] = {"name", "device", "ver"};
    for (int i = 0; i < 3; i++)
        if (j_get_str(payload, TEXTS[i], &v)) { s_cat(&s, v.p); s_cat(&s, "|"); }
    const char *e, *a = j_get_raw(payload, "alloc", &e);
    s_fmt(&s, "%I64d|%.0f|%.2f|%.1f|%.2f|%.2f|%.2f|%.2f|%.0f", (i64)j_get_num(payload, "cycleEnd"), j_get_num(payload, "units"), j_get_num(payload, "pct"), j_get_num(payload, "weekly"), j_get_num(payload, "chat"), a ? strtod(a, NULL) : -1.0, j_get_num(payload, "dive"), j_get_num(payload, "sorted"), j_get_num(payload, "tickets"));
    static const char *LISTS[] = {"tints", "climb", "dives"};
    for (int i = 0; i < 3; i++)
        if ((a = j_get_raw(payload, LISTS[i], &e)) != NULL) s_add(&s, a, e - a);
    u64 h = fnv64(s.p, s.n);
    s_free(&s);
    s_free(&v);
    return h;
}

static void report_text(Report *r, const char *text)
{
    s_clear(&r->text);
    view_text(&r->text, text);
    r->at = (i64)j_get_num(text, "updated");
    take_text(text, "mid", r->mid, sizeof r->mid);
    if (!id_ok(r->mid)) r->mid[0] = 0;
}

static const char *report_mine(const char *payload, i64 now)
{
    char aad[ID_CAP + 8], tag[48];
    Report *r = report_at(g_own.pc);
    r->keep = 1;
    lstrcpyA(r->card, g_own.card);
    if (!payload && !r->text.n) return NULL;
    sprintf(tag, "%08x", (unsigned)fnv64((const char *)g_own.k, 32));
    if (strcmp(r->tag, tag) == 0 && (!payload || (now - r->at < UPLOAD_KEEP_MS && payload_mark(r->text.p) == payload_mark(payload)))) return NULL;
    Str t = {0}, text = {0};
    view_text(&text, payload ? payload : r->text.p);
    s_cat(&t, "{\"v\":1,\"d\":\"");
    sprintf(aad, "pc:%s", g_own.pc);
    int ok = box(g_own.k, aad, text.p, (int)text.n, &t);
    s_cat(&t, "\"}");
    ok = ok && file_put(g_own.pc, t.p, NULL);
    if (ok)
    {
        report_text(r, text.p);
        lstrcpyA(r->tag, tag);
    }
    s_free(&t);
    s_free(&text);
    return ok ? NULL : "google upload failed";
}

static int report_other(const char *file, const char *card, const char *md5)
{
    char aad[ID_CAP + 8];
    Str raw = {0}, locked = {0}, text = {0};
    Report *r = report_at(file);
    r->keep = 1;
    lstrcpyA(r->card, card);
    if (md5 && md5[0] && strcmp(r->tag, md5) == 0) return 1;
    int st = md5 ? file_read(file, &raw) : public_read(file, &raw);
    if (st == 404) r->keep = 0;
    sprintf(aad, "pc:%s", file);
    int ok = st == 200 && raw.n && raw.p[0] == '{' && j_get_str(raw.p, "d", &locked) && unbox(g_own.k, aad, locked.p, &text) && text.p[0] == '{';
    if (ok)
    {
        report_text(r, text.p);
        lstrcpynA(r->tag, md5 && md5[0] ? md5 : "-", sizeof r->tag);
    }
    s_free(&raw);
    s_free(&locked);
    s_free(&text);
    return ok || st == 404;
}

static void party_person(Str *s, const char *card, const char *name, int flags)
{
    const Report *best = NULL;
    Str v = {0};
    for (int i = 0; i < g_nreports; i++)
        if (g_reports[i].keep && g_reports[i].text.n && strcmp(g_reports[i].card, card) == 0 && (!best || g_reports[i].at > best->at)) best = &g_reports[i];
    s_fmt(s, "M\t%s\t%d\t", card, flags);
    view_text(s, best && j_get_str(best->text.p, "name", &v) ? v.p : name);
    s_cat(s, "\n");
    for (int i = 0; i < g_nreports; i++)
    {
        const Report *r = &g_reports[i];
        if (!r->keep || !r->text.n || strcmp(r->card, card) != 0 || !j_get_str(r->text.p, "device", &v)) continue;
        s_cat(s, "D\t");
        view_text(s, v.p);
        s_cat(s, "\t");
        if (j_get_str(r->text.p, "name", &v)) view_text(s, v.p);
        s_cat(s, "\n");
    }
    s_free(&v);
}

static void party_save(const Card *lead)
{
    Str s = {0};
    int mine = !g_own.host[0];
    s_fmt(&s, "F\t%d\t%s\n", mine, mine ? lead->next : "");
    if (!mine) party_person(&s, g_own.host, "", 1);
    party_person(&s, g_own.card, g_name, mine ? 3 : 2);
    for (int i = 0; i < lead->ncrew; i++)
        if (strcmp(lead->crew[i].id, g_own.card) != 0) party_person(&s, lead->crew[i].id, lead->crew[i].name, 0);
    write_in(g_store, PARTY_FILE, s.p, s.n);
    s_free(&s);
}

static int party_reset(void)
{
    if (!turn_new()) return 0;
    int ended = g_own.card_open ? file_put(g_own.card, "{\"v\":1,\"end\":1}", NULL) && file_props(g_own.card, "\"t\":\"old\"") : file_drop(g_own.card);
    if (!ended) return 0;
    for (int i = 0; i < g_own.nfiles; i++)
        if (g_own.files[i].open) file_open(g_own.files[i].id, 0);
    if (!random_bytes(g_own.k, 32) || !pair_make(g_own.sec, g_own.pub)) return 0;
    g_own.host[0] = g_own.hpub[0] = g_own.card[0] = g_own.md5[0] = 0;
    g_own.shared = g_own.card_open = 0;
    store_delete(CARD_FILE);
    store_delete(LOST_FILE);
    store_delete(PARTY_FILE);
    for (int i = 0; i < g_nreports; i++)
        if (strcmp(g_reports[i].file, g_own.pc) != 0) s_clear(&g_reports[i].text);
    own_note();
    return key_save();
}

static int host_lost(i64 now)
{
    Str s = {0};
    char t[32];
    i64 since = store_read(LOST_FILE, &s) ? _atoi64(s.p) : 0;
    s_free(&s);
    if (since) return now - since > DAY_MS;
    sprintf(t, "%I64d", now);
    write_in(g_store, LOST_FILE, t, strlen(t));
    return 0;
}

static int adopt(Card *lead)
{
    Crew old;
    memset(&old, 0, sizeof old);
    lstrcpyA(old.id, g_own.host);
    lstrcpyA(old.pub, g_own.hpub);
    card_remove(lead, card_find(lead, g_own.card));
    if (lead->ncrew < MAX_CREW) lead->crew[lead->ncrew++] = old;
    lead->next[0] = 0;
    g_own.host[0] = g_own.hpub[0] = 0;
    return card_put(lead) && key_save();
}

static int follow(Card *lead, i64 now)
{
    for (int i = 0; i < 4; i++)
    {
        int res = card_get(g_own.host, g_own.hpub, lead);
        if (res == CARD_LOST) return host_lost(now) ? FOLLOW_OUT : FOLLOW_WAIT;
        if (res == CARD_FAILED) return FOLLOW_WAIT;
        store_delete(LOST_FILE);
        if (res == CARD_END) return FOLLOW_OUT;
        if (lead->to[0] && lead->to_pub[0])
        {
            int me = strcmp(lead->to, g_own.card) == 0;
            lstrcpyA(g_own.host, me ? "" : lead->to);
            lstrcpyA(g_own.hpub, me ? "" : lead->to_pub);
            card_free(lead);
            if (!key_save() || me) return FOLLOW_WAIT;
            continue;
        }
        if (res == CARD_LOCKED || card_find(lead, g_own.card) < 0) return FOLLOW_OUT;
        if (lead->rekeyed && !key_save()) return FOLLOW_WAIT;
        if (strcmp(lead->next, g_own.card) == 0) return adopt(lead) ? FOLLOW_HOST : FOLLOW_WAIT;
        return FOLLOW_OK;
    }
    return FOLLOW_WAIT;
}

static void step_down(Card *mine)
{
    Card next;
    int at = card_find(mine, mine->next);
    if (at < 0) { mine->next[0] = 0; return; }
    if (card_get(mine->next, NULL, &next) == CARD_OK && next.roster && card_find(&next, g_own.card) >= 0)
    {
        lstrcpyA(g_own.host, mine->crew[at].id);
        lstrcpyA(g_own.hpub, mine->crew[at].pub);
        if (!key_save()) g_own.host[0] = g_own.hpub[0] = 0;
    }
    card_free(&next);
}

static int rekey(Card *mine) { return random_bytes(g_own.k, 32) && card_put(mine) && key_save(); }

static int kick(Card *mine, int at)
{
    if (!turn_new()) return 0;
    card_remove(mine, at);
    return rekey(mine);
}

static const char *party_open(void)
{
    int ok = 1;
    if (g_own.shared && !g_own.card_open) ok = g_own.card_open = file_open(g_own.card, 1);
    for (int i = 0; i < g_own.nfiles; i++)
    {
        OwnFile *f = &g_own.files[i];
        if (f->open == g_own.shared) continue;
        if (file_open(f->id, g_own.shared)) f->open = g_own.shared;
        else ok = 0;
    }
    return ok ? NULL : "google sharing change failed";
}

static const char *read_people(Card *lead, int hosting, int *sealed)
{
    int lost = 0, gone = 0;
    for (int i = 0; i < g_own.nfiles; i++)
        if (strcmp(g_own.files[i].id, g_own.pc) != 0 && !report_other(g_own.files[i].id, g_own.card, g_own.files[i].md5)) lost = 1;
    for (int i = 0; !hosting && i < lead->nfiles; i++)
        if (!report_other(lead->files[i], g_own.host, NULL)) lost = 1;
    for (int i = 0; i < lead->ncrew; i++)
    {
        Card c;
        char id[ID_CAP];
        lstrcpyA(id, lead->crew[i].id);
        if (strcmp(id, g_own.card) == 0) continue;
        int res = card_get(id, NULL, &c);
        if (res == CARD_END)
        {
            gone = 1;
            card_remove(lead, i--);
        }
        else if (res == CARD_OK)
        {
            for (int k = 0; k < c.nfiles; k++)
                if (!report_other(c.files[k], id, NULL)) lost = 1;
        }
        else
        {
            lost = 1;
            for (int k = 0; k < g_nreports; k++)
                if (strcmp(g_reports[k].card, id) == 0) g_reports[k].keep = 1;
        }
        card_free(&c);
    }
    *sealed = !hosting || !gone || rekey(lead);
    if (!*sealed) return "google file write failed";
    return lost ? "some usage could not be read" : NULL;
}

static const char *party_sync(const char *payload, i64 now)
{
    static const wchar_t *OLD[] = {L"room.tsv", L"joined.tsv", L"peers.tsv", L"code.tsv"};
    Card mine, lead;
    const char *err = google_access(), *part;
    int hosting = 1, sealed = 1;
    if (err || (err = own_ready())) return err;
    invite_expire();
    if ((err = card_mine(&mine))) return err;
    memset(&lead, 0, sizeof lead);
    if (!g_own.host[0] && mine.next[0]) step_down(&mine);
    if (g_own.host[0])
    {
        int res = follow(&lead, now);
        if (res == FOLLOW_WAIT || res == FOLLOW_OUT)
        {
            card_free(&mine);
            card_free(&lead);
            if (res == FOLLOW_WAIT) return "party leader could not be read";
            memset(&lead, 0, sizeof lead);
            if (!party_reset()) return "leaving the party failed";
            if ((err = own_ready()) || (err = card_mine(&mine))) return err;
        }
        else if (res == FOLLOW_HOST)
        {
            card_free(&mine);
            mine = lead;
            memset(&lead, 0, sizeof lead);
        }
        else hosting = 0;
    }
    reports_keep(0);
    if (card_stale(&mine) && !card_put(&mine)) err = "google file write failed";
    part = read_people(hosting ? &mine : &lead, hosting, &sealed);
    if (!err) err = part;
    if (!sealed)
    {
        card_free(&mine);
        card_free(&lead);
        return err;
    }
    if (hosting && g_own.shared && !mine.ncrew) { g_own.shared = 0; key_save(); }
    part = report_mine(payload, now);
    if (!err) err = part;
    part = party_open();
    if (!err) err = part;
    crew_save();
    party_save(hosting ? &mine : &lead);
    for (int i = 0; i < 4; i++) store_delete(OLD[i]);
    card_free(&mine);
    card_free(&lead);
    return err;
}

static HANDLE share_lock(void)
{
    HANDLE m = CreateMutexW(NULL, FALSE, L"Local\\EbbmarkShare");
    DWORD held = m ? WaitForSingleObject(m, 60000) : WAIT_FAILED;
    if (held == WAIT_OBJECT_0 || held == WAIT_ABANDONED) return m;
    if (m) CloseHandle(m);
    return NULL;
}

static void share_unlock(HANDLE m)
{
    ReleaseMutex(m);
    CloseHandle(m);
}

static const char *share_sync(const char *payload, i64 now)
{
    HANDLE m = share_lock();
    if (!m) return "sharing is busy";
    crew_load();
    const char *err = google_load() ? party_sync(payload, now) : "signed out of google";
    share_unlock(m);
    return err;
}

static int party_change(const char *op, const char *who)
{
    Card mine;
    if (own_ready() || card_mine(&mine)) return 0;
    int at = card_find(&mine, who), ok = 0;
    if (strcmp(op, "leave") == 0) ok = party_reset();
    else if (g_own.host[0]) ok = 0;
    else if (strcmp(op, "keep") == 0) { mine.next[0] = 0; ok = card_put(&mine); }
    else if (at >= 0 && strcmp(op, "give") == 0) { lstrcpyA(mine.next, who); ok = card_put(&mine); }
    else if (at >= 0 && strcmp(op, "kick") == 0) ok = kick(&mine, at);
    card_free(&mine);
    return ok;
}

static int share_main(const char *cmd)
{
    char op[12] = "", arg[ID_CAP] = "";
    sscanf(strstr(cmd, "--share ") + 8, "%11s %63s", op, arg);
    load_config();
    if (!g_account[0] || g_fixed) return SHARE_FAILED;
    if (!google_load() || google_access()) return g_google.dead || !g_google.refresh[0] ? SHARE_SIGN_IN : SHARE_FAILED;
    HANDLE m = share_lock();
    if (!m) return SHARE_FAILED;
    crew_load();
    party_sync(NULL, now_ms());
    int ok = party_change(op, arg);
    if (ok) party_sync(NULL, now_ms());
    share_unlock(m);
    log_to(L"google.log", ok ? op : "sharing failed");
    if (ok) ask_refresh();
    return ok ? SHARE_DONE : SHARE_FAILED;
}

static void parties_clear(void)
{
    static const wchar_t *FILES[] = {PARTY_FILE, CREW_FILE, OWN_FILE, CARD_FILE, LOST_FILE};
    wchar_t pattern[PATH_CAP], dir[PATH_CAP], path[PATH_CAP];
    WIN32_FIND_DATAW fd;
    wpath(pattern, g_data, L"*");
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || lstrlenW(fd.cFileName) != 16) continue;
        wpath(dir, g_data, fd.cFileName);
        for (int i = 0; i < 5; i++)
        {
            wpath(path, dir, FILES[i]);
            DeleteFileW(path);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int files_drop(const char *path, const char *mid)
{
    Str out = {0}, id = {0}, name = {0};
    const char *e, *fe;
    int clean = drive("GET", path, NULL, &out) == 200;
    if (clean)
    {
        const char *it = j_get_raw(out.p, "files", &fe);
        while (it && arr_next(&it, &e))
        {
            const char *dash = j_get_str(e, "name", &name) ? strrchr(name.p, '-') : NULL;
            if (mid && (!dash || strcmp(dash + 1, mid) != 0)) continue;
            if (j_get_str(e, "id", &id) && id_ok(id.p) && !file_drop(id.p)) clean = 0;
        }
    }
    s_free(&out);
    s_free(&id);
    s_free(&name);
    return clean;
}

static int google_wipe(void)
{
    char q[120];
    Str path = {0};
    int old = g_google.old;
    if (old) g_google.dead = 0;
    if (google_access()) return 0;
    if (old) return files_drop("/drive/v3/files?spaces=appDataFolder&pageSize=1000&fields=files(id,name)", g_mid);
    sprintf(q, "appProperties has { key='m' and value='%s' } and trashed=false", g_mid);
    s_cat(&path, "/drive/v3/files?pageSize=200&spaces=drive&fields=files(id,name)");
    form_field(&path, "q", q);
    int clean = files_drop(path.p, NULL);
    s_free(&path);
    return clean;
}

static int google_forget(void)
{
    int clean = google_wipe();
    if (!clean) log_to(L"google.log", "could not delete this PC's files in google drive");
    return clean;
}
