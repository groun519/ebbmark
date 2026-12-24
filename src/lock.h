typedef LONG(WINAPI *BCryptGenerateKeyPair_t)(void *, void **, ULONG, ULONG);
typedef LONG(WINAPI *BCryptFinalizeKeyPair_t)(void *, ULONG);
typedef LONG(WINAPI *BCryptExportKey_t)(void *, void *, LPCWSTR, PUCHAR, ULONG, ULONG *, ULONG);
typedef LONG(WINAPI *BCryptSecretAgreement_t)(void *, void *, void **, ULONG);
typedef LONG(WINAPI *BCryptDeriveKey_t)(void *, LPCWSTR, void *, PUCHAR, ULONG, ULONG *, ULONG);
typedef LONG(WINAPI *BCryptSetProperty_t)(void *, LPCWSTR, PUCHAR, ULONG, ULONG);
typedef LONG(WINAPI *BCryptGenerateSymmetricKey_t)(void *, void **, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef LONG(WINAPI *BCryptCrypt_t)(void *, PUCHAR, ULONG, void *, PUCHAR, ULONG, PUCHAR, ULONG, ULONG *, ULONG);
typedef LONG(WINAPI *BCryptDestroy_t)(void *);

#define LOCK_FUNCS(X) \
    X(BCryptOpenAlgorithmProvider) X(BCryptCreateHash) X(BCryptHashData) X(BCryptFinishHash) X(BCryptGetProperty) \
    X(BCryptImportKeyPair) X(BCryptGenRandom) X(BCryptGenerateKeyPair) X(BCryptFinalizeKeyPair) X(BCryptExportKey) \
    X(BCryptSecretAgreement) X(BCryptDeriveKey) X(BCryptSetProperty) X(BCryptGenerateSymmetricKey)

#define NONCE_N 12
#define TAG_N 16
#define PUB_CAP 90
#define SEC_CAP 48

typedef unsigned char Key[32];
typedef struct { ULONG cb, ver; PUCHAR nonce; ULONG nonce_n; PUCHAR aad; ULONG aad_n; PUCHAR tag; ULONG tag_n; PUCHAR mac; ULONG mac_n, aad_all; ULONGLONG data_n; ULONG flags; } AuthInfo;
typedef struct { ULONG magic, cb; unsigned char xy[64], d[32]; } EcBlob;
typedef struct { ULONG cb, type; void *p; } KdfItem;
typedef struct { ULONG ver, n; KdfItem *items; } KdfList;

#define LOCK_DECL(n) static n##_t p_##n;
LOCK_FUNCS(LOCK_DECL)
static BCryptCrypt_t p_BCryptEncrypt, p_BCryptDecrypt;
static BCryptDestroy_t p_BCryptDestroyKey, p_BCryptDestroySecret, p_BCryptDestroyHash;
static void *g_sha, *g_aes, *g_ecdh;

static int lock_load(void)
{
    static int state;
    if (state) return state > 0;
    state = -1;
    HMODULE m = LoadLibraryW(L"bcrypt.dll");
    if (!m) return 0;
#define LOCK_LOAD(n) if (!(p_##n = (n##_t)GetProcAddress(m, #n))) return 0;
    LOCK_FUNCS(LOCK_LOAD)
    p_BCryptEncrypt = (BCryptCrypt_t)GetProcAddress(m, "BCryptEncrypt");
    p_BCryptDecrypt = (BCryptCrypt_t)GetProcAddress(m, "BCryptDecrypt");
    p_BCryptDestroyKey = (BCryptDestroy_t)GetProcAddress(m, "BCryptDestroyKey");
    p_BCryptDestroySecret = (BCryptDestroy_t)GetProcAddress(m, "BCryptDestroySecret");
    p_BCryptDestroyHash = (BCryptDestroy_t)GetProcAddress(m, "BCryptDestroyHash");
    if (!p_BCryptEncrypt || !p_BCryptDecrypt || !p_BCryptDestroyKey || !p_BCryptDestroySecret || !p_BCryptDestroyHash) return 0;
    if (p_BCryptOpenAlgorithmProvider(&g_sha, L"SHA256", NULL, 0) || p_BCryptOpenAlgorithmProvider(&g_aes, L"AES", NULL, 0) || p_BCryptOpenAlgorithmProvider(&g_ecdh, L"ECDH_P256", NULL, 0)) return 0;
    if (p_BCryptSetProperty(g_aes, L"ChainingMode", (PUCHAR)L"ChainingModeGCM", sizeof L"ChainingModeGCM", 0)) return 0;
    state = 1;
    return 1;
}

static int random_bytes(unsigned char *out, int n) { return lock_load() && !p_BCryptGenRandom(NULL, out, n, 2); }

static int sha256(const char *data, size_t n, unsigned char *hash)
{
    void *h = NULL;
    ULONG cb = 0, got = 0;
    if (!lock_load() || p_BCryptGetProperty(g_sha, L"ObjectLength", (PUCHAR)&cb, sizeof cb, &got, 0)) return 0;
    unsigned char *obj = (unsigned char *)malloc(cb);
    int ok = !p_BCryptCreateHash(g_sha, &h, obj, cb, NULL, 0, 0) && !p_BCryptHashData(h, (PUCHAR)data, (ULONG)n, 0) && !p_BCryptFinishHash(h, hash, 32, 0);
    if (h) p_BCryptDestroyHash(h);
    free(obj);
    return ok;
}

static void base64url(const unsigned char *b, int n, char *out)
{
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    unsigned v = 0;
    int bits = 0;
    for (int i = 0; i < n; i++)
        for (v = v << 8 | b[i], bits += 8; bits >= 6; bits -= 6) *out++ = T[v >> (bits - 6) & 63];
    if (bits) *out++ = T[v << (6 - bits) & 63];
    *out = 0;
}

static int unbase64(const char *s, unsigned char *out, int cap)
{
    unsigned v = 0;
    int bits = 0, n = 0;
    for (; *s; s++)
    {
        int c = *s, d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
        if (d < 0) return -1;
        v = v << 6 | (unsigned)d;
        bits += 6;
        if (bits < 8) continue;
        bits -= 8;
        if (n == cap) return -1;
        out[n++] = (unsigned char)(v >> bits);
    }
    return n;
}

static int gcm(int enc, const unsigned char *key, const char *aad, unsigned char *nonce, unsigned char *tag, const unsigned char *in, int n, unsigned char *out)
{
    AuthInfo a;
    void *k = NULL;
    ULONG cb = 0, got = 0;
    if (!lock_load() || p_BCryptGetProperty(g_aes, L"ObjectLength", (PUCHAR)&cb, sizeof cb, &got, 0)) return 0;
    unsigned char *obj = (unsigned char *)malloc(cb);
    memset(&a, 0, sizeof a);
    a.cb = sizeof a;
    a.ver = 1;
    a.nonce = nonce;
    a.nonce_n = NONCE_N;
    a.aad = (PUCHAR)aad;
    a.aad_n = (ULONG)strlen(aad);
    a.tag = tag;
    a.tag_n = TAG_N;
    int ok = !p_BCryptGenerateSymmetricKey(g_aes, &k, obj, cb, (PUCHAR)key, 32, 0) &&
             !(enc ? p_BCryptEncrypt : p_BCryptDecrypt)(k, (PUCHAR)in, n, &a, NULL, 0, out, n, &got, 0) && (int)got == n;
    if (k) p_BCryptDestroyKey(k);
    free(obj);
    return ok;
}

static int box(const unsigned char *key, const char *aad, const void *data, int n, Str *out)
{
    unsigned char *raw = (unsigned char *)malloc(NONCE_N + n + TAG_N);
    char *text = (char *)malloc((NONCE_N + n + TAG_N) * 4 / 3 + 4);
    int ok = random_bytes(raw, NONCE_N) && gcm(1, key, aad, raw, raw + NONCE_N + n, (const unsigned char *)data, n, raw + NONCE_N);
    if (ok) { base64url(raw, NONCE_N + n + TAG_N, text); s_cat(out, text); }
    free(raw);
    free(text);
    return ok;
}

static int unbox(const unsigned char *key, const char *aad, const char *text, Str *out)
{
    int cap = (int)strlen(text), n;
    unsigned char *raw = (unsigned char *)malloc(cap + 1), *plain = (unsigned char *)malloc(cap + 1);
    n = unbase64(text, raw, cap) - NONCE_N - TAG_N;
    int ok = n > 0 && gcm(0, key, aad, raw, raw + NONCE_N + n, raw + NONCE_N, n, plain);
    s_clear(out);
    if (ok) s_add(out, (char *)plain, n);
    free(raw);
    free(plain);
    return ok;
}

static int pair_make(char *sec, char *pub)
{
    EcBlob b;
    void *k = NULL;
    ULONG got = 0;
    int ok = lock_load() && !p_BCryptGenerateKeyPair(g_ecdh, &k, 256, 0) && !p_BCryptFinalizeKeyPair(k, 0) && !p_BCryptExportKey(k, NULL, L"ECCPRIVATEBLOB", (PUCHAR)&b, sizeof b, &got, 0) && got == sizeof b;
    if (ok) { base64url(b.d, 32, sec); base64url(b.xy, 64, pub); }
    if (k) p_BCryptDestroyKey(k);
    return ok;
}

static int pair_key(const char *sec, const char *pub, const char *peer, unsigned char *out)
{
    EcBlob mine = {0x324B4345, 32, {0}, {0}}, other = {0x314B4345, 32, {0}, {0}};
    void *a = NULL, *b = NULL, *s = NULL;
    ULONG got = 0;
    KdfItem item = {sizeof L"SHA256", 0, (void *)L"SHA256"};
    KdfList list = {0, 1, &item};
    int ok = lock_load() && unbase64(sec, mine.d, 32) == 32 && unbase64(pub, mine.xy, 64) == 64 && unbase64(peer, other.xy, 64) == 64 &&
             !p_BCryptImportKeyPair(g_ecdh, NULL, L"ECCPRIVATEBLOB", &a, (PUCHAR)&mine, sizeof mine, 0) &&
             !p_BCryptImportKeyPair(g_ecdh, NULL, L"ECCPUBLICBLOB", &b, (PUCHAR)&other, sizeof other - 32, 0) &&
             !p_BCryptSecretAgreement(a, b, &s, 0) && !p_BCryptDeriveKey(s, L"HASH", &list, out, 32, &got, 0) && got == 32;
    if (s) p_BCryptDestroySecret(s);
    if (a) p_BCryptDestroyKey(a);
    if (b) p_BCryptDestroyKey(b);
    return ok;
}
