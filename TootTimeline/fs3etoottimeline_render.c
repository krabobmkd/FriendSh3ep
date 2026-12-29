/*
 * TootTimeline – GM_LAYOUT, GM_RENDER, GM_DOMAIN.
 *
 * GM_LAYOUT / size-change detection
 * ----------------------------------
 * GM_LAYOUT (called by the parent layout gadget when the window is
 * resized) updates gadWidth/gadHeight.  If gadWidth differs from
 * lastTileWidth the tile pool is freed and rebuilt, and all posts are
 * re-laid-out so their heights reflect the new column width.
 *
 * TTLM_Prepare (main task, before RefreshGList -- see fs3etoottimeline.h)
 * ------------
 * 1. Detect size change and call ttl_do_layout if needed.
 * 2. Apply any pending scroll delta (set by TTIMELINE_ScrollY/ScrollBy).
 * 3. Evict tiles outside the warm window:
 *    [scrollY - TTL_TILE_BUF*TTL_TILE_HEIGHT,
 *     scrollY + gadHeight + TTL_TILE_BUF*TTL_TILE_HEIGHT)
 * 4. Acquire every tile of the warm window and ttl_render_tile() AT MOST
 *    ONE dirty one (visible rows first, then the warm buffer). Returns
 *    TTLPR_MORE while dirty tiles remain, so the main loop calls again on
 *    its next round, after the messages that arrived meanwhile -- a burst
 *    of N tiles never blocks the app for N tile renders in a row.
 *    TTLPR_REDRAW is only returned once every visible tile is clean.
 *
 * Why this is not in GM_RENDER: Intuition runs GM_RENDER with the
 * window's layer locked, and while it is held input.device stalls
 * (pointer freeze on slow CPUs). Rendering a dozen tiles of FreeType text
 * and images there made every timeline refresh freeze the mouse.
 *
 *    (Waiting mode instead: render the wait text into tiles[0], see
 *    ttl_prepare_wait -- GM_RENDER only blits it next to waitImage.)
 * 5. Check whether the committed scroll/extent brings the pinned "Load
 *    more…" row into view -> TTIMELINE_LoadOlderNeeded (latched).
 *
 * GM_RENDER -- blit only, never sends a message
 * ---------
 * 1. For each tile row intersecting the VISIBLE area: ttl_tile_find (no
 *    assignment), BltBitMapRastPort if clean, else background fill. No
 *    tile rendering, no relayout, no scroll apply, no eviction.
 * 2. Fill empty space above or below all posts with bgPen.
 * 3. Resize grip.
 * Whatever it couldn't show is caught by the main loop's TTLM_Prepare +
 * RefreshGList (inst->renderMissed -> inst->redrawPending).
 */

#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layers.h>
#include <proto/alib.h>
#include <intuition/gadgetclass.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>

#include "fs3etoottimeline_private.h"

#include "../bdbprintf.h"

/* ------------------------------------------------------------------ */
/* Internal layout                                                      */
/* ------------------------------------------------------------------ */

static void ttl_do_layout(Class *cl, Object *o, WORD newW, WORD newH, struct RastPort *rp)
{
    TTLData    *inst = TTL_DATA(cl, o);
    TTLChannel *active;
    BOOL widthChanged = (newW != inst->lastTileWidth);

    inst->gadWidth  = newW;
    inst->gadHeight = newH;

    if (widthChanged || inst->tileCount == 0) {
        ttl_tiles_free(inst);
        ttl_tiles_alloc(inst,rp);
        /* Relays out every channel (not just the active one) so any of
         * them is ready to display correctly the moment it becomes
         * active -- see ttl_layout_all_posts. It already rebuilds Y
         * positions for every channel itself. */
        if (widthChanged)
            ttl_layout_all_posts(inst);
    }

    /* Clamp the active channel's scrollY to its valid range -- also runs
     * on a pure TTIMELINE_ViewMode switch (no width change), since the
     * newly active channel's extents may differ from the previous one's. */
    active = ttl_active(inst);
    {
        LONG minScroll = ttl_channel_min_scroll(active);
        LONG maxScroll = active->contentBottomY - inst->gadHeight;
        if (maxScroll < minScroll) maxScroll = minScroll;
        if (active->scrollY < minScroll) active->scrollY = minScroll;
        if (active->scrollY > maxScroll) active->scrollY = maxScroll;
    }
}

