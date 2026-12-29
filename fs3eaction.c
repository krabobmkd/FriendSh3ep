/*
 * fs3eaction.c - Action dispatch and implementations for FriendSh3ep.
 *
 * Pattern adapted from EmojiGear/egaction.c.
 *
 * Each FS3EActionID maps to one FS3EAction entry: a function pointer plus the
 * MSG_* id that names the action.  FS3EAction_Execute() is the single call site
 * for the WMHI_MENUPICK handler in friendsh3ep.c (and any future key shortcuts).
 */

#include <stdio.h>
#include <string.h>

#include <proto/exec.h>
#include <proto/intuition.h>
#include <intuition/intuition.h>
#include <gadgets/button.h>
#include <gadgets/unitexteditor.h>
#include "fs3eaction.h"
#include "fs3elocale.h"
#include "friendsh3ep.h"
#include "fs3eloginview.h"
#include "fs3etootview.h"
#include "fs3eunicodetricks.h"
#include "fs3ethemeview.h"
#include "fs3esettingsview.h"
#include "fs3esettings.h"
#include "fs3erequests.h"
#include "fs3eaccounts.h"
#include "fs3erequester.h"
#include "clipboard.h"
#include "fs3etimer.h"
#include "TootTimeline/fs3etoottimeline.h"
#include "network_fs3e/fs3enet.h"

/* Forward-declared in friendsh3ep.c */
extern void FS3EApp_ApplyFontSettings(void);
extern void cleanexit(const char *pmessage);
extern BOOL FS3EApp_NetSend(ULONG type, APTR data, ULONG dataLen);

#define FONTSIZE_MIN  8
#define FONTSIZE_MAX 24
#define FONTSIZE_STEP  2

/* -------------------------------------------------------------------------
 * Action table – MUST stay in sync with enum FS3EActionID in fs3eaction.h
 * -------------------------------------------------------------------------*/
static FS3EAction s_actions[FS3EACTION_COUNT] = {
    /* FS3EACTION_ACCOUNTS         */ { Action_Accounts,       MSG_MENU_ACCOUNTS,         NULL },
    /* FS3EACTION_NEW_TOOT         */ { Action_NewToot,        MSG_MENU_NEW_TOOT,         NULL },
    /* FS3EACTION_NEW_POLL         */ { Action_NewPoll,        MSG_MENU_NEW_POLL,         NULL },
    /* FS3EACTION_SHOW_BLOCKED_USERS   */ { Action_ShowBlockedUsers,   MSG_MENU_BLOCKED_USERS,   NULL },
    /* FS3EACTION_SHOW_BLOCKED_SERVERS */ { Action_ShowBlockedServers, MSG_MENU_BLOCKED_SERVERS, NULL },
    /* FS3EACTION_ABOUT            */ { Action_About,          MSG_MENU_ABOUT,            NULL },
    /* FS3EACTION_QUIT             */ { Action_Quit,           MSG_MENU_QUIT,             NULL },

    /* FS3EACTION_VIEW_USER        */ { Action_ViewUser,       MSG_VIEW_USER,             NULL },
    /* FS3EACTION_VIEW_HOME        */ { Action_ViewHome,       MSG_VIEW_HOME,             NULL },
    /* FS3EACTION_VIEW_LOCAL       */ { Action_ViewLocal,      MSG_VIEW_LOCAL,            NULL },
    /* FS3EACTION_VIEW_FEDERATED   */ { Action_ViewFederated,  MSG_VIEW_FEDERATED,        NULL },
    /* FS3EACTION_VIEW_SEARCH      */ { Action_ViewSearch,     MSG_VIEW_SEARCH,           NULL },
    /* FS3EACTION_VIEW_NOTIF       */ { Action_ViewNotif,      MSG_VIEW_NOTIFICATIONS,            NULL },
    /* FS3EACTION_VIEW_BOOKMARKS   */ { Action_ViewBookmark,  MSG_VIEW_BOOKMARK,        NULL },
    /* FS3EACTION_VIEW_NEWS      */ { Action_ViewNews,     MSG_VIEW_NEWS,           NULL },

   /* FS3EACTION_VIEW_REFRESH   */ { Action_Refresh,     MSG_VIEW_REFRESH,           NULL },
   /* FS3EACTION_VIEW_ABOUT_SERVER */ { Action_ViewAboutServer, MSG_MENU_ABOUT_SERVER, NULL },

    /* FS3EACTION_TIMELINE_NEXT_TOOT       */ { Action_TimelineNextToot,       MSG_TIMELINE_NEXT_TOOT,       NULL },
    /* FS3EACTION_TIMELINE_TOP             */ { Action_TimelineTop,            MSG_TIMELINE_TOP,             NULL },
    /* FS3EACTION_TIMELINE_AUTOSCROLL_PLAY */ { Action_TimelineAutoscrollPlay, MSG_TIMELINE_AUTOSCROLL_PLAY, NULL },
    /* FS3EACTION_TIMELINE_AUTOSCROLL_STOP */ { Action_TimelineAutoscrollStop, MSG_TIMELINE_AUTOSCROLL_STOP, NULL },
    /* FS3EACTION_TIMELINE_BACK            */ { Action_TimelineBack,           MSG_TIMELINE_BACK,            NULL },
    /* FS3EACTION_TIMELINE_COPY_TEXT       */ { Action_TimelineCopyText,       MSG_TIMELINE_COPY_TEXT,       NULL },
    /* FS3EACTION_TIMELINE_WHO_FAVED       */ { Action_TimelineWhoFaved,       MSG_TIMELINE_WHO_FAVED,       NULL },
    /* FS3EACTION_TIMELINE_WHO_BOOSTED     */ { Action_TimelineWhoBoosted,     MSG_TIMELINE_WHO_BOOSTED,     NULL },

    /* FS3EACTION_USER_COPY_URL      */ { Action_UserCopyProfileURL, MSG_USER_COPY_URL,      NULL },
    /* FS3EACTION_USER_FOLLOW        */ { Action_UserFollow,         MSG_USER_FOLLOW,        NULL },
    /* FS3EACTION_USER_UNFOLLOW      */ { Action_UserUnfollow,       MSG_USER_UNFOLLOW,      NULL },
    /* FS3EACTION_USER_BLOCK         */ { Action_UserBlock,          MSG_USER_BLOCK,         NULL },
    /* FS3EACTION_USER_UNBLOCK       */ { Action_UserUnblock,        MSG_USER_UNBLOCK,       NULL },
    /* FS3EACTION_USER_BLOCK_SERVER  */ { Action_UserBlockServer,    MSG_USER_BLOCK_SERVER,  NULL },
    /* FS3EACTION_USER_UNBLOCK_SERVER*/ { Action_UserUnblockServer,  MSG_USER_UNBLOCK_SERVER,NULL },

    /* FS3EACTION_SETTINGS_THEME   */ { Action_SettingsTheme,  MSG_SETTINGS_THEME,        NULL },
    /* FS3EACTION_SETTINGS_GENERAL */ { Action_SettingsGeneral,MSG_SETTINGS_GENERAL,      NULL },
    /* FS3EACTION_NETWORK_VIEW     */ { Action_NetworkView,    MSG_NETWORKV_TITLE,        NULL },
    /* FS3EACTION_SETTINGS_FONTSIZEM*/{ Action_FontSizeMinus,  MSG_SETTINGS_FONTSIZEM,    NULL },
    /* FS3EACTION_SETTINGS_FONTSIZEP*/{ Action_FontSizePlus,   MSG_SETTINGS_FONTSIZEP,    NULL },

    /* FS3EACTION_TOOT_UNICODE_BOLD      */ { Action_TootUnicodeBold,          MSG_TOOTMENU_UNICODE_BOLD,     NULL },
    /* FS3EACTION_TOOT_UNICODE_BOLD_SANS */ { Action_TootUnicodeBoldSansSerif, MSG_TOOTMENU_UNICODE_BOLD2,    NULL },
    /* FS3EACTION_TOOT_UNICODE_COURRIER  */ { Action_TootUnicodeCourrier,      MSG_TOOTMENU_UNICODE_COURRIER, NULL },
    /* FS3EACTION_TOOT_UNICODE_ITALIC    */ { Action_TootUnicodeItalic,        MSG_TOOTMENU_UNICODE_ITALIC,   NULL },
    /* FS3EACTION_TOOT_UNICODE_REVERSE   */ { Action_TootUnicodeReverse,       MSG_TOOTMENU_UNICODE_REVERSE,  NULL },
};

