/*
 * TootTimeline – tile pool management and tile rendering.
 *
 * Pool lifecycle
 * --------------
 * ttl_tiles_alloc() allocates TTL_TILE_POOL_MAX or fewer bitmaps of
 * (gadWidth × TTL_TILE_HEIGHT) plus one shared clipping Layer+RastPort.
 * All tiles start free (tileBaseY == TTL_TILE_UNUSED).
 *
 * ttl_tile_acquire() finds or borrows a tile for a given tileBaseY:
 *   - If already active with that base Y, returns it.
 *   - Otherwise takes a free tile, assigns the base Y, marks dirty.
 *   - If no free tile is available, evicts the farthest one from the
 *     current viewport.
 *
 * ttl_render_tile() swaps the tile bitmap into the shared Layer's
 * RastPort and draws all posts that overlap the tile's Y band.
 *
 * Post drawing
 * ------------
 * Each post is drawn at its position relative to tileBaseY.  The clipping
 * layer ensures nothing spills outside [0, TTL_TILE_HEIGHT).
 * Drawing uses URPDrawTextUTF8 when a draw context is set; plain pen
 * fills are used for placeholders (avatar box, separators).
 */

#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/intuition.h>
#include <proto/alib.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/layers.h>
#include <graphics/view.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#include "fs3etoottimeline_private.h"
#include "../avatarimages.h"
#include "../bmimage.h"
#include "../bdbprintf.h"

/* ------------------------------------------------------------------ */
/* Tile pool allocation / deallocation                                  */
/* ------------------------------------------------------------------ */

BOOL ttl_tiles_alloc(TTLData *inst, struct RastPort *rp)
{
    ULONG  i, depth, needed;
//bdbprintf("ttl_tiles_alloc\n");
    ttl_tiles_free(inst);  /* free old pool first if any */

    if (inst->gadWidth <= 0 || inst->gadHeight <= 0 || !rp || !rp->BitMap) return FALSE;

    /* Pool size: 2× gadget height + buffer rows, capped at TTL_TILE_POOL_MAX */
    needed = (ULONG)((inst->gadHeight * 2) / TTL_TILE_HEIGHT) + TTL_TILE_BUF * 2 + 2;
    if (needed > TTL_TILE_POOL_MAX) needed = TTL_TILE_POOL_MAX;

    depth    = (ULONG)GetBitMapAttr(rp->BitMap, BMA_DEPTH);

    /* Allocate tile bitmaps */
    for (i = 0; i < needed; i++) {
        inst->tiles[i].bm = AllocBitMap((ULONG)inst->gadWidth, TTL_TILE_HEIGHT,
                                         depth, BMF_CLEAR, rp->BitMap);
        if (!inst->tiles[i].bm) break;
        inst->tiles[i].tileBaseY = TTL_TILE_UNUSED;
        inst->tiles[i].dirty     = FALSE;
        inst->tileCount++;
    }

    if (inst->tileCount == 0) return FALSE;

    /* Create shared clipping Layer + RastPort on tiles[0] */
    inst->tileLayerInfo = NewLayerInfo();
    if (!inst->tileLayerInfo) { ttl_tiles_free(inst); return FALSE; }

    InstallLayerInfoHook(inst->tileLayerInfo, LAYERS_NOBACKFILL);

    inst->tileLayer = CreateUpfrontHookLayer(inst->tileLayerInfo,
                                              inst->tiles[0].bm,
                                              0, 0,
                                              inst->gadWidth - 1,
                                              TTL_TILE_HEIGHT - 1,
                                              LAYERSIMPLE,
                                              LAYERS_NOBACKFILL,
                                              NULL);
    if (!inst->tileLayer) { ttl_tiles_free(inst); return FALSE; }

    inst->lastTileWidth = inst->gadWidth;
    return TRUE;
}

void ttl_tiles_free(TTLData *inst)
{
    ULONG i;
//bdbprintf("ttl_tiles_free\n");
    if (inst->tileLayer) {
        if(inst->tileCount>0) inst->tileLayer->rp->BitMap = inst->tiles[0].bm;
        DeleteLayer(0, inst->tileLayer);
        inst->tileLayer = NULL;
    }
    if (inst->tileLayerInfo) {
        DisposeLayerInfo(inst->tileLayerInfo);
        inst->tileLayerInfo = NULL;
    }

    WaitBlit();
    for (i = 0; i < inst->tileCount; i++) {
        if (inst->tiles[i].bm) {
            FreeBitMap(inst->tiles[i].bm);
            inst->tiles[i].bm = NULL;
        }
        inst->tiles[i].tileBaseY = TTL_TILE_UNUSED;
    }
    inst->tileCount     = 0;
    inst->lastTileWidth = -1;
    inst->waitReady     = FALSE;   /* text lived in tiles[0] */
}

/* ------------------------------------------------------------------ */
/* Invalidation                                                         */
/* ------------------------------------------------------------------ */

void ttl_tiles_invalidate_all(TTLData *inst)
{
//bdbprintf("ttl_tiles_invalidate_all\n");
    ULONG i;
    for (i = 0; i < inst->tileCount; i++)
        inst->tiles[i].dirty = TRUE;
}

void ttl_tiles_invalidate_range(TTLData *inst, LONG fromY, LONG toY)
{
    ULONG i;
    for (i = 0; i < inst->tileCount; i++) {
        LONG base = inst->tiles[i].tileBaseY;
        if (base == TTL_TILE_UNUSED) continue;
        if (base + TTL_TILE_HEIGHT > fromY && base < toY)
            inst->tiles[i].dirty = TRUE;
    }
}

/* ------------------------------------------------------------------ */
/* Tile lookup                                                          */
/* ------------------------------------------------------------------ */

TTLTile *ttl_tile_find(TTLData *inst, LONG tileBaseY)
{
    ULONG i;
    for (i = 0; i < inst->tileCount; i++)
        if (inst->tiles[i].tileBaseY == tileBaseY)
            return &inst->tiles[i];
    return NULL;
}

/* ------------------------------------------------------------------ */
/* ttl_tile_acquire                                                     */
/*                                                                      */
/* Return (or assign) a tile for tileBaseY.  If no free tile exists,   */
/* evict the one farthest from the current scroll position.            */
/* ------------------------------------------------------------------ */

TTLTile *ttl_tile_acquire(TTLData *inst, LONG tileBaseY)
{
    ULONG    i;
    TTLTile *found    = NULL;
    TTLTile *freeTile = NULL;
    TTLTile *farthest = NULL;
    LONG     farthestDist = -1;
//bdbprintf("ttl_tile_acquire\n");
    if (inst->tileCount == 0) return NULL;

    for (i = 0; i < inst->tileCount; i++) {
        if (inst->tiles[i].tileBaseY == tileBaseY) return &inst->tiles[i];
        if (inst->tiles[i].tileBaseY == TTL_TILE_UNUSED && !freeTile)
            freeTile = &inst->tiles[i];
    }

    found = freeTile;
    if (!found) {
        /* Evict the tile whose base is farthest from the current scroll */
        for (i = 0; i < inst->tileCount; i++) {
            LONG d = inst->tiles[i].tileBaseY - ttl_active(inst)->scrollY;
            if (d < 0) d = -d;
            if (d > farthestDist) {
                farthestDist = d;
                farthest     = &inst->tiles[i];
            }
        }
        found = farthest;
    }

    if (!found) return NULL;

    found->tileBaseY = tileBaseY;
    found->dirty     = TRUE;
    return found;
}

/* ------------------------------------------------------------------ */
/* ttl_tile_evict                                                       */
/* ------------------------------------------------------------------ */

void ttl_tile_evict(TTLData *inst, TTLTile *tile)
{
//bdbprintf("ttl_tile_evict\n");
    (void)inst;
    if (!tile) return;
    tile->tileBaseY = TTL_TILE_UNUSED;
    tile->dirty     = FALSE;
}

/* ------------------------------------------------------------------ */
/* ttl_tile_evict_out_of_range                                          */
/* ------------------------------------------------------------------ */

void ttl_tile_evict_out_of_range(TTLData *inst, LONG keepTopY, LONG keepBotY)
{
    ULONG i;
    for (i = 0; i < inst->tileCount; i++) {
        LONG base = inst->tiles[i].tileBaseY;
        if (base == TTL_TILE_UNUSED) continue;
        if (base + TTL_TILE_HEIGHT <= keepTopY || base >= keepBotY)
            ttl_tile_evict(inst, &inst->tiles[i]);
    }
}

/* ------------------------------------------------------------------ */
/* Action-bar button labels/types — the single shared copy.             */
/*                                                                      */
/* Both drawing (below) and hot-spot rect computation                  */
/* (ttl_post_build_hotspots in fs3etoottimeline_posts.c) measure/draw   */
/* from ttl_build_action_labels()'s output, so a click always lines up  */
/* with what's on screen -- previously each file kept its own hand-     */
/* typed copy of these strings and they'd quietly drifted apart         */
/* (different Boost/Fave glyphs), which threw off the hot-spot rects    */
/* vs the drawn glyphs. Labels are now per-post (they carry that post's */
/* Reply/Boost/Fave counts, and the Fave glyph toggles empty/full star  */
/* by post->favourited), so they can no longer be one static array.     */
/* ------------------------------------------------------------------ */

const UBYTE ttl_actionTypes[4] = {
    TTL_HOT_REPLY, TTL_HOT_BOOST, TTL_HOT_BOOKMARK, TTL_HOT_FAVORITE
};

/* Left-aligned, own-toot-only action buttons (post->isOwn) -- plain text,
 * no per-post counts unlike Reply/Boost/Fave above, so there's no
 * "build labels" step: render and hot-spot code both just measure/draw
 * this same array directly, same "single shared copy" reasoning. */
const UBYTE ttl_ownActionTypes[2] = {
    TTL_HOT_MODIFY, TTL_HOT_DELETE
};
const ULONG ttl_ownActionMsgIds[2] = {
    MSG_TL_MODIFY, MSG_TL_DELETE
};

/* Notifications view's generalized actor/verb prefix -- parameterizes the
 * exact mechanism the "boosted" line below already uses (reserve one
 * mini-line, dcMini/dim pen, one %s format string) instead of hardcoding
 * a single verb, indexed by TTL_NOTIF_* (see fs3etoottimeline.h). NULL glyph
 * entries draw nothing: TTL_NOTIF_NONE because there's nothing to say
 * (ordinary toot), TTL_NOTIF_MENTION because the byline already shows the
 * mentioning author -- a prefix there would just repeat it. */
static const struct { const char *glyph; ULONG msgId; } notifVerbFormat[] = {
    { NULL, 0 },                                     /* TTL_NOTIF_NONE */
    { NULL, 0 },                                     /* TTL_NOTIF_MENTION */
    { "\xE2\x99\xBB ", MSG_TL_BOOSTEDYOURS },        /* TTL_NOTIF_REBLOG */
    { "\xE2\x98\x85 ", MSG_TL_FAVEDYOURS },          /* TTL_NOTIF_FAVOURITE */
    { "", MSG_TL_POLLENDED },                        /* TTL_NOTIF_POLL */
    { "", MSG_TL_EDITED },                           /* TTL_NOTIF_UPDATE */
};
#define TTL_NOTIF_VERBFORMAT_COUNT (sizeof(notifVerbFormat) / sizeof(notifVerbFormat[0]))

