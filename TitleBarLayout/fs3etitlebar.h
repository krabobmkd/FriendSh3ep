#ifndef FS3ETITLEBAR_H
#define FS3ETITLEBAR_H

/*
 * TitleBarLayout - layout.gadget subclass for Part A of the FriendSh3ep
 * main window.  Always two rows of height dpiHeight each:
 *
 *   Row 1: [X]  ...drag area...  [-][=][^]
 *   Row 2: [icon]  ...  [led][^][play][<][refresh][accounts][toot+]
 *
 * Children MUST be added via LAYOUT_AddChild in this exact order (the
 * settings button that used to sit at slot 4 was removed -- see
 * TitleBarLayout_OnLayout's "row 2 right cluster" block in fs3etitlebar.c,
 * which indexes children[4..10] directly and must be kept in sync with this
 * order):
 *   0  close button
 *   1  iconify button
 *   2  altpos button
 *   3  depth button
 *   4  network-led button   (row 2, right cluster, image from btdeck.iff)
 *   5  scroll-up button     (row 2, right cluster, image from btdeck.iff)
 *   6  play-mode button     (row 2, right cluster, image from btdeck.iff)
 *   7  back button          (row 2, right cluster, deck-button size)
 *   8  refresh button       (row 2, right cluster, deck-button size)
 *   9  accounts button      (row 2, right cluster)
 *  10  new-toot button      (row 2, right cluster, rightmost)
 *  11  user icon            (row 2, far left: TBUserIconClass, see
 *                            fs3etbusericon.h)
 *
 * The row 2 right cluster is packed right-to-left: new-toot sits at the
 * far right, then accounts, then refresh/back/play-mode/scroll-up/network-led
 * (in that order) continuing leftward -- see TitleBarLayout_OnLayout.
 *
 * The row-2 user icon (child 11) is a private TBUserIconClass button: it
 * draws the connected account's RgbImage avatar itself (or a plain colour
 * when not connected) and reports clicks as WMHI_GADGETUP. Its account /
 * avatar cache are set on that gadget directly (TBUI_AccountAcct/
 * TBUI_AvatarImages), not on this layout.
 */

#include <exec/types.h>
#include <intuition/classusr.h>
#include "../fs3estyle.h"

#define TBLAYOUT_NUMCHILDREN  12

#define TBLAYOUT_Base         (TAG_USER | 0x53510UL)
#define TBLAYOUT_DpiHeight    (TBLAYOUT_Base + 0)  /* UWORD: row height in pixels */
#define TBLAYOUT_Style        (TBLAYOUT_Base + 1)  /* FS3EStyle *: layout metrics + colors */
/* TBLAYOUT_Base + 2/+3 (AvatarImages/AccountAcct) are retired: the user
 * icon gadget owns them now (TBUI_*, fs3etbusericon.h). */

extern Class *TitleBarLayoutClass;

int  TitleBarLayout_Init(void);
void TitleBarLayout_Exit(void);

#endif /* FS3ETITLEBAR_H */