/* Defined further down, next to s_easeTable/FS3ENextTootAnim_Hook --
 * forward-declared here so FS3EAction_Init (this file's one designated
 * one-time-setup entry point) can build the table once at startup. */
static void FS3EEase_BuildTable(void);

/* -------------------------------------------------------------------------
 * Dispatch infrastructure
 * -------------------------------------------------------------------------*/

void FS3EAction_Init(void)
{
    ULONG i;
    for (i = 0; i < FS3EACTION_COUNT; i++)
        s_actions[i].name = LOC(s_actions[i].nameStringID);

    FS3EEase_BuildTable();
}

FS3EAction *FS3EAction_Get(ULONG actionID)
{
    if (actionID >= FS3EACTION_COUNT) return NULL;
    return &s_actions[actionID];
}

BOOL FS3EAction_Execute(ULONG actionID, struct App *ctx)
{
    FS3EAction *a = FS3EAction_Get(actionID);
    if (!a || !a->func) return FALSE;
    return a->func(ctx);
}

/* -------------------------------------------------------------------------
 * FriendSh3ep menu actions
 * -------------------------------------------------------------------------*/

BOOL Action_Accounts(struct App *ctx)
{
    if (!ctx) return FALSE;
    FS3ELoginView_Open(&ctx->loginView);
    return TRUE;
}

BOOL Action_NewToot(struct App *ctx)
{
    if (!ctx) return FALSE;
    if (!FS3EApp_RequireRealAccount()) return TRUE; /* error shown, nothing else to do */
    /* Resets any leftover MODIFY/REPLY compose state from a previous open
     * (postId, title), and empties bodyEditor (see
     * FS3ETootView_SetComposeContext). Mirrors GID_TITLEBAR_NEWTOOT's
     * handling in friendsh3ep.c. */
    FS3ETootView_SetComposeContext(&ctx->tootView, FS3ETOOT_KIND_NEW, NULL);
    FS3ETootView_Open(&ctx->tootView);
    return TRUE;
}

BOOL Action_NewPoll(struct App *ctx)
{
    if (!ctx) return FALSE;
    if (!FS3EApp_RequireRealAccount()) return TRUE; /* error shown, nothing else to do */
    /* Same reconfigure-then-open shape as Action_NewToot, just with
     * FS3ETOOT_KIND_POLL -- empties bodyEditor too, and swaps
     * tv->extrasLayout's child to the four poll-answer rows + expiration
     * row instead of the two attach-media rows (see
     * FS3ETootView_SetComposeContext). */
    FS3ETootView_SetComposeContext(&ctx->tootView, FS3ETOOT_KIND_POLL, NULL);
    FS3ETootView_Open(&ctx->tootView);
    return TRUE;
}

BOOL Action_ShowBlockedUsers(struct App *ctx)
{
    if (!ctx) return FALSE;
    if (!FS3EApp_RequireRealAccount()) return TRUE; /* error shown, nothing else to do */
    FS3EApp_ShowBlockedUsers();
    return TRUE;
}

BOOL Action_ShowBlockedServers(struct App *ctx)
{
    if (!ctx) return FALSE;
    if (!FS3EApp_RequireRealAccount()) return TRUE; /* error shown, nothing else to do */
    FS3EApp_ShowBlockedServers();
    return TRUE;
}