/* A glyph, then a localized format with one %s */
static void ttl_format_glyph_line(char *buf, ULONG bufsz, const char *glyph,
                                  ULONG msgId, const char *arg)
{
    ULONG n = (ULONG)strlen(glyph);

    if (n >= bufsz) { buf[0] = '\0'; return; }
    CopyMem((APTR)glyph, buf, n);
    snprintf(buf + n, bufsz - n, LOC(msgId), arg);
}

/* A zero count draws as a trailing space instead of "0" -- keeps the
 * button from shouting a meaningless zero at every fresh/unboosted toot
 * while still reserving roughly the same slot the digit(s) would take. */
static void ttl_append_count(char *buf, ULONG bufsz, const char *glyph,
                             const char *word, ULONG count)
{
    const char *sep = word[0] ? " " : "";

    if (count == 0)
        snprintf(buf, bufsz, "%s%s%s ", glyph, sep, word);
    else
        snprintf(buf, bufsz, "%s%s%s %lu", glyph, sep, word, (unsigned long)count);
}

/* \xF0\x9F\x92\xAB = 💫 (dizzy symbol, stand-in for an empty/outline
 * star -- none of the bundled fonts have one); \xE2\xAD\x90 = ⭐ (filled
 * star), shown once the connected user has favourited the post.
 * \xF0\x9F\x94\x81 = 🔁 (plain repeat, not-yet-boosted); \xE2\x99\xBB = ♻
 * (same glyph notifVerbFormat's TTL_NOTIF_REBLOG line already uses for
 * "boosted"), shown once the connected user has reblogged the post.
 * \xF0\x9F\x93\x91 = 📑 (bookmark tabs, not-yet-bookmarked, same "different
 * but related glyph, no true outline exists" choice as Boost's 🔁/♻ pair
 * above); \xF0\x9F\x94\x96 = 🔖 (bookmark ribbon), shown once the connected
 * user has bookmarked the post -- no count digit (unlike Reply/Boost/Fave,
 * see TTLPostSetup.bookmarked's own doc comment for why), but still carries
 * the "Bookmark" word same as Reply/Boost do, unlike Fave's glyph-only
 * label -- glyph alone read as ambiguous in testing. */
void ttl_build_action_labels(const TTLPost *post,
                              char labels[4][TTL_ACTION_LABEL_MAX])
{
    ttl_append_count(labels[0], TTL_ACTION_LABEL_MAX,
                      "\xe2\x86\xa9", LOC(MSG_TL_REPLY), post->repliesCount);
    ttl_append_count(labels[1], TTL_ACTION_LABEL_MAX,
                      post->reblogged ? "\xE2\x99\xBB" : "\xF0\x9F\x94\x81", LOC(MSG_TL_BOOST),
                      post->reblogsCount);
    snprintf(labels[2], TTL_ACTION_LABEL_MAX, "%s %s",
             post->bookmarked ? "\xF0\x9F\x94\x96" : "\xF0\x9F\x93\x91", LOC(MSG_TL_BOOKMARK));
    ttl_append_count(labels[3], TTL_ACTION_LABEL_MAX,
                      post->favourited ? "\xE2\xAD\x90" : "\xF0\x9F\x92\xAB", "",
                      post->favouritesCount);
}

/* ------------------------------------------------------------------ */
/* Post drawing helpers                                                  */
/* ------------------------------------------------------------------ */


/* Draw UTF-8 text at tile-relative (x, baseline_y) using the shared RP.
 * Falls back to nothing if dc is NULL. */
static void tile_draw_text(TTLData *inst, struct RastPort *rp,
                           WORD x, WORD y, const char *utf8,
                           struct URPDrawContext *dc)
{
//bdbprintf("tile_draw_text\n");
    struct URPTextPos pos;
    if (!dc || !utf8 || !utf8[0]) return;
    /* colour must be set on the draw context via URPDC_SetDrawColorFromPen before calling */
    pos.x = x;
    pos.y = y;
    URPDrawTextUTF8(rp, dc, &pos, utf8, -1);
}

/* Same as tile_draw_text, but for a byte-bounded, non-NUL-terminated run
 * (TTLHotSpot.data is a borrowed pointer/length into another string's
 * buffer -- see the TTLHotSpot comment in fs3etoottimeline_private.h). */
static void tile_draw_text_n(struct RastPort *rp, WORD x, WORD y,
                              const char *utf8, ULONG byteLen,
                              struct URPDrawContext *dc)
{
    struct URPTextPos pos;
    if (!dc || !utf8 || byteLen == 0) return;
    pos.x = x;
    pos.y = y;
    URPDrawTextUTF8(rp, dc, &pos, utf8,
                     (ULONG)utf8_codepoints_range(utf8, utf8 + byteLen));
}

/* post->timestamp is the raw "YYYY-MM-DDTHH:MM:SS.sssZ" string Mastodon's
 * API returns (see fmas_CreatedAt, network_fs3e/fs3enet.h) -- always UTC.
 * Split for display into the two stacked corner lines ttl_toot_render
 * draws below: the date unchanged, and "HH:MM:SS UTC" with the
 * milliseconds and trailing "Z" dropped in favour of a spelled-out unit
 * (there's no horizontal room in that corner, next to the name/acct
 * block, for the raw string on one line). Falls back to the whole raw
 * string on the date line (empty time line) if it doesn't look like that
 * shape, rather than guessing at a partial split. */
static void ttl_format_timestamp_lines(const char *raw,
                                        char *dateLine, ULONG dateLineSize,
                                        char *timeLine, ULONG timeLineSize)
{
    const char *t;

    dateLine[0] = '\0';
    timeLine[0] = '\0';
    if (!raw || !raw[0]) return;

    t = strchr(raw, 'T');
    if (!t || (ULONG)(t - raw) >= dateLineSize || strlen(t + 1) < 8) {
        snprintf(dateLine, dateLineSize, "%s", raw);
        return;
    }

    snprintf(dateLine, dateLineSize, "%.*s", (int)(t - raw), raw);
    snprintf(timeLine, timeLineSize, "%.8s UTC", t + 1);
}

/* Howard Hinnant's well-known constant-time algorithm, proleptic Gregorian
 * civil calendar date -> days since 1970-01-01 (the Unix epoch) -- used by
 * ttl_parse_iso8601_utc below to turn a poll's expires_at into a value
 * comparable against time(NULL), without a full localtime/mktime/timezone
 * dependency (everything Mastodon sends is already UTC, same as
 * fmas_CreatedAt -- see ttl_format_timestamp_lines above). y/m/d are the
 * calendar year/month(1-12)/day(1-31). */
static long ttl_days_from_civil(long y, int m, int d)
{
    long era;
    unsigned long yoe, doy, doe;

    y -= (m <= 2);
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned long)(y - era * 400);
    doy = (unsigned long)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}

/* Parses an ISO8601 "YYYY-MM-DDTHH:MM:SS[.sss][Z]" UTC string (same shape
 * as fmas_CreatedAt/fmas_PollExpiresAt) into Unix epoch seconds. Returns
 * FALSE (leaves *outEpoch untouched) if raw doesn't look like that shape --
 * same "fall back rather than guess" rule as ttl_format_timestamp_lines. */
static BOOL ttl_parse_iso8601_utc(const char *raw, LONG *outEpoch)
{
    int y, mo, d, h, mi, se;
    if (!raw || !raw[0]) return FALSE;
    if (sscanf(raw, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) != 6) return FALSE;
    *outEpoch = (LONG)((long)ttl_days_from_civil(y, mo, d) * 86400L + h * 3600 + mi * 60 + se);
    return TRUE;
}

/* post->pollExpiresAt -> "X left" (days/hours/minutes, whichever is the
 * largest non-zero unit) for an open poll's summary line -- see
 * ttl_poll_show_results/TTL_POST_MAX_POLL_OPTIONS's render-mode comment in
 * fs3etoottimeline.h. Falls back to "Poll closed" if expiresAt is missing/
 * unparseable/already past (shouldn't normally happen -- pollExpired
 * should already be TRUE by then and take the other render mode -- but a
 * local clock a little behind the server's is exactly the kind of edge
 * case worth not showing garbage for, rather than a negative number).
 *
 * clockOffset (TTIMELINE_ServerClockOffset, inst->serverClockOffset) is
 * added to time(NULL) instead of trusting it bare -- some real Amigas have
 * no battery-backed clock at all (or a wildly wrong one), so this is really
 * "now, corrected to the Mastodon server's own clock" whenever that's been
 * observed (see fs3em_ServerEpoch's doc comment in network_fs3e/fs3enet.h);
 * 0 (time(NULL) unmodified) until then, same as a genuinely correct local
 * clock would read. */
static void ttl_format_poll_remaining(const char *expiresAt, LONG clockOffset,
                                       char *out, ULONG outSize)
{
    LONG expEpoch, remain;

    if (!ttl_parse_iso8601_utc(expiresAt, &expEpoch)) {
        snprintf(out, outSize, "%s", LOC(MSG_TL_POLLCLOSED));
        return;
    }
    remain = expEpoch - ((LONG)time(NULL) + clockOffset);
    if (remain <= 0) {
        snprintf(out, outSize, "%s", LOC(MSG_TL_POLLCLOSED));
    } else if (remain >= 86400) {
        LONG days = remain / 86400;
        snprintf(out, outSize, LOC(days == 1 ? MSG_TL_DAYLEFT : MSG_TL_DAYSLEFT), (long)days);
    } else if (remain >= 3600) {
        LONG hours = remain / 3600;
        snprintf(out, outSize, LOC(hours == 1 ? MSG_TL_HOURLEFT : MSG_TL_HOURSLEFT), (long)hours);
    } else {
        LONG mins = remain / 60;
        if (mins < 1) mins = 1;
        snprintf(out, outSize, LOC(mins == 1 ? MSG_TL_MINUTELEFT : MSG_TL_MINUTESLEFT), (long)mins);
    }
}

/* Check box of a multiple-choice poll option: size x size at x,y. Drawn
 * rather than a font glyph so it never depends on the font's coverage. */
static void ttl_draw_check_box(struct RastPort *rp, WORD x, WORD y, WORD size,
                               BOOL checked, LONG framePen, LONG markPen)
{
    WORD r = (WORD)(x + size - 1), b = (WORD)(y + size - 1);

    SetAPen(rp, framePen);
    Move(rp, x, y);
    Draw(rp, r, y);
    Draw(rp, r, b);
    Draw(rp, x, b);
    Draw(rp, x, y);
    if (checked) {
        WORD midX = (WORD)(x + (size * 2) / 5);
        WORD i;
        SetAPen(rp, markPen);
        for (i = 0; i < 2; i++) {   /* 2 pixels thick */
            Move(rp, (WORD)(x + 2 + i), (WORD)(y + size / 2));
            Draw(rp, (WORD)(midX + i), (WORD)(b - 2));
            Draw(rp, (WORD)(r - 3 + i), (WORD)(y + 2));
        }
    }
}

