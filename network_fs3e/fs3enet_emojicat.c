/*
 * FriendSh3ep - custom emoji catalog of one Mastodon server.
 * See fs3enet_emojicat.h for the format and the reasoning behind it.
 */

#include "fs3enet_emojicat.h"
#include "fs3enet_cache.h"
#include "cjson/cJSON.h"

#include <dos/dos.h>
#include <proto/dos.h>
#include <exec/memory.h>
#include <proto/exec.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define NCLASS FS3EEMOJICAT_NCLASS

/* -------------------------------------------------------------------------
 * Character order (see ORDER in the header)
 * ---------------------------------------------------------------------- */

static UBYTE EmojiCat_Class(UBYTE c)
{
    if (c >= 'a' && c <= 'z') return (UBYTE)(13 + (c - 'a'));
    if (c >= 'A' && c <= 'Z') return (UBYTE)(13 + (c - 'A'));
    if (c >= '0' && c <= '9') return (UBYTE)(2 + (c - '0'));
    if (c == '_') return 12;
    return 1;
}

/* Sort rank of character i of s (len bytes): class, then the raw byte for
 * "other" bytes. 0 past the end, which sorts before everything. */
static UWORD EmojiCat_Rank(const UBYTE *s, ULONG len, ULONG i)
{
    UBYTE c, k;

    if (i >= len) return 0;
    c = s[i];
    k = EmojiCat_Class(c);
    return (UWORD)((k << 8) | (k == 1 ? c : 0));
}

/* Compares the first `limit` characters of a and b by rank. */
static int EmojiCat_CmpFold(const UBYTE *a, ULONG alen, const UBYTE *b, ULONG blen,
                            ULONG limit)
{
    ULONG i;

    for (i = 0; i < limit; i++) {
        UWORD ra = EmojiCat_Rank(a, alen, i);
        UWORD rb = EmojiCat_Rank(b, blen, i);
        if (ra != rb) return (ra < rb) ? -1 : 1;
        if (ra == 0) break;  /* both ended */
    }
    return 0;
}

static ULONG EmojiCat_Pair(const UBYTE *s, ULONG len)
{
    ULONG c0 = len > 0 ? EmojiCat_Class(s[0]) : 0;
    ULONG c1 = len > 1 ? EmojiCat_Class(s[1]) : 0;
    return c0 * NCLASS + c1;
}

static UBYTE EmojiCat_Lower(UBYTE c)
{
    return (c >= 'A' && c <= 'Z') ? (UBYTE)(c + ('a' - 'A')) : c;
}

/* -------------------------------------------------------------------------
 * Building
 * ---------------------------------------------------------------------- */

typedef struct EmojiCatTmp {
    const char *name;
    const char *url;
    const char *cat;
    ULONG       urlHash;
    UWORD       catIdx;
    UBYTE       nameLen;
    UBYTE       flags;
} EmojiCatTmp;

static int EmojiCat_TmpCompare(const void *pa, const void *pb)
{
    const EmojiCatTmp *a = (const EmojiCatTmp *)pa;
    const EmojiCatTmp *b = (const EmojiCatTmp *)pb;
    int r = EmojiCat_CmpFold((const UBYTE *)a->name, a->nameLen,
                             (const UBYTE *)b->name, b->nameLen, 0xFFFFFFFFUL);
    if (r) return r;
    return strcmp(a->name, b->name);
}

static int EmojiCat_StrPtrCompare(const void *pa, const void *pb)
{
    return strcmp(*(const char *const *)pa, *(const char *const *)pb);
}

static const char *EmojiCat_JsonString(const cJSON *obj, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (item && cJSON_IsString(item) && item->valuestring) return item->valuestring;
    return NULL;
}

static ULONG EmojiCat_Align4(ULONG v) { return (v + 3UL) & ~3UL; }

ULONG FS3EEmojiCat_Now(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return (ULONG)ds.ds_Days * 86400UL + (ULONG)ds.ds_Minute * 60UL
         + (ULONG)ds.ds_Tick / TICKS_PER_SECOND;
}