BOOL Action_About(struct App *ctx)
{
    char version[64], body[640];

    (void)ctx;

    snprintf(version, sizeof(version), LOC(MSG_ABOUT_VERSION), FRIENDSH3EP_VERSION);
    snprintf(body, sizeof(body),
        "FriendSh3ep\n"
        "%s\n"
        "github.com/krabobmkd/FriendSh3ep\n"
        "%s\n\n"
        "%s utf8rastport.library\n"
        "UniTextEditor.gadget\n"
        "UniButton.gadget\n"
        "AmiSSLv5 picture.datatype\n"
        "AHI mpega.library cjson\n\n",
        LOC(MSG_ABOUT_INTRO), version, LOC(MSG_ABOUT_BUILTWITH));

    FS3ERequester_Show(NULL, LOC(MSG_ABOUT_TITLE), body,
        LOC(MSG_REQ_OK_GADGETS), FS3EREQ_INFO);
    ExpungeMessages();
    return TRUE;
}

BOOL Action_Quit(struct App *ctx)
{
    (void)ctx;
    cleanexit(NULL);
    return TRUE; /* not reached */
}

/* -------------------------------------------------------------------------
 * View menu actions
 * -------------------------------------------------------------------------*/

BOOL Action_ViewUser(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_User);
    return TRUE;
}

BOOL Action_ViewHome(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_Home);
    return TRUE;
}

BOOL Action_ViewLocal(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_Local);
    return TRUE;
}

BOOL Action_ViewFederated(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_Fed);
    return TRUE;
}

BOOL Action_ViewSearch(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_Search);
    /* in that case, give focus to search bar when possible */
    ctx->searchWordEditor_activateNextRound = 2;

    return TRUE;
}

BOOL Action_ViewNotif(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_Notifs);
    return TRUE;
}
BOOL Action_ViewBookmark(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_Bookmarks);
    return TRUE;
}
BOOL Action_ViewNews(struct App *ctx)
{
    (void)ctx;
    fs3e_setViewMode(VIEWMODE_News);
    return TRUE;
}
/* Menu-triggered counterpart of the F5 key (see friendsh3ep.c's
 * WMHI_RAWKEY handling, key 0x54) and of the title bar refresh button
 * (GID_TITLEBAR_REFRESH) -- all converge on the same
 * FS3EApp_RefreshVisibleToots(), same "thin wrapper around the real
 * app-level call" pattern every other Action_View* above already uses
 * for its own key/menu counterpart. */
BOOL Action_Refresh(struct App *ctx)
{
    (void)ctx;
    FS3EApp_RefreshVisibleToots();
    return TRUE;
}

/* Menu-triggered counterpart of the Delete key (WMHI_RAWKEY, key 0x46)
 * and of the title bar back button (GID_TITLEBAR_BACK). */
BOOL Action_TimelineBack(struct App *ctx)
{
    (void)ctx;
    FS3EApp_HistoryBack();
    return TRUE;
}

BOOL Action_ViewAboutServer(struct App *ctx)
{
    if (!ctx->accountApiBaseUrl || !ctx->accountApiBaseUrl[0]) return FALSE;
    FS3EApp_SearchInstance(ctx->accountApiBaseUrl);
    return TRUE;
}

/* -------------------------------------------------------------------------
 * Timeline menu actions. Move to Top (U) and Copy Toot Text (C) are real
 * GadTools CommKeys (see fs3emenu.c -- no NM_COMMANDSTRING), so Intuition
 * fires them itself via the normal WMHI_MENUPICK -> FS3EAction_Execute
 * path, same as every other real-CommKey item (T/Q/F/P...). Next toot and
 * both Autoscroll entries (Space/P) can't be real CommKeys -- Space isn't
 * a sensible one, and P already belongs to Settings->General -- so those
 * are wired directly in friendsh3ep.c's WMHI_RAWKEY instead, calling the
 * very same Action_ functions this table also points at.
 *
 * Next toot (Space, when autoscroll is idle) is implemented -- an
 * animated scroll that brings the post right after the currently
 * first-visible one all the way up to the gadget's own top edge, see
 * FS3ENextTootAnim_Hook/Action_TimelineNextToot below. Move to Top (U)
 * is implemented too -- an instant jump via TTIMELINE_ScrollToNewest,
 * see Action_TimelineTop below. AUTOSCROLL_PLAY/STOP ("Play mode") are
 * implemented too -- a second, independent repeating FS3ETimer
 * (s_playModeTimer) that fires one Next-toot move every
 * playTootTimeSec seconds, see FS3EPlayModeAnim_Hook/
 * Action_TimelineAutoscrollPlay below. Only COPY_TEXT remains a stub --
 * it needs a "currently focused toot" concept TootTimeline doesn't have
 * yet -- that's the one piece of follow-up work this menu/key
 * scaffolding is still preparing for.
 * -------------------------------------------------------------------------*/

/* "Next toot" animated scroll -- see TTIMELINE_NextTootScrollDelta's own
 * doc comment (TootTimeline/fs3etoottimeline.h) for why that metric is
 * computed by TootTimeline itself but the actual scrolling/animation
 * happens out here: the gadget only ever answers "how far", an
 * FS3ETimer (fs3etimer.h) drives *when*, one absolute
 * SetAttrs(TTIMELINE_ScrollY) per animation frame -- never
 * TTIMELINE_ScrollBy, so rounding never accumulates across frames the
 * way repeated relative deltas could.
 *
 * FS3ETimer's hook only receives the FS3ETimer* itself, no separate
 * user-data pointer -- s_nextTootAnim embeds one as its FIRST member so
 * the hook can cast the pointer it's given straight back to the wrapper
 * (same idiom BOOPSI's own INST_DATA(cl,o) uses to reach a subclass's
 * private struct from its base Object*). */
typedef struct {
    FS3ETimer timer;       /* MUST stay first -- see comment above */
    LONG      scrollStart; /* TTIMELINE_ScrollY at the moment Start() was called */
    LONG      scrollDelta; /* TTIMELINE_NextTootScrollDelta at that same moment */
} FS3ENextTootAnim;

static FS3ENextTootAnim s_nextTootAnim;

