/*
 * fs3eemojiresults.c - clickable emojis found by the emoji search field of
 * the toot window. See fs3eemojiresults.h
 *
 * Forked from EmojiGear/egstatusbar.c, without the status text.
 */
#include <string.h>

#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <graphics/layers.h>
#include <proto/utility.h>
#include <proto/alib.h>

#include <proto/bevel.h>
#include <images/bevel.h>

#include <devices/inputevent.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <intuition/icclass.h>
#include <intuition/imageclass.h>
#include <intuition/screens.h>
#include <graphics/view.h>
#include <proto/cybergraphics.h>
#include <cybergraphx/cybergraphics.h>

#include <libraries/utf8rastport.h>
#include <proto/utf8rastport.h>

#include "compilers.h"
#include "fs3eboopsimainwindow.h"
#include "fs3eemojiresults.h"
#include "fs3ecustomemoji.h"

/* Extra size around the screen font, to estimate the size of a button */
#define BUTTON_EXTRA     10

/* Skin tones: U+1F3FB..U+1F3FF, so many of them, their strip is 1/TONE_STRIP
 * of a button wide, added to its width. */
#define NB_TONES         5
#define TONE_STRIP       4

/* What to draw. The low bits: one emoji each. */
#define DRAW_EMOJI(i)   (1UL << (i))
#define DRAW_EMOJIS     ((1UL << FS3EEMOJIRESULTS_MAX_EMOJIS) - 1)
#define DRAW_REST       (1UL << FS3EEMOJIRESULTS_MAX_EMOJIS) /* right of them */
#define DRAW_ALL        (DRAW_EMOJIS | DRAW_REST)

typedef struct {
    /* main task */
    struct URPDrawContext *dc;
    Object         *bevel;
    WORD            bevelW;             /* thickness of its vertical lines */
    WORD            bevelH;             /* thickness of its horizontal lines */
    ULONG           pressed;            /* index + 1, or 0 */
    BOOL            tonesDirty;         /* toneMask must be computed */
    volatile BOOL   pendingRender;

    /* GA_BackFill given by layout.gadget, or NULL. It can be set at any time:
     * the semaphore is so that it's not changed while drawing. */
    struct Hook    *backFill;
    struct SignalSemaphore backFillSem;

    /* written by the main task, read by the input methods */
    FS3EEmojiResultList shown;
    volatile WORD   buttonW;            /* without tone strip */
    volatile WORD   nbButtons;          /* those with enough room */
    volatile ULONG  toneMask;           /* bit i: emoji i has skin tones */
    volatile WORD   buttonEnd[FS3EEMOJIRESULTS_MAX_EMOJIS]; /* from the left
                                         * edge to the right of button i */

    /* input methods. held is also reset by the main task. */
    volatile WORD   held;               /* index, or -1 */
    ULONG           heldId;
    WORD            heldTone;           /* pressed on: 0 the emoji, else strip */
    BOOL            pressedSent;

    /* kept here because OM_NOTIFY and GetAttr(GA_ID) fail on OS3.9 */
    Object         *target;
    ULONG           id;
} ResultsInst;

#define INST(cl, o) ((ResultsInst *)INST_DATA((cl), (o)))
#define G(o)        ((struct Gadget *)(o))

extern struct Task *myTask;
extern struct Library *CyberGfxBase;   /* optional, NULL without RTG */

static Class *resultsClass = NULL;

/* ---- Layout: shared by drawing and input -------------------------------- */

/* Buttons are put from the left edge of the gadget, the first one there */
static WORD ButtonOffset(ResultsInst *inst, int index)
{
    return (WORD)(index > 0 ? inst->buttonEnd[index - 1] : 0);
}

static WORD ButtonWidth(ResultsInst *inst, int index)
{
    return (WORD)(inst->buttonEnd[index] - ButtonOffset(inst, index));
}

/* Width of all the buttons that are shown */
static WORD ButtonsWidth(ResultsInst *inst)
{
    return (WORD)(inst->nbButtons > 0 ? inst->buttonEnd[inst->nbButtons - 1] : 0);
}

/* The tone strip of a button with tones, relative to its left and top: inside
 * the bevel, on the right. FALSE if the button has none. */