/* Relayout if the gadget size changed (or GM_LAYOUT asked for it), then
 * apply any pending scroll. TTLM_Prepare only; caller holds listSem.
 * Cheap when there's nothing to do. Returns TRUE if the picture must be
 * redrawn (relayout done, or the committed scrollY moved). */
static BOOL ttl_layout_and_scroll(Class *cl, Object *o, struct RastPort *rp)
{
    TTLData       *inst = TTL_DATA(cl, o);
    struct Gadget *g    = G(o);
    BOOL           changed = FALSE;

    if (inst->LastLayoutedWidth != g->Width ||
        inst->LastLayoutedHeight != g->Height)
    {
        inst->layoutToDo = TRUE;
    }

    if (inst->layoutToDo)
    {
        ttl_do_layout(cl, o, g->Width, g->Height, rp);

        inst->LastLayoutedWidth = g->Width;
        inst->LastLayoutedHeight = g->Height;
        inst->layoutToDo = FALSE;
        changed = TRUE;
    }

    if (!ttl_is_waiting(inst) && inst->pendingScroll) {
        TTLChannel *active = ttl_active(inst);
        LONG minScroll = ttl_channel_min_scroll(active);
        LONG maxScroll = active->contentBottomY - g->Height;
        LONG oldScroll = active->scrollY;
        if (maxScroll < minScroll) maxScroll = minScroll;
        active->scrollY = inst->pendingScrollY;
        if (active->scrollY < minScroll) active->scrollY = minScroll;
        if (active->scrollY > maxScroll) active->scrollY = maxScroll;
        inst->pendingScroll = FALSE;
        if (active->scrollY != oldScroll) changed = TRUE;
    }
    return changed;
}

static void ttl_prepare_wait(TTLData *inst);   /* waiting screen, below */

/* ------------------------------------------------------------------ */
/* TTLM_Prepare                                                         */
/* ------------------------------------------------------------------ */

