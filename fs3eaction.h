#ifndef FS3EACTION_H
#define FS3EACTION_H

/*
 * fs3eaction.h - Table-driven action dispatch for FriendSh3ep.
 *
 * Actions are triggered by menu picks (FS3EMenu_ToActionID → FS3EAction_Execute)
 * or directly from button handlers.
 *
 * Two separate enums are used and must be kept independent:
 *   MSG_*        in fs3elocale.h  – locale string IDs
 *   FS3EActionID here             – action IDs
 *
 * The menu encodes both with ACTION_UD (defined in fs3emenu.c):
 *   nm_UserData = ACTION_UD(FS3EActionID) | MSG_label_id
 */

#include <exec/types.h>

struct App; /* forward decl */

typedef BOOL (*FS3EActionFunc)(struct App *app);

typedef struct {
    FS3EActionFunc  func;
    ULONG           nameStringID; /* MSG_* locale id for the action's name */
    const char     *name;         /* cached localized name (set by FS3EAction_Init) */
} FS3EAction;

/* Action IDs — one per user-triggerable operation */
typedef enum {
    /* FriendSh3ep menu */
    FS3EACTION_ACCOUNTS = 0,
    FS3EACTION_NEW_TOOT,
    FS3EACTION_NEW_POLL,
    FS3EACTION_SHOW_BLOCKED_USERS,
    FS3EACTION_SHOW_BLOCKED_SERVERS,
    FS3EACTION_ABOUT,
    FS3EACTION_QUIT,

    /* View menu */
    FS3EACTION_VIEW_USER,
    FS3EACTION_VIEW_HOME,
    FS3EACTION_VIEW_LOCAL,
    FS3EACTION_VIEW_FEDERATED,

    FS3EACTION_VIEW_SEARCH,
    FS3EACTION_VIEW_NOTIF,
    FS3EACTION_VIEW_BOOKMARKS,
    FS3EACTION_VIEW_NEWS,

    FS3EACTION_VIEW_REFRESH,
    FS3EACTION_VIEW_ABOUT_SERVER,

    /* Timeline menu -- see fs3elocale.h's MSG_MENU_TIMELINE comment for
     * the Space/AUTOSCROLL_STOP-vs-NEXT_TOOT key-sharing note. */
    FS3EACTION_TIMELINE_NEXT_TOOT,
    FS3EACTION_TIMELINE_TOP,
    FS3EACTION_TIMELINE_AUTOSCROLL_PLAY,
    FS3EACTION_TIMELINE_AUTOSCROLL_STOP,
    FS3EACTION_TIMELINE_BACK,
    FS3EACTION_TIMELINE_COPY_TEXT,
    FS3EACTION_TIMELINE_WHO_FAVED,
    FS3EACTION_TIMELINE_WHO_BOOSTED,

    /* User menu -- acts on whichever profile is open in the Search
     * view's FS3ESEARCH_USER_PROFILE sub-mode. */
    FS3EACTION_USER_COPY_URL,
    FS3EACTION_USER_FOLLOW,
    FS3EACTION_USER_UNFOLLOW,
    FS3EACTION_USER_BLOCK,
    FS3EACTION_USER_UNBLOCK,
    FS3EACTION_USER_BLOCK_SERVER,
    FS3EACTION_USER_UNBLOCK_SERVER,

    /* Settings menu */
    FS3EACTION_SETTINGS_THEME,
    FS3EACTION_SETTINGS_GENERAL,
    FS3EACTION_NETWORK_VIEW,
    FS3EACTION_SETTINGS_FONTSIZEM,
    FS3EACTION_SETTINGS_FONTSIZEP,

    /* Toot compose window -- "Unicode Tricks" menu (fs3etootview.c). Each
     * replaces app->tootView.bodyEditor's current selection with a
     * transformed copy (see fs3eunicodetricks.h); a no-op (FALSE) when
     * nothing is selected. Unlike the window's own Cut/Copy/Paste/Undo/
     * Redo/Clear (handled inline in FS3ETootView_HandleInput, see that
     * function's own comment on why -- purely local, never triggered from
     * anywhere else), these fit FS3EActionFunc's plain (struct App *ctx)
     * shape as-is, so they're dispatched through this table like any other
     * action instead of duplicating that inline switch. */
    FS3EACTION_TOOT_UNICODE_BOLD,
    FS3EACTION_TOOT_UNICODE_BOLD_SANS, /* "bold 2" -- FS3EUnicodeTricks_BoldSansSerif */
    FS3EACTION_TOOT_UNICODE_COURRIER,
    FS3EACTION_TOOT_UNICODE_ITALIC,
    FS3EACTION_TOOT_UNICODE_REVERSE,

    /* Must be last */
    FS3EACTION_COUNT
} FS3EActionID;