FS3EEmojiCat *FS3EEmojiCat_Build(const struct cJSON *json, const char *serverBaseUrl)
{
    const cJSON         *item;
    EmojiCatTmp         *tmp = NULL;
    const char         **cats = NULL;
    ULONG                n = 0, count = 0, catCount = 0, permCount = 0;
    ULONG                i, j, k;
    ULONG                lcp = 0;
    ULONG                poolSize, totalSize;
    ULONG                entriesOff, prefix2Off, catStartOff, catNameOffOff, catPermOff, poolOff;
    FS3EEmojiCat        *cat = NULL;
    FS3EEmojiCatEntry   *entries;
    UWORD               *prefix2, *catPerm;
    ULONG               *catStart, *catNameOff;
    char                *pool, *pp;

    if (!json || !cJSON_IsArray(json)) return NULL;
    if (!serverBaseUrl) serverBaseUrl = "";

    n = (ULONG)cJSON_GetArraySize(json);
    if (n > FS3EEMOJICAT_MAX_ENTRIES) n = FS3EEMOJICAT_MAX_ENTRIES;

    /* AllocVec(0) is not a thing: keep at least one slot. */
    tmp  = (EmojiCatTmp *)AllocVec((n ? n : 1) * sizeof(EmojiCatTmp), MEMF_ANY);
    cats = (const char **)AllocVec((n ? n : 1) * sizeof(char *), MEMF_ANY);
    if (!tmp || !cats) goto done;

    /* 1. Collect the usable entries (pointers into the cJSON strings). */
    cJSON_ArrayForEach(item, json) {
        const char  *name, *url, *c;
        const cJSON *vis;
        ULONG        len;

        if (count >= n) break;
        if (!cJSON_IsObject(item)) continue;

        name = EmojiCat_JsonString(item, "shortcode");
        url  = EmojiCat_JsonString(item, "static_url");
        if (!url || !url[0]) url = EmojiCat_JsonString(item, "url");
        if (!name || !name[0] || !url || !url[0]) continue;
        len = strlen(name);
        if (len > FS3EEMOJICAT_MAX_NAMELEN) continue;

        c = EmojiCat_JsonString(item, "category");
        vis = cJSON_GetObjectItemCaseSensitive(item, "visible_in_picker");

        tmp[count].name    = name;
        tmp[count].url     = url;
        tmp[count].cat     = c ? c : "";
        tmp[count].nameLen = (UBYTE)len;
        /* Missing visible_in_picker = visible (older servers). */
        tmp[count].flags   = (vis && cJSON_IsFalse(vis)) ? 0 : FS3EEMOJI_F_VISIBLE;
        tmp[count].urlHash = FS3ECache_HashUrl(url);
        tmp[count].catIdx  = 0;
        count++;
    }

    /* 2. Sort; drop exact duplicates (now adjacent), keeping the first. */
    if (count > 1) qsort(tmp, count, sizeof(EmojiCatTmp), EmojiCat_TmpCompare);
    for (i = 0, j = 0; i < count; i++) {
        if (j > 0 && strcmp(tmp[j - 1].name, tmp[i].name) == 0) continue;
        if (j != i) tmp[j] = tmp[i];
        j++;
    }
    count = j;

    /* 3. Unique category names, sorted ("" comes first). */
    for (i = 0; i < count; i++) cats[i] = tmp[i].cat;
    if (count > 1) qsort(cats, count, sizeof(char *), EmojiCat_StrPtrCompare);
    for (i = 0, j = 0; i < count; i++) {
        if (j > 0 && strcmp(cats[j - 1], cats[i]) == 0) continue;
        cats[j++] = cats[i];
    }
    catCount = j;
    for (i = 0; i < count; i++) {
        const char **hit = (const char **)bsearch(&tmp[i].cat, cats, catCount,
                                                  sizeof(char *), EmojiCat_StrPtrCompare);
        tmp[i].catIdx = (UWORD)(hit ? (hit - cats) : 0);
        if (tmp[i].flags & FS3EEMOJI_F_VISIBLE) permCount++;
    }

    /* 4. Shared URL prefix, cut back to its last '/'. */
    if (count > 0) {
        lcp = strlen(tmp[0].url);
        for (i = 1; i < count && lcp > 0; i++) {
            const char *u = tmp[i].url;
            for (k = 0; k < lcp && u[k] == tmp[0].url[k]; k++) ;
            lcp = k;
        }
        while (lcp > 0 && tmp[0].url[lcp - 1] != '/') lcp--;
    }

    /* 5. Sizes and offsets. */
    poolSize = strlen(serverBaseUrl) + 1 + lcp + 1;
    for (i = 0; i < catCount; i++) poolSize += strlen(cats[i]) + 1;
    for (i = 0; i < count; i++)
        poolSize += tmp[i].nameLen + 1 + (strlen(tmp[i].url) - lcp) + 1;

    entriesOff    = EmojiCat_Align4(sizeof(FS3EEmojiCatHeader));
    prefix2Off    = EmojiCat_Align4(entriesOff + count * sizeof(FS3EEmojiCatEntry));
    catStartOff   = EmojiCat_Align4(prefix2Off + (NCLASS * NCLASS + 1) * sizeof(UWORD));
    catNameOffOff = EmojiCat_Align4(catStartOff + (catCount + 1) * sizeof(ULONG));
    catPermOff    = EmojiCat_Align4(catNameOffOff + catCount * sizeof(ULONG));
    poolOff       = EmojiCat_Align4(catPermOff + permCount * sizeof(UWORD));
    totalSize     = EmojiCat_Align4(poolOff + poolSize);

    cat = (FS3EEmojiCat *)AllocVec(totalSize, MEMF_ANY | MEMF_PUBLIC | MEMF_CLEAR);
    if (!cat) goto done;

    cat->magic         = FS3EEMOJICAT_MAGIC;
    cat->version       = FS3EEMOJICAT_VERSION;
    cat->totalSize     = totalSize;
    cat->fetchTime     = FS3EEmojiCat_Now();
    cat->count         = count;
    cat->catCount      = catCount;
    cat->permCount     = permCount;
    cat->nclass        = NCLASS;
    cat->entriesOff    = entriesOff;
    cat->prefix2Off    = prefix2Off;
    cat->catStartOff   = catStartOff;
    cat->catNameOffOff = catNameOffOff;
    cat->catPermOff    = catPermOff;
    cat->poolOff       = poolOff;

    entries    = (FS3EEmojiCatEntry *)((UBYTE *)cat + entriesOff);
    prefix2    = (UWORD *)((UBYTE *)cat + prefix2Off);
    catStart   = (ULONG *)((UBYTE *)cat + catStartOff);
    catNameOff = (ULONG *)((UBYTE *)cat + catNameOffOff);
    catPerm    = (UWORD *)((UBYTE *)cat + catPermOff);
    pool       = (char *)cat + poolOff;
    pp         = pool;

    /* 6. String pool + entries. */
    cat->serverOff = (ULONG)(pp - pool);
    strcpy(pp, serverBaseUrl); pp += strlen(serverBaseUrl) + 1;
    cat->urlPrefixOff = (ULONG)(pp - pool);
    cat->urlPrefixLen = lcp;
    if (count > 0) memcpy(pp, tmp[0].url, lcp);
    pp[lcp] = '\0'; pp += lcp + 1;

    for (i = 0; i < catCount; i++) {
        catNameOff[i] = (ULONG)(pp - pool);
        strcpy(pp, cats[i]); pp += strlen(cats[i]) + 1;
    }
    for (i = 0; i < count; i++) {
        const char *suffix = tmp[i].url + lcp;
        entries[i].urlHash  = tmp[i].urlHash;
        entries[i].category = tmp[i].catIdx;
        entries[i].nameLen  = tmp[i].nameLen;
        entries[i].flags    = tmp[i].flags;
        entries[i].nameOff  = (ULONG)(pp - pool);
        memcpy(pp, tmp[i].name, tmp[i].nameLen); pp[tmp[i].nameLen] = '\0';
        pp += tmp[i].nameLen + 1;
        entries[i].urlSuffixOff = (ULONG)(pp - pool);
        strcpy(pp, suffix); pp += strlen(suffix) + 1;
    }

    /* 7. 2-char prefix table: prefix2[p] = first entry whose pair >= p. */
    for (i = 0, k = 0; k <= NCLASS * NCLASS; k++) {
        while (i < count &&
               EmojiCat_Pair((const UBYTE *)tmp[i].name, tmp[i].nameLen) < k)
            i++;
        prefix2[k] = (UWORD)i;
    }

    /* 8. Categories: counting sort of the visible entries; stable, so each
     *    category stays sorted by shortcode. catStart[] first holds counts. */
    for (i = 0; i < count; i++)
        if (entries[i].flags & FS3EEMOJI_F_VISIBLE) catStart[entries[i].category + 1]++;
    for (i = 0; i < catCount; i++) catStart[i + 1] += catStart[i];
    {
        /* One write cursor per category, starting at its catStart. */
        ULONG *cursor = (ULONG *)AllocVec((catCount ? catCount : 1) * sizeof(ULONG), MEMF_ANY);
        if (!cursor) { FreeVec(cat); cat = NULL; goto done; }
        for (i = 0; i < catCount; i++) cursor[i] = catStart[i];
        for (i = 0; i < count; i++)
            if (entries[i].flags & FS3EEMOJI_F_VISIBLE)
                catPerm[cursor[entries[i].category]++] = (UWORD)i;
        FreeVec(cursor);
    }

done:
    if (tmp)  FreeVec(tmp);
    if (cats) FreeVec((APTR)cats);
    return cat;
}

