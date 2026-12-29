/*
 * TootTimeline – private BOOPSI gadget: Mastodon timeline scroll area.
 *
 * Inherits from gadgetclass.  Content is rendered into pre-allocated
 * bitmap tile strips (gadWidth × TTL_TILE_HEIGHT) that are blitted into
 * the gadget RastPort via BltBitMapRastPort.  New posts prepended at
 * the top grow the scroll domain upward without moving the current view.
 *
 * See fs3etoottimeline_private.h for data-structure documentation.
 */

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <proto/alib.h>
#include <intuition/gadgetclass.h>

#include "fs3etoottimeline_private.h"

/* ------------------------------------------------------------------ */
/* Dispatcher                                                           */
/* ------------------------------------------------------------------ */

ULONG ASM SAVEDS TootTimeline_Dispatch(
    REG(a0, Class  *cl),
    REG(a2, Object *o),
    REG(a1, Msg     msg))
{
    ULONG r;

    /* Methods that may leave work for TTLM_Prepare (scroll, relayout,
     * dirty tiles, missed render) raise inst->prepareWanted AFTER the
     * change, so a Prepare running concurrently either sees the change
     * or is followed by another one -- see TTLData.prepareWanted. */
    switch (msg->MethodID) {
        case OM_NEW:
            return TTL_OnNew    (cl, o, (struct opSet *)msg);
        case OM_DISPOSE:
            return TTL_OnDispose(cl, o, msg);
        case OM_SET:
        case OM_UPDATE:
            r = TTL_OnSet    (cl, o, (struct opSet *)msg);
            TTL_DATA(cl, o)->prepareWanted = TRUE;
            return r;
        case OM_GET:
            return TTL_OnGet    (cl, o, (struct opGet *)msg);

        case GM_LAYOUT:
            r = TTL_OnLayout (cl, o, (struct gpLayout *)msg);
            TTL_DATA(cl, o)->prepareWanted = TRUE;
            return r;
        case GM_RENDER:
            r = TTL_OnRender (cl, o, (struct gpRender *)msg);
            if (TTL_DATA(cl, o)->renderMissed)
                TTL_DATA(cl, o)->prepareWanted = TRUE;
            return r;
        case GM_DOMAIN:
            return TTL_OnDomain (cl, o, (struct gpDomain *)msg);
        case TTLM_Prepare:
            return TTL_OnPrepare(cl, o, (struct ttlpPrepare *)msg);

        case GM_HITTEST:
            return TTL_OnHitTest    (cl, o, (struct gpHitTest *)msg);
        case GM_GOACTIVE:
            r = TTL_OnGoActive   (cl, o, (struct gpInput *)msg);
            TTL_DATA(cl, o)->prepareWanted = TRUE;
            return r;
        case GM_HANDLEINPUT:
            r = TTL_OnHandleInput(cl, o, (struct gpInput *)msg);
            TTL_DATA(cl, o)->prepareWanted = TRUE;
            return r;
        case GM_GOINACTIVE:
            r = TTL_OnGoInactive (cl, o, (struct gpGoInactive *)msg);
            TTL_DATA(cl, o)->prepareWanted = TRUE;
            return r;

        default:
            return DoSuperMethodA(cl, o, (APTR)msg);
    }
}

/* ------------------------------------------------------------------ */
/* Class init / exit                                                    */
/* ------------------------------------------------------------------ */

Class *TootTimelineClass = NULL;

int TootTimeline_Init(void)
{
    if (TootTimelineClass) return 1;

    TootTimelineClass = MakeClass(NULL, "gadgetclass", NULL,
                                  sizeof(TTLData), 0);
    if (!TootTimelineClass) return 0;

    TootTimelineClass->cl_Dispatcher.h_Entry    = (HOOKFUNC)TootTimeline_Dispatch;
    TootTimelineClass->cl_Dispatcher.h_SubEntry = NULL;
    TootTimelineClass->cl_Dispatcher.h_Data     = NULL;

    return 1;
}

void TootTimeline_Exit(void)
{
    if (TootTimelineClass) {
        FreeClass(TootTimelineClass);
        TootTimelineClass = NULL;
    }
}
