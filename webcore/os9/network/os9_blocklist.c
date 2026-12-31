/* Chromilla AuBL Ad & Tracker Blocker (Milla AuBL v1 binary format + built-in list).
 * Uses identical 48-bit FNV-1a-64 + MurmurHash3 finalizer hashing as Milla's blocklist.c. */
#include "os9_blocklist.h"

#include <sys/mman.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AUBL_HEADER_BYTES 88u
#define AUBL_HASH_BYTES   6u
#define AUBL_MAX_LISTS    8

typedef struct AublList {
    uint8_t *raw;
    size_t raw_len;
    const uint8_t *blocks;
    uint32_t block_count;
    const uint8_t *allows;
    uint32_t allow_count;
    char title[64];
} AublList;

/* Compact built-in ad/tracker list (cuts ~70%+ of heavy JS/ad requests on Mac OS 9
 * even before the user drops in a full EasyList/HaGeZi .aubl file). */
static const char *const kBuiltinBlockedDomains[] = {
    "2mdn.net",
    "adclick.g.doubleclick.net",
    "adnxs.com",
    "ads-twitter.com",
    "ads.linkedin.com",
    "ads.pinterest.com",
    "ads.pubmatic.com",
    "ads.reddit.com",
    "ads.yahoo.com",
    "ads.youtube.com",
    "adservice.google.com",
    "adsrvr.org",
    "adsystem.com",
    "amazon-adsystem.com",
    "amplitude.com",
    "analytics.google.com",
    "analytics.tiktok.com",
    "app-measurement.com",
    "bat.bing.com",
    "bounceexchange.com",
    "branch.io",
    "bugsnag.com",
    "casalemedia.com",
    "chartbeat.com",
    "chartbeat.net",
    "clarity.ms",
    "connect.facebook.net",
    "criteo.com",
    "criteo.net",
    "demdex.net",
    "doubleclick.net",
    "doubleverify.com",
    "facebook.net",
    "fullstory.com",
    "google-analytics.com",
    "googleadservices.com",
    "googlesyndication.com",
    "googletagmanager.com",
    "googletagservices.com",
    "hotjar.com",
    "hotjar.io",
    "imrworldwide.com",
    "indexww.com",
    "krxd.net",
    "lijit.com",
    "logrocket.io",
    "mathtag.com",
    "media.net",
    "mixpanel.com",
    "moatads.com",
    "newrelic.com",
    "nr-data.net",
    "omtrdc.net",
    "openx.net",
    "optimizely.com",
    "outbrain.com",
    "pagead2.googlesyndication.com",
    "pendo.io",
    "permutive.com",
    "pixel.facebook.com",
    "pixel.wp.com",
    "pubmatic.com",
    "quantcount.com",
    "quantserve.com",
    "rubiconproject.com",
    "sb.scorecardresearch.com",
    "scorecardresearch.com",
    "segment.com",
    "segment.io",
    "sentry.io",
    "sharethrough.com",
    "smartadserver.com",
    "snap.licdn.com",
    "spotxchange.com",
    "static.ads-twitter.com",
    "stats.g.doubleclick.net",
    "taboola.com",
    "tapad.com",
    "teads.tv",
    "tiqcdn.com",
    "trc.taboola.com",
    "turn.com",
    "yieldmo.com",
    "zedo.com"
};

#define kBuiltinCount (sizeof(kBuiltinBlockedDomains) / sizeof(kBuiltinBlockedDomains[0]))

static uint8_t g_builtin_hashes[kBuiltinCount * AUBL_HASH_BYTES];
static int g_inited = 0;
static int g_enabled = 1;
static uint32_t g_checked = 0;
static uint32_t g_blocked = 0;
static AublList g_lists[AUBL_MAX_LISTS];
static uint32_t g_list_count = 0;

/* Identical to Milla's au_block_hash() */
static uint64_t aubl_hash(const char *s, size_t n)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < n; ++i) {
        h ^= (uint8_t)s[i];
        h *= 0x100000001b3ULL;
    }
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return h >> 16;
}

