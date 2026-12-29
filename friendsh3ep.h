#ifndef FRIENDSH3EP_H
#define FRIENDSH3EP_H

/*
 * FriendSh3ep - main application header: struct App and global state.
 *
 * Scope (see friendsh3ep.c's own file header for the fuller rationale):
 * this header exists to expose struct App/FS3EAccount/the enums and to let
 * other files reach app-wide state -- it is not the place to declare a new
 * subsystem's functions. A subsystem split out of friendsh3ep.c (requests,
 * accounts, ...) gets its own <name>.h instead.
 *
 * See ARCHITECTURE.md for the overall design.
 */

#include <exec/types.h>
#include <exec/ports.h>
#include <intuition/classusr.h>
#include <libraries/utf8rastport.h>

#include "fs3eboopsimainwindow.h"
#include "fs3eloginview.h"
#include "fs3etootview.h"
#include "fs3ethemeview.h"
#include "fs3esettingsview.h"
#include "fs3enetworkview.h"
#include "fs3eemojibox.h"
#include "fs3emediaview.h"
#include "fs3estyle.h"
#include "fs3emenu.h"
#include "fs3esettings.h"
#include "avatarimages.h"

#define FRIENDSH3EP_VERSION "1.2"

/* Login two-phase OAuth state machine */
typedef enum {
    FS3ELOGIN_IDLE = 0,
    FS3ELOGIN_WAITING_START,   /* LOGIN_START sent, awaiting async reply */
    FS3ELOGIN_WAITING_CODE,    /* authorize URL shown; waiting for code paste */
    FS3ELOGIN_WAITING_FINISH,  /* LOGIN_FINISH sent, awaiting async reply */
    FS3ELOGIN_DONE
} FS3ELoginPhase;

typedef enum {
    VIEWMODE_User    = 0,
    VIEWMODE_Home,
    VIEWMODE_Local,
    VIEWMODE_Fed,
    VIEWMODE_Search,
    VIEWMODE_Notifs,
    VIEWMODE_Bookmarks,
    VIEWMODE_News,
    VIEWMODE_NumberOf
} fs3eViewMode;

/* What the Search channel (VIEWMODE_Search) is currently showing --
 * TootTimeline itself only knows "does this channel have a profile
 * header" (see TTLChannel.headerPost); this is the app-level policy of
 * *why*, driving which requests to fire when Search is (re-)entered. */
typedef enum {
    FS3ESEARCH_NONE = 0,
    FS3ESEARCH_USER_PROFILE,
    FS3ESEARCH_DISCUSSION, /* see FS3EApp_OpenDiscussion(), searchDiscussionStatusId */
    FS3ESEARCH_WORD,       /* see FS3EApp_SearchWord(); word/hashtag search, both
                             * go through the same FS3ENET_TLSHAPE_SEARCH_STATUSES
                             * request -- flat status list, no profile header,
                             * same as FS3ESEARCH_DISCUSSION */
    FS3ESEARCH_ACCOUNT,    /* see FS3EApp_SearchAccount(); fuzzy account search --
                             * flat list of TTLAccountRow_Class rows, no profile header */
    FS3ESEARCH_FOLLOWERS,  /* see FS3EApp_ShowFollowers(); searchProfileAccountId's
                             * followers, same flat account-row list */
    FS3ESEARCH_FOLLOWING,  /* see FS3EApp_ShowFollowing(); same, but following */
    FS3ESEARCH_INSTANCE,   /* see FS3EApp_SearchInstance(); "tell me about this
                             * server" lookup -- a pinned TTLInstanceHeaderSetup
                             * header (TTIMELINE_ShowInstanceInfo), no post list
                             * below it, same "no toots to page" reasoning as
                             * FS3ESEARCH_DISCUSSION has none either (that one
                             * DOES have a post list though; this one has none
                             * at all) */
    FS3ESEARCH_BLOCKED_USERS,   /* see FS3EApp_ShowBlockedUsers() -- the connected
                             * account's own GET /api/v1/blocks, same flat
                             * account-row list as FOLLOWERS/FOLLOWING above,
                             * no profile header (there's no single "whose
                             * list" to name -- it's always your own), pinned
                             * "Blocked users" title row instead of "Followers
                             * for @user". Menu-triggered (FriendSh3ep menu),
                             * not a profile-header button. */
    FS3ESEARCH_BLOCKED_SERVERS, /* see FS3EApp_ShowBlockedServers() -- the connected
                             * account's own GET /api/v1/domain_blocks, a flat
                             * list of TTLDomainRow_Class rows (plain domain
                             * strings, not accounts) instead. Same menu-
                             * triggered, no-profile-header shape as
                             * FS3ESEARCH_BLOCKED_USERS above. */
    FS3ESEARCH_FAVOURITED_BY, /* see FS3EApp_ShowFavouritedBy() -- who
                             * favourited the "selected" toot (Timeline menu's
                             * "Who Faved that Toot", see
                             * TTIMELINE_SelectedPostId), same flat account-row
                             * list as FOLLOWERS/FOLLOWING/BLOCKED_USERS, no
                             * profile header, pinned "Favourited by" title
                             * (there's no single @user to name -- this is
                             * about a TOOT, not a profile). */
    FS3ESEARCH_REBLOGGED_BY   /* see FS3EApp_ShowRebloggedBy() -- same, but who
                             * boosted it ("Who Boosted that Toot"), pinned
                             * "Boosted by" title. */
} FS3ESearchMode;

/* searchWordTypeChooser's three entries (CHOOSER_Active), read by
 * StartSearchFromLine() to decide whether Return dispatches a word search,
 * an account search, or a server lookup. */
typedef enum {
    FS3ESEARCHTYPE_WORD = 0,
    FS3ESEARCHTYPE_PEOPLE,
    FS3ESEARCHTYPE_SERVER
} FS3ESearchTypeChoice;