/* -------------------------------------------------------------------------
 * Saving / loading
 * ---------------------------------------------------------------------- */

BOOL FS3EEmojiCat_Save(const FS3EEmojiCat *cat, const char *path)
{
    char *tmpPath;
    BPTR  fh;
    LONG  written;
    ULONG len;

    if (!cat || !path || !path[0]) return FALSE;

    len = strlen(path);
    tmpPath = (char *)AllocVec(len + 5, MEMF_ANY);
    if (!tmpPath) return FALSE;
    memcpy(tmpPath, path, len);
    strcpy(tmpPath + len, ".tmp");

    fh = Open((STRPTR)tmpPath, MODE_NEWFILE);
    if (!fh) { FreeVec(tmpPath); return FALSE; }
    written = Write(fh, (APTR)cat, (LONG)cat->totalSize);
    Close(fh);

    if (written != (LONG)cat->totalSize) {
        DeleteFile((STRPTR)tmpPath);
        FreeVec(tmpPath);
        return FALSE;
    }

    DeleteFile((STRPTR)path);  /* Rename() won't replace an existing file */
    if (!Rename((STRPTR)tmpPath, (STRPTR)path)) {
        DeleteFile((STRPTR)tmpPath);
        FreeVec(tmpPath);
        return FALSE;
    }
    FreeVec(tmpPath);
    return TRUE;
}