static BOOL ToneStripBox(ResultsInst *inst, struct Gadget *g, int index,
                         WORD *x1, WORD *y1, WORD *x2, WORD *y2)
{
    WORD w = ButtonWidth(inst, index);

    if (!(inst->toneMask & (1UL << index))) return FALSE;
    *x2 = w - 1 - inst->bevelW;
    *x1 = *x2 + 1 - inst->buttonW / TONE_STRIP;
    *y1 = inst->bevelH;
    *y2 = g->Height - 1 - inst->bevelH;
    return (BOOL)(*x1 <= *x2 && *y2 - *y1 + 1 >= NB_TONES);
}

/* Square buttons, unless an emoji is larger. A button with tones is wider. */
static void UpdateButtonSizes(ResultsInst *inst, struct Gadget *g)
{
    WORD  width = g->Height, count = 0, end = 0;
    ULONG i;

    for (i = 0; i < inst->shown.count; i++) {
        struct URPTextMetric m;
        if (inst->shown.emojis[i].urlHash) continue;   /* square images */
        URPDC_TextSizeUTF8(inst->dc, inst->shown.emojis[i].utf8, -1, &m);
        if (m.width + 2 * inst->bevelW > width)
            width = m.width + 2 * inst->bevelW;
    }
    for (i = 0; i < inst->shown.count && width > 0; i++) {
        WORD w = width;
        if (inst->toneMask & (1UL << i)) w += width / TONE_STRIP;
        if (end + w > g->Width) break;
        end += w;
        inst->buttonEnd[i] = end;
        count++;
    }

    inst->buttonW   = width;
    inst->nbButtons = count;
}

/* Bytes of the first character of utf8, U+FE0F not included */
static ULONG FirstCharLength(const char *utf8)
{
    UBYTE c = (UBYTE)utf8[0];
    ULONG n = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
    ULONG i;

    for (i = 1; i < n; i++)
        if (!utf8[i]) return i;
    return n;
}

BOOL FS3EEmojiResults_AddTone(char *out, ULONG outSize, const char *utf8, ULONG tone)
{
    ULONG first, restLen;
    const char *rest;

    if (!utf8[0] || tone < 1 || tone > NB_TONES) return FALSE;
    first = FirstCharLength(utf8);
    rest  = utf8 + first;
    /* U+FE0F asks for the colour form: the tone already does */
    if ((UBYTE)rest[0] == 0xEF && (UBYTE)rest[1] == 0xB8 && (UBYTE)rest[2] == 0x8F)
        rest += 3;
    restLen = strlen(rest);
    if (first + 4 + restLen + 1 > outSize) return FALSE;

    memcpy(out, utf8, first);
    out[first]     = (char)0xF0;           /* U+1F3FA + tone */
    out[first + 1] = (char)0x9F;
    out[first + 2] = (char)0x8F;
    out[first + 3] = (char)(0xBA + tone);
    memcpy(out + first + 4, rest, restLen + 1);
    return TRUE;
}

/* Which emojis the fonts also have with skin tones: the emoji with U+1F3FB
 * is one glyph. Needs utf8rastport.library V7. */
static void UpdateTones(ResultsInst *inst)
{
    ULONG i, mask = 0;

    inst->tonesDirty = FALSE;
    if (inst->dc && URPBase && URPBase->lib_Version >= 7) {
        for (i = 0; i < inst->shown.count; i++) {
            char test[sizeof(inst->shown.emojis[0].utf8) + 4];

            if (!inst->shown.emojis[i].urlHash &&
                FS3EEmojiResults_AddTone(test, sizeof(test),
                                         inst->shown.emojis[i].utf8, 1) &&
                URPDC_IsSingleGlyphUTF8(inst->dc, (STRPTR)test, -1))
                mask |= 1UL << i;
        }
    }
    inst->toneMask = mask;
}

/* ---- Drawing: main task only --------------------------------------------- */

/* Draw the background of the user's ReAction preferences. layout.gadget only
 * installs its hook in the layer while it draws the whole window, so we do it
 * ourselves, then put the previous one back. */