/* Play mode's own repeating timer -- see FS3EPlayModeAnim_Hook and
 * Action_TimelineAutoscrollPlay/Stop further down. Plain FS3ETimer, no
 * wrapper struct needed (unlike s_nextTootAnim above): its hook needs no
 * extra per-instance state beyond calling the shared next-toot helper. */
static FS3ETimer s_playModeTimer;

/* Ease-in-out lookup table -- turns the animation's linear 0..255
 * "how far through" index into a smoothed 0..255 output that starts
 * slow, accelerates through the middle, and slows back down into the
 * landing (a symmetric quadratic ease, the classic "S-curve"), so
 * FS3ENextTootAnim_Hook below can use s_easeTable[frac] instead of frac
 * itself. All integer, no float -- see FS3EEase_BuildTable's own
 * comment for the exact fixed-point derivation. Built once by
 * FS3EAction_Init(), read-only after that. */
static UBYTE s_easeTable[256];

/* First half (i = 0..127): treat i as the first half of the curve's
 * domain -- doubling it (x2 = i*2) maps that half back onto the FULL
 * 0..254 domain the plain quadratic ease-in shape (y = t^2) is defined
 * over, i.e. "as if i's own 0..127 range were really 0..0.5" per this
 * table's own design note. Squaring x2 and halving it
 * (((i*2)*(i*2))/2, all integer) computes that quadratic shape scaled
 * up by 256 (since x2 itself is already on a 0..255-ish scale, its
 * square lands two scale factors of 256 too high), so the trailing >>8
 * rescales back down to fit an unsigned char. Net effect, folded into
 * one shift: table[i] = (i*2)^2 / 512 = i^2/128.
 *
 * Second half (i = 128..255): rather than repeat a mirrored formula,
 * point-reflect the first half through the curve's own center
 * (127.5, 127.5) -- table[255-k] = 255-table[k] -- which is exactly
 * "the same curve with x and y both inverted", turning the ease-IN
 * shape already built into an ease-OUT tail, so the two halves meet at
 * the middle as one continuous accelerate-then-decelerate curve. */
static void FS3EEase_BuildTable(void)
{
    ULONG i;

    for (i = 0; i <= 127; i++) {
        ULONG x2 = i * 2;
        ULONG sq = x2 * x2;   /* (i*2)^2 */
        s_easeTable[i] = (UBYTE)((sq >> 1) >> 8); /* /2, then rescale into a byte */
    }
    for (i = 128; i <= 255; i++)
        s_easeTable[i] = (UBYTE)(255 - s_easeTable[255 - i]);
}

/* Runs every other vblank (divTick=2 -- ~25Hz@50Hz PAL / ~30Hz@60Hz
 * NTSC, see Action_TimelineNextToot below) for one second. ticks is real
 * elapsed vblanks since Start() (not a call-count -- see FS3ETimerHook's
 * own doc comment in fs3etimer.h), turned here into an 8-bit fixed-point
 * 0..256 "how far through the one-second animation" fraction (256 ==
 * 1.0, i.e. a normalized 0..1 counter as a 0..256 "fixed real"), then
 * run through s_easeTable for a smooth accelerate/decelerate feel
 * instead of a constant-speed linear scroll. linFrac is clamped to 256
 * (not looked up in the 0..255-sized table at that point) rather than
 * trusted to land exactly on it -- ticks can overshoot
 * FS3ETimer_Frequency() by a vblank or two depending on which absolute
 * vblank Start() happened to land on (divTick is checked against the
 * shared global vblank counter, not a per-timer-relative one -- see
 * FS3ETimer_IntServer's own comment in fs3etimer.c) -- so the very last
 * frame always snaps to the exact target (easedFrac=256) instead of
 * either overshooting or landing on the table's own slightly-short
 * table[255]=255. */
static void FS3ENextTootAnim_Hook(FS3ETimer *t, ULONG ticks)
{
    FS3ENextTootAnim *anim = (FS3ENextTootAnim *)t;
    ULONG totalTicks = FS3ETimer_Frequency();
    ULONG linFrac = totalTicks ? (ticks * 256) / totalTicks : 256;
    ULONG easedFrac;
    LONG  newScrollY;

    easedFrac = (linFrac >= 256) ? 256 : s_easeTable[linFrac];

    newScrollY = anim->scrollStart + (anim->scrollDelta * (LONG)easedFrac) / 256;

    if (app && app->tootTimeline)
        SetGdAttrs(app->tootTimeline, TTIMELINE_ScrollY, (ULONG)newScrollY, TAG_DONE);
}

/* Actual "move to next toot" work, shared by both the user-facing
 * Action_TimelineNextToot below and Play mode's own repeating timer
 * (FS3EPlayModeAnim_Hook) -- deliberately NOT the same function: a
 * user-triggered Next Toot must cancel Play mode (see
 * Action_TimelineNextToot), but Play mode's own hook calling this same
 * scroll every interval must NOT cancel itself. */
static BOOL FS3ETimelineNextToot_Internal(struct App *ctx)
{
    LONG scrollNow = 0, delta = 0;

    if (!ctx || !ctx->tootTimeline) return FALSE;

    /* Metrics noted up front, at the scroll position the animation
     * starts from -- see this function's own description in the task
     * that introduced it: ask TootTimeline where it is now and how far
     * it needs to go, then drive the actual scrolling entirely from out
     * here, one SetAttrs per timer tick. */
    GetAttr(TTIMELINE_ScrollY, ctx->tootTimeline, (ULONG *)&scrollNow);
    GetAttr(TTIMELINE_NextTootScrollDelta, ctx->tootTimeline, (ULONG *)&delta);
    if (delta == 0) return TRUE; /* already at the end of content -- nothing to reveal */

    if (!ctx->settings.smoothAutoScroll) {
        /* Smooth auto scroll off: skip the 25Hz eased-animation timer
         * entirely and land directly on the next toot in a single
         * SetAttrs -- same target FS3ENextTootAnim_Hook's last frame
         * would have reached, just without the vblanks in between. */
        FS3ETimer_Stop(&s_nextTootAnim.timer);
        SetGdAttrs(ctx->tootTimeline, TTIMELINE_ScrollY, (ULONG)(scrollNow + delta), TAG_DONE);
        return TRUE;
    }

    s_nextTootAnim.scrollStart = scrollNow;
    s_nextTootAnim.scrollDelta = delta;

    /* divTick=2, totalTicks=one second's worth of real vblanks -- see
     * FS3ENextTootAnim_Hook's own comment for why totalTicks is in raw
     * vblank units (independent of divTick) while divTick alone controls
     * how often the hook actually runs during that second. Restarts
     * cleanly (FS3ETimer_Start's own contract) if Space is pressed again
     * before a previous animation finished, picking a fresh target from
     * wherever the scroll position currently is. */
    FS3ETimer_Start(&s_nextTootAnim.timer, FS3ENextTootAnim_Hook, 2, FS3ETimer_Frequency());
    return TRUE;
}

