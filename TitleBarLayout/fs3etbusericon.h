#ifndef FS3ETBUSERICON_H
#define FS3ETBUSERICON_H

/*
 * TBUserIcon - private gadgetclass subclass for the title bar's row-2
 * "user icon" (the connected account's avatar), child #10 of
 * TitleBarLayout (see fs3etitlebar.h).
 *
 * A plain button.gadget can't be used: the avatar is an RgbImage (Fast-RAM
 * RGB24 buffer box-fit-scaled at draw time by RgbImage_DrawScaled, see
 * rgbimage.h), not a struct Image/BitMap a stock image class could wrap.
 *
 * Rendering (GM_RENDER): reads the image fresh from TBUI_AvatarImages
 * keyed by TBUI_AccountAcct every time, so a new download, a re-login or a
 * font/DPI rescale just needs a refresh, with no image object to rebuild.
 *   - account set and its avatar loaded: avatar box-fit and centred in the
 *     gadget's bounds;
 *   - otherwise (not connected, or avatar not downloaded yet): the gadget
 *     rect is filled with the style's FS3E_COLOR_ACCENT pen.
 * The gadget does not erase the margins a non-square avatar leaves: it is
 * meant to be repainted through its parent TitleBarLayout, which erases
 * the whole bar with the themed backfill first (refresh
 * app->titleBarLayout, not this gadget alone).
 *
 * Input: momentary button. Needs GA_RelVerify TRUE and a GA_ID; a release
 * over the gadget returns GMR_VERIFY, so the click reaches the main loop
 * as WMHI_GADGETUP like any other title bar button. Pressed feedback is a
 * COMPLEMENT-mode frame toggled on/off in the input.device context: the
 * avatar itself is never redrawn there (no scaling in input context).
 */

#include <exec/types.h>
#include <intuition/classusr.h>

#define TBUI_Base          (TAG_USER | 0x53560UL)
/* [IS] struct AvatarImages *: avatar cache to read from at render time.
 * Not owned. */
#define TBUI_AvatarImages  (TBUI_Base + 0)
/* [IS] STRPTR: connected account's @user@instance (AvatarImages key).
 * Copied. NULL/"" = not connected: draws the plain colour. */
#define TBUI_AccountAcct   (TBUI_Base + 1)
/* [I] FS3EStyle *: draw context (dcNormal) + placeholder colour, and
 * avatarSize for GM_DOMAIN. Not owned. */
#define TBUI_Style         (TBUI_Base + 2)

extern Class *TBUserIconClass;

int  TBUserIcon_Init(void);
void TBUserIcon_Exit(void);

#endif /* FS3ETBUSERICON_H */