/* ------------------------------------------------------------------ */
/* ttl_draw_avatar_placeholder                                          */
/*                                                                      */
/* Shared by ttl_toot_render below, ttl_notif_follow_render             */
/* (fs3etoottimeline_notif.c) and ttl_profile_header_render             */
/* (fs3etoottimeline_profile.c) -- same as x as square, different bgPen */
/* per caller (each draws against its own background colour). Solid    */
/* accent square with an inset, unfilled rectangle frame -- a nested-   */
/* rectangle "picture frame" look (same idea as a Workbench disk/drawer */
/* icon), not a 2x2 grid: an earlier version split the square with a   */
/* full cross, which at a glance read as the Windows logo. */
/* ------------------------------------------------------------------ */
void ttl_draw_avatar_placeholder(struct RastPort *rp, WORD ax, WORD ay, WORD as,
                                 LONG accentPen, LONG bgPen)
{
    WORD inset = as / 5;
    if (inset < 1) inset = 1;

    SetAPen(rp, accentPen);
    RectFill(rp, ax, ay, ax + as - 1, ay + as - 1);

    if (as - inset * 2 >= 3) {
        SetAPen(rp, bgPen);
        Move(rp, ax + inset,          ay + inset);
        Draw(rp, ax + as - 1 - inset, ay + inset);
        Draw(rp, ax + as - 1 - inset, ay + as - 1 - inset);
        Draw(rp, ax + inset,          ay + as - 1 - inset);
        Draw(rp, ax + inset,          ay + inset);
    }
}

/* Sensitive-content blur/reveal zone -- see TTL_HOT_SENSITIVE_TOGGLE and
 * TTLPost.sensitiveTopY/BottomY. Only called for post->sensitive posts.
 *
 * Hidden (!contentRevealed): the real body text/media draws were already
 * skipped by the caller (ttl_toot_render), so [sensitiveTopY,
 * sensitiveBottomY) is otherwise blank -- this draws two warning-pen lines
 * bracketing the whole zone plus a centered "Show sensitive content"
 * label, matching the ONE big TTL_HOT_SENSITIVE_TOGGLE hotspot
 * ttl_toot_build_hotspots gives that same rect while hidden.
 *
 * Revealed: real content already drew normally (nothing was skipped) --
 * this only adds a small "Hide sensitive content" label in the zone's
 * top-right corner, matching the small corner hotspot
 * ttl_toot_build_hotspots adds in that case. Deliberately not a full-zone
 * overlay here: the real content underneath (links, media click-to-view)
 * must stay reachable, and the reserved zone height never changes between
 * the two states (see TTLPost.sensitive's doc comment), so there's no
 * extra row to put this in without covering something. */
static void ttl_draw_sensitive_zone(TTLData *inst, struct RastPort *rp,
                                     TTLPost *post, WORD drawY)
{
    struct URPDrawContext *dcBody = inst->style ? inst->style->dcNormal : NULL;
    LONG  warnPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_SENSITIVE_WARNING);
    LONG  txtPen  = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TEXT);
    LONG  bgPen   = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);
    WORD  avatarW, padLeft, avatarGap, textX;
    WORD  zoneTop    = (WORD)(drawY + post->sensitiveTopY);
    WORD  zoneBottom = (WORD)(drawY + post->sensitiveBottomY);
    WORD  zoneRight  = (WORD)(inst->gadWidth - TTL_POST_PAD_RIGHT);
    const char *label = LOC(post->contentRevealed ? MSG_TL_HIDESENSITIVE : MSG_TL_SHOWSENSITIVE);
    struct URPTextMetric m;
    struct URPTextPos    pos;
    LONG  nc;

    if (!dcBody || zoneBottom <= zoneTop) return;

    if (inst->style && inst->style->avatarSize > 0) {
        avatarW = inst->style->avatarSize;
        padLeft = inst->style->postPadLeft;
        avatarGap = inst->style->avatarGap;
    } else {
        avatarW = 35;
        padLeft = 6;
        avatarGap = 6;
    }
    textX = (WORD)(padLeft + avatarW + avatarGap);

    nc = utf8_codepoints_range(label, label + strlen(label));
    /* Label always in the theme's normal text pen -- FS3E_COLOR_SENSITIVE_
     * WARNING is only used for the two bracket lines below; some themes
     * pick a warning yellow too close to their own background/text pens
     * to stay legible, but the normal text pen is guaranteed readable
     * (every other post already relies on it). */
    URPDC_SetDrawColorFromPen(dcBody, inst->screen, txtPen, bgPen);
    URPDC_TextSizeUTF8(dcBody, label, nc, &m);

    if (!post->contentRevealed) {
        WORD midY = (WORD)((zoneTop + zoneBottom - inst->lineHeight) / 2);

        SetAPen(rp, warnPen);
        Move(rp, textX, zoneTop);
        Draw(rp, zoneRight, zoneTop);
        Move(rp, textX, (WORD)(zoneBottom - 1));
        Draw(rp, zoneRight, (WORD)(zoneBottom - 1));

        pos.x = (WORD)(textX + (zoneRight - textX - m.width) / 2);
        pos.y = (WORD)(midY + inst->lineAscent);
        URPDrawTextUTF8(rp, dcBody, &pos, label, (ULONG)nc);
    } else {
        pos.x = (WORD)(zoneRight - m.width);
        pos.y = (WORD)(zoneTop + inst->lineAscent);
        URPDrawTextUTF8(rp, dcBody, &pos, label, (ULONG)nc);
    }
}

/* ------------------------------------------------------------------ */
/* ttl_toot_render -- TTLItemClass.render for TTLToot_Class             */
/*                                                                      */
/* Draw one toot into rp at (post->timelineY - tileBaseY). Caller       */
/* (ttl_render_tile) has already ensured post->hotSpots is fresh, filled */
/* the tile background, and draws the post-bottom separator itself      */
/* after this returns -- both are generic across every item kind.       */
/* ------------------------------------------------------------------ */

void ttl_toot_render(TTLData *inst, struct RastPort *rp, TTLPost *post, LONG tileBaseY)
{
    WORD  avatarW, padLeft, avatarGap;
    WORD  textX;
    LONG  bgpen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);
    /* drawY = Y within tile of the post top (may be negative) */
    WORD  drawY = (WORD)(post->timelineY - tileBaseY);

    if (inst->style && inst->style->avatarSize > 0) {
        avatarW  = inst->style->avatarSize;
        padLeft  = inst->style->postPadLeft;
        avatarGap = inst->style->avatarGap;
    } else {
        avatarW  = 35;
        padLeft  = 6;
        avatarGap = 6;
    }
    textX = (WORD)(padLeft + avatarW + avatarGap);

    /* Thread-reply marker: full-height vertical accent line down the left
     * edge, for posts shown as replies in "discussion mode" (see
     * TTL_HOT_THREAD / TTLPost.isThreadReply) -- drawn unconditionally (no
     * style-DC dependency), same as the post-bottom separator line in
     * ttl_render_item_in_tile, so it survives even a transient
     * no-style-yet render. Purely decorative, no layout/height impact --
     * otherwise identical to a normal toot, per the "same layouting as
     * classic toots" requirement. */
    if (post->isThreadReply) {
        SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
        Move(rp, 2, drawY);
        Draw(rp, 2, (WORD)(drawY + post->height - 1));
    }

    /* ---- Avatar: draw from cache if available, else placeholder ---- */
    {
        WORD ay = (WORD)(drawY + TTL_POST_PAD_TOP);
            WORD ax = padLeft;
            WORD as = avatarW;
            RgbImage *avImg = inst->avatarImages
                            ? AvatarImages_Get(inst->avatarImages, post->acct)
                            : NULL;

            if (avImg) {
                /* The cached image is already box-fit to a fixed size (see
                 * fs3ethumb.h) and may not be square -- aspect-fit it into
                 * the as x as avatar box (same rule bmimage.c's box-fit
                 * uses) and centre it, then let RgbImage_DrawScaled do the
                 * actual scale+draw at whatever the live avatarSize is. */
                ULONG dw, dh;
                WORD  bx, by;

                if (avImg->width >= avImg->height) {
                    dw = as;
                    dh = ((ULONG)avImg->height * (ULONG)as) / avImg->width;
                } else {
                    dh = as;
                    dw = ((ULONG)avImg->width * (ULONG)as) / avImg->height;
                }
                if (dw < 1) dw = 1;
                if (dh < 1) dh = 1;

                bx = (WORD)(ax + (as - (WORD)dw) / 2);
                by = (WORD)(ay + (as - (WORD)dh) / 2);

                RgbImage_DrawScaled(avImg, rp, inst->screen, inst->style->dcNormal,
                                     bx, by, (UWORD)dw, (UWORD)dh);
            } else {
                UBYTE fmt = BMFMT_UNKNOWN;
                BOOL  failed = (inst->avatarImages && post->acct)
                             && AvatarImages_Failed(inst->avatarImages, post->acct, &fmt);

                ttl_draw_avatar_placeholder(rp, ax, ay, as,
                    (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT), bgpen);

                /* Decode failed and the source sniffed as WebP -- same
                 * "say so instead of a bare box" treatment as a failed
                 * media thumbnail below (see the TTL_HOT_IMAGE case in
                 * this same function). */
                if (failed && fmt == BMFMT_WEBP && inst->style && inst->style->dcNormal) {
                    struct URPDrawContext *dcBody = inst->style->dcNormal;
                    const char *label = "webp";
                    struct URPTextMetric m;
                    struct URPTextPos    pos;
                    LONG nc = utf8_codepoints_range(label, label + strlen(label));

                    URPDC_SetDrawColorFromPen(dcBody, inst->screen,
                        (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT), bgpen);
                    URPDC_TextSizeUTF8(dcBody, label, nc, &m);
                    pos.x = (WORD)(ax + (as - m.width) / 2);
                    pos.y = (WORD)(ay + (as - inst->lineHeight) / 2 + inst->lineAscent);
                    URPDrawTextUTF8(rp, dcBody, &pos, label, (ULONG)nc);
                }
            }
        }

        /* ---- Text rendering (requires style DCs) ---- */
        if (inst->style && inst->style->dcNormal) {


            struct URPDrawContext *dcName = inst->style->dcUsername;
            struct URPDrawContext *dcMini = inst->style->dcMini;
            struct URPDrawContext *dcBody = inst->style->dcNormal;
            WORD   curY;
            WORD   baselineY;

            LONG bgPen  = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);
            LONG txtPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TEXT);
            LONG dimPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TEXT_DIM);
            LONG namePen= (LONG)FS3E_PEN(inst->style, FS3E_COLOR_USERNAME);