/* User-facing "Next toot" -- Space (autoscroll idle) or the menu item,
 * see fs3emenu.c/friendsh3ep.c. A deliberate manual Next Toot always
 * cancels Play mode first (most relevant when clicked from the MENU,
 * which -- unlike Space -- isn't itself gated on whether Play mode is
 * currently running): otherwise a manual move here would fight Play
 * mode's own next scheduled advance. See FS3ETimelineNextToot_Internal
 * above for the actual scroll logic, also used by Play mode's own timer
 * hook WITHOUT this cancellation (it must not stop itself). */
BOOL Action_TimelineNextToot(struct App *ctx)
{
    Action_TimelineAutoscrollStop(ctx,TRUE);
    return FS3ETimelineNextToot_Internal(ctx);
}

/* Play mode's own repeating timer -- see Action_TimelineAutoscrollPlay
 * below for how it's started (divTick = playTootTimeSec seconds' worth
 * of vblanks, totalTicks = 0 i.e. unbounded, so this fires once per
 * interval, forever, until FS3ETimer_Stop()'d). Calls the internal
 * next-toot helper directly, NOT the public Action_TimelineNextToot --
 * that would cancel Play mode via Action_TimelineAutoscrollStop on
 * every single advance, immediately undoing itself after one toot. */
static void FS3EPlayModeAnim_Hook(FS3ETimer *t, ULONG ticks)
{
    (void)t;
    (void)ticks;
    FS3ETimelineNextToot_Internal(app);
}

/* See this function's own doc comment in fs3eaction.h -- stops every
 * FS3ETimer-driven scroll animation/mode that exists: the Next-toot
 * smooth-scroll animation AND Play mode's own repeating timer, plus
 * resets timelineAutoscrollActive so Space's context-dependent dispatch
 * (friendsh3ep.c) correctly falls back to "Next toot" instead of
 * staying stuck offering "Stop autoscroll" for a mode that's no longer
 * actually running. Also syncs the title bar's PlayMode button (GID_
 * TITLEBAR_PLAYMODE) back to unselected -- this is the path keyboard/
 * wheel/drag-scroll (friendsh3ep.c) actually calls to cancel Play mode,
 * not Action_TimelineAutoscrollStop, so without this the button stayed
 * depressed even though playback had actually stopped (confirmed bug). */
void Action_TimelineStopScrollAnimation(void)
{
    FS3ETimer_Stop(&s_nextTootAnim.timer);
    FS3ETimer_Stop(&s_playModeTimer);
    if (app) {
        app->timelineAutoscrollActive = FALSE;
        if (app->titlebar_playModeBtn)
            SetGdAttrs(app->titlebar_playModeBtn, GA_Selected, FALSE, TAG_END);
    }
}

/* "Move to Top" -- an instant jump, not animated (unlike Next Toot):
 * TTIMELINE_ScrollToNewest already does exactly this (scrollY =
 * contentTopY, see its own doc comment in fs3etoottimeline.h), generic
 * over whatever the active channel's content actually is (toots,
 * search/account-row list, ...), so there's nothing to compute out here
 * -- just forward to it. That tag's doc comment says it's meant to be
 * sent "right after a channel's first page lands", but that's about
 * when it was originally introduced for, not a real constraint -- the
 * underlying operation is just an immediate, always-safe scrollY
 * assignment. Cancels any in-flight Next-toot animation first, same
 * "a deliberate manual jump wins" reasoning as the arrow-key/wheel/
 * drag-scroll cases in friendsh3ep.c. */
BOOL Action_TimelineTop(struct App *ctx)
{
    if (!ctx || !ctx->tootTimeline) return FALSE;

    Action_TimelineStopScrollAnimation();
    SetGdAttrs(ctx->tootTimeline, TTIMELINE_ScrollToNewest, TRUE, TAG_DONE);
    return TRUE;
}

/* Starts Play mode: an FS3ETimer that fires FS3EPlayModeAnim_Hook once
 * every app->settings.playTootTimeSec seconds (divTick = that many
 * vblanks, totalTicks = 0 i.e. never auto-stops -- see that hook's own
 * comment), each firing doing one Next-toot move. Restarts cleanly
 * (FS3ETimer_Start's own contract) if pressed again while already
 * playing, picking the interval back up from a fresh countdown. */
BOOL Action_TimelineAutoscrollPlay(struct App *ctx, int updateBt)
{
    ULONG secs;

    if (!ctx) return FALSE;

    secs = (ULONG)ctx->settings.playTootTimeSec;
    if (secs < 3) secs = 3; /* matches fs3esettings.h's own clamp, defensive */

    ctx->timelineAutoscrollActive = TRUE;
    FS3ETimer_Start(&s_playModeTimer, FS3EPlayModeAnim_Hook,
                     secs * FS3ETimer_Frequency(), 0);

    /* Keep the title bar's PlayMode button (GID_TITLEBAR_PLAYMODE) in sync
     * regardless of which of the 3 entry points (this function, Stop
     * below, or the button's own click) actually changed the state -- the
     * Space/P key paths in friendsh3ep.c would otherwise leave the button
     * showing stale GA_Selected. Harmless redundant SetGdAttrs when this
     * call came from the button's own click roundtrip. */
    if (updateBt && ctx->titlebar_playModeBtn)
        SetGdAttrs(ctx->titlebar_playModeBtn,BUTTON_PushButton,TRUE, GA_Selected, TRUE,  TAG_END);
    return TRUE;
}