/* Checks every offset and size against the block size, so a damaged file
 * can never make a query read outside the block. */
static BOOL EmojiCat_Validate(const FS3EEmojiCat *cat, ULONG size)
{
    const FS3EEmojiCatEntry *e;
    const UWORD *prefix2, *perm;
    const ULONG *catStart, *catNameOff;
    ULONG poolSize, i;

    if (size < sizeof(FS3EEmojiCatHeader)) return FALSE;
    if (cat->magic != FS3EEMOJICAT_MAGIC || cat->version != FS3EEMOJICAT_VERSION) return FALSE;
    if (cat->totalSize != size || cat->nclass != NCLASS) return FALSE;
    if (cat->count > FS3EEMOJICAT_MAX_ENTRIES || cat->permCount > cat->count) return FALSE;
    if (cat->catCount > cat->count + 1) return FALSE;

#define FITS(off, bytes) ((off) <= size && (bytes) <= size - (off) && ((off) & 1) == 0)
    if (!FITS(cat->entriesOff, cat->count * sizeof(FS3EEmojiCatEntry))) return FALSE;
    if (!FITS(cat->prefix2Off, (NCLASS * NCLASS + 1) * sizeof(UWORD))) return FALSE;
    if (!FITS(cat->catStartOff, (cat->catCount + 1) * sizeof(ULONG))) return FALSE;
    if (!FITS(cat->catNameOffOff, cat->catCount * sizeof(ULONG))) return FALSE;
    if (!FITS(cat->catPermOff, cat->permCount * sizeof(UWORD))) return FALSE;
    if (cat->poolOff > size) return FALSE;
#undef FITS

    poolSize = size - cat->poolOff;
    if (poolSize == 0) return FALSE;
    /* A NUL as last pool byte guarantees every pool string terminates. */
    if (FS3EEMOJICAT_POOL(cat)[poolSize - 1] != '\0') return FALSE;
    if (cat->serverOff >= poolSize || cat->urlPrefixOff >= poolSize) return FALSE;
    if (cat->urlPrefixLen > poolSize - cat->urlPrefixOff - 1) return FALSE;

    e = FS3EEMOJICAT_ENTRIES(cat);
    for (i = 0; i < cat->count; i++) {
        if (e[i].nameOff >= poolSize || e[i].urlSuffixOff >= poolSize) return FALSE;
        if (e[i].nameLen > poolSize - e[i].nameOff - 1) return FALSE;
        if (e[i].category >= cat->catCount) return FALSE;
    }
    prefix2 = (const UWORD *)((const UBYTE *)cat + cat->prefix2Off);
    for (i = 0; i <= NCLASS * NCLASS; i++) {
        if (prefix2[i] > cat->count) return FALSE;
        if (i > 0 && prefix2[i] < prefix2[i - 1]) return FALSE;
    }
    catStart   = (const ULONG *)((const UBYTE *)cat + cat->catStartOff);
    catNameOff = (const ULONG *)((const UBYTE *)cat + cat->catNameOffOff);
    for (i = 0; i < cat->catCount; i++) {
        if (catNameOff[i] >= poolSize) return FALSE;
        if (catStart[i] > catStart[i + 1]) return FALSE;
    }
    if (catStart[0] != 0 || catStart[cat->catCount] != cat->permCount) return FALSE;
    perm = (const UWORD *)((const UBYTE *)cat + cat->catPermOff);
    for (i = 0; i < cat->permCount; i++)
        if (perm[i] >= cat->count) return FALSE;
    return TRUE;
}