/* Cache localized action names. Call once after FS3ELocale_Init(). */
void        FS3EAction_Init(void);

/* Look up an action by ID. Returns NULL if out of range. */
FS3EAction *FS3EAction_Get(ULONG actionID);

/* Dispatch: run action actionID with ctx. Returns FALSE if invalid. */
BOOL        FS3EAction_Execute(ULONG actionID, struct App *ctx);

/* Individual action function declarations */
BOOL Action_Accounts(struct App *ctx);
BOOL Action_NewToot(struct App *ctx);
/* Opens the toot window pre-configured in poll mode (FS3ETOOT_KIND_POLL --
 * see FS3ETootView_SetComposeContext), same "reconfigure then open" shape
 * as Action_NewToot. */
BOOL Action_NewPoll(struct App *ctx);
/* Opens the connected account's own GET /api/v1/blocks list (blocked
 * users) / GET /api/v1/domain_blocks list (blocked servers) in the Search
 * channel -- see FS3EApp_ShowBlockedUsers/ShowBlockedServers. */
BOOL Action_ShowBlockedUsers(struct App *ctx);
BOOL Action_ShowBlockedServers(struct App *ctx);
BOOL Action_About(struct App *ctx);
BOOL Action_Quit(struct App *ctx);

BOOL Action_ViewUser(struct App *ctx);
BOOL Action_ViewHome(struct App *ctx);
BOOL Action_ViewLocal(struct App *ctx);
BOOL Action_ViewFederated(struct App *ctx);
BOOL Action_ViewSearch(struct App *ctx);
BOOL Action_ViewNotif(struct App *ctx);
BOOL Action_ViewBookmark(struct App *ctx);
BOOL Action_ViewNews(struct App *ctx);
BOOL Action_Refresh(struct App *ctx);
/* Back in the page history: same as the title bar back button and the
 * Delete key -- FS3EApp_HistoryBack(), no-op without history. */
BOOL Action_TimelineBack(struct App *ctx);

/* "About This Server" -- looks up the connected account's own instance the
 * same way FS3EApp_SearchInstance does for a typed domain (rich info
 * header in the Search channel: char/media/poll limits, translation
 * support, registrations, rules, ...). No-op if not logged into any
 * server (app->accountApiBaseUrl unset). */
BOOL Action_ViewAboutServer(struct App *ctx);

/* Timeline menu -- see FS3EACTION_TIMELINE_* in the enum above.
 * NEXT_TOOT is implemented (an FS3ETimer-driven animated scroll, see
 * Action_TimelineNextToot's own comment in fs3eaction.c). TOP is
 * implemented too (an instant TTIMELINE_ScrollToNewest jump, see
 * Action_TimelineTop). AUTOSCROLL_PLAY/STOP ("Play mode") are
 * implemented too (a second, independent repeating FS3ETimer that fires
 * one Next-toot move every settings.playTootTimeSec seconds, see
 * FS3EPlayModeAnim_Hook in fs3eaction.c). COPY_TEXT is implemented too --
 * copies the "selected" toot's plain text to the Amiga clipboard, see
 * TTIMELINE_CopySelectedText's doc comment in
 * TootTimeline/fs3etoottimeline.h for what "selected" means (there's no
 * real multi-toot selection concept, just "last clicked, or topmost
 * visible before any click"). Menu entries + key wiring are in place for
 * all five either way -- TOP/COPY_TEXT (U/C) are real
 * Amiga+Key CommKeys (see fs3emenu.c), reaching here via the normal
 * WMHI_MENUPICK path; NEXT_TOOT/AUTOSCROLL_* (Space/P) are plain
 * keypresses instead, wired directly in friendsh3ep.c's WMHI_RAWKEY
 * (Space can't be a sensible CommKey, P already belongs to
 * Settings->General). */