BOOL Action_TimelineAutoscrollStop(struct App *ctx, int updateBt)
{

    if (ctx) ctx->timelineAutoscrollActive = FALSE;
    FS3ETimer_Stop(&s_playModeTimer);
    /* See Action_TimelineAutoscrollPlay's comment above. */
    if (ctx && ctx->titlebar_playModeBtn && updateBt)
        SetGdAttrs(ctx->titlebar_playModeBtn, GA_Selected, FALSE, TAG_END);

    return TRUE;
}

/* Asks TootTimeline itself to copy the "selected" toot's plain UTF-8
 * body to the Amiga clipboard -- see TTIMELINE_CopySelectedText's own
 * doc comment in TootTimeline/fs3etoottimeline.h for what "selected"
 * means (last mouse-down post, or the topmost visible one before any
 * click). Same "just SetAttrs and let the gadget do it" shape as
 * Action_TimelineTop above; TootTimeline owns Clipboard_WriteText() call
 * itself, there's nothing left for this function to do. */
BOOL Action_TimelineCopyText(struct App *ctx)
{
    if (!ctx || !ctx->tootTimeline) return FALSE;

    SetAttrs(ctx->tootTimeline, TTIMELINE_CopySelectedText, TRUE, TAG_DONE);
    return TRUE;
}

/* "Who Faved/Boosted that Toot" -- same "selected" toot as
 * Action_TimelineCopyText above, just read via TTIMELINE_SelectedPostId
 * (the status id) instead of TTIMELINE_CopySelectedText (the body text).
 * A no-op (FALSE) if nothing real is selected -- see that tag's own doc
 * comment for when that happens (empty timeline, or the selection is a
 * pseudo row with no real status). FS3EApp_ShowFavouritedBy/RebloggedBy
 * (fs3erequests.c) do the actual list-fetch-and-display, same
 * search-channel flow as the User menu's Followers/Following. */
BOOL Action_TimelineWhoFaved(struct App *ctx)
{
    ULONG postId = 0;

    if (!ctx || !ctx->tootTimeline) return FALSE;

    GetAttr(TTIMELINE_SelectedPostId, ctx->tootTimeline, &postId);
    if (!postId) return FALSE;

    FS3EApp_ShowFavouritedBy((const char *)postId);
    return TRUE;
}

BOOL Action_TimelineWhoBoosted(struct App *ctx)
{
    ULONG postId = 0;

    if (!ctx || !ctx->tootTimeline) return FALSE;

    GetAttr(TTIMELINE_SelectedPostId, ctx->tootTimeline, &postId);
    if (!postId) return FALSE;

    FS3EApp_ShowRebloggedBy((const char *)postId);
    return TRUE;
}

/* -------------------------------------------------------------------------
 * User menu actions -- act on whichever profile is open in the Search
 * view's FS3ESEARCH_USER_PROFILE sub-mode (ctx->searchProfileAcct/
 * searchProfileAccountId). A no-op (FALSE) when no profile is open --
 * there's no menu enable/disable wired to the current view yet, so these
 * guard themselves instead of relying on the item being greyed out.
 * -------------------------------------------------------------------------*/

/* Builds the canonical web profile URL from the acct string alone (same
 * local-vs-remote split FS3EApp_OpenProfile already does in reverse to
 * build a "user@server" handle, fs3erequests.c) -- a remote acct
 * ("user@remote.instance") already names its own home instance, a local
 * one (no '@') lives on ours. Mastodon's Account object also carries this
 * as a "url" field server-side, but that's not parsed into
 * FS3EMastodonAccount today; deriving it from the acct string needs no
 * new network plumbing. */
BOOL Action_UserCopyProfileURL(struct App *ctx)
{
    char url[300];
    const char *acct;
    const char *at;

    if (!ctx || !ctx->searchProfileAcct || !ctx->searchProfileAcct[0]) return FALSE;
    acct = ctx->searchProfileAcct;
    at = strchr(acct, '@');

    if (at) {
        snprintf(url, sizeof(url), "https://%s/@%.*s",
                 at + 1, (int)(at - acct), acct);
    } else {
        const char *domain = ctx->accountApiBaseUrl ? ctx->accountApiBaseUrl : "";
        if (strncmp(domain, "https://", 8) == 0) domain += 8;
        else if (strncmp(domain, "http://", 7) == 0) domain += 7;
        snprintf(url, sizeof(url), "https://%s/@%s", domain, acct);
    }

    return Clipboard_WriteText(url);
}

/* Force-follow/unforce-follow, unlike the profile header's own Follow/
 * Unfollow button (a single toggle that reads the current state before
 * deciding which way to flip): these are two separate, explicit menu
 * items, so each just asserts its own direction outright via the same
 * Action_ToggleFollow the button uses -- POSTing .../follow or .../unfollow
 * again when already in that state is a harmless no-op server-side. */
BOOL Action_UserFollow(struct App *ctx)
{
    if (!ctx || !ctx->searchProfileAccountId || !ctx->searchProfileAccountId[0]) return FALSE;
    return Action_ToggleFollow(ctx, ctx->searchProfileAccountId, FALSE);
}

BOOL Action_UserUnfollow(struct App *ctx)
{
    if (!ctx || !ctx->searchProfileAccountId || !ctx->searchProfileAccountId[0]) return FALSE;
    return Action_ToggleFollow(ctx, ctx->searchProfileAccountId, TRUE);
}

BOOL Action_UserBlock(struct App *ctx)
{
    if (!ctx || !ctx->searchProfileAccountId || !ctx->searchProfileAccountId[0]) return FALSE;
    return Action_ToggleBlock(ctx, ctx->searchProfileAccountId, FALSE);
}

