/*
 * TBUserIcon - title bar row-2 user icon button for FriendSh3ep.
 * See fs3etbusericon.h for the contract.
 *
 * GM_RENDER may run on the app task (RefreshGList of the title bar) or in
 * Intuition's context; GM_GOACTIVE/HANDLEINPUT/GOINACTIVE always run in
 * the input.device context. The latter only toggle a COMPLEMENT frame
 * through ObtainGIRPort(): drawing it twice restores the pixels, so the
 * avatar is never rescaled there. GM_RENDER draws the frame again on top
 * of the freshly drawn avatar while GFLG_SELECTED is set, so a full
 * refresh in the middle of a press stays consistent.
 */

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/graphics.h>
#include <clib/alib_protos.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <string.h>

#include "../compilers.h"
#include "fs3etbusericon.h"
#include "../fs3estyle.h"
#include "../avatarimages.h"
#include "../rgbimage.h"

#ifndef G
#define G(o) ((struct Gadget *)(o))
#endif

/* Pressed-feedback frame thickness, pixels. */
#define TBUI_FRAME  2

typedef struct {
    struct AvatarImages *avatarImages;   /* not owned */
    char                *accountAcct;    /* AllocVec'd copy; NULL = not connected */
    FS3EStyle           *style;          /* not owned */
} TBUserIconData;

Class *TBUserIconClass = NULL;

static char *tbui_dup_str(const char *s)
{
    ULONG len;
    char *copy;
    if (!s || !s[0]) return NULL;
    len  = (ULONG)strlen(s);
    copy = (char *)AllocVec(len + 1, MEMF_ANY);
    if (copy) CopyMem((APTR)s, copy, len + 1);
    return copy;
}

static void tbui_set_attrs(TBUserIconData *inst, struct TagItem *tags)
{
    struct TagItem *state = tags;
    struct TagItem *tag;

    while ((tag = NextTagItem(&state)) != NULL) {
        switch (tag->ti_Tag) {
            case TBUI_AvatarImages:
                inst->avatarImages = (struct AvatarImages *)tag->ti_Data;
                break;
            case TBUI_AccountAcct:
                if (inst->accountAcct) { FreeVec(inst->accountAcct); inst->accountAcct = NULL; }
                inst->accountAcct = tbui_dup_str((const char *)tag->ti_Data);
                break;
            case TBUI_Style:
                inst->style = (FS3EStyle *)tag->ti_Data;
                break;
            default:
                break;
        }
    }
}

/* The loaded avatar for the current account, or NULL (not connected /
 * not downloaded yet). */
static RgbImage *tbui_image(TBUserIconData *inst)
{
    if (!inst->accountAcct || !inst->avatarImages) return NULL;
    return AvatarImages_Get(inst->avatarImages, inst->accountAcct);
}

/* Rect the content occupies: the box-fit, centred avatar rect when img is
 * given, else the whole gadget rect. The pressed frame is drawn inside
 * this rect so the avatar redraw in GM_RENDER always covers it. */
static void tbui_content_rect(struct Gadget *g, const RgbImage *img,
                              WORD *x, WORD *y, WORD *w, WORD *h)
{
    WORD gw = g->Width, gh = g->Height;
    ULONG dw = (ULONG)gw, dh = (ULONG)gh;

    if (img && img->width > 0 && img->height > 0) {
        /* Fit in the gadget, keep the aspect ratio. */
        if ((ULONG)img->width * (ULONG)gh >= (ULONG)img->height * (ULONG)gw) {
            dw = (ULONG)gw;
            dh = ((ULONG)img->height * (ULONG)gw) / img->width;
        } else {
            dh = (ULONG)gh;
            dw = ((ULONG)img->width * (ULONG)gh) / img->height;
        }
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
    }
    *w = (WORD)dw;
    *h = (WORD)dh;
    *x = (WORD)(g->LeftEdge + (gw - (WORD)dw) / 2);
    *y = (WORD)(g->TopEdge  + (gh - (WORD)dh) / 2);
}

/* XOR a TBUI_FRAME-thick frame just inside (x,y,w,h). Four non-overlapping
 * strips, so every pixel is complemented exactly once and a second call
 * restores the original pixels. */