/* One page of the global Back-navigation history (see App.history/
 * historyDepth and FS3EApp_HistoryBack() in fs3erequests.c): whichever
 * view mode was shown, the scroll position it was left at, and -- for
 * VIEWMODE_Search, which hosts many different "pages" (profile,
 * discussion, word/people search, server info, followers lists...) --
 * the parameters needed to rebuild that page. Search-only fields are
 * left NULL/0 for every other view mode, and only the ones `searchMode`
 * needs are filled. */
typedef struct {
    ULONG  viewMode;           /* enum fs3eViewMode */
    ULONG  searchMode;         /* FS3ESearchMode, VIEWMODE_Search only */
    char  *profileAcct;        /* NetStrDup copies, or NULL */
    char  *profileAccountId;
    char  *statusId;           /* DISCUSSION / FAVOURITED_BY / REBLOGGED_BY */
    char  *queryText;          /* WORD/ACCOUNT/INSTANCE */
    ULONG  queryChooser;       /* FS3ESearchTypeChoice, WORD/ACCOUNT/INSTANCE */
    LONG   scrollY;            /* TTIMELINE_ScrollY at the moment of leaving */
    UBYTE  discussionUp;       /* DISCUSSION: opened with ancestors */
    UBYTE  pad[3];
} FS3EHistoryEntry;

#define FS3E_HISTORY_MAX 8

/* Max number of accounts kept in App.accounts[] / persisted to
 * accounts.dat (see FS3EApp_SwitchAccount and fs3eloginview.c's
 * acclistGroup). Was 8 (a personal multi-instance/multi-account budget);
 * raised once anonymous connections (see FS3EACCOUNT_ANON_ACCT in
 * fs3eaccounts.h) turned this same list into a "servers I like to browse"
 * list too, not just real logins -- each FS3EAccount is just 6 small
 * AllocVec'd pointers, and the one fixed-size array sized off this
 * (FS3ELoginAccountRow rows[FS3E_MAX_ACCOUNTS], a stack-local in
 * FS3EApp_RefreshLoginAccountsList) is trivially small even at this size. */
#define FS3E_MAX_ACCOUNTS 128

/* One known/logged account -- same shape as the App.accountXXX fields
 * below, which always mirror accounts[N] for whichever one is currently
 * active. All fields NetStrDup'd (AllocVec'd), NULL when unset. */
typedef struct FS3EAccount {
    char *apiBaseUrl;
    char *accessToken;
    char *displayName;
    char *acct;
    char *avatarURL;
    char *accountId;

    /* Id of the newest notification this account has ever been marked
     * caught-up-to (stamped when the user switches INTO VIEWMODE_Notifs
     * while app->notifHasUnseen was set -- see fs3e_setViewMode). NULL =
     * never visited/never polled yet. Read as an optional trailing field
     * (older account.dat entries won't have it, see FS3EApp_LoadAccount)
     * so no accounts.dat format bump was needed for this. Mirrored into
     * app->accountLastSeenNotifId for the active account, same convention
     * as every other field here -- see FS3EApp_SetAccount. */
    char *lastSeenNotifId;

    /* OAuth renewal credentials -- see App.accountRefreshToken. NULL/0
     * for anonymous accounts, accounts saved before this existed, and
     * servers whose tokens never expire (real Mastodon). */
    char *clientId;
    char *clientSecret;
    char *refreshToken;
    ULONG tokenExpiresAt;
} FS3EAccount;

/* Application struct: holds every persistent BOOPSI object and IPC handle. */
struct App {
    Object *window_obj;        /* window.class object (persistent) */
    struct MsgPort *app_port;  /* needed to keep receiving messages while iconified */

    FS3EMainWindow mainwindow;
    FS3EMenu       menu;
    FS3ESettings   settings;

    /* Root vertical layout (Part A + B + C) */
    Object *mainlayout;

    /* Alternate window position for the altpos button.
     * Swapped with the current position on each button press via ChangeWindowBox.
     * altWinWidth == 0 means not yet set (first press only saves, doesn't move). */
    LONG altWinLeft, altWinTop, altWinWidth, altWinHeight;

    /* Part A: title bar (TitleBarLayoutClass).
     * Children owned by titleBarLayout and disposed with it. */
    Object *titleBarLayout;
    Object *titlebar_closeBtn;       /* GID_TITLEBAR_CLOSE   */
    Object *titlebar_iconifyBtn;     /* GID_TITLEBAR_ICONIFY */
    Object *titlebar_altposBtn;      /* GID_TITLEBAR_ALTPOS  */
    Object *titlebar_depthBtn;       /* GID_TITLEBAR_DEPTH   */
    /* Row-2 user icon (GID_TITLEBAR_USERICON): private TBUserIconClass
     * button (TitleBarLayout/fs3etbusericon.h), child 11 of titleBarLayout.
     * Draws app->accountAcct's avatar from app->avatarImages (plain colour
     * when not connected); set TBUI_AccountAcct on it when the account
     * changes, then refresh titleBarLayout. Click = user view (F1). */
    Object *titlebar_userIconBtn;      /* GID_TITLEBAR_USERICON */
//olde    Object *titlebar_settingsBtn;       /*  */
    Object *titlebar_accountBtn;       /*  */
    Object *titlebar_newtootBtn;       /*  */
    /* Row 2 right cluster, packed left of accounts/newtoot -- plain
     * button.gadget, image from btdeck.iff (see FS3ESTYLE_BTDECK_* in
     * fs3estyle.h). networkLedBtn is GA_ReadOnly (never clickable, driven
     * programmatically); scrollUpBtn/playModeBtn are ordinary clickable
     * buttons (see GID_TITLEBAR_SCROLLUP/PLAYMODE in friendsh3ep.c).
     * playModeBtn is BUTTON_PushButton (stays depressed/GA_Selected until
     * clicked again). */
    Object *titlebar_networkLedBtn;    /* GID_TITLEBAR_NETWORKLED */
    Object *titlebar_scrollUpBtn;      /* GID_TITLEBAR_SCROLLUP   */
    Object *titlebar_playModeBtn;      /* GID_TITLEBAR_PLAYMODE   */
    /* History "back" (GID_TITLEBAR_BACK): momentary, same plain
     * button.gadget family as the 3 above, right after playModeBtn. Its images are btdeck.iff's 4th row
     * (FS3ESTYLE_BTDECK_BACK), see FS3EStyle_SyncTitleBarDeckButtons. */
    Object *titlebar_backBtn;          /* GID_TITLEBAR_BACK       */
    /* "Refresh" (GID_TITLEBAR_REFRESH): momentary, same as F5, between
     * backBtn and accounts. btdeck.iff's 5th row (FS3ESTYLE_BTDECK_REFRESH). */
    Object *titlebar_refreshBtn;       /* GID_TITLEBAR_REFRESH    */