FS3EEmojiCat *FS3EEmojiCat_Load(const char *path)
{
    BPTR          fh;
    LONG          size;
    FS3EEmojiCat *cat = NULL;

    if (!path || !path[0]) return NULL;
    fh = Open((STRPTR)path, MODE_OLDFILE);
    if (!fh) return NULL;

    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);  /* returns the previous position */
    if (size >= (LONG)sizeof(FS3EEmojiCatHeader)) {
        cat = (FS3EEmojiCat *)AllocVec((ULONG)size, MEMF_ANY | MEMF_PUBLIC);
        if (cat) {
            if (Read(fh, cat, size) != size || !EmojiCat_Validate(cat, (ULONG)size)) {
                FreeVec(cat);
                cat = NULL;
            }
        }
    }
    Close(fh);
    return cat;
}

void FS3EEmojiCat_Free(FS3EEmojiCat *cat)
{
    if (cat) FreeVec(cat);
}

BOOL FS3EEmojiCat_IsStale(const FS3EEmojiCat *cat)
{
    ULONG now;
    if (!cat) return TRUE;
    now = FS3EEmojiCat_Now();
    if (now < cat->fetchTime) return TRUE;
    return (now - cat->fetchTime) > FS3EEMOJICAT_MAX_AGE_SECS;
}