BOOL Action_TimelineNextToot(struct App *ctx);
BOOL Action_TimelineTop(struct App *ctx);
BOOL Action_TimelineAutoscrollPlay(struct App *ctx, int updateBt);
BOOL Action_TimelineAutoscrollStop(struct App *ctx, int updateBt);
BOOL Action_TimelineCopyText(struct App *ctx);

/* "Who Faved/Boosted that Toot" -- same "selected" toot COPY_TEXT above
 * uses, read via TTIMELINE_SelectedPostId (the status id) instead of
 * TTIMELINE_CopySelectedText (the body text). Opens the Search channel
 * with a flat account-row list (GET /api/v1/statuses/:id/favourited_by or
 * .../reblogged_by), same shape as the User menu's Followers/Following --
 * see FS3EApp_ShowFavouritedBy/RebloggedBy in fs3erequests.h. */
BOOL Action_TimelineWhoFaved(struct App *ctx);
BOOL Action_TimelineWhoBoosted(struct App *ctx);

/* Stops whichever FS3ETimer-driven scroll animation is currently running
 * (today: just "Next toot"'s, see s_nextTootAnim in fs3eaction.c; meant
 * to also cover the future continuous autoscroll timer once
 * Action_TimelineAutoscrollPlay is implemented, so callers of this
 * function never need to know which animation(s) exist). A harmless
 * no-op if nothing is currently animating. Call whenever the user
 * manually scrolls by some OTHER means, so a still-running animation
 * doesn't fight the user's own input -- see its call sites in
 * friendsh3ep.c (Up/Down arrow keys, and TootTimeline's own
 * TTIMELINE_ScrollStarted notification for its internal mouse-drag
 * scroll). Not itself an FS3EActionFunc/menu entry. */
void Action_TimelineStopScrollAnimation(void);

/* User menu -- see FS3EACTION_USER_* in the enum above, all acting on
 * whichever account is open as ctx->searchProfileAcct/AccountId (the User
 * menu is only enabled while that's true, see friendsh3ep.c's
 * userMenuEnabled). Follow/Unfollow/Block/Unblock (user and server) are
 * "force" entries, not toggles -- each just asserts its own direction
 * outright via Action_ToggleFollow/Action_ToggleBlock, same reasoning
 * Action_UserFollow's own comment documents (re-asserting an already-
 * current state is a harmless server-side no-op). Block/Unblock server act
 * on the open profile's OWN home server (derived from its acct's "@domain"
 * suffix), not the connected account's -- a no-op for a local profile (no
 * '@'), since that domain IS the connected account's own home server and
 * blocking it makes no sense. */
BOOL Action_UserCopyProfileURL(struct App *ctx);
BOOL Action_UserFollow(struct App *ctx);
BOOL Action_UserUnfollow(struct App *ctx);
BOOL Action_UserBlock(struct App *ctx);
BOOL Action_UserUnblock(struct App *ctx);
BOOL Action_UserBlockServer(struct App *ctx);
BOOL Action_UserUnblockServer(struct App *ctx);

BOOL Action_SettingsTheme(struct App *ctx);
BOOL Action_SettingsGeneral(struct App *ctx);
BOOL Action_NetworkView(struct App *ctx);
BOOL Action_FontSizeMinus(struct App *ctx);
BOOL Action_FontSizePlus(struct App *ctx);

/* "Unicode Tricks" menu (fs3etootview.c) -- see FS3EACTION_TOOT_UNICODE_*
 * above. Replaces app->tootView.bodyEditor's current selection with a
 * bold/monospace/upside-down look-alike copy (fs3eunicodetricks.h).
 * Returns FALSE (no-op) if the toot window isn't open or nothing is
 * currently selected. */