    /* Part B: navigation bar (NavBarLayoutClass).
     * nav_btns[0..7] correspond to GID_NAV_HOME..GID_NAV_ACCOUNTS. */
    Object *navBarLayout;
    Object *nav_btns[8];

    /* Part C: search bar, shown only in VIEWMODE_Search (fs3e_setViewMode).
     * searchBarRow (plain HORIZ layout: searchWordEditor +
     * searchWordTypeChooser) is a child of mainlayout only while shown,
     * between navBarLayout and tootTimeline. layout.gadget (OS3.2) can
     * only append (no LAYOUT_InsertChild), so showing it removes
     * tootTimeline, appends the row, then re-appends tootTimeline. Both
     * are added with CHILD_NoDispose (survive LAYOUT_RemoveChild;
     * exitclose disposes them itself). No empty "slot" gadget: an empty
     * layout.gadget still reports a 1-2 px minimum height, visible as a
     * stray band. searchBarShown tracks the state. Use
     * FS3EApp_SetSearchBarAttrs() to set attributes on the row's gadgets:
     * never SetGadgetAttrs() them while detached. */
    Object *searchBarRow;
    BOOL    searchBarShown;
    Object *searchWordEditor;
    int     searchWordEditor_activateNextRound;
    Object *searchWordTypeChooser;
    struct List   searchWordTypeList;
    struct Node  *searchWordTypeNodes[3]; /* 0="Word", 1="People", 2="Server" -- see FS3ESearchTypeChoice */
    Object *tootTimeline;
    /* tootTimeline's "TTLM_Prepare has work" flag (TTIMELINE_PrepareWantedPtr),
     * read every main-loop round -- see FS3EApp_TimelineStepNeeded(). */
    volatile BOOL *tootTimelinePrepareWanted;

    /* Shared draw context for all UniButtonP9 buttons */
    struct URPDrawContext *buttonDC;

    /* Classic BOOPSI sub-windows, opened on demand */
    FS3ELoginView  loginView;
    FS3ETootView   tootView;
    FS3EThemeView  themeView;
    FS3ESettingsView settingsView;
    FS3ENetworkView networkView;
    FS3EEmojiBoxWindow emojiBoxWindow;

    /* window.class/layout.gadget full-size media viewer (see
     * fs3emediaview.h), opened by clicking a toot's media preview. */
    FS3EMediaView  mediaView;

    /* fs3enet ports: requestPort send-only; replyPort receives async replies */
    struct MsgPort *netRequestPort;
    struct MsgPort *netReplyPort;

    /* Count of FS3EApp_NetSend() calls not yet matched by a reply drained
     * from netReplyPort -- incremented on every successful send, decremented
     * on every reply EXCEPT FS3ENETQ_FETCH_PROGRESS pings (those are interim
     * status for a download whose original request is still outstanding,
     * not a completion -- see FS3EApp_HandleNetReply). Drives
     * GID_TITLEBAR_NETWORKLED's GA_Selected via FS3EApp_UpdateNetworkLed()
     * (friendsh3ep.c): TRUE while > 0, i.e. "the network process has work
     * queued or in flight" in the broadest sense (timeline/login/post
     * requests included, not just downloads despite the button's name). */
    ULONG netRequestsPending;

    /* time(NULL) + serverClockOffset approximates the Mastodon server's own
     * clock -- some real Amigas have no battery-backed clock at all (or a
     * wildly wrong one), so trusting the local RTC for anything
     * time-sensitive is unsafe. Derived from FS3ENetMessage.fs3em_ServerEpoch
     * (see its own doc comment in fs3enet.h) whenever a reply carries one;
     * see FS3EApp_HandleNetReply. serverClockKnown is FALSE until the first
     * one arrives -- callers must NOT trust serverClockOffset (still its
     * zeroed default) until then. Pushed into TootTimeline via
     * TTIMELINE_ServerClockOffset so ttl_format_poll_remaining can use it --
     * see fs3etoottimeline_tiles.c. */
    LONG serverClockOffset;
    BOOL serverClockKnown;

    /* fs3ethumb ports: same shape as the fs3enet ports above, but talking
     * to the thumbnail process (see fs3ethumb.h) instead of the network
     * process. */
    struct MsgPort *thumbRequestPort;
    struct MsgPort *thumbReplyPort;

    /* fs3eaudio ports: same shape again, talking to the MP3/AHI playback
     * process (see fs3eaudio.h). Generic player only for now -- nothing
     * yet requests FS3EAUDIOQ_PLAY (no toot-audio UI wiring), so
     * audioReplyPort is only drained to avoid leaking messages. */
    struct MsgPort *audioRequestPort;
    struct MsgPort *audioReplyPort;