static void put_hash6(uint8_t *p, uint64_t h)
{
    p[0] = (uint8_t)(h >> 40);
    p[1] = (uint8_t)(h >> 32);
    p[2] = (uint8_t)(h >> 24);
    p[3] = (uint8_t)(h >> 16);
    p[4] = (uint8_t)(h >> 8);
    p[5] = (uint8_t)h;
}

static uint32_t rd32_be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t fnv32_bytes(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static int cmp_hash6(const void *a, const void *b)
{
    return memcmp(a, b, AUBL_HASH_BYTES);
}

static int find_hash6(const uint8_t *entries, uint32_t count, const uint8_t key[AUBL_HASH_BYTES])
{
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        int c = memcmp(entries + (size_t)mid * AUBL_HASH_BYTES, key, AUBL_HASH_BYTES);
        if (c == 0) return 1;
        if (c < 0) lo = mid + 1u;
        else hi = mid;
    }
    return 0;
}

static size_t norm_host(const char *host, char out[256])
{
    if (!host) return 0;
    size_t n = strlen(host);
    while (n > 0 && host[n - 1] == '.') --n;
    if (n == 0 || n >= 255) return 0;
    for (size_t i = 0; i < n; ++i)
        out[i] = (char)tolower((unsigned char)host[i]);
    out[n] = '\0';
    return n;
}

/* Simple eTLD+1 approximation for first-party check (handles standard TLDs & common co.uk/com.au) */
static const char *approx_site(const char *host, size_t len)
{
    const char *last_dot = NULL;
    const char *prev_dot = NULL;
    const char *prev2_dot = NULL;
    for (size_t i = 0; i < len; ++i) {
        if (host[i] == '.') {
            prev2_dot = prev_dot;
            prev_dot = last_dot;
            last_dot = host + i;
        }
    }
    if (!last_dot) return host;
    if (!prev_dot) return host;
    size_t tld_len = len - (size_t)(last_dot + 1 - host);
    size_t sld_len = (size_t)(last_dot - (prev_dot + 1));
    if (tld_len == 2 && sld_len <= 3 && prev2_dot)
        return prev2_dot + 1;
    return prev_dot + 1;
}

void os9_blocklist_init(void)
{
    if (g_inited) return;
    g_inited = 1;

    for (size_t i = 0; i < kBuiltinCount; ++i) {
        uint64_t h = aubl_hash(kBuiltinBlockedDomains[i], strlen(kBuiltinBlockedDomains[i]));
        put_hash6(g_builtin_hashes + i * AUBL_HASH_BYTES, h);
    }
    qsort(g_builtin_hashes, kBuiltinCount, AUBL_HASH_BYTES, cmp_hash6);

    /* Auto-load optional Milla AuBL lists placed alongside Chromilla */
    static const char *const kAutoFiles[] = {
        "blocklist.aubl",
        ":blocklist.aubl",
        "ads.aubl",
        ":ads.aubl",
        "easylist.aubl",
        ":easylist.aubl",
        NULL
    };
    for (int i = 0; kAutoFiles[i]; ++i) {
        os9_blocklist_load_aubl_file(kAutoFiles[i]);
    }
}

