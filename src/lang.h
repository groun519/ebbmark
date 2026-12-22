#define TR(ko, en) (g_lang ? en : ko)

static int g_lang;

static void lang_load(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    char *f[12];
    g_lang = PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_KOREAN;
    wpath(path, g_data, L"ui.tsv");
    if (read_file(path, &s) && s.n && split(s.p, f, 12) == 12) g_lang = atoi(f[11]) == 1;
    s_free(&s);
}
