/*
 * fs3ecustomemoji.c - Mastodon custom emojis drawn inline in toot text.
 * See fs3ecustomemoji.h.
 */

#include <string.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <libraries/utf8rastport.h>
#include <proto/utf8rastport.h>

#include "friendsh3ep.h"
#include "fs3erequests.h"
#include "fs3ecustomemoji.h"
#include "network_fs3e/fs3enet.h"
#include "network_fs3e/fs3enet_cache.h"
#include "TootTimeline/fs3etoottimeline.h"
#include "fs3eemojibox.h"
#include "fs3ethumb.h"

extern struct Library *URPBase;

#define CE_HASH          256
#define CE_MAX_SHORTCODE 64

enum { CE_PENDING = 0, CE_LOADED, CE_FAILED };

typedef struct CEEntry {
    struct CEEntry *next;       /* hash chain (by urlHash) */
    ULONG  urlHash;             /* FS3ECache_HashUrl(url) */
    UWORD  index;               /* codepoint = URP_PUA_FIRST + index */
    UBYTE  state;               /* CE_* */
    UBYTE  inToots;             /* met in a toot: its arrival redraws the timeline */
    char  *shortcode;           /* first shortcode seen for it, for ToText() */
    char  *url;
    UBYTE *argb;                /* CE_LOADED: the original image, AllocVec'd; the
                                 * glyph set reads it, see CE_LinkImage() */
    /* strings follow in the same block */
} CEEntry;

static struct {
    struct URPGlyphSet *gs;     /* NULL: no image glyphs (library < v7) */
    CEEntry *byIndex[FS3ECUSTOMEMOJI_MAX];  /* codepoint = URP_PUA_FIRST + index */
    ULONG    count;
    CEEntry *buckets[CE_HASH];
} ce;