int os9_blocklist_load_aubl_file(const char *path)
{
    if (!path || g_list_count >= AUBL_MAX_LISTS) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < (long)AUBL_HEADER_BYTES || sz > 32L * 1024L * 1024L) {
        fclose(f);
        return -2;
    }

    uint8_t *buf = (uint8_t *)mmap(NULL, (size_t)sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (buf == MAP_FAILED) {
        fclose(f);
        return -3;
    }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        munmap(buf, (size_t)sz);
        return -4;
    }

    /* Validate AuBL v1 header */
    uint16_t ver = (uint16_t)((buf[4] << 8) | buf[5]);
    uint16_t hbytes = (uint16_t)((buf[6] << 8) | buf[7]);
    uint32_t nblocks = rd32_be(buf + 8);
    uint32_t nallows = rd32_be(buf + 12);
    uint32_t crc = rd32_be(buf + 16);
    size_t expected = AUBL_HEADER_BYTES + (size_t)(nblocks + nallows) * AUBL_HASH_BYTES;
    if (memcmp(buf, "AuBL", 4) != 0 || ver != 1 || hbytes != AUBL_HASH_BYTES ||
        expected != got || fnv32_bytes(buf + AUBL_HEADER_BYTES, got - AUBL_HEADER_BYTES) != crc) {
        munmap(buf, got);
        return -5;
    }

    AublList *lst = &g_lists[g_list_count++];
    lst->raw = buf;
    lst->raw_len = got;
    lst->blocks = buf + AUBL_HEADER_BYTES;
    lst->block_count = nblocks;
    lst->allows = lst->blocks + (size_t)nblocks * AUBL_HASH_BYTES;
    lst->allow_count = nallows;
    memcpy(lst->title, buf + 24, 63);
    lst->title[63] = '\0';
    return 0;
}

void os9_blocklist_shutdown(void)
{
    for (uint32_t i = 0; i < g_list_count; ++i) {
        if (g_lists[i].raw && g_lists[i].raw_len > 0) {
            munmap(g_lists[i].raw, g_lists[i].raw_len);
            g_lists[i].raw = NULL;
            g_lists[i].raw_len = 0;
        }
    }
    g_list_count = 0;
    g_inited = 0;
}

void os9_blocklist_set_enabled(int enabled)
{
    g_enabled = enabled ? 1 : 0;
}

int os9_blocklist_is_enabled(void)
{
    return g_enabled;
}

int os9_blocklist_should_block(const char *target_host, const char *page_host, int is_main_frame)
{
    if (!g_inited)
        os9_blocklist_init();
    if (!g_enabled || is_main_frame || !target_host || !target_host[0])
        return 0;

    char th[256];
    size_t tlen = norm_host(target_host, th);
    if (tlen < 3) return 0;

    g_checked++;

    /* Never block first-party requests (same registrable domain as the page). */
    if (page_host && page_host[0]) {
        char ph[256];
        size_t plen = norm_host(page_host, ph);
        if (plen >= 3) {
            const char *ts = approx_site(th, tlen);
            const char *ps = approx_site(ph, plen);
            if (strcmp(ts, ps) == 0)
                return 0;
        }
    }

    /* Check target host and each parent domain up to registrable domain */
    const char *p = th;
    for (int depth = 0; depth < 8 && p && *p; ++depth) {
        size_t rem = strlen(p);
        if (!strchr(p, '.'))
            break; /* never match bare TLD */
        uint8_t key[AUBL_HASH_BYTES];
        put_hash6(key, aubl_hash(p, rem));

        /* Check custom AuBL allow lists first */
        for (uint32_t i = 0; i < g_list_count; ++i) {
            if (g_lists[i].allow_count > 0 && find_hash6(g_lists[i].allows, g_lists[i].allow_count, key))
                return 0;
        }
        /* Check built-in list */
        if (find_hash6(g_builtin_hashes, (uint32_t)kBuiltinCount, key)) {
            g_blocked++;
            return 1;
        }
        /* Check custom AuBL block lists */
        for (uint32_t i = 0; i < g_list_count; ++i) {
            if (g_lists[i].block_count > 0 && find_hash6(g_lists[i].blocks, g_lists[i].block_count, key)) {
                g_blocked++;
                return 1;
            }
        }
        const char *dot = strchr(p, '.');
        if (!dot) break;
        p = dot + 1;
    }
    return 0;
}

void os9_blocklist_get_stats(Os9BlocklistStats *out)
{
    if (!out) return;
    if (!g_inited) os9_blocklist_init();
    uint32_t total = (uint32_t)kBuiltinCount;
    for (uint32_t i = 0; i < g_list_count; ++i)
        total += g_lists[i].block_count;
    out->enabled = (uint32_t)g_enabled;
    out->checked = g_checked;
    out->blocked = g_blocked;
    out->custom_lists = g_list_count;
    out->total_entries = total;
}