// bdbprintf("ttl_render_tile bgPen:%d\n",bgPen);
// bdbprintf("ttl_render_tile txtPen:%d\n",txtPen);
            curY = (WORD)(drawY + TTL_POST_PAD_TOP);

            /* "↺ Name boosted" header line (dcMini, dim pen) — reblogs only.
             * Mutually exclusive with the notifications-view prefix line
             * below -- see TTLPost.notifType's comment. */
            if (post->boostBy && post->boostBy[0]) {
                char boostLine[128];

                ttl_format_glyph_line(boostLine, sizeof(boostLine), "\xE2\x99\xBB ",
                                      MSG_TL_BOOSTED, post->boostBy);
                baselineY = (WORD)(curY + inst->miniLineAscent);
                URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                tile_draw_text(inst, rp, textX, baselineY, boostLine, dcMini);
                curY += inst->miniLineHeight;
            } else if (post->notifType < TTL_NOTIF_VERBFORMAT_COUNT &&
                       notifVerbFormat[post->notifType].glyph != NULL) {
                char notifLine[256];

                ttl_format_glyph_line(notifLine, sizeof(notifLine),
                         notifVerbFormat[post->notifType].glyph,
                         notifVerbFormat[post->notifType].msgId,
                         (post->notifActorName && post->notifActorName[0])
                             ? post->notifActorName : LOC(MSG_TL_SOMEONE));
                baselineY = (WORD)(curY + inst->miniLineAscent);
                URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                tile_draw_text(inst, rp, textX, baselineY, notifLine, dcMini);
                curY += inst->miniLineHeight;
            }

            /* Username (dcUsername) */
            baselineY = (WORD)(curY + inst->nameLineAscent);
            URPDC_SetDrawColorFromPen(dcName, inst->screen, namePen, bgPen);
            tile_draw_text(inst, rp, textX, baselineY, post->username, dcName);
            curY += inst->nameLineHeight;

            /* Acct (dcMini, dim pen) */
            URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
            baselineY = (WORD)(curY + inst->miniLineAscent);
            tile_draw_text(inst, rp, textX, baselineY, post->acct, dcMini);
            curY += inst->miniLineHeight;

            /* Timestamp -- top-right corner, dcMini, stacked as two lines
             * (date, then "HH:MM:SS UTC") since the raw single-line string
             * is too wide to fit that corner alongside the name/acct block
             * -- see ttl_format_timestamp_lines. Both lines share ONE X
             * (the wider line's right-aligned X, i.e. the smaller/more
             * leftward of the two): the date is always a bit narrower
             * than "HH:MM:SS UTC", and right-aligning each line
             * independently would stagger their left edges into a ragged,
             * harder-to-read block instead of a flush-left one. */
            if (post->timestamp && post->timestamp[0]) {
                char dateLine[16], timeLine[16];
                struct URPTextMetric tsm;
                WORD tsX = inst->gadWidth, tsY1;

                ttl_format_timestamp_lines(post->timestamp, dateLine, sizeof(dateLine),
                                            timeLine, sizeof(timeLine));
                URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                tsY1 = (WORD)(drawY + TTL_POST_PAD_TOP + inst->nameLineAscent);

                if (dateLine[0]) {
                    URPDC_TextSizeUTF8(dcMini, dateLine, -1, &tsm);
                    tsX = (WORD)(inst->gadWidth - TTL_POST_PAD_RIGHT - tsm.width);
                }
                if (timeLine[0]) {
                    WORD x;
                    URPDC_TextSizeUTF8(dcMini, timeLine, -1, &tsm);
                    x = (WORD)(inst->gadWidth - TTL_POST_PAD_RIGHT - tsm.width);
                    if (x < tsX) tsX = x;
                }

                if (dateLine[0])
                    tile_draw_text(inst, rp, tsX, tsY1, dateLine, dcMini);
                if (timeLine[0]) {
                    WORD tsY2 = (WORD)(tsY1 + inst->miniLineHeight);
                    tile_draw_text(inst, rp, tsX, tsY2, timeLine, dcMini);
                }
            }

            /* Ensure text Y is below avatar */
            {
                WORD minY = (WORD)(drawY + TTL_POST_PAD_TOP + avatarW);
                if (curY < minY) curY = minY;
            }

            /* Body text: draw the pre-wrapped TTL_SPAN_BODY spans built by
             * ttl_post_layout (via fs3etextwrap) -- this is what makes
             * drawn pixels match the height layout reserved; there is no
             * re-wrapping at draw time anymore. Skipped while a sensitive
             * post is hidden -- ttl_draw_sensitive_zone() below draws the
             * blur/warning zone over the same [sensitiveTopY,
             * sensitiveBottomY) rect instead. */
            URPDC_SetDrawColorFromPen(dcBody, inst->screen, txtPen, bgPen);
            {
                TTLTextSpan *sp;
                UBYTE hi;
                BOOL  contentHidden = (post->sensitive && !post->contentRevealed);

                if (!contentHidden) {
                for (sp = (TTLTextSpan *)post->textSpans.mlh_Head;
                     sp->node.mln_Succ;
                     sp = (TTLTextSpan *)sp->node.mln_Succ)
                {
                    WORD lineY, baseline;
                    if (sp->spanType != TTL_SPAN_BODY) continue;
                    lineY    = (WORD)(drawY + sp->postRelY);
                    baseline = (WORD)(lineY + sp->ascent);
                    tile_draw_text(inst, rp, sp->x, baseline, sp->utf8, dcBody);
                }
                }

                if (post->sensitive)
                    ttl_draw_sensitive_zone(inst, rp, post, drawY);

                /* Recolor @mention / #hashtag / URL tokens with the link
                 * pen: same glyphs, same spot, redrawn on top in a
                 * different draw colour (see ttl_post_ensure_hotspots for
                 * where these rects/strings come from). Draws hs->visibleLen
                 * bytes, NOT hs->dataLen -- dataLen is the token's full,
                 * unwrapped click-target text (can run past this row when
                 * word-wrap split a long URL across rows), while
                 * visibleLen is just the prefix that actually landed in
                 * this hotspot's own [x,w) -- see TTLHotSpot.visibleLen's
                 * doc comment. Using dataLen here redrew the WHOLE token as
                 * one unwrapped, unclickable line past the wrapped text. */
                {
                    LONG linkPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_HASHTAG);
                    URPDC_SetDrawColorFromPen(dcBody, inst->screen, linkPen, bgPen);
                    for (hi = 0; hi < post->hotSpotCount; hi++) {
                        TTLHotSpot *hs = &post->hotSpots[hi];
                        if (hs->type != TTL_HOT_MENTION &&
                            hs->type != TTL_HOT_HASHTAG &&
                            hs->type != TTL_HOT_URL) continue;
                        tile_draw_text_n(rp, hs->x,
                                         (WORD)(drawY + hs->y + inst->lineAscent),
                                         hs->data, hs->visibleLen, dcBody);
                    }
                }

                /* Media preview: the actual thumbnail once its RgbImage is
                 * loaded (AvatarImages_GetMedia -- same fetch/thumbnail/
                 * cache pipeline as avatars, a separate pool keyed by
                 * URL), else the placeholder rectangle as before. */
                for (hi = 0; hi < post->hotSpotCount; hi++) {
                    TTLHotSpot *hs = &post->hotSpots[hi];
                    WORD rx, ry;
                    RgbImage *thumb;

                    /* Audio attachment: no thumbnail was ever fetched for
                     * this slot (see friendsh3ep.c's FETCH_IMAGE loop) --
                     * draw the theme's soundplay.png (st->soundPlayImage,
                     * see its doc comment in fs3estyle.h) box-fit-scaled in
                     * its place, same box-fit math as the real media thumb
                     * below. Falls back to a filled rect with a centered
                     * play glyph (the original placeholder, same pattern as
                     * the prev/next arrows below) when no theme provides
                     * that image. */
                    if (hs->type == TTL_HOT_PLAY_AUDIO) {
                        RgbImage *soundPlay = &inst->style->soundPlayImage;

                        rx = hs->x;
                        ry = (WORD)(drawY + hs->y);

                        if (RgbImage_IsLoaded(soundPlay)) {
                            ULONG dw, dh;
                            WORD  bx, by;

                            if ((ULONG)hs->w * soundPlay->height <= (ULONG)hs->h * soundPlay->width) {
                                dw = hs->w;
                                dh = ((ULONG)soundPlay->height * (ULONG)hs->w) / soundPlay->width;
                            } else {
                                dh = hs->h;
                                dw = ((ULONG)soundPlay->width * (ULONG)hs->h) / soundPlay->height;
                            }
                            if (dw < 1) dw = 1;
                            if (dh < 1) dh = 1;

                            bx = (WORD)(rx + (hs->w - (WORD)dw) / 2);
                            by = (WORD)(ry + (hs->h - (WORD)dh) / 2);

                            RgbImage_DrawScaled(soundPlay, rp, inst->screen, inst->style->dcNormal,
                                                 bx, by, (UWORD)dw, (UWORD)dh);
                        } else {
                            const char *glyph = "\xE2\x96\xB6"; /* ▶ */
                            struct URPTextMetric m;
                            struct URPTextPos    pos;
                            LONG nc;

                            SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
                            RectFill(rp, rx, ry, (WORD)(rx + hs->w - 1), (WORD)(ry + hs->h - 1));

                            nc = utf8_codepoints_range(glyph, glyph + strlen(glyph));
                            URPDC_SetDrawColorFromPen(dcBody, inst->screen,
                                (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT), bgPen);
                            URPDC_TextSizeUTF8(dcBody, glyph, nc, &m);
                            pos.x = (WORD)(rx + (hs->w - m.width) / 2);
                            pos.y = (WORD)(ry + (hs->h - inst->lineHeight) / 2 + inst->lineAscent);
                            URPDrawTextUTF8(rp, dcBody, &pos, glyph, (ULONG)nc);
                        }
                        continue;
                    }

                    if (hs->type != TTL_HOT_IMAGE) continue;
                    rx = hs->x;
                    ry = (WORD)(drawY + hs->y);

                    /* Where the "mp4"/"gif" badge below actually lands --
                     * the real drawn image rect (bx,by/dw,dh) when a thumb
                     * is loaded, since box-fit can letterbox it well
                     * inside [rx,ry,hs->w,hs->h) and a badge anchored to
                     * the outer hotspot rect could then sit in the empty
                     * letterbox margin instead of over the actual pixels;
                     * the placeholder/blurhash rect otherwise, which does
                     * fill [rx,ry,hs->w,hs->h) exactly. */
                    WORD badgeX = rx, badgeY = ry;

                    thumb = (inst->avatarImages && hs->data)
                          ? AvatarImages_GetMedia(inst->avatarImages, hs->data)
                          : NULL;

                    if (thumb && RgbImage_IsLoaded(thumb)) {
                        /* Box-fit thumb into hs->w x hs->h (not
                         * necessarily square, unlike the avatar box) --
                         * whichever axis is the tighter constraint wins;
                         * see rgbimage.h's box-fit rule. */
                        ULONG dw, dh;
                        WORD  bx, by;

                        if ((ULONG)hs->w * thumb->height <= (ULONG)hs->h * thumb->width) {
                            dw = hs->w;
                            dh = ((ULONG)thumb->height * (ULONG)hs->w) / thumb->width;
                        } else {
                            dh = hs->h;
                            dw = ((ULONG)thumb->width * (ULONG)hs->h) / thumb->height;
                        }
                        if (dw < 1) dw = 1;
                        if (dh < 1) dh = 1;

                        bx = (WORD)(rx + (hs->w - (WORD)dw) / 2);
                        by = (WORD)(ry + (hs->h - (WORD)dh) / 2);
                        badgeX = bx;
                        badgeY = by;

                        RgbImage_DrawScaled(thumb, rp, inst->screen, inst->style->dcNormal,
                                             bx, by, (UWORD)dw, (UWORD)dh);
                    } else {
                        UBYTE fmt = BMFMT_UNKNOWN;
                        BOOL  failed = (inst->avatarImages && hs->data)
                                     && AvatarImages_MediaFailed(inst->avatarImages, hs->data, &fmt);
                        BOOL  drewBlurhash = FALSE;

                        /* No thumbnail yet (still fetching, or deferred
                         * altogether by settings.thumbnailsOnlyOnClick --
                         * see fs3esettings.h) -- draw the attachment's
                         * blurhash (decoded once into 16 flat colors at
                         * post-setup time, see fs3eblurhash.h/TTLPost.
                         * mediaBlurhashColors) as a 4x4 mosaic instead of
                         * the plain accent-colored placeholder rect below,
                         * remapping each cell's RGB to the screen's actual
                         * palette via FindColor() (no ObtainBestPenA --
                         * these are transient per-post colors, not worth
                         * permanently allocating a pen for, unlike
                         * FS3EManagedColor in fs3estyle.c). */
                        if (post->mediaCurrentIndex < post->mediaCount &&
                            post->mediaBlurhashValid[post->mediaCurrentIndex])
                        {
                            struct ColorMap *cm = inst->screen->ViewPort.ColorMap;
                            UBYTE (*cellColors)[3] = post->mediaBlurhashColors[post->mediaCurrentIndex];
                            WORD  gr, gc;

                            for (gr = 0; gr < FS3EBLURHASH_GRID; gr++) {
                                WORD cy0 = (WORD)(ry + ((LONG)hs->h * gr) / FS3EBLURHASH_GRID);
                                WORD cy1 = (WORD)(ry + ((LONG)hs->h * (gr + 1)) / FS3EBLURHASH_GRID - 1);
                                for (gc = 0; gc < FS3EBLURHASH_GRID; gc++) {
                                    UBYTE *col = cellColors[gr * FS3EBLURHASH_GRID + gc];
                                    WORD   cx0 = (WORD)(rx + ((LONG)hs->w * gc) / FS3EBLURHASH_GRID);
                                    WORD   cx1 = (WORD)(rx + ((LONG)hs->w * (gc + 1)) / FS3EBLURHASH_GRID - 1);
                                    LONG   pen = FindColor(cm,
                                        0x01010101UL * col[0],
                                        0x01010101UL * col[1],
                                        0x01010101UL * col[2], -1);

                                    SetAPen(rp, pen);
                                    RectFill(rp, cx0, cy0, cx1, cy1);
                                }
                            }
                            drewBlurhash = TRUE;
                        }

                        if (!drewBlurhash) {
                            SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
                            RectFill(rp, rx, ry, (WORD)(rx + hs->w - 1), (WORD)(ry + hs->h - 1));
                        }

                        /* Decode failed and the source sniffed as WebP
                         * (see BmImage_SniffFormat) -- say so instead of
                         * leaving a bare box with no explanation. Same
                         * treatment for BMFMT_UNKNOWN: the download
                         * succeeded but the bytes match no known image
                         * signature at all -- diagnosed as a stale proxy
                         * URL baked into an old bookmark's cached status
                         * JSON (the server only proxies/caches a remote
                         * post's media for a limited time; a live/Search
                         * fetch always gets a fresh URL, a bookmark's raw
                         * JSON can outlive it). Same text as
                         * MSG_MEDIA_CACHE_EXPIRED, which is not in UTF-8. */
                        if (failed && (fmt == BMFMT_WEBP || fmt == BMFMT_UNKNOWN)) {
                            const char *label = (fmt == BMFMT_WEBP)
                                              ? "webp" : LOC(MSG_TL_IMAGEEXPIRED);
                            struct URPTextMetric m;
                            struct URPTextPos    pos;
                            LONG nc = utf8_codepoints_range(label, label + strlen(label));

                            URPDC_SetDrawColorFromPen(dcBody, inst->screen,
                                (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT), bgPen);
                            URPDC_TextSizeUTF8(dcBody, label, nc, &m);
                            pos.x = (WORD)(rx + (hs->w - m.width) / 2);
                            pos.y = (WORD)(ry + (hs->h - inst->lineHeight) / 2 + inst->lineAscent);
                            URPDrawTextUTF8(rp, dcBody, &pos, label, (ULONG)nc);
                        }
                    }

                    /* "mp4 🎬"/"gif 🎬" badge for a video/GIFV attachment,
                     * drawn directly over the top-left corner of the real
                     * image/placeholder pixels just drawn above (badgeX/Y,
                     * not the outer hotspot rect -- see that variable's own
                     * doc comment for why) -- these still just show the
                     * ordinary preview-frame thumbnail like a plain image,
                     * so this is the only thing marking it as playable
                     * rather than a still. No filled background box (that
                     * read as an ugly grey slab over the picture) -- a
                     * plain 1px dark drop-shadow behind light text instead,
                     * same "readable over arbitrary image content" trick
                     * as any photo app's HUD text. Not
                     * localized: a file type. */
                    if (post->mediaCurrentIndex < post->mediaCount) {
                        ULONG curKind = post->mediaKinds[post->mediaCurrentIndex];

                        if (curKind == TTL_MEDIA_KIND_VIDEO || curKind == TTL_MEDIA_KIND_GIFV) {
                            /* Both kinds say "mp4" -- Mastodon transcodes
                             * any uploaded GIF server-side into a muted,
                             * looping mp4 (that's what "gifv" itself
                             * means: GIF-like playback, video delivery),
                             * so a GIFV attachment's real downloadable
                             * file genuinely is an mp4 too, same as
                             * VIDEO -- see fmas_MediaVideoUrls' doc
                             * comment in fs3enet.h. */
                            const char *label = "mp4 \xF0\x9F\x8E\xAC"; /* 🎬 */
                            struct URPTextPos pos;
                            LONG  nc = utf8_codepoints_range(label, label + strlen(label));
                            WORD  pad = 3;
                            /* NOT named shadowPen/textPen -- those collide
                             * with #define shadowPen SHADOWPEN / #define
                             * textPen TEXTPEN, obsolete gadget-rendering
                             * aliases pulled in transitively by <proto/
                             * intuition.h> (see intuition/iobsolete.h), and
                             * silently rewrite the declaration into
                             * nonsense ("LONG SHADOWPEN_VALUE = ..."). */
                            LONG  badgeShadowPen = FindColor(inst->screen->ViewPort.ColorMap, 0, 0, 0, -1);
                            LONG  badgeTextPen   = FindColor(inst->screen->ViewPort.ColorMap,
                                                         0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, -1);

                            pos.x = (WORD)(badgeX + pad + 1);
                            pos.y = (WORD)(badgeY + pad + inst->lineAscent + 1);
                            URPDC_SetDrawColorFromPen(dcBody, inst->screen, badgeShadowPen, -1);
                            URPDrawTextUTF8(rp, dcBody, &pos, label, (ULONG)nc);

                            pos.x = (WORD)(badgeX + pad);
                            pos.y = (WORD)(badgeY + pad + inst->lineAscent);
                            URPDC_SetDrawColorFromPen(dcBody, inst->screen, badgeTextPen, -1);
                            URPDrawTextUTF8(rp, dcBody, &pos, label, (ULONG)nc);
                        }
                    }
                }

                /* Prev/next arrows, overlaid on the image, at the exact
                 * zones ttl_post_build_hotspots computed -- only present
                 * (TTL_HOT_MEDIA_PREV/NEXT hot-spots exist) when the post
                 * has more than one image. */
                {
                    LONG arrowPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT);
                    URPDC_SetDrawColorFromPen(dcBody, inst->screen, arrowPen, bgPen);
                    for (hi = 0; hi < post->hotSpotCount; hi++) {
                        TTLHotSpot *hs = &post->hotSpots[hi];
                        const char *glyph;
                        struct URPTextMetric m;
                        struct URPTextPos pos;
                        LONG nc;

                        if      (hs->type == TTL_HOT_MEDIA_PREV) glyph = "\xE2\x97\x80"; /* ◀ */
                        else if (hs->type == TTL_HOT_MEDIA_NEXT) glyph = "\xE2\x96\xB6"; /* ▶ */
                        else continue;

                        nc = utf8_codepoints_range(glyph, glyph + strlen(glyph));
                        URPDC_TextSizeUTF8(dcBody, glyph, nc, &m);
                        pos.x = (WORD)(hs->x + (hs->w - m.width) / 2);
                        pos.y = (WORD)(drawY + hs->y + (hs->h - inst->lineHeight) / 2 + inst->lineAscent);
                        URPDrawTextUTF8(rp, dcBody, &pos, glyph, (ULONG)nc);
                    }
                }

                /* Attachment counter ("1/2"), pinned to the bottom-right
                 * corner of the preview rect whenever there's more than
                 * one to browse between (same condition as the prev/next
                 * arrows above) -- background-filled so it stays legible
                 * over any image content, not just plain-colored ones.
                 * Skipped while hidden: unlike the image/arrow draws above
                 * (which naturally no-op with no TTL_HOT_IMAGE/MEDIA_PREV/
                 * NEXT hotspots present -- see ttl_toot_build_hotspots),
                 * this one is driven by post->mediaCount directly, so it
                 * needs its own explicit check. */
                if (post->mediaCount > 1 && !contentHidden) {
                    char  counter[16];
                    struct URPTextMetric m;
                    struct URPTextPos    pos;
                    LONG  nc;
                    WORD  padX = 3, padY = 1;
                    WORD  boxW, boxH, boxX, boxY;

                    snprintf(counter, sizeof(counter), "%lu/%lu",
                             (unsigned long)(post->mediaCurrentIndex + 1),
                             (unsigned long)post->mediaCount);
                    nc = utf8_codepoints_range(counter, counter + strlen(counter));
                    URPDC_TextSizeUTF8(dcBody, counter, nc, &m);

                    boxW = (WORD)(m.width + padX * 2);
                    boxH = (WORD)(inst->lineHeight + padY * 2);
                    boxX = (WORD)(post->previewX + post->previewW - boxW);
                    boxY = (WORD)(drawY + post->previewY + post->previewH - boxH);

                    SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
                    RectFill(rp, boxX, boxY, (WORD)(boxX + boxW - 1), (WORD)(boxY + boxH - 1));

                    URPDC_SetDrawColorFromPen(dcBody, inst->screen,
                        (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT),
                        (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
                    pos.x = (WORD)(boxX + padX);
                    pos.y = (WORD)(boxY + padY + inst->lineAscent);
                    URPDrawTextUTF8(rp, dcBody, &pos, counter, (ULONG)nc);
                }

                /* Link preview card -- see TTLPost.hasCard/cardX/Y/W/H/
                 * cardImgH/cardTitleLines/cardDescLines, all computed once
                 * by ttl_toot_layout. Image strip (if any) via the
                 * identical AvatarImages_GetCard()/RgbImage_DrawScaled
                 * pipeline the media thumbnail above already uses, just a
                 * separate cache pool; provider/title/description are
                 * plain text rows drawn directly (not via post->textSpans --
                 * card text isn't selectable, unlike the toot body). */
                if (post->hasCard && post->cardW > 0) {
                    WORD cardPad = 4;
                    WORD rx = post->cardX;
                    WORD ry = (WORD)(drawY + post->cardY);
                    WORD rowY;
                    WORD cardRight  = (WORD)(rx + post->cardW - 1);
                    WORD cardBottom = (WORD)(ry + post->cardH - 1);
                    LONG cardBgPen  = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_CARD_BG);

                    /* Opaque background -- without this, an unbroken long
                     * line in the body text above (typically a URL
                     * fs3etextwrap can't find a break point in) can run
                     * underneath and show through the card's own text,
                     * since nothing was ever painted behind it before. The
                     * border is drawn last (see below), after the image/
                     * text content, so it's never partly covered by an
                     * image that happens to box-fit flush to an edge. */
                    SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_CARD_BG));
                    RectFill(rp, rx, ry, cardRight, cardBottom);

                    if (post->cardImgH > 0) {
                        RgbImage *cimg = (inst->avatarImages && post->cardImageUrl)
                                       ? AvatarImages_GetCard(inst->avatarImages, post->cardImageUrl)
                                       : NULL;

                        if (cimg && RgbImage_IsLoaded(cimg)) {
                            ULONG dw, dh;
                            WORD  bx, by;
                            WORD  boxW = post->cardW, boxH = post->cardImgH;

                            if ((ULONG)boxW * cimg->height <= (ULONG)boxH * cimg->width) {
                                dw = boxW;
                                dh = ((ULONG)cimg->height * (ULONG)boxW) / cimg->width;
                            } else {
                                dh = boxH;
                                dw = ((ULONG)cimg->width * (ULONG)boxH) / cimg->height;
                            }
                            if (dw < 1) dw = 1;
                            if (dh < 1) dh = 1;

                            bx = (WORD)(rx + (boxW - (WORD)dw) / 2);
                            by = (WORD)(ry + (boxH - (WORD)dh) / 2);

                            RgbImage_DrawScaled(cimg, rp, inst->screen, inst->style->dcNormal,
                                                 bx, by, (UWORD)dw, (UWORD)dh);
                        } else {
                            SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
                            RectFill(rp, rx, ry, (WORD)(rx + post->cardW - 1), (WORD)(ry + post->cardImgH - 1));
                        }
                    }

                    /* Text block below the image strip (or right at the
                     * box top, padded, if there's no image at all). */
                    rowY = (WORD)(ry + post->cardImgH + cardPad);

                    if (post->cardProviderName && post->cardProviderName[0]) {
                        URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, cardBgPen);
                        tile_draw_text(inst, rp, (WORD)(rx + cardPad),
                                       (WORD)(rowY + inst->miniLineAscent),
                                       post->cardProviderName, dcMini);
                        rowY += inst->miniLineHeight;
                    }

                    {
                        ULONG li;
                        URPDC_SetDrawColorFromPen(dcMini, inst->screen, txtPen, cardBgPen);
                        for (li = 0; li < post->cardTitleLineCount; li++) {
                            tile_draw_text(inst, rp, (WORD)(rx + cardPad),
                                           (WORD)(rowY + inst->miniLineAscent),
                                           post->cardTitleLines[li], dcMini);
                            rowY += inst->miniLineHeight;
                        }
                    }

                    {
                        ULONG li;
                        URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, cardBgPen);
                        for (li = 0; li < post->cardDescLineCount; li++) {
                            tile_draw_text(inst, rp, (WORD)(rx + cardPad),
                                           (WORD)(rowY + inst->miniLineAscent),
                                           post->cardDescLines[li], dcMini);
                            rowY += inst->miniLineHeight;
                        }
                    }

                    /* Thin border, drawn last so it's always crisp on top
                     * of the fill/image/text above. */
                    SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_CARD_BORDER));
                    Move(rp, rx, ry);
                    Draw(rp, cardRight, ry);
                    Draw(rp, cardRight, cardBottom);
                    Draw(rp, rx, cardBottom);
                    Draw(rp, rx, ry);
                }

                /* Poll ("survey") -- two render modes, see
                 * ttl_poll_show_results/TTL_POST_MAX_POLL_OPTIONS's own
                 * comment in fs3etoottimeline.h. pollBlockY was computed
                 * once by ttl_toot_layout and is reused verbatim here --
                 * never re-derived (see that function's comment); the
                 * unvoted-open row math below MUST match
                 * ttl_toot_build_hotspots's own poll loop exactly, same
                 * reason. */
                if (post->pollOptionCount > 0) {
                    BOOL  showResults = ttl_poll_show_results(post);
                    WORD  pollTextW = (WORD)(inst->gadWidth - textX - TTL_POST_PAD_RIGHT);
                    WORD  rowY = (WORD)(drawY + post->pollBlockY);
                    ULONG oi;

                    if (showResults) {
                        LONG accentPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT);
                        LONG trackPen  = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_BUTTON_BG);

                        for (oi = 0; oi < post->pollOptionCount; oi++) {
                            const char *title = post->pollOptionTitles[oi] ? post->pollOptionTitles[oi] : "";
                            ULONG votes = post->pollOptionVotes[oi];
                            ULONG pct = (post->pollVotesCount > 0)
                                      ? (votes * 100) / post->pollVotesCount : 0;
                            char pctLabel[16];
                            struct URPTextMetric m;
                            WORD barY = (WORD)(rowY + inst->miniLineHeight);
                            WORD fillW;

                            snprintf(pctLabel, sizeof(pctLabel), "%lu%%", (unsigned long)pct);

                            URPDC_SetDrawColorFromPen(dcMini, inst->screen, txtPen, bgPen);
                            tile_draw_text(inst, rp, textX, (WORD)(rowY + inst->miniLineAscent), title, dcMini);

                            URPDC_TextSizeUTF8(dcMini, pctLabel, -1, &m);
                            URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                            tile_draw_text(inst, rp,
                                           (WORD)(inst->gadWidth - TTL_POST_PAD_RIGHT - m.width),
                                           (WORD)(rowY + inst->miniLineAscent), pctLabel, dcMini);

                            SetAPen(rp, trackPen);
                            RectFill(rp, textX, barY, (WORD)(textX + pollTextW - 1), (WORD)(barY + TTL_POLL_BAR_H - 1));

                            fillW = (WORD)(((LONG)pollTextW * (LONG)pct) / 100);
                            if (fillW > 0) {
                                SetAPen(rp, accentPen);
                                RectFill(rp, textX, barY, (WORD)(textX + fillW - 1), (WORD)(barY + TTL_POLL_BAR_H - 1));
                            }

                            rowY = (WORD)(rowY + inst->miniLineHeight + TTL_POLL_BAR_H + TTL_POLL_ROW_GAP);
                        }
                    } else {
                        /* Open, not yet voted -- a round radio-button glyph
                         * (unchecked; there's no local "selected but not
                         * yet submitted" state to reflect -- picking an
                         * option and confirming are the same click, see
                         * TTL_HOT_POLL_VOTE) plus the plain option title,
                         * no percentage/bar (matches official Mastodon
                         * apps: results stay hidden from an un-voted open
                         * poll so seeing them can't bias the vote). */
                        for (oi = 0; oi < post->pollOptionCount; oi++) {
                            const char *title = post->pollOptionTitles[oi] ? post->pollOptionTitles[oi] : "";
                            WORD markW;

                            if (post->pollMultiple) {
                                markW = inst->miniLineAscent;
                                if (markW < 7) markW = 7;
                                ttl_draw_check_box(rp, textX, rowY, markW,
                                    (BOOL)((post->pollSelMask >> oi) & 1), dimPen, txtPen);
                                markW += 2;
                            } else {
                                struct URPTextMetric m;
                                URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                                tile_draw_text(inst, rp, textX, (WORD)(rowY + inst->miniLineAscent),
                                               "\xE2\x97\x8B" /* U+25CB WHITE CIRCLE */, dcMini);
                                URPDC_TextSizeUTF8(dcMini, "\xE2\x97\x8B", -1, &m);
                                markW = (WORD)m.width;
                            }

                            URPDC_SetDrawColorFromPen(dcMini, inst->screen, txtPen, bgPen);
                            tile_draw_text(inst, rp, (WORD)(textX + markW + TTL_POLL_ROW_GAP),
                                           (WORD)(rowY + inst->miniLineAscent), title, dcMini);

                            rowY = (WORD)(rowY + inst->miniLineHeight + TTL_POLL_ROW_GAP);
                        }

                        /* "Vote" -- a filled button once a box is checked,
                         * before that just a dim outline (not clickable,
                         * see ttl_toot_build_hotspots). */
                        if (post->pollMultiple && post->pollVoteRowY > 0) {
                            WORD btnY = (WORD)(drawY + post->pollVoteRowY);
                            WORD btnR = (WORD)(textX + ttl_poll_vote_width(inst) - 1);
                            WORD btnB = (WORD)(btnY + ttl_poll_vote_height(inst) - 1);

                            if (post->pollSelMask) {
                                LONG btnPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_BUTTON_BG);
                                SetAPen(rp, btnPen);
                                RectFill(rp, textX, btnY, btnR, btnB);
                                URPDC_SetDrawColorFromPen(dcMini, inst->screen,
                                    (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT), btnPen);
                            } else {
                                SetAPen(rp, dimPen);
                                Move(rp, textX, btnY);
                                Draw(rp, btnR, btnY);
                                Draw(rp, btnR, btnB);
                                Draw(rp, textX, btnB);
                                Draw(rp, textX, btnY);
                                URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                            }
                            tile_draw_text(inst, rp, (WORD)(textX + TTL_POLL_VOTE_PADX),
                                (WORD)(btnY + TTL_POLL_VOTE_PADY + inst->miniLineAscent),
                                TTL_POLL_VOTE_LABEL, dcMini);
                            rowY = (WORD)(btnB + 1 + TTL_POLL_ROW_GAP);
                        }
                    }

                    {
                        char votes[64], summary[224];

                        snprintf(votes, sizeof(votes), LOC(MSG_TL_NVOTES),
                                 (unsigned long)post->pollVotesCount);
                        if (post->pollExpired) {
                            snprintf(summary, sizeof(summary), "%s \xC2\xB7 %s",
                                     votes, LOC(MSG_TL_POLLCLOSED));
                        } else if (post->pollVoted) {
                            char remain[80];
                            ttl_format_poll_remaining(post->pollExpiresAt, inst->serverClockOffset,
                                                       remain, sizeof(remain));
                            snprintf(summary, sizeof(summary), "%s \xC2\xB7 %s \xC2\xB7 %s",
                                     votes, remain, LOC(MSG_TL_ALREADYVOTED));
                        } else {
                            ttl_format_poll_remaining(post->pollExpiresAt, inst->serverClockOffset,
                                                       summary, sizeof(summary));
                        }
                        URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                        tile_draw_text(inst, rp, textX, (WORD)(rowY + inst->miniLineAscent), summary, dcMini);
                    }
                }

                /* "Follow discussion up" -- this post is itself a reply;
                 * threadUpRowY was computed once by ttl_toot_layout and is
                 * reused verbatim here, same rule as pollBlockY above.
                 * Clickable -- see TTL_HOT_THREAD_UP. Opens the whole
                 * thread (ancestors AND descendants), unlike the "...down"
                 * row below (descendants only). */
                if (post->isReply && post->threadUpRowY > 0) {
                    LONG accentPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT);
                    WORD rowY    = (WORD)(drawY + post->threadUpRowY);
                    WORD barBotY = (WORD)(rowY + inst->miniLineHeight - 1);
                    char line[128];

                    SetAPen(rp, accentPen);
                    Move(rp, textX, rowY);
                    Draw(rp, textX, barBotY);

                    URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                    snprintf(line, sizeof(line), "\xE2\x86\x91 %s", LOC(MSG_TL_THREADUP)); /* ↑ */
                    tile_draw_text(inst, rp, (WORD)(textX + 6), (WORD)(rowY + inst->miniLineAscent),
                                   line, dcMini);
                }

                /* Thread indicator: short vertical bar + "..." meaning
                 * "this toot has replies, click to see the discussion" --
                 * threadRowY was computed once by ttl_toot_layout and is
                 * reused verbatim here -- never re-derived, same rule as
                 * pollBlockY above. Clickable -- see TTL_HOT_THREAD. */
                if (post->repliesCount > 0 && post->threadRowY > 0) {
                    LONG accentPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT);
                    WORD rowY    = (WORD)(drawY + post->threadRowY);
                    WORD barBotY = (WORD)(rowY + inst->miniLineHeight - 1);
                    char line[128];

                    SetAPen(rp, accentPen);
                    Move(rp, textX, rowY);
                    Draw(rp, textX, barBotY);

                    URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                    snprintf(line, sizeof(line), "\xE2\x86\x93 %s \xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2",
                             LOC(MSG_TL_THREADDOWN)); /* ↓ ... ••• */
                    tile_draw_text(inst, rp, (WORD)(textX + 6), (WORD)(rowY + inst->miniLineAscent),
                                   line, dcMini);
                }

                /* "Translate"/"Original Text" -- translateRowY was computed
                 * once by ttl_toot_layout and is reused verbatim here, same
                 * rule as pollBlockY/threadRowY above. Clickable -- see
                 * TTL_HOT_TRANSLATE. Label reflects post->showingTranslation,
                 * NOT merely whether translatedBody is cached -- a post can
                 * have a cached translation currently toggled back to
                 * showing the original. */
                if (post->canTranslate && post->translateRowY > 0) {
                    LONG accentPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT);
                    WORD rowY    = (WORD)(drawY + post->translateRowY);
                    WORD barBotY = (WORD)(rowY + inst->miniLineHeight - 1);
                    char line[128];

                    SetAPen(rp, accentPen);
                    Move(rp, textX, rowY);
                    Draw(rp, textX, barBotY);

                    URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, bgPen);
                    snprintf(line, sizeof(line), "\xF0\x9F\x8C\x90 %s", /* 🌐 */
                             LOC(post->showingTranslation ? MSG_TL_ORIGINALTEXT : MSG_TL_TRANSLATE));
                    tile_draw_text(inst, rp, (WORD)(textX + 6), (WORD)(rowY + inst->miniLineAscent),
                                   line, dcMini);
                }

                /* Action bar: ↩ Reply N  🔁 Boost N  📑/🔖  ⭐/💫 N — right-aligned,
                 * normal font. Same row Y formula, and the same labels/
                 * ttl_actionTypes[], that the hot-spot rects in
                 * ttl_post_build_hotspots are measured from (both build
                 * from ttl_build_action_labels(), see that function) --
                 * rather than re-deriving "where does the content end"
                 * from the body spans here (which used to ignore the media
                 * preview rect entirely when it was taller than the text,
                 * or stacked below it), this reads post->height, which
                 * ttl_post_layout already computed correctly accounting
                 * for whichever of the two is taller. */
                {
                    LONG actionPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT);
                    WORD barTopY = (WORD)(drawY + post->actionBarY);
                    WORD barBaselineY = (WORD)(barTopY + inst->lineAscent);
                    WORD xRight = (WORD)(inst->gadWidth - TTL_POST_PAD_RIGHT);
                    char labels[4][TTL_ACTION_LABEL_MAX];
                    int  a;
                    ttl_build_action_labels(post, labels);
                    URPDC_SetDrawColorFromPen(dcBody, inst->screen, actionPen, bgPen);
                    for (a = 3; a >= 0; a--) {
                        struct URPTextMetric m;
                        struct URPTextPos pos;
                        WORD itemX;
                        LONG nc = utf8_codepoints_range(labels[a],
                                     labels[a] + strlen(labels[a]));
                        URPDC_TextSizeUTF8(dcBody, labels[a], nc, &m);
                        itemX = (WORD)(xRight - m.width);
                        pos.x = itemX;
                        pos.y = barBaselineY;
                        URPDrawTextUTF8(rp, dcBody, &pos, labels[a], (ULONG)nc);
                        xRight = (WORD)(itemX - TTL_ACTION_GAP);
                    }
                }

                /* Modify/Delete -- left-aligned, own toots only. Same bar
                 * row (barBaselineY recomputed identically to the block
                 * above) and same ttl_ownActionTypes[]/ttl_ownActionMsgIds[]
                 * shared arrays that ttl_toot_build_hotspots measures its
                 * hot-spot rects from -- see the "single shared copy"
                 * comment on those arrays' definition. */
                if (post->isOwn) {
                    LONG actionPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACTION_TEXT);
                    WORD barTopY = (WORD)(drawY + post->actionBarY);
                    WORD barBaselineY = (WORD)(barTopY + inst->lineAscent);
                    WORD xLeft = textX;
                    /* Polls can't be edited (Mastodon has no endpoint for
                     * it), so a==0 (TTL_HOT_MODIFY/"Modify") is skipped for
                     * one -- see ttl_toot_build_hotspots's matching skip in
                     * fs3etoottimeline_posts.c, both driven by the same
                     * post->pollOptionCount check. Delete (a==1) still
                     * shows: you can always delete your own poll, just not
                     * change its options after the fact. */
                    int  a = (post->pollOptionCount > 0) ? 1 : 0;
                    URPDC_SetDrawColorFromPen(dcBody, inst->screen, actionPen, bgPen);
                    for (; a < 2; a++) {
                        struct URPTextMetric m;
                        struct URPTextPos pos;
                        const char *label = LOC(ttl_ownActionMsgIds[a]);
                        LONG nc = utf8_codepoints_range(label, label + strlen(label));
                        URPDC_TextSizeUTF8(dcBody, label, nc, &m);
                        pos.x = xLeft;
                        pos.y = barBaselineY;
                        URPDrawTextUTF8(rp, dcBody, &pos, label, (ULONG)nc);
                        xLeft = (WORD)(xLeft + m.width + TTL_ACTION_GAP);
                    }
                }

                /* Embedded quote block: a bordered box (same FS3E_COLOR_
                 * CARD_BG/CARD_BORDER pens and "fill+content first, border
                 * last so it's always crisp on top" order the link-preview
                 * card above already uses -- see that block's comment),
                 * containing a smaller avatar (same cache/pipeline as the
                 * main avatar above, keyed by quoteAuthorAcct), username/
                 * acct+timestamp, and wrapped body -- see TTLPost.hasQuote's
                 * doc comment and ttl_toot_layout for how quoteX/Y/W/H were
                 * computed. */
                if (post->hasQuote && post->quoteW > 0 && post->quoteH > 0) {
                    LONG accentPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT);
                    WORD qLeft   = post->quoteX;
                    WORD qTop    = (WORD)(drawY + post->quoteY);
                    WORD qRight  = (WORD)(qLeft + post->quoteW - 1);
                    WORD qBottom = (WORD)(qTop + post->quoteH - 1);
                    WORD qPad = 4;
                    WORD qAvatarSize = (WORD)(((LONG)avatarW * TTL_QUOTE_AVATAR_SCALE_NUM) / TTL_QUOTE_AVATAR_SCALE_DEN);
                    WORD qAvX = (WORD)(qLeft + qPad);
                    WORD qAvY = (WORD)(qTop + qPad);
                    WORD qTextX = (WORD)(qAvX + qAvatarSize + avatarGap);
                    WORD qY;
                    LONG quoteBgPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_CARD_BG);

                    SetAPen(rp, quoteBgPen);
                    RectFill(rp, qLeft, qTop, qRight, qBottom);

                    {
                        RgbImage *qAvImg = inst->avatarImages
                                          ? AvatarImages_Get(inst->avatarImages, post->quoteAuthorAcct)
                                          : NULL;
                        if (qAvImg) {
                            ULONG dw, dh;
                            WORD  bx, by;
                            if (qAvImg->width >= qAvImg->height) {
                                dw = qAvatarSize;
                                dh = ((ULONG)qAvImg->height * (ULONG)qAvatarSize) / qAvImg->width;
                            } else {
                                dh = qAvatarSize;
                                dw = ((ULONG)qAvImg->width * (ULONG)qAvatarSize) / qAvImg->height;
                            }
                            if (dw < 1) dw = 1;
                            if (dh < 1) dh = 1;
                            bx = (WORD)(qAvX + (qAvatarSize - (WORD)dw) / 2);
                            by = (WORD)(qAvY + (qAvatarSize - (WORD)dh) / 2);
                            RgbImage_DrawScaled(qAvImg, rp, inst->screen, dcBody, bx, by, (UWORD)dw, (UWORD)dh);
                        } else {
                            ttl_draw_avatar_placeholder(rp, qAvX, qAvY, qAvatarSize, accentPen, quoteBgPen);
                        }
                    }

                    qY = (WORD)(qTop + qPad);

                    if (post->quoteAuthorName && post->quoteAuthorName[0]) {
                        URPDC_SetDrawColorFromPen(dcMini, inst->screen, txtPen, quoteBgPen);
                        tile_draw_text(inst, rp, qTextX, (WORD)(qY + inst->miniLineAscent),
                                       post->quoteAuthorName, dcMini);
                    }
                    qY = (WORD)(qY + inst->miniLineHeight);

                    {
                        char line[192];
                        snprintf(line, sizeof(line), "%s%s%s",
                                 (post->quoteAuthorAcct && post->quoteAuthorAcct[0]) ? post->quoteAuthorAcct : "",
                                 (post->quoteTimestamp && post->quoteTimestamp[0]) ? " \xC2\xB7 " : "",
                                 (post->quoteTimestamp && post->quoteTimestamp[0]) ? post->quoteTimestamp : "");
                        if (line[0]) {
                            URPDC_SetDrawColorFromPen(dcMini, inst->screen, dimPen, quoteBgPen);
                            tile_draw_text(inst, rp, qTextX, (WORD)(qY + inst->miniLineAscent), line, dcMini);
                        }
                    }
                    qY = (WORD)(qY + inst->miniLineHeight);

                    if (post->quoteBodyLineCount > 0) {
                        ULONG bi;
                        qY = (WORD)(qY + 2);
                        URPDC_SetDrawColorFromPen(dcMini, inst->screen, txtPen, quoteBgPen);
                        for (bi = 0; bi < post->quoteBodyLineCount; bi++) {
                            if (post->quoteBodyLines[bi])
                                tile_draw_text(inst, rp, qTextX, (WORD)(qY + inst->miniLineAscent),
                                               post->quoteBodyLines[bi], dcMini);
                            qY = (WORD)(qY + inst->miniLineHeight);
                        }
                    }

                    /* Thin border, drawn last so it's always crisp on top
                     * of the fill/avatar/text above -- same rule the card
                     * box's own border follows. */
                    SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_CARD_BORDER));
                    Move(rp, qLeft, qTop);
                    Draw(rp, qRight, qTop);
                    Draw(rp, qRight, qBottom);
                    Draw(rp, qLeft, qBottom);
                    Draw(rp, qLeft, qTop);
                }
            }
        }
}