static void tbui_toggle_frame(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h)
{
    UBYTE oldMode = rp->DrawMode;
    WORD  t = TBUI_FRAME;
    WORD  x2 = (WORD)(x + w - 1), y2 = (WORD)(y + h - 1);

    if (w < 1 || h < 1) return;
    if (w <= 2 * t || h <= 2 * t) {
        SetDrMd(rp, COMPLEMENT);
        RectFill(rp, x, y, x2, y2);
        SetDrMd(rp, oldMode);
        return;
    }

    SetDrMd(rp, COMPLEMENT);
    RectFill(rp, x,              y,              x2,             (WORD)(y + t - 1));  /* top    */
    RectFill(rp, x,              (WORD)(y2 - t + 1), x2,         y2);                 /* bottom */
    RectFill(rp, x,              (WORD)(y + t),  (WORD)(x + t - 1), (WORD)(y2 - t));  /* left   */
    RectFill(rp, (WORD)(x2 - t + 1), (WORD)(y + t), x2,          (WORD)(y2 - t));     /* right  */
    SetDrMd(rp, oldMode);
}

/* Toggle the pressed frame from the input.device context. */
static void tbui_toggle_frame_gi(TBUserIconData *inst, struct Gadget *g,
                                 struct GadgetInfo *gi)
{
    struct RastPort *rp;
    WORD x, y, w, h;

    if (!gi) return;
    rp = ObtainGIRPort(gi);
    if (!rp) return;
    tbui_content_rect(g, tbui_image(inst), &x, &y, &w, &h);
    tbui_toggle_frame(rp, x, y, w, h);
    ReleaseGIRPort(rp);
}

/* Set or clear GFLG_SELECTED, toggling the frame only on a real change so
 * "frame visible" always matches the flag. */
static void tbui_set_selected(TBUserIconData *inst, struct Gadget *g,
                              struct GadgetInfo *gi, BOOL sel)
{
    BOOL was = (BOOL)((g->Flags & GFLG_SELECTED) != 0);
    if (was == sel) return;
    if (sel) g->Flags |=  GFLG_SELECTED;
    else     g->Flags &= ~GFLG_SELECTED;
    tbui_toggle_frame_gi(inst, g, gi);
}

/* ------------------------------------------------------------------ */

static ULONG TBUserIcon_OnNew(Class *cl, Object *o, struct opSet *msg)
{
    Object         *newObj = (Object *)DoSuperMethodA(cl, o, (APTR)msg);
    TBUserIconData *inst;

    if (!newObj) return 0;
    inst = (TBUserIconData *)INST_DATA(cl, newObj);
    inst->avatarImages = NULL;
    inst->accountAcct  = NULL;
    inst->style        = NULL;
    tbui_set_attrs(inst, msg->ops_AttrList);
    return (ULONG)newObj;
}

static ULONG TBUserIcon_OnDispose(Class *cl, Object *o, Msg msg)
{
    TBUserIconData *inst = (TBUserIconData *)INST_DATA(cl, o);
    if (inst->accountAcct) { FreeVec(inst->accountAcct); inst->accountAcct = NULL; }
    return DoSuperMethodA(cl, o, msg);
}

static ULONG TBUserIcon_OnDomain(Class *cl, Object *o, struct gpDomain *msg)
{
    TBUserIconData *inst = (TBUserIconData *)INST_DATA(cl, o);
    WORD sz = (inst->style && inst->style->avatarSize > 0) ? (WORD)inst->style->avatarSize : 32;

    msg->gpd_Domain.Left   = 0;
    msg->gpd_Domain.Top    = 0;
    msg->gpd_Domain.Width  = sz;
    msg->gpd_Domain.Height = sz;
    return 1;
}

static ULONG TBUserIcon_OnRender(Class *cl, Object *o, struct gpRender *msg)
{
    TBUserIconData  *inst   = (TBUserIconData *)INST_DATA(cl, o);
    struct Gadget   *g      = G(o);
    struct RastPort *rp     = msg->gpr_RPort;
    struct Screen   *screen = msg->gpr_GInfo ? msg->gpr_GInfo->gi_Screen : NULL;
    RgbImage        *img;
    WORD             x, y, w, h;

    if (!rp || g->Width < 1 || g->Height < 1) return 0;

    img = tbui_image(inst);
    if (img && !(screen && inst->style)) img = NULL;   /* can't draw it: use the colour */

    tbui_content_rect(g, img, &x, &y, &w, &h);

    if (img) {
        RgbImage_DrawScaled(img, rp, screen, inst->style->dcNormal,
                            x, y, (UWORD)w, (UWORD)h);
    } else if (inst->style) {
        /* Not connected or avatar not loaded yet: plain colour. */
        UBYTE oldMode = rp->DrawMode;
        SetDrMd(rp, JAM1);
        SetAPen(rp, (LONG)FS3E_PEN(inst->style, FS3E_COLOR_ACCENT));
        RectFill(rp, x, y, (WORD)(x + w - 1), (WORD)(y + h - 1));
        SetDrMd(rp, oldMode);
    }

    if (g->Flags & GFLG_SELECTED)
        tbui_toggle_frame(rp, x, y, w, h);

    return 0;
}