BOOL Action_TootUnicodeBold(struct App *ctx);
BOOL Action_TootUnicodeBoldSansSerif(struct App *ctx);
BOOL Action_TootUnicodeCourrier(struct App *ctx);
BOOL Action_TootUnicodeItalic(struct App *ctx);
BOOL Action_TootUnicodeReverse(struct App *ctx);

/* -------------------------------------------------------------------------
 * Toot actions -- one specific toot is always involved, so these take
 * extra parameters and don't fit FS3EActionFunc/s_actions[]. Called
 * directly from wherever the target toot is already known: today that's
 * TootTimeline's TTL_HOT_FAVORITE click (friendsh3ep.c); once a "This
 * Toot" context menu exists (see todo.txt) it calls the very same
 * function for its Fave entry, so the two can never drift apart.
 * -------------------------------------------------------------------------*/

/* Toggles favourite state on postId (POSTs .../favourite if
 * !currentlyFavourited, else .../unfavourite) and sends the request to the
 * network process. Returns FALSE immediately on a local problem (no
 * account, alloc failure, send failure); the actual server-side result
 * arrives later as an FS3ENETQ_FAVORITE reply, handled in friendsh3ep.c by
 * updating TootTimeline via TTIMELINE_UpdatePost. */
BOOL Action_ToggleFavorite(struct App *ctx, const char *postId, BOOL currentlyFavourited);

/* Same shape as Action_ToggleFavorite: toggles reblog (boost) state on
 * postId (POSTs .../reblog if !currentlyReblogged, else .../unreblog) and
 * sends the request to the network process. Returns FALSE immediately on a
 * local problem (no account, alloc failure, send failure); the actual
 * server-side result arrives later as an FS3ENETQ_REBLOG reply, handled in
 * fs3erequests.c by updating TootTimeline via TTIMELINE_UpdatePost. */
BOOL Action_ToggleReblog(struct App *ctx, const char *postId, BOOL currentlyReblogged);

/* Same shape as Action_ToggleFavorite: toggles bookmark state on postId
 * (POSTs .../bookmark if !currentlyBookmarked, else .../unbookmark) and
 * sends the request to the network process. Returns FALSE immediately on a
 * local problem (no account, alloc failure, send failure); the actual
 * server-side result arrives later as an FS3ENETQ_BOOKMARK reply, handled
 * in fs3erequests.c by updating TootTimeline via TTIMELINE_UpdatePost. */
BOOL Action_ToggleBookmark(struct App *ctx, const char *postId, BOOL currentlyBookmarked);

/* Same shape as Action_ToggleFavorite, one specific account instead of one
 * specific toot: toggles follow state on accountId (POSTs .../follow if
 * !currentlyFollowing, else .../unfollow). The server-side result arrives
 * later as an FS3ENETQ_FOLLOW reply, handled in friendsh3ep.c by updating
 * TootTimeline's profile header via TTIMELINE_UpdateProfileFollow. Called
 * from TootTimeline's TTL_HOT_FOLLOW click today; a future "User" context
 * menu (see todo.txt) would call the same function for its Follow entry. */
BOOL Action_ToggleFollow(struct App *ctx, const char *accountId, BOOL currentlyFollowing);

/* Same shape as Action_ToggleFollow: toggles block state on accountId
 * (POSTs .../block if !currentlyBlocked, else .../unblock). The server-side
 * result arrives later as an FS3ENETQ_BLOCK/UNBLOCK reply, handled in
 * fs3erequests.c by updating TootTimeline's profile header via
 * TTIMELINE_UpdateProfileBlocked (and, for a block, also
 * TTIMELINE_UpdateProfileFollow -- see FS3EMastodon_Block's own comment on
 * why). Called from TootTimeline's TTL_HOT_UNBLOCK click and the User
 * menu's Block/Unblock entries alike. */
BOOL Action_ToggleBlock(struct App *ctx, const char *accountId, BOOL currentlyBlocked);

#endif /* FS3EACTION_H */