/* ------------------------------------------------------------------ */
/* ttl_boundary_render -- TTLItemClass.render for TTLLoadNewer_Class /  */
/* TTLLoadOlder_Class: a single centered line drawn from post->body.    */
/* ------------------------------------------------------------------ */

void ttl_boundary_render(TTLData *inst, struct RastPort *rp, TTLPost *post, LONG tileBaseY)
{
    WORD  drawY = (WORD)(post->timelineY - tileBaseY);
    LONG  bgPen  = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);
    LONG  txtPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT);
    struct URPDrawContext *dc = inst->style ? inst->style->dcNormal : NULL;

    if (!dc || !post->body || !post->body[0]) return;

    {
        struct URPTextMetric m;
        struct URPTextPos    pos;
        LONG nc = utf8_codepoints_range(post->body, post->body + strlen(post->body));

        URPDC_SetDrawColorFromPen(dc, inst->screen, txtPen, bgPen);
        URPDC_TextSizeUTF8(dc, post->body, nc, &m);

        pos.x = (WORD)((inst->gadWidth - m.width) / 2);
        pos.y = (WORD)(drawY + (post->height - inst->lineHeight) / 2 + inst->lineAscent);
        URPDrawTextUTF8(rp, dc, &pos, post->body, (ULONG)nc);
    }
}