    /* Login two-phase state machine (FS3ELoginPhase) */
    ULONG  loginPhase;
    char  *loginApiBaseUrl;    /* saved between LOGIN_START reply and LOGIN_FINISH send */
    char  *loginClientId;
    char  *loginClientSecret;

    /* GID_TOOT_SEND_BUTTON's own two-phase state, same shape as login above:
     * TRUE while an FS3ENETQ_UPLOAD_MEDIA is in flight for the compose
     * window's current attachment(s), between the click and the follow-up
     * FS3EApp_SubmitToot() the last upload's reply triggers (see
     * fs3erequests.c's FS3ENETQ_UPLOAD_MEDIA case). pendingToot* save what
     * GID_TOOT_SEND_BUTTON already read off app->tootView's gadgets at
     * click time, so FS3EApp_SubmitToot() doesn't have to re-read a window
     * that might have been edited (or even closed) while the upload was in
     * flight. pendingTootBody is AllocVec'd (FS3ETootView_GetUTF8Body()'s
     * result, ownership moved here), freed by whichever of
     * FS3EApp_SubmitToot() or the UPLOAD_MEDIA failure path ends up
     * handling it. tootUploadPending also gates
     * FS3ETootView_UpdateSendEnabled() so the Toot button can't be
     * double-clicked mid-upload. */
    BOOL   tootUploadPending;
    char  *pendingTootBody;
    LONG   pendingTootVisibility;
    LONG   pendingTootQuotePolicy;
    BOOL   pendingTootSensitive;
    char   pendingTootLanguage[8]; /* ISO 639 code copy (see FS3ETootView_GetLanguage) --
                                     * fixed buffer, not AllocVec'd: codes are a handful
                                     * of bytes at most, same "small enough to just copy"
                                     * reasoning as pendingTootMedia2Path's mime type isn't
                                     * but this is even smaller. "" = unspecified. */

    /* Second attach-media row (FS3ETootView.attachMedia2GF) queued behind
     * the first -- Mastodon's media endpoint takes one file per request, so
     * with two attachments picked they're uploaded one at a time. Read off
     * attachMedia2GF at GID_TOOT_SEND_BUTTON click time, same "don't
     * re-read a window that might have changed mid-upload" reasoning as
     * pendingTootBody above; pendingTootMedia2Path[0]=='\0' means nothing
     * is queued. pendingTootMedia2MimeType always points at one of
     * FS3ETootView_CheckAttachment[2]'s static string literals (e.g.
     * "image/jpeg"), safe to keep as a bare pointer across the async gap.
     * pendingTootMediaIds[]/pendingTootMediaCount accumulate each queued
     * attachment's resulting media id (AllocVec'd copies) as its upload's
     * reply comes back, in upload order -- fed straight into
     * FS3EApp_SubmitToot()'s newMediaIds/newMediaCount once the last one
     * (whichever attachment that was) finishes. */
    char        pendingTootMedia2Path[512];
    const char *pendingTootMedia2MimeType;
    char       *pendingTootMediaIds[2];
    ULONG       pendingTootMediaCount;

    /* Logged-in account — all NULL when not logged in */
    char  *accountApiBaseUrl;
    char  *accountAccessToken;
    char  *accountDisplayName;
    char  *accountAcct;
    char  *accountAvatarURL;
    char  *accountId;         /* Mastodon numeric account id (fma_Id); used
                                * for VIEWMODE_User's accounts/{id}/statuses
                                * fetch (see ViewModeTimeline). */
    char  *accountLastSeenNotifId; /* mirrors FS3EAccount.lastSeenNotifId
                                * for the active account -- see its own
                                * doc comment. Reset/repopulated on every
                                * real account change, same as
                                * accountMaxChars below (see the
                                * !sameAccount block in FS3EApp_SetAccount). */

    /* OAuth token renewal for the active account. Some servers (Pleroma/
     * Akkoma: 30 days by default) expire access tokens and hand out a
     * refresh token instead; FS3EApp_VerifyStoredAccount() uses these to
     * renew the access token without a browser round-trip. Same lifetime
     * rules as accountLastSeenNotifId: untouched by FS3EApp_FreeAccount()
     * (a same-account re-confirm must keep them), repopulated from
     * accounts[] on a real account change, set by FS3EApp_SetAccountOAuth().
     * accountTokenExpiresAt is absolute Unix seconds on the SERVER's clock
     * (the network process computes and compares it, so a battery-less
     * Amiga RTC never matters), 0 = never expires/unknown. */
    char  *accountClientId;
    char  *accountClientSecret;
    char  *accountRefreshToken;
    ULONG  accountTokenExpiresAt;

    /* Background notification-polling state -- see FS3EApp_PollNotifications/
     * FS3EApp_RestartNotifPollTimer in fs3erequests.c and FS3EApp_UpdateNotifBadge
     * in friendsh3ep.c. notifNewestKnownId is the newest notification id
     * seen by the most recent poll (in-memory only, not persisted --
     * accountLastSeenNotifId above is the persisted "caught up to" marker);
     * notifHasUnseen is TRUE whenever that poll found anything newer than
     * accountLastSeenNotifId, and drives the warning glyph on the
     * Notifications nav button. notifPollInFlight guards against a second
     * poll firing while one is still outstanding. */
    char  *notifNewestKnownId;
    BOOL   notifHasUnseen;
    BOOL   notifPollInFlight;