static BOOL CE_IsShortcodeChar(UBYTE c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static BOOL CE_IsAlnum(UBYTE c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

void FS3ECustomEmoji_Init(void)
{
    memset(&ce, 0, sizeof(ce));
    if (URPBase && URPBase->lib_Version >= 7)
        ce.gs = URPGS_Create();
}

/* Gives entry index idx its image. The library links argb, it doesn't copy
 * it: argb must stay allocated until another image is linked or the glyph
 * is removed. URPIMF_SQUARE: whatever its proportions, every image has the
 * placeholder's metrics, the ones the text was laid out with. */
static BOOL CE_LinkImage(ULONG idx, const UBYTE *argb, ULONG w, ULONG h)
{
    struct URPImage im;
    im.argb        = argb;
    im.width       = w;
    im.height      = h;
    im.bytesPerRow = 0;
    im.flags       = URPIMF_SQUARE;
    return URPGS_SetGlyph(ce.gs, URP_PUA_FIRST + idx, &im);
}

void FS3ECustomEmoji_Cleanup(void)
{
    ULONG i;
    for (i = 0; i < ce.count; i++) {
        /* Unlink before freeing: a DC still attached keeps the set alive. */
        URPGS_RemoveGlyph(ce.gs, URP_PUA_FIRST + i);
        FreeVec(ce.byIndex[i]->argb);
        FreeVec(ce.byIndex[i]);
    }
    if (ce.gs) URPGS_Release(ce.gs);
    memset(&ce, 0, sizeof(ce));
}

struct URPGlyphSet *FS3ECustomEmoji_GlyphSet(void)
{
    return ce.gs;
}

/* Sends the image request for entry e. FALSE if it couldn't be sent. */
static BOOL CE_Fetch(const CEEntry *e)
{
    FS3ENetFetchImageReq *req;
    ULONG size;

    size = sizeof(FS3ENetFetchImageReq) + 2 * (strlen(e->url) + 1)
         + sizeof(FS3E_CACHE_SUBDIR_EMOJIS) + 1;
    /* key = the URL itself, echoed back in the reply */
    req = FS3ENetFetchImageReq_Alloc(e->url, e->url, FS3E_CACHE_SUBDIR_EMOJIS, TRUE, FALSE);
    if (!req) return FALSE;
    /* On failure FS3EApp_NetSend() has already freed req. */
    return FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, size);
}

static CEEntry *CE_FindByUrl(const char *url, ULONG hash)
{
    CEEntry *e;
    for (e = ce.buckets[hash % CE_HASH]; e; e = e->next)
        if (e->urlHash == hash && strcmp(e->url, url) == 0) return e;
    return NULL;
}

/* Codepoint for the image at url (registering it, with a placeholder glyph
 * and an image request, the first time), or 0 if none can be given.
 * fromToot: called for toot text (Substitute), not for the picker. */
static ULONG CE_CodepointFor(const char *shortcode, ULONG scLen, const char *url,
                             BOOL fromToot)
{
    static const UBYTE transparent[4] = { 0, 0, 0, 0 };
    ULONG    hash = FS3ECache_HashUrl(url);
    CEEntry *e    = CE_FindByUrl(url, hash);
    ULONG    ulen, idx;

    if (e) {
        if (fromToot) e->inToots = 1;
        return URP_PUA_FIRST + e->index;
    }
    if (ce.count >= FS3ECUSTOMEMOJI_MAX) return 0;

    ulen = (ULONG)strlen(url);
    e = (CEEntry *)AllocVec(sizeof(CEEntry) + scLen + 1 + ulen + 1, MEMF_ANY | MEMF_CLEAR);
    if (!e) return 0;
    e->urlHash   = hash;
    e->state     = CE_PENDING;
    e->inToots   = fromToot ? 1 : 0;
    e->shortcode = (char *)(e + 1);
    memcpy(e->shortcode, shortcode, scLen);
    e->shortcode[scLen] = '\0';
    e->url = e->shortcode + scLen + 1;
    memcpy(e->url, url, ulen + 1);

    idx = ce.count;
    e->index = (UWORD)idx;
    /* Placeholder first: a 1x1 transparent image is drawn as an empty
     * square, the exact size the real image will take (see CE_LinkImage). */
    if (!CE_LinkImage(idx, transparent, 1, 1)) {
        FreeVec(e);
        return 0;
    }
    ce.byIndex[idx] = e;
    ce.count++;
    e->next = ce.buckets[hash % CE_HASH];
    ce.buckets[hash % CE_HASH] = e;

    if (!CE_Fetch(e)) e->state = CE_FAILED;  /* stays an empty square */
    return URP_PUA_FIRST + idx;
}

ULONG FS3ECustomEmoji_Find(ULONG urlHash, ULONG *state)
{
    CEEntry *e;

    if (state) *state = FS3ECUSTOMEMOJI_NONE;
    if (!ce.gs) return 0;
    /* Hash only, no URL compare: the catalog entry has no URL string at
     * hand, and a 32-bit collision between two emojis of one session
     * would at worst show the other image. */
    for (e = ce.buckets[urlHash % CE_HASH]; e; e = e->next) {
        if (e->urlHash == urlHash) {
            if (state)
                *state = (e->state == CE_LOADED) ? FS3ECUSTOMEMOJI_LOADED :
                         (e->state == CE_FAILED) ? FS3ECUSTOMEMOJI_FAILED :
                                                   FS3ECUSTOMEMOJI_PENDING;
            return URP_PUA_FIRST + e->index;
        }
    }
    return 0;
}

ULONG FS3ECustomEmoji_Request(const char *shortcode, const char *url, BOOL retryFailed)
{
    CEEntry *e;
    ULONG scLen;

    if (!ce.gs || !shortcode || !url || !url[0]) return 0;

    e = CE_FindByUrl(url, FS3ECache_HashUrl(url));
    if (e) {
        if (e->state == CE_FAILED && retryFailed) {
            e->state = CE_PENDING;
            if (!CE_Fetch(e)) e->state = CE_FAILED;
        }
        return URP_PUA_FIRST + e->index;
    }
    scLen = (ULONG)strlen(shortcode);
    if (scLen > CE_MAX_SHORTCODE) scLen = CE_MAX_SHORTCODE;
    return CE_CodepointFor(shortcode, scLen, url, FALSE);
}

/* UTF-8 encoding of a supplementary-plane codepoint: always 4 bytes. */
static void CE_PutCodepoint(char *out, ULONG cp)
{
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
}

/* URL for shortcode name[0..len) in a packed fmas_Emojis table, or NULL. */
static const char *CE_LookupTable(const char *emojis, const char *name, ULONG len)
{
    const char *q = emojis;
    while (*q) {
        const char *url = q + strlen(q) + 1;
        if (strlen(q) == len && memcmp(q, name, len) == 0) return url;
        q = url + strlen(url) + 1;
    }
    return NULL;
}

char *FS3ECustomEmoji_Substitute(const char *text, const char *emojis)
{
    const char *s;
    char *out = NULL, *o = NULL;
    ULONG len;

    if (!ce.gs || !text || !emojis || !emojis[0] || !strchr(text, ':')) return NULL;

    s = text;
    while (*s) {
        const char *name, *end, *url;
        ULONG nlen, cp;

        /* ":name:" with name in [A-Za-z0-9_]+, not glued to a word on
         * either side (so "12:30:45" or "a:b:c" never match). */
        if (*s != ':' || (s > text && CE_IsAlnum((UBYTE)s[-1]))) {
            if (o) *o++ = *s;
            s++;
            continue;
        }
        name = s + 1;
        for (end = name; CE_IsShortcodeChar((UBYTE)*end); end++) ;
        nlen = (ULONG)(end - name);
        url  = NULL;
        if (*end == ':' && nlen > 0 && nlen <= CE_MAX_SHORTCODE &&
            !CE_IsAlnum((UBYTE)end[1]))
            url = CE_LookupTable(emojis, name, nlen);
        cp = url ? CE_CodepointFor(name, nlen, url, TRUE) : 0;
        if (!cp) {
            if (o) *o++ = *s;
            s++;
            continue;
        }
        if (!out) {
            /* First replacement: allocate and copy what came before. A
             * ":x:" (3 bytes) becomes 4, so 2x is always enough. */
            len = (ULONG)strlen(text);
            out = (char *)AllocVec(len * 2 + 1, MEMF_ANY);
            if (!out) return NULL;
            memcpy(out, text, (ULONG)(s - text));
            o = out + (s - text);
        }
        CE_PutCodepoint(o, cp);
        o += 4;
        s = end + 1;
    }
    if (out) *o = '\0';
    return out;
}

char *FS3ECustomEmoji_ToText(const char *text)
{
    const UBYTE *s;
    char *out, *o;
    ULONG extra = 0, n = 0;

    if (!text || ce.count == 0) return NULL;

    /* Pass 1: size. Our codepoints are U+F0000.. -> UTF-8 F3 B0.. */
    for (s = (const UBYTE *)text; *s; s++) {
        if (s[0] == 0xF3 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 &&
            (s[3] & 0xC0) == 0x80) {
            ULONG cp = ((ULONG)(s[0] & 0x07) << 18) | ((ULONG)(s[1] & 0x3F) << 12) |
                       ((ULONG)(s[2] & 0x3F) << 6) | (ULONG)(s[3] & 0x3F);
            if (cp >= URP_PUA_FIRST && cp < URP_PUA_FIRST + ce.count) {
                extra += (ULONG)strlen(ce.byIndex[cp - URP_PUA_FIRST]->shortcode) + 2;
                n++;
                s += 3;
            }
        }
    }
    if (n == 0) return NULL;

    out = (char *)AllocVec((ULONG)strlen(text) + extra + 1, MEMF_ANY);
    if (!out) return NULL;
    for (s = (const UBYTE *)text, o = out; *s; ) {
        if (s[0] == 0xF3 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 &&
            (s[3] & 0xC0) == 0x80) {
            ULONG cp = ((ULONG)(s[0] & 0x07) << 18) | ((ULONG)(s[1] & 0x3F) << 12) |
                       ((ULONG)(s[2] & 0x3F) << 6) | (ULONG)(s[3] & 0x3F);
            if (cp >= URP_PUA_FIRST && cp < URP_PUA_FIRST + ce.count) {
                const char *sc = ce.byIndex[cp - URP_PUA_FIRST]->shortcode;
                ULONG l = (ULONG)strlen(sc);
                *o++ = ':';
                memcpy(o, sc, l); o += l;
                *o++ = ':';
                s += 4;
                continue;
            }
        }
        *o++ = (char)*s++;
    }
    *o = '\0';
    return out;
}

/* e's image won't come: its picker cell, if shown, turns into "?". */
static void CE_Fail(CEEntry *e)
{
    if (e->state != CE_LOADED) e->state = CE_FAILED;
    FS3EEmojiBoxWindow_ImageArrived(&app->emojiBoxWindow, e->urlHash);
    FS3EEmojiSearch_ImageArrived(&app->tootView.emojiSearch, app->tootView.window,
                                 e->urlHash);
}

BOOL FS3ECustomEmoji_OnFetchReply(struct FS3ENetMessage *msg)
{
    /* On success fs3em_Data is an FS3ENetFetchImageReply, on failure still
     * the FS3ENetFetchImageReq: fs3enf_Key/fs3enf_Subdir sit at the same
     * offsets in both (the trick fs3erequests.c already relies on). */
    const FS3ENetFetchImageReply *r = (const FS3ENetFetchImageReply *)msg->fs3em_Data;
    CEEntry *e;

    if (!r || !r->fs3enf_Subdir || strcmp(r->fs3enf_Subdir, FS3E_CACHE_SUBDIR_EMOJIS) != 0)
        return FALSE;
    if (!ce.gs || !r->fs3enf_Key) return TRUE;

    e = CE_FindByUrl(r->fs3enf_Key, FS3ECache_HashUrl(r->fs3enf_Key));
    if (!e) return TRUE;

    if (msg->fs3em_Result != FS3ENETR_OK || !r->fs3enf_LocalPath) {
        CE_Fail(e);
        return TRUE;
    }
    /* Decoded by the thumbnail process (which also deletes a temporary
     * file); still CE_PENDING until FS3ECustomEmoji_OnDecoded(). */
    if (!app->thumbRequestPort || !app->thumbReplyPort ||
        !FS3EThumb_Request(app->thumbRequestPort, app->thumbReplyPort,
                           r->fs3enf_LocalPath, e->url, FS3ETHUMB_KIND_EMOJI,
                           NULL, r->fs3enf_IsTemp, 0, 0, TRUE))
    {
        if (r->fs3enf_IsTemp) DeleteFile((STRPTR)r->fs3enf_LocalPath);
        CE_Fail(e);
    }
    return TRUE;
}

BOOL FS3ECustomEmoji_OnDecoded(const char *url, UBYTE *argb, UWORD width, UWORD height)
{
    CEEntry *e = ce.gs ? CE_FindByUrl(url, FS3ECache_HashUrl(url)) : NULL;
    UBYTE   *old;

    if (!e || !argb || !CE_LinkImage(e->index, argb, width, height)) {
        FreeVec(argb);
        if (e) CE_Fail(e);
        return FALSE;
    }
    old      = e->argb;   /* no longer read by the library from here on */
    e->argb  = argb;
    e->state = CE_LOADED;
    FreeVec(old);

    FS3EEmojiBoxWindow_ImageArrived(&app->emojiBoxWindow, e->urlHash);
    FS3EEmojiSearch_ImageArrived(&app->tootView.emojiSearch, app->tootView.window,
                                 e->urlHash);

    /* Same metrics as the placeholder: no relayout, only the tiles already
     * drawn with the empty square need redrawing. Skipped for an image only
     * the picker asked for: "Load images" can bring dozens, and each would
     * otherwise rebuild the visible tiles. */
    if (!e->inToots || !app->tootTimeline) return FALSE;
    SetAttrs(app->tootTimeline, TTIMELINE_InvalidateImages, TRUE, TAG_DONE);
    return TRUE;
}