BOOL Action_UserUnblock(struct App *ctx)
{
    if (!ctx || !ctx->searchProfileAccountId || !ctx->searchProfileAccountId[0]) return FALSE;
    return Action_ToggleBlock(ctx, ctx->searchProfileAccountId, TRUE);
}

/* Derives the domain of ctx->searchProfileAcct's home server -- same
 * local-vs-remote acct split Action_UserCopyProfileURL's own comment
 * documents. Returns FALSE (nothing written to outDomain) for a local
 * profile (acct has no '@') -- that domain IS the connected account's own
 * home server, and blocking your own server makes no sense, so
 * Action_UserBlockServer/UnblockServer treat this as "nothing to do"
 * rather than actually acting on it. */
static BOOL FS3EAction_ProfileServerDomain(struct App *ctx, char *outDomain, ULONG outSize)
{
    const char *acct;
    const char *at;

    if (!ctx || !ctx->searchProfileAcct || !ctx->searchProfileAcct[0]) return FALSE;
    acct = ctx->searchProfileAcct;
    at = strchr(acct, '@');
    if (!at || !at[1]) return FALSE;

    snprintf(outDomain, outSize, "%s", at + 1);
    return TRUE;
}

/* Force-block/unblock the open profile's OWN home server -- same "two
 * separate, explicit menu items, no current-state read" reasoning
 * Action_UserFollow/Unfollow's own comment documents, just for
 * FS3ENETQ_DOMAIN_BLOCK_TOGGLE (the same request TTL_HOT_BLOCK_SERVER on
 * the instance header uses) instead of FS3ENETQ_FOLLOW. apiBaseUrl is
 * always the CONNECTED account's own server (domain_blocks belongs to
 * your account, not the target's), only the domain itself names the other
 * server. */
static BOOL Action_UserToggleBlockServer(struct App *ctx, BOOL block)
{
    char domain[256];
    FS3ENetDomainBlockToggleReq *req;

    if (!ctx) return FALSE;
    if (!ctx->accountAccessToken || !ctx->accountAccessToken[0]) return FALSE;
    if (!ctx->accountApiBaseUrl) return FALSE;
    if (!FS3EAction_ProfileServerDomain(ctx, domain, sizeof(domain))) return FALSE;

    req = FS3ENetDomainBlockToggleReq_Alloc(ctx->accountApiBaseUrl, ctx->accountAccessToken,
                                            domain, block);
    if (!req) return FALSE;

    if (!FS3EApp_NetSend(FS3ENETQ_DOMAIN_BLOCK_TOGGLE, req, sizeof(*req))) {
        FreeVec(req);
        return FALSE;
    }
    return TRUE;
}

BOOL Action_UserBlockServer(struct App *ctx)
{
    return Action_UserToggleBlockServer(ctx, TRUE);
}

BOOL Action_UserUnblockServer(struct App *ctx)
{
    return Action_UserToggleBlockServer(ctx, FALSE);
}

/* -------------------------------------------------------------------------
 * Settings menu actions
 * -------------------------------------------------------------------------*/

BOOL Action_SettingsTheme(struct App *ctx)
{
    if (!ctx) return FALSE;
    FS3EThemeView_Open(&ctx->themeView);
    return TRUE;
}

BOOL Action_SettingsGeneral(struct App *ctx)
{
    if (!ctx) return FALSE;
    FS3ESettingsView_Open(&ctx->settingsView);
    return TRUE;
}

BOOL Action_NetworkView(struct App *ctx)
{
    if (!ctx) return FALSE;
    FS3ENetworkView_Open(&ctx->networkView);
    return TRUE;
}

BOOL Action_FontSizeMinus(struct App *ctx)
{
    if (!ctx) return FALSE;

    if (ctx->settings.fontPointSize > FONTSIZE_MIN)
        ctx->settings.fontPointSize -= FONTSIZE_STEP;

    FS3EApp_ApplyFontSettings();
    return TRUE;
}

BOOL Action_FontSizePlus(struct App *ctx)
{
    if (!ctx) return FALSE;

    if (ctx->settings.fontPointSize < FONTSIZE_MAX)
        ctx->settings.fontPointSize += FONTSIZE_STEP;

    FS3EApp_ApplyFontSettings();
    return TRUE;
}

/* -------------------------------------------------------------------------
 * Toot actions
 * -------------------------------------------------------------------------*/

BOOL Action_ToggleFavorite(struct App *ctx, const char *postId, BOOL currentlyFavourited)
{
    FS3ENetFavouriteReq *req;

    if (!ctx || !postId || !postId[0]) return FALSE;
    if (!ctx->accountAccessToken || !ctx->accountAccessToken[0]) return FALSE;

    req = FS3ENetFavouriteReq_Alloc(ctx->accountApiBaseUrl, ctx->accountAccessToken,
                                    postId, !currentlyFavourited);
    if (!req) return FALSE;

    if (!FS3EApp_NetSend(FS3ENETQ_FAVORITE, req, sizeof(*req))) {
        FreeVec(req);
        return FALSE;
    }
    return TRUE;
}

BOOL Action_ToggleReblog(struct App *ctx, const char *postId, BOOL currentlyReblogged)
{
    FS3ENetReblogReq *req;

    if (!ctx || !postId || !postId[0]) return FALSE;
    if (!ctx->accountAccessToken || !ctx->accountAccessToken[0]) return FALSE;

    req = FS3ENetReblogReq_Alloc(ctx->accountApiBaseUrl, ctx->accountAccessToken,
                                 postId, !currentlyReblogged);
    if (!req) return FALSE;

    if (!FS3EApp_NetSend(FS3ENETQ_REBLOG, req, sizeof(*req))) {
        FreeVec(req);
        return FALSE;
    }
    return TRUE;
}