    /* TRUE once a FS3ENETQ_VERIFY_ACCOUNT reply comes back FS3ENETR_AUTH_
     * ERROR -- the server positively rejected accountAccessToken (a real
     * HTTP response came back, just not a valid account -- see
     * FS3EMastodon_VerifyCredentials' outRejected param), as opposed to
     * merely being unable to reach it at all (FS3ENETR_NETWORK_ERROR,
     * which leaves this alone -- inconclusive, could just be offline).
     * Set by FS3EApp_VerifyStoredAccount()'s reply in fs3erequests.c
     * (fired once at startup, right after FS3EApp_LoadAccount()); cleared
     * by FS3EApp_SetAccount() on any confirmed-good login/re-verify.
     * Every other channel (Local/Federated/a profile's own statuses) still
     * works while this is TRUE -- Mastodon just falls back to anonymous,
     * public-only access for a rejected token instead of erroring those
     * endpoints outright -- but FS3EApp_CheckConnectionState() still shows
     * this as its own "your token has expired" message, distinct from the
     * "Anonymous connexion" one shown for an account that was deliberately
     * never logged in to begin with (accountAccessToken NULL from the
     * start, see FS3EACCOUNT_ANON_ACCT in fs3eaccounts.h) -- this one used
     * to work and stopped, that one never tried. See
     * FS3EApp_CheckConnectionState's own comments for the exact wording of
     * both. */
    BOOL   accountTokenRejected;

    /* Active account's per-toot character limit (instance-specific --
     * varies a lot across the Fediverse, not just Mastodon's own 500
     * default). 0 means "not confirmed by the server yet" (no account
     * connected, or its FS3ENETQ_INSTANCE_INFO reply hasn't arrived/came
     * back with fs3eii_Known FALSE) -- fs3etootview.c's charCountLabel
     * shows "Max: -" in that case rather than presenting a guessed number
     * as if it were real. Reset to 0 on every real account change (see
     * FS3EApp_SetAccount) and only ever set to a nonzero value from a
     * FS3ENetInstanceInfoReply with fs3eii_Known TRUE.
     * See FS3EMastodon_GetInstanceInfo in network_fs3e/fs3enet_mastodon.h. */
    ULONG  accountMaxChars;

    /* Whether the CONNECTED account's own server offers server-side toot
     * translation (see FS3ENETQ_INSTANCE_INFO's fs3eii_TranslationEnabled/
     * Known) -- drives whether TootTimeline offers a "Translate" hot-spot
     * at all (see FS3EApp_MapStatusToPostSetup's canTranslate computation).
     * accountTranslationEnabled is meaningless (FALSE) unless
     * accountTranslationKnown is TRUE -- same "unknown isn't a confirmed
     * no" rule as accountMaxChars/fs3eii_Known. Both reset FALSE on every
     * real account change, same as accountMaxChars. */
    BOOL   accountTranslationEnabled;
    BOOL   accountTranslationKnown;

    /* Custom emoji catalog of the active account's SERVER (one per server,
     * not per account -- see fs3enet_emojicat.h): what the emoji picker
     * lists and ":bl..." autocomplete searches. NULL until the
     * FS3ENETQ_CUSTOM_EMOJIS reply arrives (see
     * FS3EApp_RequestCustomEmojis), and for anonymous connections, which
     * can't post anyway. Kept across an account switch that stays on the
     * same server; dropped on a switch to another server. One AllocVec
     * block, owned here, freed with FS3EEmojiCat_Free(). */
    struct FS3EEmojiCatHeader *customEmojis;

    /* VIEWMODE_User's own profile header (bio, follower/following counts --
     * see TTIMELINE_ShowProfile) -- fetched once per real account via
     * FS3EApp_ShowOwnProfileHeader(), not cached locally beyond these two
     * flags (the fetched data is handed straight to TootTimeline, which
     * owns displaying it; fs3erequests.c doesn't keep its own copy).
     * accountProfileFetched TRUE means the header is already showing (or
     * failed after landing -- either way, don't re-fetch just from
     * switching back to the User tab); accountProfileLookupPending TRUE
     * means the FS3ENETQ_ACCOUNT_LOOKUP for it is still in flight (guards
     * against firing a second one on a fast repeat tab switch, and lets the
     * reply handler tell this lookup apart from an unrelated Search-flow
     * one for the same account -- see the FS3ENETQ_ACCOUNT_LOOKUP case in
     * fs3erequests.c). Both reset FALSE on every real account change, same
     * as accountMaxChars above. */
    BOOL   accountProfileFetched;
    BOOL   accountProfileLookupPending;

    /* Bumped by FS3EApp_SetAccount() every time the active account changes
     * (fresh login, saved-account load, or a multi-account switch).
     * Stamped into every FS3ENETQ_TIMELINE request's fs3et_AccountGeneration
     * and echoed back unchanged in the reply -- the network process is a
     * single serialized task, so a request sent for the outgoing account
     * right before a switch can still reply afterwards; comparing this
     * against the reply's stamp is how FS3EApp_HandleNetReply tells that
     * stale reply apart from a fresh one for the now-active account and
     * discards it outright, instead of intermixing two accounts' posts or
     * re-clearing timelineFetchedMask and causing a request/reply ping-pong
     * between the two accounts. */
    ULONG  accountGeneration;

    /* Every known/logged account (accounts[0..accountCount-1]), persisted
     * to <userDataPath>/accounts.dat -- lets the accounts list in
     * fs3eloginview.c's acclistGroup offer one-click switching without a
     * fresh OAuth round-trip. The currently active account (accountXXX
     * fields above) is always also present in this array once logged in
     * -- see FS3EApp_UpsertAccountsList/FS3EApp_SwitchAccount. */
    FS3EAccount accounts[FS3E_MAX_ACCOUNTS];
    ULONG       accountCount;
    ULONG       accountCurrentlyConnecting;
    ULONG       accountListJustRefreshing; /*bool, to avoid recursion */