ULONG TTL_OnPrepare(Class *cl, Object *o, struct ttlpPrepare *msg)
{
    TTLData       *inst = TTL_DATA(cl, o);
    struct Gadget *g    = G(o);
    struct Window *win  = msg->ttlp_Window;
    LONG           firstIdx, lastIdx, visFirst, visLast, tileIdx;
    int            pass;
    BOOL           needOlder = FALSE;
    BOOL           rendered  = FALSE; /* this call's one tile is done */
    BOOL           visDirty  = FALSE; /* a visible tile is still dirty */
    BOOL           anyDirty  = FALSE; /* a warm-window tile is still dirty */
    ULONG          result    = 0;

    if (FindTask(NULL) != inst->callerTask)
        return 0;

    /* Latch the caller's redraw request first: it must survive the early
     * return below (window not usable / not laid out yet). */
    if (msg->ttlp_Flags & TTLPF_REDRAW)
        inst->redrawPending = TRUE;

    /* Cleared before the work: a change made meanwhile (input.device)
     * sets it again and gets its own pass. The main loop normally only
     * calls when it is TRUE (TTIMELINE_PrepareWantedPtr). */
    inst->prepareWanted = FALSE;

    /* Not usable yet: no retry flag -- whatever makes it usable (style
     * set, GM_LAYOUT giving a size) raises prepareWanted again, and the
     * latched redrawPending/renderMissed are handled by that pass. */
    if (!win || !win->RPort || !win->RPort->BitMap ||
        g->Width <= 0 || g->Height <= 0 || inst->style == NULL)
        return 0;

    inst->screen = win->WScreen;

    /* A GM_RENDER that couldn't show a current picture since the last
     * pass -- owe it a RefreshGList. */
    if (inst->renderMissed) {
        inst->renderMissed  = FALSE;
        inst->redrawPending = TRUE;
    }

    ObtainSemaphore(&inst->listSem);

    /* The one place scrollY is committed: every scroll request (drag/
     * wheel in GM_HANDLEINPUT, TTIMELINE_ScrollY/ScrollBy) only queues
     * pendingScroll, and relayout/resize clamps happen here too. */
    if (ttl_layout_and_scroll(cl, o, win->RPort))
        inst->redrawPending = TRUE;

    if (ttl_is_waiting(inst)) {
        /* Waiting screen text goes to tiles[0] here, never in GM_RENDER
         * -- one small render, done in one go. */
        if (!inst->waitReady && inst->tileCount > 0) {
            ttl_prepare_wait(inst);
            inst->redrawPending = TRUE;
        }
        ReleaseSemaphore(&inst->listSem);
        goto done;
    }
    /* tiles[0] is about to be reused for posts: next waiting screen must
     * re-render its text. */
    inst->waitReady = FALSE;

    if (inst->tileCount == 0) {
        ReleaseSemaphore(&inst->listSem);
        goto done;
    }

    /* So this is where "did the scroll position / content extent just
     * bring the pinned "Load more…" row into view" is decided --
     * mobile-app style infinite scroll, no click. olderLoadTriggered
     * latches it once per arrival at the bottom (reset when older
     * content actually lands, see ttl_channel_insert_bottom). postCount>0
     * guards mlh_TailPred, which is only a real node once the channel has
     * at least one real post. The notify itself is sent after listSem is
     * released. */
    {
        TTLChannel *active = ttl_active(inst);
        if (active->postCount > 0 && !active->olderLoadTriggered) {
            TTLPost *tail = (TTLPost *)active->posts.mlh_TailPred;
            if (tail->cls == &TTLLoadOlder_Class &&
                active->scrollY + g->Height >= active->contentBottomY)
            {
                active->olderLoadTriggered = TRUE;
                needOlder = TRUE;
            }
        }
    }

    {
        TTLChannel *active = ttl_active(inst);
        LONG warmTop = active->scrollY - (LONG)TTL_TILE_BUF * TTL_TILE_HEIGHT;
        LONG warmBot = active->scrollY + g->Height + (LONG)TTL_TILE_BUF * TTL_TILE_HEIGHT;

        ttl_tile_evict_out_of_range(inst, warmTop, warmBot);

        firstIdx = ttl_tile_index(warmTop);
        lastIdx  = ttl_tile_index(warmBot - 1);
        visFirst = ttl_tile_index(active->scrollY);
        visLast  = ttl_tile_index(active->scrollY + g->Height - 1);
    }

    ReleaseSemaphore(&inst->listSem);

    if (needOlder)
        ttl_notify(cl, o, NULL, TTIMELINE_LoadOlderNeeded, TRUE);

    /* Pass 0: visible rows, pass 1: the warm buffer rows around them.
     * Renders only the FIRST dirty tile found; the rest are just
     * acquired and checked, to know whether work remains (TTLPR_MORE ->
     * the main loop calls again next round, after its other messages)
     * and whether the visible picture is complete (TTLPR_REDRAW). One
     * listSem hold per tile, so a concurrent GM_HANDLEINPUT/GM_GOACTIVE
     * on input.device waits at most one tile render. The tile pool itself
     * is only ever touched on this task (GM_RENDER off callerTask defers,
     * see TTL_OnRender), so the indices computed above stay valid. */
    for (pass = 0; pass < 2; pass++) {
        for (tileIdx = firstIdx; tileIdx <= lastIdx; tileIdx++) {
            BOOL     isVisible = (tileIdx >= visFirst && tileIdx <= visLast);
            TTLTile *tile;

            if (isVisible != (pass == 0)) continue;

            ObtainSemaphore(&inst->listSem);
            tile = ttl_tile_acquire(inst, ttl_tile_base(tileIdx));
            if (tile && tile->dirty) {
                if (!rendered) {
                    ttl_render_tile(inst, tile);
                    rendered = TRUE;
                    if (isVisible) inst->redrawPending = TRUE;
                } else {
                    anyDirty = TRUE;
                    if (isVisible) visDirty = TRUE;
                }
            }
            ReleaseSemaphore(&inst->listSem);
        }
    }

    if (anyDirty) {
        result |= TTLPR_MORE;
        inst->prepareWanted = TRUE;   /* more tiles for the next round */
    }

done:
    /* Never show a half-rendered visible area: the window keeps its
     * previous picture until every visible tile is clean. */
    if (inst->redrawPending && !visDirty) {
        inst->redrawPending = FALSE;
        result |= TTLPR_REDRAW;
    }
    return result;
}

/* ------------------------------------------------------------------ */
/* GM_LAYOUT                                                            */
/* ------------------------------------------------------------------ */