/* TTLItemClass.render for TTLDomainRow_Class (see fs3etoottimeline_posts.c)
 * -- one blocked-server domain per row. Reuses ttl_boundary_layout's fixed
 * one-line height (same as ttl_boundary_render above), but left-aligned in
 * the ordinary body text column and drawn in the normal text pen, not
 * centered/accent-colored -- unlike TTLLoadNewer_Class/TTLLoadOlder_Class/
 * TTLListTitle_Class above, this is ordinary scrolling list content (one
 * row per domain), not a singular pinned banner, so it should read like a
 * plain list row, not another "banner". */
void ttl_domain_row_render(TTLData *inst, struct RastPort *rp, TTLPost *post, LONG tileBaseY)
{
    WORD  drawY  = (WORD)(post->timelineY - tileBaseY);
    LONG  bgPen  = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);
    LONG  txtPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TEXT);
    struct URPDrawContext *dc = inst->style ? inst->style->dcNormal : NULL;
    WORD  padLeft = (inst->style && inst->style->postPadLeft > 0) ? inst->style->postPadLeft : 6;

    if (!dc || !post->body || !post->body[0]) return;

    {
        struct URPTextPos pos;
        LONG nc = utf8_codepoints_range(post->body, post->body + strlen(post->body));

        URPDC_SetDrawColorFromPen(dc, inst->screen, txtPen, bgPen);
        pos.x = padLeft;
        pos.y = (WORD)(drawY + (post->height - inst->lineHeight) / 2 + inst->lineAscent);
        URPDrawTextUTF8(rp, dc, &pos, post->body, (ULONG)nc);
    }
}