/* -------------------------------------------------------------------------
 * Queries
 * ---------------------------------------------------------------------- */

BOOL FS3EEmojiCat_GetUrl(const FS3EEmojiCat *cat, ULONG i, char *buf, ULONG bufSize)
{
    const char *pool, *prefix, *suffix;
    ULONG plen, slen;

    if (!buf || bufSize == 0) return FALSE;
    buf[0] = '\0';
    if (!cat || i >= cat->count) return FALSE;

    pool   = FS3EEMOJICAT_POOL(cat);
    prefix = pool + cat->urlPrefixOff;
    suffix = pool + FS3EEMOJICAT_ENTRIES(cat)[i].urlSuffixOff;
    plen   = cat->urlPrefixLen;
    slen   = strlen(suffix);

    if (plen + slen + 1 > bufSize) {
        ULONG n = (plen < bufSize - 1) ? plen : bufSize - 1;
        memcpy(buf, prefix, n);
        buf[n] = '\0';
        if (n < bufSize - 1) {
            ULONG m = bufSize - 1 - n;
            memcpy(buf + n, suffix, m);
            buf[n + m] = '\0';
        }
        return FALSE;
    }
    memcpy(buf, prefix, plen);
    memcpy(buf + plen, suffix, slen + 1);
    return TRUE;
}

/* Compares entry i's first len characters against prefix. */
static int EmojiCat_CmpEntryPrefix(const FS3EEmojiCat *cat, ULONG i,
                                   const UBYTE *prefix, ULONG len)
{
    const FS3EEmojiCatEntry *e = &FS3EEMOJICAT_ENTRIES(cat)[i];
    const UBYTE *name = (const UBYTE *)FS3EEMOJICAT_POOL(cat) + e->nameOff;
    return EmojiCat_CmpFold(name, e->nameLen, prefix, len, len);
}

void FS3EEmojiCat_Narrow(const FS3EEmojiCat *cat, const char *prefix, ULONG len,
                         ULONG *lo, ULONG *hi)
{
    const UBYTE *p = (const UBYTE *)prefix;
    ULONG a, b, m, first;

    if (!cat || *lo >= *hi || len == 0) return;

    /* lower bound: first entry >= prefix */
    a = *lo; b = *hi;
    while (a < b) {
        m = (a + b) >> 1;
        if (EmojiCat_CmpEntryPrefix(cat, m, p, len) < 0) a = m + 1; else b = m;
    }
    first = a;
    /* upper bound: first entry > prefix */
    b = *hi;
    while (a < b) {
        m = (a + b) >> 1;
        if (EmojiCat_CmpEntryPrefix(cat, m, p, len) <= 0) a = m + 1; else b = m;
    }
    *lo = first;
    *hi = a;
}

void FS3EEmojiCat_FindPrefix(const FS3EEmojiCat *cat, const char *prefix, ULONG len,
                             ULONG *lo, ULONG *hi)
{
    const UWORD *prefix2;
    const UBYTE *p = (const UBYTE *)prefix;
    ULONG c0, k;

    *lo = *hi = 0;
    if (!cat || cat->count == 0) return;
    if (len == 0) { *hi = cat->count; return; }

    prefix2 = (const UWORD *)((const UBYTE *)cat + cat->prefix2Off);
    c0 = EmojiCat_Class(p[0]);
    if (len == 1) {
        *lo = prefix2[c0 * NCLASS];
        *hi = prefix2[(c0 + 1) * NCLASS];
    } else {
        k = c0 * NCLASS + EmojiCat_Class(p[1]);
        *lo = prefix2[k];
        *hi = prefix2[k + 1];
    }
    /* Exact already for 1-2 letter [A-Za-z0-9_] prefixes; needed for longer
     * ones and for "other" bytes, which share class 1. */
    if (len > 2 || c0 == 1 || (len == 2 && EmojiCat_Class(p[1]) == 1))
        FS3EEmojiCat_Narrow(cat, prefix, len, lo, hi);
}