ULONG TTL_OnLayout(Class *cl, Object *o, struct gpLayout *msg)
{
    TTLData      *inst   = TTL_DATA(cl, o);
    // struct Gadget    *g   = G(o);
    // struct GadgetInfo *gi = msg->gpl_GInfo;
    // struct Screen    *sc  = gi && gi->gi_Window ? gi->gi_Window->WScreen : NULL;

    inst->layoutToDo = TRUE;

    return TRUE;
}

/* ------------------------------------------------------------------ */
/* GM_DOMAIN                                                            */
/* ------------------------------------------------------------------ */

ULONG TTL_OnDomain(Class *cl, Object *o, struct gpDomain *msg)
{
    TTLData      *inst   = TTL_DATA(cl, o);
    struct IBox  *domain = &msg->gpd_Domain;
    WORD asz = (inst->style && inst->style->avatarSize > 0)
               ? inst->style->avatarSize : 35;

    switch (msg->gpd_Which) {
        case GDOMAIN_MINIMUM:
            domain->Width  = (WORD)(asz * 4);
            domain->Height = 8; /* for the window layout sake */
            break;
        case GDOMAIN_MAXIMUM:
            domain->Width  = 32767;
            domain->Height = 32767;
            break;
        case GDOMAIN_NOMINAL:
        default:
            domain->Width  = 200;
            domain->Height = (WORD)(asz * 20);
            break;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Waiting screen (see TTIMELINE_ViewMode / ttl_is_waiting)              */
/* ------------------------------------------------------------------ */

#define TTL_WAIT_DEFAULT_TEXT "Loading\xE2\x80\xA6"   /* "Loading…" */
#define TTL_WAIT_GAP 8   /* pixels between image and text */

/* TTLM_Prepare side (main task, listSem held, no layer lock): render the
 * wait text into tiles[0] at (0,0), exactly textW x textH. While the
 * active channel is empty no tile is in use (Prepare returns before the
 * tile passes), so tiles[0] is free to borrow -- and its shared tile
 * Layer clips the text, so no new bitmap is allocated. The tile is left
 * TTL_TILE_UNUSED, so the first non-waiting Prepare re-acquires it
 * (dirty) and renders real content over it. UTF8 metrics/drawing can
 * recurse into font disk loading, which is why this must never run in
 * GM_RENDER. */
static void ttl_prepare_wait(TTLData *inst)
{
    TTLTile    *tile = &inst->tiles[0];
    const char *text = (inst->waitText && inst->waitText[0])
                       ? inst->waitText : TTL_WAIT_DEFAULT_TEXT;
    WORD  textW = 0, textH = 0, textAscent = 0;

    tile->tileBaseY = TTL_TILE_UNUSED;
    tile->dirty     = FALSE;

    if (inst->style->dcNormal && text[0]) {
        struct URPTextMetric tm;
        URPDC_TextSizeUTF8(inst->style->dcNormal, text, -1, &tm);
        textW      = (tm.width  > 0) ? (WORD)tm.width  : 0;
        textH      = (tm.height > 0) ? (WORD)tm.height : inst->lineHeight;
        textAscent = (tm.baseY  > 0) ? (WORD)tm.baseY  : inst->lineAscent;
    }
    if (textW > inst->lastTileWidth) textW = inst->lastTileWidth;
    if (textH > TTL_TILE_HEIGHT)     textH = TTL_TILE_HEIGHT;

    if (textW > 0 && textH > 0 && inst->tileLayer) {
        struct RastPort  *rp;
        struct URPTextPos pos;
        ULONG txtPen = FS3E_PEN(inst->style, FS3E_COLOR_TEXT);
        ULONG bgPen  = FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);

        inst->tileLayer->rp->BitMap = tile->bm;
        rp = inst->tileLayer->rp;

        SetAPen(rp, (LONG)bgPen);
        SetDrMd(rp, JAM1);
        RectFill(rp, 0, 0, textW - 1, textH - 1);

        pos.x = 0;
        pos.y = textAscent;
        URPDC_SetDrawColorFromPen(inst->style->dcNormal, inst->screen,
                                  (LONG)txtPen, (LONG)bgPen);
        SetAPen(rp, (LONG)txtPen);
        SetBPen(rp, (LONG)bgPen);
        SetDrMd(rp, JAM2);
        URPDrawTextUTF8(rp, inst->style->dcNormal, &pos, text, (ULONG)(-1));
    } else {
        textW = textH = 0;
    }

    inst->waitTextW = textW;
    inst->waitTextH = textH;
    inst->waitReady = TRUE;
}

/* GM_RENDER side: background, waitImage and the text pre-rendered by
 * ttl_prepare_wait -- blits and fills only. Clipped to the gadget. */
static void ttl_render_wait(TTLData *inst, struct RastPort *rp, struct Gadget *g)
{
    WORD  gadLeft = g->LeftEdge, gadTop = g->TopEdge;
    WORD  gadW    = g->Width,    gadH   = g->Height;
    WORD  gadBot  = (WORD)(gadTop + gadH);
    BmImage *img  = &inst->style->waitImage;
    BOOL  haveImg = BmImage_IsLoaded(img);
    WORD  imgW    = haveImg ? (WORD)img->width  : 0;
    WORD  imgH    = haveImg ? (WORD)img->height : 0;
    BOOL  haveTxt = inst->waitReady && inst->tileCount > 0 && inst->waitTextW > 0;
    WORD  textW   = haveTxt ? inst->waitTextW : 0;
    WORD  textH   = haveTxt ? inst->waitTextH : 0;
    WORD  blockH, blockTop, y, w, h;

    SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG));
    SetDrMd(rp, JAM1);
    RectFill(rp, gadLeft, gadTop, gadLeft + gadW - 1, gadBot - 1);

    if (!inst->waitReady) inst->renderMissed = TRUE;   /* text comes with next Prepare */

    blockH   = (WORD)(imgH + ((haveImg && haveTxt) ? TTL_WAIT_GAP : 0) + textH);
    blockTop = (WORD)(gadTop + (gadH - blockH) / 2);
    if (blockTop < gadTop) blockTop = gadTop;

    if (haveImg) {
        w = imgW < gadW ? imgW : gadW;
        h = (blockTop + imgH <= gadBot) ? imgH : (WORD)(gadBot - blockTop);
        if (w > 0 && h > 0)
            BltBitMapRastPort(img->bitmap, 0, 0, rp,
                              (WORD)(gadLeft + (gadW - w) / 2), blockTop, w, h, 0xC0);
    }

    if (haveTxt) {
        y = (WORD)(blockTop + (haveImg ? imgH + TTL_WAIT_GAP : 0));
        w = textW < gadW ? textW : gadW;
        h = (y + textH <= gadBot) ? textH : (WORD)(gadBot - y);
        if (w > 0 && h > 0)
            BltBitMapRastPort(inst->tiles[0].bm, 0, 0, rp,
                              (WORD)(gadLeft + (gadW - w) / 2), y, w, h, 0xC0);
    }
}