    /* Bitmask of VIEWMODE channels with an INITIAL fetch currently in
     * flight -- set the moment the request is sent, cleared the moment
     * its reply (success or failure) lands. Purely a "busy" indicator for
     * FS3EApp_CheckConnectionState's "Updating..." text; does NOT mean
     * "already has data" (see channelPopulatedMask below for that --
     * conflating the two here was a real bug: clearing this bit on
     * success used to also be the only thing gating FS3EApp_FetchTimeline
     * against re-fetching, so switching away from a channel and back
     * after its reply had already landed re-fired the initial fetch and
     * re-inserted the same first page on top of itself via AddPost). */
    ULONG  timelineFetchedMask;

    /* Bitmask of VIEWMODE channels that have received their first page at
     * least once this session -- set only on a successful INITIAL fetch,
     * never cleared except on account switch/logout (see the reset next
     * to timelineFetchedMask=0 in those paths). This is what
     * FS3EApp_FetchTimeline actually checks before firing an initial
     * fetch, so re-entering an already-populated channel (e.g. switching
     * views and back) doesn't insert a duplicate first page -- see
     * timelineFetchedMask's comment for the bug this fixes. */
    ULONG  channelPopulatedMask;

    /* Bitmask of channels whose last fetch returned an error.
     * Cleared for a channel when a new fetch starts for it. */
    ULONG  timelineErrorMask;
    /* FS3ENetResult of the last timeline fetch that failed (for message text). */
    ULONG  lastTimelineResult;

    /* Bitmask of channels whose last INITIAL fetch completed successfully
     * with zero items -- lets FS3EApp_CheckConnectionState show "Nothing
     * found." instead of the generic "Account connected." idle text,
     * which was actively misleading for an empty word/account search
     * (TootTimeline's own "waiting" mode -- see TTIMELINE_ViewMode's doc
     * comment in fs3etoottimeline.h -- never clears on its own when
     * nothing was ever added, so without this bit there was no way to
     * tell "genuinely nothing to show" apart from "connected, idle").
     * Set/cleared alongside channelPopulatedMask at every INITIAL-page
     * reply (FS3ENETQ_TIMELINE/NOTIFICATIONS/ACCOUNTS_LIST); untouched by
     * older/newer pagination pages, which don't speak to whether the
     * channel as a whole is empty. */
    ULONG  channelEmptyMask;

    /* Bitmasks of channels with an older/newer pagination page currently
     * in flight (see FS3EApp_FetchTimelinePage) -- separate from
     * timelineFetchedMask, which only ever guards the one initial fetch
     * per channel. Bit i set → do not start another page fetch in that
     * direction for channel i until the current one replies. */
    ULONG  olderPageInFlightMask;
    ULONG  newerPageInFlightMask;

    /* VIEWMODE_News's own pagination cursor -- trends/links has no
     * status-id concept to page by (see FS3ENetNewsReq's doc comment), so
     * unlike every other channel's max_id/min_id-driven OldestPostId/
     * NewestPostId, "how many items already loaded" is tracked here by
     * hand and sent back as the next page's ?offset=. Reset to 0 wherever
     * channelPopulatedMask/timelineFetchedMask are reset (account switch/
     * login), so a fresh account starts News over from offset 0 too. */
    ULONG  newsLoadedCount;

    /* VIEWMODE_Bookmarks's own local-cache pagination cursor -- mirrors
     * newsLoadedCount above, but counts entries already shown from the
     * on-disk offline-bookmarks cache (see FS3ENETQ_BOOKMARKS_LOCAL's own
     * doc comment in fs3enet.h), not a server page. Reset to 0 wherever
     * newsLoadedCount is (account switch/login) and at the start of every
     * fresh VIEWMODE_Bookmarks session (see FS3EApp_FetchTimeline). */
    ULONG  bookmarksLoadedCount;

    /* Avatar bitmap cache — one scaled BmImage per @user@instance */
    struct AvatarImages *avatarImages;

    /* Color theme — pens obtained from the current screen's ColorMap */
    FS3EStyle style;

    /* enum fs3eViewMode */
    ULONG     viewMode;

    ULONG   delayColorUpdate;

    /* POINTERTYPE_* currently applied to CurrentMainWindow via
     * SetWindowPointer() -- see FS3EApp_HoverPointerType/WMHI_MOUSEMOVE in
     * friendsh3ep.c. Tracked so that handler only calls SetWindowPointer()
     * again when the hovered region's desired shape actually changes
     * (TootTimeline hot-spots, TitleBarLayout/NavBarLayout buttons, or
     * neither). */
    ULONG currentHoverPointerType;


    /* Search channel (VIEWMODE_Search) profile-view state -- see
     * FS3ESearchMode and FS3EApp_OpenProfile(). searchProfileAcct is set
     * the moment a profile is requested (before the account id is even
     * known) so an FS3ENETQ_ACCOUNT_LOOKUP/RELATIONSHIP/FOLLOW reply can
     * be checked against it and discarded if stale (the user opened a
     * different profile before this one's reply arrived).
     * searchProfileAccountId is only set once the lookup reply lands;
     * ViewModeTimeline's VIEWMODE_Search case needs it for the profile's
     * own accounts/{id}/statuses fetch, same as accountId above does for
     * VIEWMODE_User. */
    ULONG  searchMode;            /* FS3ESearchMode */
    char  *searchProfileAcct;
    char  *searchProfileAccountId;

    /* The query text most recently passed to FS3EApp_SearchWord/
     * SearchAccount, valid whenever searchMode is FS3ESEARCH_WORD/
     * ACCOUNT -- kept as its own copy (NOT re-read from searchWordEditor)
     * specifically so FS3EApp_HistoryPush() can snapshot the OLD query when
     * re-searching within the same mode: by the time SearchWord/
     * SearchAccount runs for a NEW query, the editor gadget already
     * displays that new text (StartSearchFromLine reads-then-calls), so
     * re-reading the live gadget at push time would wrongly capture the
     * new query as if it were history. Which chooser selection (Word vs
     * People) this query was searched under is NOT stored separately --
     * it's always implied by searchMode itself (WORD vs ACCOUNT). */
    char  *searchLastQueryText;