/* ------------------------------------------------------------------ */
/* ttl_render_tile                                                      */
/*                                                                      */
/* Draw every item that overlaps this tile into its bitmap, dispatching */
/* per-item drawing through item->cls->render -- see the TTLItemClass   */
/* comment in fs3etoottimeline_private.h. The tile background fill and  */
/* the post-bottom separator line are the same for every item kind, so  */
/* they stay here rather than being duplicated per class.               */
/* ------------------------------------------------------------------ */

/* One item's contribution to one tile: ensure-hotspots, class render,
 * bottom separator -- same for every item kind, and (see below) for the
 * profile header too, which isn't a member of the channel's post list so
 * can't just fall out of the loop below. Returns FALSE (nothing to do)
 * if this item doesn't overlap tileBaseY..+TILE_HEIGHT at all. */
static BOOL ttl_render_item_in_tile(TTLData *inst, struct RastPort *rp,
                                     TTLPost *post, LONG tileBaseY)
{
    LONG postTop = post->timelineY;
    LONG postBot = postTop + post->height;

    if (postBot <= tileBaseY)                  return FALSE;
    if (postTop >= tileBaseY + TTL_TILE_HEIGHT) return FALSE;

    /* Pool-backed hot-spots -- cheap no-op if already fresh. Must run
     * before item->cls->render, which may read post->hotSpots. */
    ttl_post_ensure_hotspots(inst, post);

    if (post->cls && post->cls->render)
        post->cls->render(inst, rp, post, tileBaseY);

    /* ---- Separator line at post bottom (every item kind) ---- */
    {
        WORD sepY = (WORD)(postBot - 1 - tileBaseY);
        SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
        Move(rp, 0,                sepY);
        Draw(rp, inst->gadWidth-1, sepY);
    }
    return TRUE;
}