static BOOL tbui_mouse_over(struct Gadget *g, struct gpInput *gpi)
{
    WORD mx = gpi->gpi_Mouse.X;   /* gadget-relative */
    WORD my = gpi->gpi_Mouse.Y;
    return (BOOL)(mx >= 0 && mx < g->Width && my >= 0 && my < g->Height);
}

static ULONG TBUserIcon_OnGoActive(Class *cl, Object *o, struct gpInput *msg)
{
    TBUserIconData *inst = (TBUserIconData *)INST_DATA(cl, o);

    if (!msg->gpi_IEvent) return GMR_NOREUSE;
    if (G(o)->Flags & GFLG_DISABLED) return GMR_NOREUSE;
    tbui_set_selected(inst, G(o), msg->gpi_GInfo, TRUE);
    return GMR_MEACTIVE;
}

static ULONG TBUserIcon_OnHandleInput(Class *cl, Object *o, struct gpInput *msg)
{
    TBUserIconData    *inst = (TBUserIconData *)INST_DATA(cl, o);
    struct InputEvent *ie   = msg->gpi_IEvent;

    if (!ie || ie->ie_Class != IECLASS_RAWMOUSE) return GMR_MEACTIVE;

    if (ie->ie_Code == SELECTUP) {
        BOOL over = tbui_mouse_over(G(o), msg);
        tbui_set_selected(inst, G(o), msg->gpi_GInfo, FALSE);
        if (over) {
            /* GACT_RELVERIFY -> IDCMP_GADGETUP -> WMHI_GADGETUP. */
            *msg->gpi_Termination = 0;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        return GMR_NOREUSE;
    }

    if (ie->ie_Code == MENUDOWN) {
        tbui_set_selected(inst, G(o), msg->gpi_GInfo, FALSE);
        return GMR_REUSE;
    }

    /* Mouse move while held: frame follows "pointer over the icon". */
    tbui_set_selected(inst, G(o), msg->gpi_GInfo, tbui_mouse_over(G(o), msg));
    return GMR_MEACTIVE;
}

static ULONG TBUserIcon_OnGoInactive(Class *cl, Object *o, struct gpGoInactive *msg)
{
    TBUserIconData *inst = (TBUserIconData *)INST_DATA(cl, o);
    tbui_set_selected(inst, G(o), msg->gpgi_GInfo, FALSE);
    return 0;
}

ULONG ASM SAVEDS TBUserIcon_Dispatch(
    REG(a0, Class  *cl),
    REG(a2, Object *o),
    REG(a1, Msg     msg))
{
    switch (msg->MethodID) {
        case OM_NEW:
            return TBUserIcon_OnNew(cl, o, (struct opSet *)msg);
        case OM_DISPOSE:
            return TBUserIcon_OnDispose(cl, o, msg);
        case OM_SET:
        case OM_UPDATE:
        {
            ULONG r = DoSuperMethodA(cl, o, msg);
            tbui_set_attrs((TBUserIconData *)INST_DATA(cl, o),
                           ((struct opSet *)msg)->ops_AttrList);
            return r;
        }
        case GM_DOMAIN:
            return TBUserIcon_OnDomain(cl, o, (struct gpDomain *)msg);
        case GM_RENDER:
            return TBUserIcon_OnRender(cl, o, (struct gpRender *)msg);
        case GM_HITTEST:
            return GMR_GADGETHIT;
        case GM_GOACTIVE:
            return TBUserIcon_OnGoActive(cl, o, (struct gpInput *)msg);
        case GM_HANDLEINPUT:
            return TBUserIcon_OnHandleInput(cl, o, (struct gpInput *)msg);
        case GM_GOINACTIVE:
            return TBUserIcon_OnGoInactive(cl, o, (struct gpGoInactive *)msg);
        default:
            return DoSuperMethodA(cl, o, msg);
    }
}

int TBUserIcon_Init(void)
{
    if (TBUserIconClass) return 1;
    TBUserIconClass = MakeClass(NULL, "gadgetclass", NULL, sizeof(TBUserIconData), 0);
    if (!TBUserIconClass) return 0;
    TBUserIconClass->cl_Dispatcher.h_Entry    = (HOOKFUNC)TBUserIcon_Dispatch;
    TBUserIconClass->cl_Dispatcher.h_SubEntry = NULL;
    TBUserIconClass->cl_Dispatcher.h_Data     = NULL;
    return 1;
}

void TBUserIcon_Exit(void)
{
    if (TBUserIconClass) {
        FreeClass(TBUserIconClass);
        TBUserIconClass = NULL;
    }
}