static void EraseBackground(ResultsInst *inst, struct RastPort *rp,
                            struct DrawInfo *dri,
                            WORD x1, WORD y1, WORD x2, WORD y2)
{
    struct Hook *hook, *oldHook = NULL;
    BOOL         installed = FALSE;

    if (x2 < x1 || y2 < y1) return;

    ObtainSemaphore(&inst->backFillSem);
    hook = inst->backFill;
    /* With no GA_BackFill, the layer may have its own hook: let it. */
    if (rp->Layer && hook != LAYERS_BACKFILL && hook != LAYERS_NOBACKFILL) {
        oldHook   = InstallLayerHook(rp->Layer, hook);
        installed = TRUE;
    }

    if (rp->Layer && rp->Layer->BackFill == LAYERS_NOBACKFILL) {
        /* EraseRect() would do nothing */
        SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
        SetDrMd(rp, JAM1);
        RectFill(rp, x1, y1, x2, y2);
    } else {
        EraseRect(rp, x1, y1, x2, y2);
    }

    /* NULL is a valid old hook: the default one */
    if (installed) InstallLayerHook(rp->Layer, oldHook);
    ReleaseSemaphore(&inst->backFillSem);
}

/* The 5 skin tones, light at the top, as the colours of the emoji font's own
 * tone swatches. Up to 8 bits deep: the nearest pen of the screen palette
 * (FindColor, nothing allocated). Deeper, on a CyberGraphX bitmap: the exact
 * RGB, with FillPixelArray. */
static void DrawToneStrip(ResultsInst *inst, struct RastPort *rp,
                          struct Screen *screen,
                          WORD x1, WORD y1, WORD x2, WORD y2)
{
    static const ULONG rgb[NB_TONES] = {
        0xFADBB6,   /* U+1F3FB */
        0xDCB790,
        0xB58967,
        0xA06841,
        0x6C4F46    /* U+1F3FF */
    };
    struct ColorMap *cm = screen->ViewPort.ColorMap;
    ULONG depth  = GetBitMapAttr(rp->BitMap, BMA_DEPTH);
    BOOL  direct = (BOOL)(depth > 8 && CyberGfxBase &&
                          GetCyberMapAttr(rp->BitMap, CYBRMATTR_ISCYBERGFX));
    WORD  h = y2 - y1 + 1;
    int   i;

    if (!direct && !cm) return;
    SetDrMd(rp, JAM1);
    for (i = 0; i < NB_TONES; i++) {
        WORD  top    = y1 + (WORD)(i * h / NB_TONES);
        WORD  bottom = y1 + (WORD)((i + 1) * h / NB_TONES) - 1;
        ULONG c      = rgb[i];

        if (direct) {
            /* clipped to the layer like any RastPort drawing */
            FillPixelArray(rp, x1, top, x2 - x1 + 1, bottom - top + 1, c);
        } else {
            SetAPen(rp, FindColor(cm, ((c >> 16) & 0xFF) * 0x01010101UL,
                                      ((c >>  8) & 0xFF) * 0x01010101UL,
                                      ( c        & 0xFF) * 0x01010101UL,
                                  -1));
            RectFill(rp, x1, top, x2, bottom);
        }
    }
}

static void DrawEmojiButton(ResultsInst *inst, struct Gadget *g, int index,
                            struct RastPort *rp, struct Screen *screen,
                            struct DrawInfo *dri)
{
    BOOL  pressed = (BOOL)(inst->pressed == (ULONG)index + 1);
    ULONG bgPen   = dri->dri_Pens[pressed ? FILLPEN : BACKGROUNDPEN];
    ULONG fgPen   = dri->dri_Pens[pressed ? FILLTEXTPEN : TEXTPEN];
    WORD  left    = g->LeftEdge + ButtonOffset(inst, index);
    WORD  width   = ButtonWidth(inst, index);
    WORD  x1, y1, x2, y2;
    const char *utf8 = inst->shown.emojis[index].utf8;
    struct URPTextMetric m;
    struct URPTextPos    pos;

    SetAPen(rp, bgPen);
    SetDrMd(rp, JAM1);
    RectFill(rp, left, g->TopEdge, left + width - 1,
             g->TopEdge + g->Height - 1);