LONG FS3EEmojiCat_FindExact(const FS3EEmojiCat *cat, const char *name, ULONG len)
{
    ULONG lo, hi, i;
    const char *pool;

    if (!cat || !name || len == 0 || len > FS3EEMOJICAT_MAX_NAMELEN) return -1;
    FS3EEmojiCat_FindPrefix(cat, name, len, &lo, &hi);
    /* Names equal to `name` up to case are the first ones of the range,
     * since shorter sorts first; compare those case-sensitively. */
    pool = FS3EEMOJICAT_POOL(cat);
    for (i = lo; i < hi; i++) {
        const FS3EEmojiCatEntry *e = &FS3EEMOJICAT_ENTRIES(cat)[i];
        if (e->nameLen != len) break;
        if (memcmp(pool + e->nameOff, name, len) == 0) return (LONG)i;
    }
    return -1;
}

ULONG FS3EEmojiCat_Collect(const FS3EEmojiCat *cat, ULONG lo, ULONG hi,
                           UWORD *out, ULONG max, BOOL skipHidden)
{
    const FS3EEmojiCatEntry *e;
    ULONG n = 0, i;

    if (!cat || !out) return 0;
    if (hi > cat->count) hi = cat->count;
    e = FS3EEMOJICAT_ENTRIES(cat);
    for (i = lo; i < hi && n < max; i++) {
        if (skipHidden && !(e[i].flags & FS3EEMOJI_F_VISIBLE)) continue;
        out[n++] = (UWORD)i;
    }
    return n;
}

ULONG FS3EEmojiCat_CollectContains(const FS3EEmojiCat *cat, const char *needle, ULONG len,
                                   ULONG excludeLo, ULONG excludeHi,
                                   UWORD *out, ULONG max, BOOL skipHidden)
{
    const FS3EEmojiCatEntry *e;
    const char *pool;
    UBYTE first;
    ULONG n = 0, i, j, k;

    if (!cat || !out || !needle || len == 0) return 0;
    e = FS3EEMOJICAT_ENTRIES(cat);
    pool = FS3EEMOJICAT_POOL(cat);
    first = EmojiCat_Lower((UBYTE)needle[0]);

    for (i = 0; i < cat->count && n < max; i++) {
        const UBYTE *name;
        ULONG nlen = e[i].nameLen;

        if (i >= excludeLo && i < excludeHi) continue;
        if (skipHidden && !(e[i].flags & FS3EEMOJI_F_VISIBLE)) continue;
        if (nlen < len) continue;
        name = (const UBYTE *)pool + e[i].nameOff;
        for (j = 0; j + len <= nlen; j++) {
            if (EmojiCat_Lower(name[j]) != first) continue;
            for (k = 1; k < len; k++)
                if (EmojiCat_Lower(name[j + k]) != EmojiCat_Lower((UBYTE)needle[k])) break;
            if (k == len) { out[n++] = (UWORD)i; break; }
        }
    }
    return n;
}

const char *FS3EEmojiCat_CategoryName(const FS3EEmojiCat *cat, ULONG c)
{
    const ULONG *catNameOff;
    if (!cat || c >= cat->catCount) return "";
    catNameOff = (const ULONG *)((const UBYTE *)cat + cat->catNameOffOff);
    return FS3EEMOJICAT_POOL(cat) + catNameOff[c];
}

void FS3EEmojiCat_CategoryRange(const FS3EEmojiCat *cat, ULONG c, ULONG *first, ULONG *end)
{
    const ULONG *catStart;
    *first = *end = 0;
    if (!cat || c >= cat->catCount) return;
    catStart = (const ULONG *)((const UBYTE *)cat + cat->catStartOff);
    *first = catStart[c];
    *end   = catStart[c + 1];
}