BOOL Action_ToggleBookmark(struct App *ctx, const char *postId, BOOL currentlyBookmarked)
{
    FS3ENetBookmarkReq *req;
    char cacheDir[400];

    if (!ctx || !postId || !postId[0]) return FALSE;
    if (!ctx->accountAccessToken || !ctx->accountAccessToken[0]) return FALSE;

    /* "" (caching disabled for this call) rather than failing the toggle
     * outright if the cache dir can't be built -- see FS3ENetBookmarkReq's
     * own doc comment on fs3ebk_CacheDir. */
    if (!FS3EApp_BookmarksCacheDir(cacheDir, sizeof(cacheDir))) cacheDir[0] = '\0';

    req = FS3ENetBookmarkReq_Alloc(ctx->accountApiBaseUrl, ctx->accountAccessToken,
                                   postId, !currentlyBookmarked, cacheDir);
    if (!req) return FALSE;

    if (!FS3EApp_NetSend(FS3ENETQ_BOOKMARK, req, sizeof(*req))) {
        FreeVec(req);
        return FALSE;
    }
    return TRUE;
}

BOOL Action_ToggleFollow(struct App *ctx, const char *accountId, BOOL currentlyFollowing)
{
    FS3ENetFollowReq *req;

    if (!ctx || !accountId || !accountId[0]) return FALSE;
    if (!ctx->accountAccessToken || !ctx->accountAccessToken[0]) return FALSE;

    req = FS3ENetFollowReq_Alloc(ctx->accountApiBaseUrl, ctx->accountAccessToken,
                                 accountId, !currentlyFollowing);
    if (!req) return FALSE;

    if (!FS3EApp_NetSend(FS3ENETQ_FOLLOW, req, sizeof(*req))) {
        FreeVec(req);
        return FALSE;
    }
    return TRUE;
}

/* -------------------------------------------------------------------------
 * "Unicode Tricks" menu actions (fs3etootview.c) -- transform
 * app->tootView.bodyEditor's current selection in place. Shared worker:
 * read the selection (UTED_GetSelectedText), run it through one of
 * fs3eunicodetricks.h's transforms, then UTED_InsertText the result back.
 * UTED_InsertText deletes any active selection before inserting (see
 * unitexteditor.h), so this both replaces the old text and leaves the
 * cursor right after the transformed copy -- the same place it would land
 * after typing over a selection normally.
 * -------------------------------------------------------------------------*/

typedef char *(*FS3EUnicodeTrickFunc)(const char *utf8In);

static BOOL FS3ETootUnicodeTrick_Apply(struct App *ctx, FS3EUnicodeTrickFunc trick)
{
    FS3ETootView *tv;
    const char *selected = NULL;
    char *transformed;

    if (!ctx) return FALSE;
    tv = &ctx->tootView;
    if (!tv->bodyEditor) return FALSE;

    GetAttr(UTED_GetSelectedText, tv->bodyEditor, (ULONG *)&selected);
    if (!selected || !selected[0]) {
        if (selected) FreeVec((APTR)selected);
        return FALSE; /* nothing selected -- no-op */
    }

    transformed = trick(selected);
    FreeVec((APTR)selected);
    if (!transformed) return FALSE;

    if (tv->window)
        SetGadgetAttrs((struct Gadget *)tv->bodyEditor, tv->window, NULL,
                       UTED_InsertText, (ULONG)transformed, TAG_DONE);
    else
        SetAttrs(tv->bodyEditor, UTED_InsertText, (ULONG)transformed, TAG_DONE);

    FreeVec(transformed);

    FS3ETootView_UpdateCharCount(tv);
    /* tv->reactivateEditor itself is set by the FS3ETMENU_UNICODE_* case in
     * FS3ETootView_HandleInput right after this call returns, same
     * "reactvalue" debounce its Undo/Redo/Cut/Copy/Paste cases already use
     * -- a menu pick steals BOOPSI activation from bodyEditor, so it needs
     * a couple of WM_HANDLEINPUT rounds re-activated before it reliably
     * takes keyboard input again. */
    return TRUE;
}

BOOL Action_TootUnicodeBold(struct App *ctx)
{
    return FS3ETootUnicodeTrick_Apply(ctx, FS3EUnicodeTricks_Bold);
}

BOOL Action_TootUnicodeBoldSansSerif(struct App *ctx)
{
    return FS3ETootUnicodeTrick_Apply(ctx, FS3EUnicodeTricks_BoldSansSerif);
}

BOOL Action_TootUnicodeCourrier(struct App *ctx)
{
    return FS3ETootUnicodeTrick_Apply(ctx, FS3EUnicodeTricks_Monospace);
}

BOOL Action_TootUnicodeItalic(struct App *ctx)
{
    return FS3ETootUnicodeTrick_Apply(ctx, FS3EUnicodeTricks_Italic);
}

BOOL Action_TootUnicodeReverse(struct App *ctx)
{
    return FS3ETootUnicodeTrick_Apply(ctx, FS3EUnicodeTricks_UpsideDown);
}

BOOL Action_ToggleBlock(struct App *ctx, const char *accountId, BOOL currentlyBlocked)
{
    if (!ctx || !accountId || !accountId[0]) return FALSE;
    if (!ctx->accountAccessToken || !ctx->accountAccessToken[0]) return FALSE;

    if (currentlyBlocked) {
        FS3ENetUnblockReq *req = FS3ENetUnblockReq_Alloc(ctx->accountApiBaseUrl,
                                                          ctx->accountAccessToken, accountId);
        if (!req) return FALSE;
        if (!FS3EApp_NetSend(FS3ENETQ_UNBLOCK, req, sizeof(*req))) {
            FreeVec(req);
            return FALSE;
        }
    } else {
        FS3ENetBlockReq *req = FS3ENetBlockReq_Alloc(ctx->accountApiBaseUrl,
                                                      ctx->accountAccessToken, accountId);
        if (!req) return FALSE;
        if (!FS3EApp_NetSend(FS3ENETQ_BLOCK, req, sizeof(*req))) {
            FreeVec(req);
            return FALSE;
        }
    }
    return TRUE;
}