/* ------------------------------------------------------------------ */
/* GM_RENDER                                                            */
/* ------------------------------------------------------------------ */

/* GM_RENDER must stay cheap: Intuition calls it with the window's layer
 * locked (input.device stalls meanwhile), possibly from another task. It
 * only blits tiles TTLM_Prepare already rendered, fills the empty space,
 * and draws the resize grip. It never renders a tile, never relayouts,
 * never applies scroll, and never sends a message. Anything it can't show
 * correctly right now (dirty/missing tile -> background; layout pending)
 * is left to the main loop: TTLM_Prepare renders it and the caller
 * RefreshGLists (see inst->renderMissed for the cases Prepare couldn't
 * otherwise notice). */
ULONG TTL_OnRender(Class *cl, Object *o, struct gpRender *msg)
{
    TTLData         *inst = TTL_DATA(cl, o);
    struct RastPort *rp   = msg->gpr_RPort;
    struct Gadget   *g    = G(o);
    WORD  gadLeft = g->LeftEdge, gadTop = g->TopEdge;
    WORD  gadW    = g->Width,    gadH   = g->Height;
    LONG  bgPen;

    if (gadW <= 0 || gadH <= 0 || rp == NULL || inst->style == NULL)
        return TRUE;

    if (msg->gpr_GInfo && msg->gpr_GInfo->gi_Screen)
        inst->screen = msg->gpr_GInfo->gi_Screen;


    bgPen = (LONG)FS3E_PEN(inst->style, FS3E_COLOR_TIMELINE_BG);

    /* listSem protects the tile pool and post lists against TTLM_Prepare
     * (main task). Off the main task never block on it -- Prepare may be
     * mid-relayout -- just leave the gadget for the main loop's catch-up
     * refresh. */
    if (FindTask(NULL) == inst->callerTask) {
        ObtainSemaphore(&inst->listSem);
    } else if (!AttemptSemaphore(&inst->listSem)) {
        inst->renderMissed = TRUE;
        return TRUE;
    }

    if (ttl_is_waiting(inst)) {
        ttl_render_wait(inst, rp, g);
    } else
    if (inst->tileCount == 0 || inst->lastTileWidth != gadW)
    {
        /* No tiles for this width yet (first show, width change): plain
         * background until TTLM_Prepare relayouts and rebuilds the pool. */
        SetAPen(rp, bgPen);
        RectFill(rp, gadLeft, gadTop, gadLeft + gadW - 1, gadTop + gadH - 1);
        inst->renderMissed = TRUE;
    }
    else
    {
        TTLChannel *active = ttl_active(inst);
        LONG scrollY = active->scrollY;
        LONG tileIdx, firstIdx, lastIdx;
        LONG minY, fillY;

        /* Height change / GM_LAYOUT not yet processed: blit what we have
         * at the current scroll, Prepare will clamp/relayout then redraw. */
        if (inst->layoutToDo || inst->LastLayoutedHeight != gadH)
            inst->renderMissed = TRUE;

        firstIdx = ttl_tile_index(scrollY);
        lastIdx  = ttl_tile_index(scrollY + gadH - 1);

        for (tileIdx = firstIdx; tileIdx <= lastIdx; tileIdx++) {
            LONG     tileBaseY = ttl_tile_base(tileIdx);
            TTLTile *tile      = ttl_tile_find(inst, tileBaseY);

            /* Intersection of tile and visible window in timeline coords */
            LONG clipTop = tileBaseY > scrollY ? tileBaseY : scrollY;
            LONG clipBot = (tileBaseY + TTL_TILE_HEIGHT) < (scrollY + gadH)
                           ? (tileBaseY + TTL_TILE_HEIGHT) : (scrollY + gadH);
            WORD dstY, rows;

            if (clipBot <= clipTop) continue;
            dstY = (WORD)(gadTop + (clipTop - scrollY));
            rows = (WORD)(clipBot - clipTop);

            if (tile && !tile->dirty) {
                BltBitMapRastPort(tile->bm, 0, (WORD)(clipTop - tileBaseY),
                                  rp, gadLeft, dstY, gadW, rows, 0xC0);
            } else {
                /* Not ready: TTLM_Prepare renders visible rows first and
                 * returns TTLPR_REDRAW once they are all clean. */
                SetAPen(rp, bgPen);
                RectFill(rp, gadLeft, dstY, gadLeft + gadW - 1, dstY + rows - 1);
                if (!tile) inst->renderMissed = TRUE;
            }
        }

        /* Area above the topmost real content (contentTopY, or 0 with a
         * profile header -- ttl_channel_min_scroll, same as the scroll
         * clamp) and below the last post: tiles there already hold
         * background, but a stale scroll may point outside them. */
        minY = ttl_channel_min_scroll(active);
        if (minY > scrollY) {
            fillY = minY - scrollY;
            if (fillY > gadH) fillY = gadH;
            SetAPen(rp, bgPen);
            RectFill(rp, gadLeft, gadTop, gadLeft + gadW - 1, gadTop + (WORD)fillY - 1);
        }
        if (active->contentBottomY < scrollY + gadH) {
            fillY = active->contentBottomY - scrollY;
            if (fillY < 0) fillY = 0;
            SetAPen(rp, bgPen);
            RectFill(rp, gadLeft, gadTop + (WORD)fillY, gadLeft + gadW - 1, gadTop + gadH - 1);
        }
    }

    ReleaseSemaphore(&inst->listSem);

    /* TODO: text-selection COMPLEMENT overlay (future: walk selSpanA..selSpanB) */

    /* Resize grip: three short diagonal lines in the bottom-right corner,
     * drawn directly onto the window RastPort so they survive tile blitting. */
    {
        WORD cx = (WORD)(gadLeft + gadW);   /* right edge (exclusive) */
        WORD cy = (WORD)(gadTop  + gadH);   /* bottom edge (exclusive) */
        int  i;
        SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
        for (i = 3; i <= TTL_RESIZE_HANDLE - 1; i += 4) {
            Move(rp, cx - 1 - i, cy - 1);
            Draw(rp, cx - 1,     cy - 1 - i);
        }
    }

    return 0;
}