void ttl_render_tile(TTLData *inst, TTLTile *tile)
{
    struct RastPort *rp;
    LONG             tileBaseY = tile->tileBaseY;
    TTLPost         *post;
    TTLChannel      *active;
    LONG bgpen;
//bdbprintf("ttl_render_tile\n");
    if (!inst->tileLayer) return;

    bgpen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);
// bdbprintf("ttl bgpen:%d\n",bgpen);
    /* Swap this tile's bitmap into the shared Layer's RastPort */
    inst->tileLayer->rp->BitMap = tile->bm;
    rp = inst->tileLayer->rp;

    /* Background fill */
    SetAPen(rp, bgpen);
    RectFill(rp, 0, 0, inst->gadWidth - 1, TTL_TILE_HEIGHT - 1);

    active = ttl_active(inst);

    /* Profile header (see TTLChannel.headerPost) is deliberately not a
     * member of the channel's post list, so the walk below would never
     * see it -- draw it first (it's always timelineY==0, the topmost
     * thing). Guarded/no-op for every channel except Search with a
     * profile loaded. */
    if (active->headerPost)
        ttl_render_item_in_tile(inst, rp, active->headerPost, tileBaseY);

    /* Walk the active channel's items; they are sorted newest-first but
     * their Y values are consecutive, so we can stop as soon as
     * item->timelineY >= tileBaseY+TILE_H */
    for (post = (TTLPost *)active->posts.mlh_Head;
         post->node.mln_Succ;
         post = (TTLPost *)post->node.mln_Succ)
    {
        if (post->timelineY >= tileBaseY + TTL_TILE_HEIGHT) break;
        if (post->timelineY + post->height <= tileBaseY) continue;
        ttl_render_item_in_tile(inst, rp, post, tileBaseY);
    }

    tile->dirty = FALSE;
}

/* ------------------------------------------------------------------ */
/* Notifications and self-render helper                                 */
/* ------------------------------------------------------------------ */

void ttl_notify(Class *cl, Object *o, struct GadgetInfo *gi,
                ULONG tag, ULONG value)
{
    TTLData         *inst = TTL_DATA(cl, o);
    struct TagItem  tags[3];
    struct opUpdate nmsg;

   if (!inst->target) return;

    tags[0].ti_Tag  = GA_ID;
    tags[0].ti_Data = inst->ga_id;
    tags[1].ti_Tag  = tag;
    tags[1].ti_Data = value;
    tags[2].ti_Tag  = TAG_DONE;

    nmsg.MethodID     = OM_UPDATE;
    nmsg.opu_AttrList = (struct TagItem *)tags;
    nmsg.opu_GInfo    = gi;
    nmsg.opu_Flags    = 0;
    DoMethodA(inst->target,(Msg)&nmsg);

}

/* Length of an optional string, 0 for NULL or "". */
static ULONG ttl_hs_len(const char *s)
{
    return (s && s[0]) ? (ULONG)strlen(s) : 0;
}

/* Copies len bytes of src (if len>0) to *cursor, NUL-terminates, sets
 * *field to it and advances *cursor; leaves *field NULL when len==0. */
static void ttl_hs_pack(char **cursor, const char **field,
                        const char *src, ULONG len)
{
    if (!len) return;
    CopyMem((APTR)src, *cursor, len);
    (*cursor)[len] = '\0';
    *field   = *cursor;
    *cursor += len + 1;
}

void ttl_notify_hotspot(TTLData *inst, const TTLPost *post,
                        const TTLHotSpot *hs)
{
    struct TTLHotSpotEvent *ev;
    struct TagItem  tags[3];
    struct opUpdate nmsg;
    const char *postId = NULL, *acct = NULL, *mediaIds = NULL;
    const char *pollId = NULL, *audioUrl = NULL, *videoUrl = NULL;
    ULONG lStr, lPost, lAcct, lMedia, lPoll, lAudio, lVideo;
    ULONG flags = 0, pollChoices = 0;
    char *cursor;

    if (!inst->target) return;

    if (post) {
        /* targetId, not postId: every hot-spot ACTION (Reply/Boost/Fave/
         * Modify/Delete/Thread) acts on the ORIGINAL status for a
         * reblog-wrapper row -- see TTLPostSetup.targetId. Falls back to
         * postId for item kinds that never set it (account rows,
         * profile headers). */
        postId   = (post->targetId && post->targetId[0]) ? post->targetId : post->postId;
        acct     = post->acct;
        mediaIds = post->mediaIdsJoined;
        pollId   = post->pollId;
        if (hs->type == TTL_HOT_POLL_SUBMIT) pollChoices = post->pollSelMask;
        /* The CURRENTLY-shown attachment's real audio/video file -- can
         * differ from hs->data, which is the cover image / preview frame
         * (see TTLPost.mediaAudioUrls/mediaVideoUrls). */
        if (post->mediaCurrentIndex < post->mediaCount) {
            audioUrl = post->mediaAudioUrls[post->mediaCurrentIndex];
            videoUrl = post->mediaVideoUrls[post->mediaCurrentIndex];
        }
        if (post->favourited) flags |= TTLHSF_FAVOURITED;
        if (post->following)  flags |= TTLHSF_FOLLOWING;
        if (post->reblogged)  flags |= TTLHSF_REBLOGGED;
        if (post->bookmarked) flags |= TTLHSF_BOOKMARKED;
        if (post->quotable)   flags |= TTLHSF_QUOTABLE;
    }

    /* hs->data is NOT NUL-terminated (may point into a TTLTextSpan row),
     * dataLen is authoritative; everything else is a C string. */
    lStr   = (hs->data && hs->dataLen > 0) ? hs->dataLen : 0;
    lPost  = ttl_hs_len(postId);
    lAcct  = ttl_hs_len(acct);
    lMedia = ttl_hs_len(mediaIds);
    lPoll  = ttl_hs_len(pollId);
    lAudio = ttl_hs_len(audioUrl);
    lVideo = ttl_hs_len(videoUrl);

    /* One block: struct + every string (+1 NUL each). MEMF_CLEAR leaves
     * absent strings NULL. */
    ev = (struct TTLHotSpotEvent *)AllocVec(sizeof(*ev)
            + lStr + lPost + lAcct + lMedia + lPoll + lAudio + lVideo + 7,
            MEMF_ANY | MEMF_CLEAR);
    if (!ev) return;

    ev->type  = (ULONG)hs->type;
    ev->flags = flags;
    ev->pollChoices = pollChoices;
    cursor = (char *)(ev + 1);
    ttl_hs_pack(&cursor, &ev->str,      hs->data, lStr);
    ttl_hs_pack(&cursor, &ev->postId,   postId,   lPost);
    ttl_hs_pack(&cursor, &ev->acct,     acct,     lAcct);
    ttl_hs_pack(&cursor, &ev->mediaIds, mediaIds, lMedia);
    ttl_hs_pack(&cursor, &ev->pollId,   pollId,   lPoll);
    ttl_hs_pack(&cursor, &ev->audioUrl, audioUrl, lAudio);
    ttl_hs_pack(&cursor, &ev->videoUrl, videoUrl, lVideo);

    tags[0].ti_Tag  = GA_ID;
    tags[0].ti_Data = inst->ga_id;
    tags[1].ti_Tag  = TTIMELINE_HotSpotEvent;
    tags[1].ti_Data = (ULONG)ev;
    tags[2].ti_Tag  = TAG_DONE;

    nmsg.MethodID     = OM_UPDATE;
    nmsg.opu_AttrList = tags;
    nmsg.opu_GInfo    = NULL; /* target is a model object, never a gadget */
    nmsg.opu_Flags    = 0;

    /* Non-zero = the target took the event (queued it). 0 = nobody owns
     * it: free it here rather than leak. */
    if (!DoMethodA(inst->target, (Msg)&nmsg))
        FreeVec(ev);
}



// void ttl_render_self(Class *cl, Object *o, struct GadgetInfo *gi)
// {
//     struct RastPort *rp;
//     if (!gi) return;
//     rp = ObtainGIRPort(gi);
//     if (rp) {
//         struct gpRender gpr;
//         gpr.MethodID   = GM_RENDER;
//         gpr.gpr_GInfo  = gi;
//         gpr.gpr_RPort  = rp;
//         gpr.gpr_Redraw = GREDRAW_UPDATE;
//         DoMethodA(o, (Msg)&gpr);
//         ReleaseGIRPort(rp);
//     }
// }