    /* Search channel (VIEWMODE_Search) discussion-view state -- see
     * FS3EApp_OpenDiscussion(). Set the moment a discussion is requested,
     * same "before either reply lands" timing as searchProfileAcct above. */
    char  *searchDiscussionStatusId;
    BOOL   searchDiscussionUp;     /* opened with ancestors (TTL_HOT_THREAD_UP) */

    /* Status id behind FS3ESEARCH_FAVOURITED_BY/REBLOGGED_BY -- kept only
     * so the Back history can rebuild that list (see FS3EApp_HistoryBack). */
    char  *searchInteractedStatusId;

    /* Search channel (VIEWMODE_Search) "about this server" state -- see
     * FS3EApp_SearchInstance()/TTIMELINE_ShowInstanceInfo. searchInstanceDomain
     * is set once the FS3ENETQ_INSTANCE_DETAILS reply resolves the real
     * domain (unlike searchProfileAcct above, there's nothing meaningful to
     * set before that reply lands -- what the user typed may be a full URL,
     * not the bare domain the block/unblock endpoints need), so an
     * FS3ENETQ_DOMAIN_BLOCK_STATE/TOGGLE reply can be checked against it and
     * discarded if stale, same reasoning as searchProfileAccountId.
     * searchInstanceBlocked mirrors it: unknown/FALSE until the
     * FS3ENETQ_DOMAIN_BLOCK_STATE reply lands, kept in sync afterwards by
     * FS3ENETQ_DOMAIN_BLOCK_TOGGLE's own reply -- read by TTL_HOT_BLOCK_SERVER's
     * click handler to decide which direction to toggle, same "app-side
     * state instead of a hot-spot notify tag" convention TTL_HOT_UNBLOCK
     * already uses for the profile header's Unblock button. */
    char  *searchInstanceDomain;


    /* Global Back-navigation history -- see FS3EApp_HistoryPush()/
     * FS3EApp_HistoryBack() in fs3erequests.c. A plain fixed-depth stack
     * (top = history[historyDepth-1]), pushed on every page move: any view
     * mode change (fs3e_setViewMode) and every new page inside the Search
     * channel. Oldest entry dropped when full.
     *
     * historyPendingScrollY: one-shot "restore this scroll position once
     * the page we just went back to has loaded" value for pages that must
     * be re-fetched (Search pages, Bookmarks), applied by the reply
     * handlers of historyPendingViewMode's channel; -1 = none pending (0 is
     * a valid scroll position). historyPendingReplies counts the
     * FS3ENETQ_TIMELINE replies still expected for that page (a discussion
     * arrives in 2-3 replies): the scroll is re-applied on each one, since
     * applying it to partial content would just clamp it. */
    FS3EHistoryEntry history[FS3E_HISTORY_MAX];
    UBYTE  historyDepth;
    UBYTE  historyPendingReplies;
    UBYTE  searchInstanceBlocked;
    UBYTE  pad;

    LONG   historyPendingScrollY;
    ULONG  historyPendingViewMode;

    /* TRUE while the Timeline menu's autoscroll is (nominally) running --
     * see Action_TimelineAutoscrollPlay/Stop in fs3eaction.c. Toggled by
     * those two even though the actual autoscroll timer isn't implemented
     * yet, purely so the Space key's context-dependent dispatch (Next
     * toot when idle, Stop autoscroll when running -- see WMHI_RAWKEY in
     * friendsh3ep.c) is already correct now; the follow-up work is
     * filling in the real timer, not touching this flag or the key
     * dispatch again. */
    BOOL   timelineAutoscrollActive;
};

extern struct App *app;

/* Print pmessage (if non-NULL) and exit(0); runs exitclose() via atexit(). */
void cleanexit(const char *pmessage);

/* Drains and discards every window's pending WM_HANDLEINPUT backlog -- see
 * the doc comment on its definition in friendsh3ep.c for why. Not static:
 * every FS3ERequester_Show() call site (fs3eaction.c, fs3eaccounts.c,
 * fs3emanageurl.c, fs3erequests.c, friendsh3ep.c) calls this right after
 * the requester closes, except main()'s very first one (no window exists
 * yet). */
void ExpungeMessages(void);

/* notifyMessage() severity levels -- see its own doc comment below. */
enum {
    FS3ENOTIFY_OK = 0,
    FS3ENOTIFY_WARNING,
    FS3ENOTIFY_ERROR
};

/* User-visible status/notification surface: drives the Network window's
 * (fs3enetworkview.c) status-bar button label. Callers (e.g. the
 * FS3ENETQ_FETCH_IMAGE reply handler in fs3erequests.c, for
 * fs3emanageurl.c's archive downloads) don't need to know or care whether
 * that window is currently open -- see FS3ENetworkView_SetStatus()'s own
 * no-op-while-closed rule. level is one of the FS3ENOTIFY_* values above;
 * unused today (no color/icon per level in the status bar yet). */
void notifyMessage(const char *message, int level);

void fs3e_setViewMode(ULONG viewMode);
/* Same, but recordHistory FALSE skips pushing the page being left onto the
 * Back history -- for callers that already pushed it themselves (Search
 * page entry points), for FS3EApp_HistoryBack itself, and for account
 * changes (the history belongs to the outgoing account). */
void fs3e_setViewModeEx(ULONG viewMode, BOOL recordHistory);

/* Set attributes on a search bar gadget (searchWordEditor,
 * searchWordTypeChooser): SetGadgetAttrs() while the bar is attached to
 * the open window, plain SetAttrs() while it is detached (outside
 * VIEWMODE_Search) -- a detached gadget must never render into the window,
 * it would draw at its stale position over the timeline. */
