#ifndef FS3EWINBORDER_H
#define FS3EWINBORDER_H

/*
 * Borderless main window: resize from every border and corner.
 *
 * The window has no Intuition border/size gadget, so resizing is done by
 * hand. Any press within FS3EWB_BORDER pixels of a window edge resizes from
 * that edge; along that strip, the first FS3EWB_CORNER pixels next to a
 * corner resize from the corner (both edges). The bottom-right
 * FS3EWB_CORNER square is a full corner zone (TootTimeline draws its grip
 * there).
 *
 * How it is wired (so a press is never stolen by a gadget):
 *  - Every private gadget that touches a window edge (TitleBarLayout,
 *    NavBarLayout, TootTimeline) returns 0 from GM_HITTEST when
 *    FS3EWinBorder_Edges() is non-zero for the mouse position. GM_HITTEST
 *    may run on input.device's task, so it only answers "not hit" -- it
 *    never touches the resize state.
 *  - The press then reaches the window as IDCMP_MOUSEBUTTONS; the main
 *    window's IDCMP hook (friendsh3ep.c, main task) starts the resize with
 *    the edge mask, WMHI_MOUSEMOVE applies it (ChangeWindowBox), button up
 *    ends it.
 *  - Hovering: FS3EApp_HoverPointerType() shows FS3EWinBorder_Pointer().
 *
 * All coordinates are window-relative (struct Window MouseX/MouseY,
 * IntuiMessage MouseX/MouseY), w/h the window's size.
 */

#include <exec/types.h>
#include <intuition/pointerclass.h>

#define FS3EWB_BORDER   3   /* pixels from each window edge */
#define FS3EWB_CORNER  12   /* corner zone length along an edge */

#define FS3EWB_LEFT    1UL
#define FS3EWB_RIGHT   2UL
#define FS3EWB_TOP     4UL
#define FS3EWB_BOTTOM  8UL

/* Edge mask (FS3EWB_xxx) for a window-relative point, 0 = not on a border. */
static inline ULONG FS3EWinBorder_Edges(WORD x, WORD y, WORD w, WORD h)
{
    ULONG e = 0;

    if (x < 0 || y < 0 || x >= w || y >= h) return 0;

    if (x < FS3EWB_BORDER || x >= w - FS3EWB_BORDER) {
        e |= (x < FS3EWB_BORDER) ? FS3EWB_LEFT : FS3EWB_RIGHT;
        if (y < FS3EWB_CORNER)      e |= FS3EWB_TOP;
        if (y >= h - FS3EWB_CORNER) e |= FS3EWB_BOTTOM;
    }
    if (y < FS3EWB_BORDER || y >= h - FS3EWB_BORDER) {
        e |= (y < FS3EWB_BORDER) ? FS3EWB_TOP : FS3EWB_BOTTOM;
        if (x < FS3EWB_CORNER)      e |= FS3EWB_LEFT;
        if (x >= w - FS3EWB_CORNER) e |= FS3EWB_RIGHT;
    }
    /* Bottom-right grip square (drawn by TootTimeline). */
    if (x >= w - FS3EWB_CORNER && y >= h - FS3EWB_CORNER)
        e |= FS3EWB_RIGHT | FS3EWB_BOTTOM;

    return e;
}

/* OS3.2 resize pointer image (WA_PointerType) for an edge mask: two-way
 * arrows, along the axis the edge/corner resizes. */
static inline ULONG FS3EWinBorder_Pointer(ULONG e)
{
    switch (e) {
        case FS3EWB_LEFT:
        case FS3EWB_RIGHT:                 return POINTERTYPE_EASTWESTRESIZE;
        case FS3EWB_TOP:
        case FS3EWB_BOTTOM:                return POINTERTYPE_NORTHSOUTHRESIZE;
        case FS3EWB_TOP    | FS3EWB_LEFT:
        case FS3EWB_BOTTOM | FS3EWB_RIGHT: return POINTERTYPE_NORTHWESTSOUTHEASTRESIZE;
        case FS3EWB_TOP    | FS3EWB_RIGHT:
        case FS3EWB_BOTTOM | FS3EWB_LEFT:  return POINTERTYPE_NORTHEASTSOUTHWESTRESIZE;
        default:                           return POINTERTYPE_NORMAL;
    }
}

#endif /* FS3EWINBORDER_H */