    if (ToneStripBox(inst, g, index, &x1, &y1, &x2, &y2))
        DrawToneStrip(inst, rp, screen, left + x1, g->TopEdge + y1,
                      left + x2, g->TopEdge + y2);

    if (inst->shown.emojis[index].urlHash) {
        ULONG state = FS3ECUSTOMEMOJI_NONE;
        ULONG cp = FS3ECustomEmoji_Find(inst->shown.emojis[index].urlHash, &state);
        char  pua[5];

        if (cp && state == FS3ECUSTOMEMOJI_LOADED) {
            /* private codepoint, 4 bytes: its glyph is the image */
            pua[0] = (char)(0xF0 | (cp >> 18));
            pua[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
            pua[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
            pua[3] = (char)(0x80 | (cp & 0x3F));
            pua[4] = 0;
            utf8 = pua;
        } else if (state == FS3ECUSTOMEMOJI_FAILED) {
            utf8 = "?";
        } else {
            /* not there yet: hollow square, half the button */
            WORD s  = (g->Height - 2 * inst->bevelH) / 2;
            WORD sx = left + (width - s) / 2;
            WORD sy = g->TopEdge + (g->Height - s) / 2;
            if (s > 3) {
                SetAPen(rp, fgPen);
                Move(rp, sx, sy);
                Draw(rp, sx + s - 1, sy);
                Draw(rp, sx + s - 1, sy + s - 1);
                Draw(rp, sx, sy + s - 1);
                Draw(rp, sx, sy);
            }
            utf8 = NULL;
        }
    }

    /* the emoji stays centered in the part without the strip */
    if (utf8) {
        URPDC_TextSizeUTF8(inst->dc, utf8, -1, &m);
        pos.x = left + (inst->buttonW - m.width) / 2;
        pos.y = g->TopEdge + (g->Height - m.height) / 2 + m.baseY;

        URPDC_SetDrawColorFromPen(inst->dc, screen, fgPen, bgPen);
        SetAPen(rp, fgPen);
        SetBPen(rp, bgPen);
        SetDrMd(rp, JAM2);
        URPDrawTextUTF8(rp, inst->dc, &pos, utf8, (ULONG)-1);
    }

    /* last, in case the glyph is a little too high */
    if (inst->bevel) {
        SetAttrs(inst->bevel,
            IA_Left,   left,
            IA_Top,    g->TopEdge,
            IA_Width,  width,
            IA_Height, g->Height,
            TAG_END);
        DrawImageState(rp, (struct Image *)inst->bevel, 0, 0,
                       pressed ? IDS_SELECTED : IDS_NORMAL, dri);
    }
}

static void RenderParts(Class *cl, Object *o, struct GadgetInfo *gi,
                        struct RastPort *rp, ULONG what)
{
    ResultsInst   *inst = INST(cl, o);
    struct Gadget *g = G(o);
    WORD oldWidth = ButtonsWidth(inst);
    int  i;

    if (FindTask(NULL) != myTask) {
        /* FreeType and the glyph cache need our own task */
        inst->pendingRender = TRUE;
        if (myTask) Signal(myTask, SIGBREAKF_CTRL_F);
        return;
    }
    if (!rp || !gi || !gi->gi_Screen || !gi->gi_DrInfo ||
        g->Width <= 0 || g->Height <= 0) return;

    if (inst->dc && inst->shown.count) {
        /* before asking for sizes */
        URPDC_SetDrawScreen(inst->dc, gi->gi_Screen);
        if (inst->tonesDirty) UpdateTones(inst);
        UpdateButtonSizes(inst, g);
    } else {
        inst->nbButtons = 0;
    }
    /* fewer or narrower buttons: the old ones are erased */
    if (ButtonsWidth(inst) != oldWidth) what |= DRAW_REST;

    for (i = 0; i < inst->nbButtons; i++)
        if (what & DRAW_EMOJI(i))
            DrawEmojiButton(inst, g, i, rp, gi->gi_Screen, gi->gi_DrInfo);

    if (what & DRAW_REST)
        EraseBackground(inst, rp, gi->gi_DrInfo,
                        g->LeftEdge + ButtonsWidth(inst), g->TopEdge,
                        g->LeftEdge + g->Width - 1, g->TopEdge + g->Height - 1);
}

/* ---- Input: no drawing here ---------------------------------------------- */

/* Index of the emoji under the mouse, or -1. *tone: 0 over the emoji,
 * 1 to 5 over that tone of its strip. */
static WORD EmojiUnderMouse(ResultsInst *inst, struct Gadget *g,
                            struct gpInput *msg, WORD *tone)
{
    /* relative to the gadget */
    WORD x = msg->gpi_Mouse.X, y = msg->gpi_Mouse.Y;
    WORD index, x1, y1, x2, y2;

    *tone = 0;
    if (x < 0 || x >= g->Width || y < 0 || y >= g->Height) return -1;
    for (index = 0; index < inst->nbButtons; index++)
        if (x < inst->buttonEnd[index]) break;
    if (index >= inst->nbButtons) return -1;

    /* the whole height of the strip side, bevel included, is the strip */
    if (ToneStripBox(inst, g, index, &x1, &y1, &x2, &y2) &&
        x - ButtonOffset(inst, index) >= x1) {
        WORD h = y2 - y1 + 1;
        if (y < y1) y = y1;
        if (y > y2) y = y2;
        *tone = 1 + (WORD)((y - y1) * NB_TONES / h);
    }
    return index;
}

static void Notify(ResultsInst *inst, struct GadgetInfo *gi,
                   ULONG pressed, ULONG clickedId, ULONG tone)
{
    struct TagItem  tags[5];
    struct opUpdate msg;

    inst->pressedSent = (BOOL)(pressed != 0);
    if (!inst->target) return;

    tags[0].ti_Tag  = GA_ID;
    tags[0].ti_Data = inst->id;
    tags[1].ti_Tag  = FS3EERN_Pressed;
    tags[1].ti_Data = pressed;
    tags[2].ti_Tag  = clickedId ? FS3EERN_Clicked : TAG_IGNORE;
    tags[2].ti_Data = clickedId;
    tags[3].ti_Tag  = clickedId ? FS3EERN_Tone : TAG_IGNORE;
    tags[3].ti_Data = tone;
    tags[4].ti_Tag  = TAG_END;
    tags[4].ti_Data = 0;

    msg.MethodID     = OM_UPDATE;
    msg.opu_AttrList = tags;
    msg.opu_GInfo    = gi;
    msg.opu_Flags    = 0;
    DoMethodA(inst->target, (Msg)&msg);
}

static ULONG OnGoActive(Class *cl, Object *o, struct gpInput *msg)
{
    ResultsInst *inst = INST(cl, o);
    WORD index, tone;

    /* NULL: ActivateGadget() or Tab */
    if (!msg->gpi_IEvent) return GMR_NOREUSE;
    index = EmojiUnderMouse(inst, G(o), msg, &tone);
    if (index < 0) return GMR_NOREUSE;

    inst->heldId   = inst->shown.emojis[index].id;
    inst->heldTone = tone;
    inst->held     = index;
    Notify(inst, msg->gpi_GInfo, (ULONG)index + 1, 0, 0);
    return GMR_MEACTIVE;
}

static ULONG OnHandleInput(Class *cl, Object *o, struct gpInput *msg)
{
    ResultsInst       *inst = INST(cl, o);
    struct InputEvent *ie = msg->gpi_IEvent;
    WORD held = inst->held, tone;
    BOOL over;

    if (!ie || ie->ie_Class != IECLASS_RAWMOUSE) return GMR_MEACTIVE;

    /* GM_GOINACTIVE releases the button */
    if (ie->ie_Code == MENUDOWN) return GMR_REUSE;

    /* Over the same button, and the same part of it: pressed on the emoji,
     * released on the emoji; pressed on the strip, released on a tone. */
    over = (BOOL)(held >= 0 && EmojiUnderMouse(inst, G(o), msg, &tone) == held &&
                  (tone != 0) == (inst->heldTone != 0));

    if (ie->ie_Code == SELECTUP) {
        if (over) Notify(inst, msg->gpi_GInfo, 0, inst->heldId, (ULONG)tone);
        return GMR_NOREUSE;
    }
    if (over != inst->pressedSent)
        Notify(inst, msg->gpi_GInfo, over ? (ULONG)held + 1 : 0, 0, 0);
    return GMR_MEACTIVE;
}

static ULONG OnGoInactive(Class *cl, Object *o, struct gpGoInactive *msg)
{
    ResultsInst *inst = INST(cl, o);

    inst->held = -1;
    if (inst->pressedSent) Notify(inst, msg->gpgi_GInfo, 0, 0, 0);
    return 0;
}

/* ---- Attributes ---------------------------------------------------------- */

/* Returns what must be drawn again */
static ULONG SetAttributes(ResultsInst *inst, struct TagItem *tags)
{
    struct TagItem *tag;
    ULONG what = 0;

    while ((tag = NextTagItem(&tags)) != NULL) {
        switch (tag->ti_Tag) {
        case FS3EER_Emojis:
        {
            const FS3EEmojiResultList *src = (const FS3EEmojiResultList *)tag->ti_Data;
            FS3EEmojiResultList        none;

            if (!src) {
                memset(&none, 0, sizeof(none));
                src = &none;
            }
            if (memcmp(&inst->shown, src, sizeof(inst->shown)) != 0) {
                /* a click that began on the old ones is cancelled */
                inst->held    = -1;
                inst->pressed = 0;
                inst->shown   = *src;
                if (inst->shown.count > FS3EEMOJIRESULTS_MAX_EMOJIS)
                    inst->shown.count = FS3EEMOJIRESULTS_MAX_EMOJIS;
                /* the font is asked on the main task, before drawing */
                inst->tonesDirty = TRUE;
                what |= DRAW_ALL;
            }
            break;
        }
        case FS3EER_RedrawHash:
        {
            ULONG i;
            for (i = 0; i < inst->shown.count; i++)
                if (tag->ti_Data && inst->shown.emojis[i].urlHash == tag->ti_Data)
                    what |= DRAW_EMOJI(i);
            break;
        }
        case FS3EER_Pressed:
            if (tag->ti_Data != inst->pressed) {
                if (inst->pressed) what |= DRAW_EMOJI(inst->pressed - 1);
                inst->pressed = (tag->ti_Data <= FS3EEMOJIRESULTS_MAX_EMOJIS)
                                ? tag->ti_Data : 0;
                if (inst->pressed) what |= DRAW_EMOJI(inst->pressed - 1);
            }
            break;
        case GA_BackFill:
            if ((struct Hook *)tag->ti_Data != inst->backFill) {
                ObtainSemaphore(&inst->backFillSem);
                inst->backFill = (struct Hook *)tag->ti_Data;
                ReleaseSemaphore(&inst->backFillSem);
                what |= DRAW_REST;
            }
            break;
        case ICA_TARGET:
            inst->target = (Object *)tag->ti_Data;
            break;
        case GA_ID:
            inst->id = tag->ti_Data;
            break;
        }
    }
    return what;
}

static ULONG OnNew(Class *cl, Object *o, struct opSet *msg)
{
    ResultsInst *inst;
    Object *obj = (Object *)DoSuperMethodA(cl, o, (Msg)msg);

    if (!obj) return 0;
    inst = INST(cl, obj);
    memset(inst, 0, sizeof(*inst));
    inst->held = -1;
    InitSemaphore(&inst->backFillSem);

    inst->dc = (struct URPDrawContext *)GetTagData(FS3EER_URPDrawContext, 0,
                                                   msg->ops_AttrList);
    if (inst->dc) URPDC_Retain(inst->dc);

    /* follows the bevel preferences of the user */
    inst->bevel = (Object *)NewObject(BEVEL_GetClass(), NULL,
        BEVEL_Style,       BVS_BUTTON,
        BEVEL_Transparent, TRUE,
        TAG_END);
    if (inst->bevel) {
        ULONG size = 0;
        GetAttr(BEVEL_VertSize, inst->bevel, &size);
        inst->bevelW = (WORD)size;
        size = 0;
        GetAttr(BEVEL_HorizSize, inst->bevel, &size);
        inst->bevelH = (WORD)size;
    }
    SetAttributes(inst, msg->ops_AttrList);
    return (ULONG)obj;
}

static ULONG OnDispose(Class *cl, Object *o, Msg msg)
{
    ResultsInst *inst = INST(cl, o);

    if (inst->bevel) DisposeObject(inst->bevel);
    inst->bevel = NULL;
    if (inst->dc) URPDC_Release(inst->dc);
    inst->dc = NULL;
    return DoSuperMethodA(cl, o, msg);
}

static ULONG OnSet(Class *cl, Object *o, struct opSet *msg)
{
    ULONG result = DoSuperMethodA(cl, o, (Msg)msg);
    ULONG what   = SetAttributes(INST(cl, o), msg->ops_AttrList);

    if (what && msg->ops_GInfo) {
        struct RastPort *rp = ObtainGIRPort(msg->ops_GInfo);
        if (rp) {
            RenderParts(cl, o, msg->ops_GInfo, rp, what);
            ReleaseGIRPort(rp);
        }
    }
    return result;
}

/* Must not depend on the emojis. The minimum is small, so that the toot
 * window can stay narrow: only the buttons that fit are shown. */
static ULONG OnDomain(Class *cl, Object *o, struct gpDomain *msg)
{
    struct IBox     *domain = &msg->gpd_Domain;
    struct TextFont *font = NULL;
    WORD fontH;

    if (msg->gpd_GInfo && msg->gpd_GInfo->gi_DrInfo)
        font = msg->gpd_GInfo->gi_DrInfo->dri_Font;
    if (!font && CurrentMainScreen) font = CurrentMainScreen->RastPort.Font;
    fontH = font ? font->tf_YSize : 8;

    domain->Left = 0;
    domain->Top  = 0;
    switch (msg->gpd_Which) {
    case GDOMAIN_MAXIMUM:
        domain->Width  = 32767;
        domain->Height = 32767;
        break;
    case GDOMAIN_MINIMUM:
        domain->Width  = 2 * (fontH + BUTTON_EXTRA);
        domain->Height = fontH + 2;
        break;
    default:
        domain->Width  = FS3EEMOJIRESULTS_MAX_EMOJIS * (fontH + BUTTON_EXTRA);
        domain->Height = fontH + 2;
        break;
    }
    return 1;
}

static ULONG ASM SAVEDS ResultsDispatch(
    REG(a0, Class *cl), REG(a2, Object *o), REG(a1, Msg msg))
{
    switch (msg->MethodID) {
    case OM_NEW:         return OnNew(cl, o, (struct opSet *)msg);
    case OM_DISPOSE:     return OnDispose(cl, o, msg);
    case OM_SET:
    case OM_UPDATE:      return OnSet(cl, o, (struct opSet *)msg);
    case GM_DOMAIN:      return OnDomain(cl, o, (struct gpDomain *)msg);
    case GM_RENDER:
        RenderParts(cl, o, ((struct gpRender *)msg)->gpr_GInfo,
                    ((struct gpRender *)msg)->gpr_RPort, DRAW_ALL);
        return 0;
    case GM_HITTEST:     return GMR_GADGETHIT;
    case GM_GOACTIVE:    return OnGoActive(cl, o, (struct gpInput *)msg);
    case GM_HANDLEINPUT: return OnHandleInput(cl, o, (struct gpInput *)msg);
    case GM_GOINACTIVE:  return OnGoInactive(cl, o, (struct gpGoInactive *)msg);
    default:             return DoSuperMethodA(cl, o, msg);
    }
}

Class *FS3EEmojiResults_GetClass(void)
{
    if (!resultsClass) {
        resultsClass = MakeClass(NULL, "gadgetclass", NULL,
                                 sizeof(ResultsInst), 0);
        if (resultsClass)
            resultsClass->cl_Dispatcher.h_Entry = (ULONG (*)())ResultsDispatch;
    }
    return resultsClass;
}

void FS3EEmojiResults_FreeClass(void)
{
    if (resultsClass) FreeClass(resultsClass);
    resultsClass = NULL;
}

void FS3EEmojiResults_FlushPendingRender(Object *o, struct Window *window)
{
    ResultsInst *inst;

    if (!o || !resultsClass) return;
    inst = INST(resultsClass, o);
    if (!inst->pendingRender) return;
    inst->pendingRender = FALSE;
    if (window) RefreshGList(G(o), window, NULL, 1);
}