void __attribute__((noinline)) FS3EApp_SetSearchBarAttrs(Object *g, ULONG tag, ...);

/* Swaps GA_Text on nav_btns[VIEWMODE_Notifs] between its normal label and
 * one with a warning glyph appended, based on app->notifHasUnseen. Safe to
 * call before the nav bar exists (SetGdAttrs on a NULL object is a no-op).
 * See fs3erequests.c's FS3ENETQ_NOTIF_POLL reply case and fs3e_setViewMode
 * (marks caught-up + clears the glyph when the user switches INTO
 * VIEWMODE_Notifs) for the two callers. */
void FS3EApp_UpdateNotifBadge(void);

/* Re-applies app->settings' font/rendering options to every draw context
 * (button bar, timeline style). Not static so fs3eboopsimainwindow.c's
 * GenericOpenWindow() can call it again right after a real screen is bound
 * -- see its comment in friendsh3ep.c for why that second call is needed. */
void FS3EApp_ApplyFontSettings_Delayed(void);

/* Request loading (or unloading) a UI theme onto the main window from
 * app->settings.themeName: unloads any currently-loaded theme bitmaps and
 * releases their pens, loads style.txt (from PROGDIR:themes/<themeName>)
 * and images if themeName is non-NULL/non-empty, or just resets colors to
 * the built-in defaults if it's NULL/empty ("no theme"), re-applies colors
 * to pens, re-syncs the title bar button images, and WM_RETHINKs the main
 * window so the new layout/colors actually show.
 *
 * Debounced like FS3EApp_ApplyFontSettings(): the real work (see
 * FS3EApp_LoadTheme_Delayed in friendsh3ep.c) runs once on the next
 * Wait() wakeup, not synchronously on this call. Rapid repeated calls
 * (e.g. two fast clicks on the theme chooser) coalesce to a single
 * WM_RETHINK against whatever app->settings.themeName holds by then,
 * instead of each doing a synchronous unload/load/WM_RETHINK re-entrantly
 * from inside WM_HANDLEINPUT dispatch, which used to crash. Callers
 * (fs3ethemeview.c's chooser handler, main()'s startup restore) are
 * expected to have already written the requested name into
 * app->settings.themeName before calling this -- the themeName parameter
 * itself is unused, kept only so call sites read as documentation of that
 * contract. Not static: fs3ethemeview.c calls this when the theme chooser
 * selection changes. */
void FS3EApp_LoadTheme(const char *themeName);

void FS3EApp_LoadTheme_Immediate(struct Screen *screen);

void flushThemeImagesFromButtons();

/* Startup progress bar stages -- one entry per FS3EProgressView_SetValue()
 * call along main()'s init path, in the order they actually happen. Kept
 * as its own enum (instead of bare FS3EProgressView_SetValue() calls with
 * inline indices) so fs3eboopsimainwindow.c's GenericOpenWindow() -- which
 * runs the last two stages, theme image loading and color/style setup,
 * since that's real startup time spent between the window object existing
 * and its first WM_OPEN -- can drive the same bar as main() without either
 * file owning a bare magic index into the other's table. Also leaves room
 * for a future name string table keyed by this same enum (see
 * fs3eInitProgressSteps' own comment in friendsh3ep.c), without call sites
 * changing again when that lands. */
typedef enum FS3EInitStage {
    FS3E_INIT_RUNTIME = 0,        /* core app/runtime init done */
    FS3E_INIT_BOOPSI_CLASSES,     /* private BOOPSI classes registered */
    FS3E_INIT_BG_PROCESSES,       /* button draw context & background processes started */
    FS3E_INIT_ACCOUNT_LOADED,     /* account data loaded */
    FS3E_INIT_SUBWINDOWS,         /* classic BOOPSI sub-windows created */
    FS3E_INIT_TITLEBAR_NAVBAR,    /* title bar & nav bar built */
    FS3E_INIT_TIMELINE_SEARCHBAR, /* toot timeline & search bar built */
    FS3E_INIT_WINDOW_OBJECT,      /* main layout & window object ready */
    FS3E_INIT_THEME_IMAGES,       /* GenericOpenWindow: theme images loaded */
    FS3E_INIT_STYLE_APPLIED,      /* GenericOpenWindow: colors/style applied, ready for WM_OPEN */
    FS3E_INIT_STAGE_COUNT
} FS3EInitStage;

/* Advances the startup progress bar to stage (see FS3EInitStage). Safe to
 * call whether or not the bar is currently open -- FS3EProgressView_
 * SetValue() is a no-op on a closed/never-opened view, which is what makes
 * it safe for GenericOpenWindow to call the last two stages again on every
 * later WM_ICONIFY/WM_UNICONIFY reopen too (the bar is long closed by
 * then). Not static: fs3eboopsimainwindow.c's GenericOpenWindow() calls
 * this for FS3E_INIT_THEME_IMAGES/FS3E_INIT_STYLE_APPLIED. */
void FS3EApp_InitProgress(FS3EInitStage stage);

/* Closes the startup progress bar. Called from GenericOpenWindow() right
 * before WM_OPEN -- not from main() right before FS3EMain_Show() anymore --
 * since GenericOpenWindow's own theme-image-loading and color/style setup
 * (FS3E_INIT_THEME_IMAGES/FS3E_INIT_STYLE_APPLIED above) is itself a
 * significant chunk of startup time that used to run after the bar had
 * already closed. Safe to call more than once (every GenericOpenWindow
 * call, including uniconify reopens) -- FS3EProgressView_Close() is a
 * no-op past the first call. Not static: see above. */
void FS3EApp_InitProgressDone(void);

#endif /* FRIENDSH3EP_H */
