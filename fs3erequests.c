/*
 * fs3erequests.c - network/thumbnail request construction and async reply
 * dispatch for FriendSh3ep, split out of friendsh3ep.c. See fs3erequests.h
 * for the public entry points and friendsh3ep.h for struct App.
 */

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/alib.h>

#include <gadgets/unitexteditor.h>
#include <gadgets/chooser.h>

#include "compilers.h"
#include "bdbprintf.h"

#include "friendsh3ep.h"
#include "fs3elocale.h"
#include "fs3eoslocale.h"
#include "fs3eboopsimainwindow.h"
#include "fs3eloginview.h"
#include "fs3etootview.h"
#include "fs3emediaview.h"
#include "avatarimages.h"
#include "bmimage.h"

#include "TootTimeline/fs3etoottimeline.h"

#include "network_fs3e/fs3enet.h"
#include "network_fs3e/fs3enet_emojicat.h"
#include "fs3ecustomemoji.h"
#include "fs3ethumb.h"
#include "fs3etimer.h"

#include "fs3erequests.h"

#include <dos/dos.h>   /* SIGBREAKF_CTRL_F */

/* main task, see friendsh3ep.c */
extern struct Task *myTask;
#include "fs3eaccounts.h"
#include "fs3enetworkhelper.h"
#include "fs3erequester.h"

/* Functions defined in friendsh3ep.c, reused here -- not static there, see
 * the "Not static" comment on each definition. */
extern void  FS3EApp_CheckConnectionState(void);
extern void  FS3EApp_UpdateUserIcon(void);
extern void  FS3EApp_UpdateNetworkLed(void);
extern void  FS3EApp_SubmitToot(const char *body, LONG visibility, LONG quotePolicy,
                                 BOOL sensitive, const char *language,
                                 const char *const *newMediaIds, ULONG newMediaCount,
                                 const char *const *pollOptions, ULONG pollOptionCount,
                                 ULONG pollExpiresIn, BOOL pollMultiple);

/* Send a pre-allocated request block to the network process asynchronously.
 * On failure, frees data and returns FALSE.
 *
 * PutMsg() enqueues via Exec's Enqueue(), which is priority-ordered (FIFO
 * within equal priority) -- so a bulk FETCH_IMAGE backlog (one avatar plus
 * up to TTL_POST_MAX_MEDIA thumbnails per status, times a whole timeline
 * page) doesn't make an interactive request like switching timelines wait
 * behind dozens of queued downloads: FETCH_IMAGE goes in at a lower
 * priority than everything else, so a fresh TIMELINE/LOGIN/POST_STATUS
 * request cuts to the front of that backlog instead of queuing after it.
 *
 * Not static: fs3eaction.c's toot actions (e.g. Action_ToggleFavorite)
 * call this directly too -- see the extern declaration there. */
BOOL FS3EApp_NetSend(ULONG type, APTR data, ULONG dataLen)
{
    FS3ENetMessage *msg;
    if (!app->netRequestPort || !app->netReplyPort || !data) {
        if (data) FreeVec(data);
        return FALSE;
    }
    msg = (FS3ENetMessage *)AllocVec(sizeof(FS3ENetMessage), MEMF_CLEAR | MEMF_PUBLIC );
    if (!msg) { FreeVec(data); return FALSE; }
    msg->fs3em_Msg.mn_Length   = sizeof(*msg);
    msg->fs3em_Msg.mn_ReplyPort = app->netReplyPort;
    msg->fs3em_Msg.mn_Node.ln_Pri = (type == FS3ENETQ_FETCH_IMAGE) ? -5 : 0;

    msg->fs3em_Type    = type;
    msg->fs3em_Data    = data;
    msg->fs3em_DataLen = dataLen;
    PutMsg(app->netRequestPort, &msg->fs3em_Msg);

    app->netRequestsPending++;
    FS3EApp_UpdateNetworkLed();
    return TRUE;
}

/* Builds the /api/v1/-relative path to fetch for a given VIEWMODE_* value
 * into buf (see FS3EMastodon_GetTimeline, which just appends this onto
 * "apiBaseUrl/api/v1/"). Returns FALSE if there's nothing to fetch yet
 * (unknown view mode, or VIEWMODE_User before accountId is known). */
static BOOL ViewModeTimeline(ULONG viewMode, char *buf, ULONG bufSize)
{
    /* Initial page is kept small on purpose: a big first page (Home used to
     * ask for 35) enqueues one low-priority FETCH_IMAGE request per avatar/
     * thumbnail, and since the network process is single-threaded/serialized
     * (see FS3ENet_ProcEntry), that backlog is what actually stalls switching
     * to another view right after startup -- not the timeline fetch itself.
     * Scrolling triggers incremental older/newer pages on top of this. */
    switch (viewMode) {
        case VIEWMODE_Home:
            snprintf(buf, bufSize, "timelines/home?limit=4");
            return TRUE;
        case VIEWMODE_Local:
            snprintf(buf, bufSize, "timelines/public?local=true&limit=4");
            return TRUE;
        case VIEWMODE_Fed:
            snprintf(buf, bufSize, "timelines/public?limit=4");
            return TRUE;
        case VIEWMODE_User:
            if (!app->accountId || !app->accountId[0]) return FALSE;
            /* exclude_reblogs=false is Mastodon's own documented default,
             * but made explicit rather than left implicit -- some servers/
             * versions could differ, and a profile that only ever boosts
             * (never posts originally) would otherwise show as empty. */
            snprintf(buf, bufSize, "accounts/%s/statuses?limit=4&exclude_reblogs=false", app->accountId);
            return TRUE;
        case VIEWMODE_Search:
            /* Only the FS3ESEARCH_USER_PROFILE sub-mode fetches anything
             * today (word/user search are future sub-modes of this same
             * channel -- see FS3ESearchMode). Mirrors VIEWMODE_User
             * above exactly, just for whichever account is currently
             * open instead of always our own. */
            if (app->searchMode != FS3ESEARCH_USER_PROFILE ||
                !app->searchProfileAccountId || !app->searchProfileAccountId[0])
                return FALSE;
            /* exclude_reblogs=false -- see the matching comment on
             * VIEWMODE_User above; a profile that only ever boosts is
             * exactly the case that prompted making this explicit. */
            snprintf(buf, bufSize, "accounts/%s/statuses?limit=4&exclude_reblogs=false", app->searchProfileAccountId);
            return TRUE;
        /* VIEWMODE_Notifs/News/Bookmarks have no case here -- none of the
         * three are a plain /api/v1/-relative Status-array GET this
         * function's own "?limit=4" shape fits. Notifs/News each have
         * their own FS3ENETQ_ request type (see FS3EApp_FetchTimeline).
         * Bookmarks is the odd one out: GET /api/v1/bookmarks DOES return
         * plain Status objects, but real pagination for it needs an
         * RFC5988 Link: header this codebase's HTTP layer doesn't parse
         * (same limitation already documented on FS3ENETQ_ACCOUNTS_LIST in
         * fs3enet.h) -- using the last shown status's own id as the next
         * page's max_id silently returns the same first page forever,
         * since bookmark order isn't status-id order. So it's served from
         * a local on-disk cache instead (FS3ENETQ_BOOKMARKS_LOCAL/SYNC),
         * which sidesteps that entirely -- see FS3EApp_FetchTimeline's own
         * VIEWMODE_Bookmarks branch. */
        default:
            return FALSE;
    }
}

/* Fires one FS3ENETQ_BOOKMARKS_LOCAL page fetch for VIEWMODE_Bookmarks,
 * reading app->bookmarksLoadedCount as the offset -- shared by the
 * FS3ENETQ_BOOKMARKS_SYNC reply handler (which calls this once,
 * unconditionally, right after the once-per-session backfill attempt --
 * see FS3EApp_HandleNetReply) and FS3EApp_FetchTimelinePage's own
 * VIEWMODE_Bookmarks branch (subsequent "Load more" pages, direction-gated
 * to OLDER only there). initial selects TTIMELINE_AddPost vs AppendPost on
 * the GUI side via the echoed fs3ebl_PageDirection -- see
 * FS3ENETQ_BOOKMARKS_LOCAL's own reply handler. */
static void FS3EApp_FetchBookmarksLocalPage(BOOL initial)
{
    FS3ENetBookmarksLocalReq *lreq;
    char  cacheDir[400];
    ULONG bit = (1UL << VIEWMODE_Bookmarks);

    if (!FS3EApp_BookmarksCacheDir(cacheDir, sizeof(cacheDir))) return;
    if (!initial && (app->olderPageInFlightMask & bit)) return;

    lreq = FS3ENetBookmarksLocalReq_Alloc(
               initial ? FS3ENETPAGE_INITIAL : FS3ENETPAGE_OLDER,
               app->accountGeneration, app->bookmarksLoadedCount, 4, cacheDir);
    if (!lreq) return;

    if (FS3EApp_NetSend(FS3ENETQ_BOOKMARKS_LOCAL, lreq, sizeof(*lreq))) {
        if (!initial) app->olderPageInFlightMask |= bit;
    }
}

void FS3EApp_ReloadBookmarks(void)
{
    ULONG bit = (1UL << VIEWMODE_Bookmarks);

    if (!app->tootTimeline) return;

    /* Reset every bit of "already loaded" bookkeeping so
     * FS3EApp_FetchTimeline's own VIEWMODE_Bookmarks branch treats this
     * exactly like a brand-new session -- fresh sync, fresh local page 0. */
    app->timelineFetchedMask   &= ~bit;
    app->channelPopulatedMask  &= ~bit;
    app->channelEmptyMask      &= ~bit;
    app->olderPageInFlightMask &= ~bit;
    app->bookmarksLoadedCount   = 0;

    /* Drop whatever's currently shown first -- both call sites only ever
     * invoke this while Bookmarks IS the active channel, so this always
     * targets it; re-fetching without clearing first would just prepend
     * duplicates of everything already there (AddPost never deduplicates
     * against existing content). */
    if (app->viewMode == VIEWMODE_Bookmarks)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    FS3EApp_FetchTimeline(VIEWMODE_Bookmarks);
}

/* Send an async TIMELINE request for viewMode if credentials are available
 * and a fetch hasn't already been started for that channel. */
void FS3EApp_FetchTimeline(ULONG viewMode)
{
    char tl[128];
    FS3ENetTimelineReq *req;
    ULONG bit = (1UL << viewMode);

    /* Search and User are never driven by this "fetch once per session the
     * first time a channel is viewed" mechanism -- both own a profile
     * header (TTIMELINE_ShowProfile) with their toots fetched as an
     * FS3ENETPAGE_OLDER page so they land via TIMELINE_AppendPost below it,
     * instead of through the AddPost/prepend path this function's
     * FS3ENETPAGE_INITIAL request below would take. Search's flow is owned
     * entirely by FS3EApp_OpenProfile (fired once per profile opened, not
     * once per view switch); User's by FS3EApp_ShowOwnProfileHeader (fired
     * from fs3e_setViewMode alongside this function, guarded by its own
     * accountProfileFetched/accountProfileLookupPending flags instead of
     * channelPopulatedMask/timelineFetchedMask). Without this guard, merely
     * switching back to an already-open profile/the User tab
     * (fs3e_setViewMode calls this unconditionally) would fire a second,
     * wrongly-directed fetch. */
    if (viewMode == VIEWMODE_Search || viewMode == VIEWMODE_User) return;

    /* Notifications aren't Status objects and don't have a /api/v1/-
     * relative timeline path the way every other channel does (see
     * ViewModeTimeline, which has no case for VIEWMODE_Notifs at all) --
     * FS3ENETQ_NOTIFICATIONS instead, reusing the exact same
     * timelineFetchedMask/timelineErrorMask bookkeeping so
     * FS3EApp_CheckConnectionState's waiting/idle text keeps working here
     * with no special-casing there. */
    if (viewMode == VIEWMODE_Notifs) {
        FS3ENetNotificationsReq *nreq;

        /* Unlike Local/Fed below, Notifications always needs a real token
         * -- there is no anonymous/public equivalent of "your
         * notifications" (see FS3EACCOUNT_ANON_ACCT's doc comment; a
         * deliberately anonymous account has accountAccessToken NULL).
         * Left un-fetched (rather than sent anonymously to fail server-
         * side) so FS3EApp_CheckConnectionState() can show its own
         * "log in to see this" text instead of a generic fetch-error one. */
        if (!app->accountApiBaseUrl || !app->accountAccessToken) return;
        if (app->channelPopulatedMask & bit) return; /* already has its first page -- see the field comment */
        if (app->timelineFetchedMask & bit) return;


        nreq = FS3ENetNotificationsReq_Alloc(FS3ENETPAGE_INITIAL,
                   app->accountGeneration, app->accountApiBaseUrl,
                   app->accountAccessToken, NULL, NULL);
        if (!nreq) return;

        if (FS3EApp_NetSend(FS3ENETQ_NOTIFICATIONS, nreq, sizeof(*nreq))) {
            app->timelineFetchedMask |= bit;
            app->timelineErrorMask   &= ~bit;
            FS3EApp_CheckConnectionState();
        }
        return;
    }

    /* News (trending links, Mastodon's "Explore" tab) is a bare array of
     * PreviewCard-shaped entries, not Status objects, and has no /api/v1/-
     * relative timeline path either -- FS3ENETQ_NEWS instead, same
     * "reuse the generic bookkeeping" reasoning as Notifs above. Public
     * endpoint (like Local/Fed below), so no token required -- an
     * anonymous connection can browse trending links same as it can browse
     * the public timelines. */
    if (viewMode == VIEWMODE_News) {
        FS3ENetNewsReq *nwreq;

        if (!app->accountApiBaseUrl) return;
        if (app->channelPopulatedMask & bit) return;
        if (app->timelineFetchedMask & bit) return;

        app->newsLoadedCount = 0; /* fresh INITIAL page -- see FS3EApp_FetchTimelinePage's own offset use */
        nwreq = FS3ENetNewsReq_Alloc(FS3ENETPAGE_INITIAL, app->accountGeneration, 0,
                    app->accountApiBaseUrl,
                    app->accountAccessToken ? app->accountAccessToken : "");
        if (!nwreq) return;

        if (FS3EApp_NetSend(FS3ENETQ_NEWS, nwreq, sizeof(*nwreq))) {
            app->timelineFetchedMask |= bit;
            app->timelineErrorMask   &= ~bit;
            FS3EApp_CheckConnectionState();
        }
        return;
    }

    /* Bookmarks: served entirely from the local offline-bookmarks cache
     * (FS3ENETQ_BOOKMARKS_LOCAL), not a live server timeline fetch -- see
     * ViewModeTimeline's own doc comment on why (Link-header pagination
     * this codebase can't do). A one-shot FS3ENETQ_BOOKMARKS_SYNC fires
     * first to backfill anything bookmarked elsewhere that isn't cached
     * yet; its reply handler then fires the first
     * FS3EApp_FetchBookmarksLocalPage(TRUE) regardless of whether the sync
     * itself succeeded -- offline browsing should still show whatever's
     * already on disk even with no network at all. Always requires a real
     * token -- bookmarks are inherently private, never anonymous. */
    if (viewMode == VIEWMODE_Bookmarks) {
        FS3ENetBookmarksSyncReq *sreq;
        char cacheDir[400];

        if (!app->accountApiBaseUrl || !app->accountAccessToken) return;
        if (app->channelPopulatedMask & bit) return;
        if (app->timelineFetchedMask & bit) return;
        if (!FS3EApp_BookmarksCacheDir(cacheDir, sizeof(cacheDir))) return;

        app->bookmarksLoadedCount = 0; /* fresh INITIAL page -- see FS3EApp_FetchBookmarksLocalPage's own offset use */
        sreq = FS3ENetBookmarksSyncReq_Alloc(app->accountApiBaseUrl, app->accountAccessToken, cacheDir);
        if (!sreq) return;

        if (FS3EApp_NetSend(FS3ENETQ_BOOKMARKS_SYNC, sreq, sizeof(*sreq))) {
            app->timelineFetchedMask |= bit;
            app->timelineErrorMask   &= ~bit;
            FS3EApp_CheckConnectionState();
        }
        return;
    }

    /* Local/Federated are genuinely public Mastodon endpoints -- only
     * Home needs a real token (see the Notifs branch above for the same
     * distinction). An anonymous account's accountAccessToken is NULL
     * (see FS3EACCOUNT_ANON_ACCT), sent below as "" so
     * FS3ENetTimelineReq_Alloc/FS3EMastodon_GetTimeline build a clean
     * unauthenticated GET (no Authorization header) rather than needing
     * any special-casing here. */
    if (!app->accountApiBaseUrl) return;
    if (viewMode == VIEWMODE_Home && !app->accountAccessToken) return;
    if (app->channelPopulatedMask & bit) return; /* already has its first page -- see the field comment */
    if (app->timelineFetchedMask & bit) return;
    if (!ViewModeTimeline(viewMode, tl, sizeof(tl))) return;


    req = FS3ENetTimelineReq_Alloc(viewMode, FS3ENETPAGE_INITIAL,
              app->accountGeneration, FS3ENET_TLSHAPE_ARRAY,
              app->accountApiBaseUrl, app->accountAccessToken ? app->accountAccessToken : "",
              tl, NULL, NULL, NULL);
    if (!req) return;

    if (FS3EApp_NetSend(FS3ENETQ_TIMELINE, req,
            sizeof(FS3ENetTimelineReq) /* net process only reads char* fields */)) {
        app->timelineFetchedMask |= bit;
        app->timelineErrorMask   &= ~bit; /* clear any previous error for this channel */
        FS3EApp_CheckConnectionState();
    }
}
/* Send an async TIMELINE request for viewMode paginating in `direction`
 * (FS3ENETPAGE_OLDER/NEWER) from whatever status id the gadget currently
 * has at that end of its list (TTIMELINE_OldestPostId/NewestPostId) --
 * no-op if a page in that direction is already in flight for this
 * channel, or there's no known id to paginate from yet. Separate from
 * FS3EApp_FetchTimeline's one-shot-per-session initial fetch: this fires
 * repeatedly, driven by scroll position/clicks on the pinned boundary
 * rows -- see the TTIMELINE_LoadOlderNeeded/TTL_HOT_LOAD_NEWER handling in
 * FS3EApp_HandleNetReply's GID_TTIMELINE case. */
void FS3EApp_FetchTimelinePage(ULONG viewMode, ULONG direction)
{
    char tl[128];
    FS3ENetTimelineReq *req;
    ULONG  bit = (1UL << viewMode);
    ULONG *inFlightMask = (direction == FS3ENETPAGE_OLDER)
                         ? &app->olderPageInFlightMask
                         : &app->newerPageInFlightMask;
    ULONG  attrTag = (direction == FS3ENETPAGE_OLDER)
                    ? TTIMELINE_OldestPostId : TTIMELINE_NewestPostId;
    ULONG  fromIdVal = 0;
    const char *fromId;

    /* Same Local/Fed-vs-Home/Notifs token distinction as
     * FS3EApp_FetchTimeline() above -- see its comments. */
    if (!app->accountApiBaseUrl) return;
    if (*inFlightMask & bit) return;
    if (!app->tootTimeline) return;

    /* Notifications: same FS3ENETQ_NOTIFICATIONS/postId-as-notification-id
     * reasoning as FS3EApp_FetchTimeline's VIEWMODE_Notifs branch --
     * TTIMELINE_OldestPostId/NewestPostId already read post->postId
     * generically, which for a notification row holds the notification's
     * own id (not the embedded status' id -- see
     * TTLPostSetup.notifStatusId), exactly what /api/v1/notifications'
     * max_id/min_id pagination needs. */
    if (viewMode == VIEWMODE_Notifs) {
        FS3ENetNotificationsReq *nreq;

        if (!app->accountAccessToken) return;

        GetAttr(attrTag, app->tootTimeline, &fromIdVal);
        fromId = (const char *)fromIdVal;
        if (!fromId || !fromId[0]) return;


        nreq = FS3ENetNotificationsReq_Alloc(direction,
                   app->accountGeneration, app->accountApiBaseUrl, app->accountAccessToken,
                   (direction == FS3ENETPAGE_OLDER) ? fromId : NULL,
                   (direction == FS3ENETPAGE_NEWER) ? fromId : NULL);
        if (!nreq) return;

        if (FS3EApp_NetSend(FS3ENETQ_NOTIFICATIONS, nreq, sizeof(*nreq)))
            *inFlightMask |= bit;
        return;
    }

    /* News: trending links aren't chronological and carry no status id to
     * page by (see FS3ENetNewsReq's doc comment) -- OLDER-only, driven by
     * newsLoadedCount (how many items already loaded) as the server's own
     * ?offset= instead of a max_id/min_id. No NEWER equivalent -- the
     * pinned "look for something new" row still exists above News content
     * (ttl_channel_add_boundaries adds both unconditionally, same as every
     * other paginated channel), but clicking it is a harmless no-op here. */
    if (viewMode == VIEWMODE_News) {
        FS3ENetNewsReq *nwreq;

        if (direction != FS3ENETPAGE_OLDER) return;
        if (!app->accountApiBaseUrl) return;

        nwreq = FS3ENetNewsReq_Alloc(FS3ENETPAGE_OLDER, app->accountGeneration,
                    app->newsLoadedCount, app->accountApiBaseUrl,
                    app->accountAccessToken ? app->accountAccessToken : "");
        if (!nwreq) return;

        if (FS3EApp_NetSend(FS3ENETQ_NEWS, nwreq, sizeof(*nwreq)))
            *inFlightMask |= bit;
        return;
    }

    /* Bookmarks: OLDER only, same "no NEWER" reasoning as News above (see
     * FS3ENetBookmarksLocalReq's own doc comment) -- served entirely from
     * the local cache, so no fromId/TTIMELINE_OldestPostId lookup at all,
     * unlike every id-paginated channel below; bookmarksLoadedCount is its
     * own cursor (see FS3EApp_FetchBookmarksLocalPage). */
    if (viewMode == VIEWMODE_Bookmarks) {
        if (direction != FS3ENETPAGE_OLDER) return;
        FS3EApp_FetchBookmarksLocalPage(FALSE);
        return;
    }

    if (viewMode == VIEWMODE_Home && !app->accountAccessToken) return;

    if (!ViewModeTimeline(viewMode, tl, sizeof(tl))) return;

    GetAttr(attrTag, app->tootTimeline, &fromIdVal);
    fromId = (const char *)fromIdVal;
    if (!fromId || !fromId[0]) return; /* nothing loaded yet to paginate from */


    req = FS3ENetTimelineReq_Alloc(viewMode, direction,
              app->accountGeneration, FS3ENET_TLSHAPE_ARRAY,
              app->accountApiBaseUrl, app->accountAccessToken ? app->accountAccessToken : "", tl,
              (direction == FS3ENETPAGE_OLDER) ? fromId : NULL,
              (direction == FS3ENETPAGE_NEWER) ? fromId : NULL,
              NULL);
    if (!req) return;

    if (FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(FS3ENetTimelineReq)))
        *inFlightMask |= bit;
}

/* ---- Back history (see App.history/historyDepth in friendsh3ep.h) ------
 *
 * Every page move pushes the page being left: a view mode change (pushed
 * centrally by fs3e_setViewMode) or a new page inside the Search channel
 * (pushed by each Search entry point below, which then switch with
 * fs3e_setViewModeEx(VIEWMODE_Search, FALSE) so the same move isn't
 * pushed twice). Back pops the newest entry and reopens it.
 *
 * Set while FS3EApp_HistoryBack re-invokes a Search entry point, so the
 * page being restored isn't pushed right back onto the history. */
static BOOL s_historyBackInProgress = FALSE;

static void historyFreeEntry(FS3EHistoryEntry *e)
{
    if (e->profileAcct)      { FreeVec(e->profileAcct);      e->profileAcct      = NULL; }
    if (e->profileAccountId) { FreeVec(e->profileAccountId); e->profileAccountId = NULL; }
    if (e->statusId)         { FreeVec(e->statusId);         e->statusId         = NULL; }
    if (e->queryText)        { FreeVec(e->queryText);        e->queryText        = NULL; }
}

/* NULL-safe string equality (two NULLs are equal). */
static BOOL historyStrEq(const char *a, const char *b)
{
    if (!a || !b) return (BOOL)(a == b);
    return (BOOL)(strcmp(a, b) == 0);
}

/* Fills e with the Search channel's current page parameters. */
static void historySnapshotSearch(FS3EHistoryEntry *e)
{
    e->searchMode = app->searchMode;

    switch (app->searchMode) {
        case FS3ESEARCH_USER_PROFILE:
        case FS3ESEARCH_FOLLOWERS:
        case FS3ESEARCH_FOLLOWING:
            /* FOLLOWERS/FOLLOWING keep the profile's identity fields
             * (FS3EApp_ShowAccountsList never clears them). */
            e->profileAcct      = NetStrDup(app->searchProfileAcct);
            e->profileAccountId = NetStrDup(app->searchProfileAccountId);
            break;
        case FS3ESEARCH_DISCUSSION:
            e->statusId     = NetStrDup(app->searchDiscussionStatusId);
            e->discussionUp = (UBYTE)(app->searchDiscussionUp ? 1 : 0);
            break;
        case FS3ESEARCH_FAVOURITED_BY:
        case FS3ESEARCH_REBLOGGED_BY:
            e->statusId = NetStrDup(app->searchInteractedStatusId);
            break;
        case FS3ESEARCH_WORD:
        case FS3ESEARCH_ACCOUNT:
        case FS3ESEARCH_INSTANCE:
            /* searchLastQueryText, NOT the live searchWordEditor -- it may
             * already show the NEW query (see that field's comment). */
            e->queryText    = NetStrDup(app->searchLastQueryText);
            e->queryChooser = (app->searchMode == FS3ESEARCH_ACCOUNT)  ? FS3ESEARCHTYPE_PEOPLE
                            : (app->searchMode == FS3ESEARCH_INSTANCE) ? FS3ESEARCHTYPE_SERVER
                            : FS3ESEARCHTYPE_WORD;
            break;
        default:
            break;
    }
}

/* TRUE if the Search channel still shows exactly the page e describes
 * (nothing navigated inside Search since e was pushed), so going back to
 * it is a plain view switch: no re-fetch, scroll restored right away. */
static BOOL historySearchPageIsCurrent(const FS3EHistoryEntry *e)
{
    if (e->searchMode != app->searchMode) return FALSE;

    switch (e->searchMode) {
        case FS3ESEARCH_USER_PROFILE:
        case FS3ESEARCH_FOLLOWERS:
        case FS3ESEARCH_FOLLOWING:
            return historyStrEq(e->profileAcct, app->searchProfileAcct);
        case FS3ESEARCH_DISCUSSION:
            return (BOOL)(historyStrEq(e->statusId, app->searchDiscussionStatusId) &&
                          e->discussionUp == (UBYTE)(app->searchDiscussionUp ? 1 : 0));
        case FS3ESEARCH_FAVOURITED_BY:
        case FS3ESEARCH_REBLOGGED_BY:
            return historyStrEq(e->statusId, app->searchInteractedStatusId);
        case FS3ESEARCH_WORD:
        case FS3ESEARCH_ACCOUNT:
        case FS3ESEARCH_INSTANCE:
            return historyStrEq(e->queryText, app->searchLastQueryText);
        default:
            return TRUE; /* NONE, BLOCKED_USERS/SERVERS: no parameters */
    }
}

void FS3EApp_HistoryPush(void)
{
    FS3EHistoryEntry entry;

    if (s_historyBackInProgress) return;

    /* A real new navigation cancels any scroll restore still waiting for
     * a previous Back's replies. */
    app->historyPendingScrollY  = -1;
    app->historyPendingReplies  = 0;

    memset(&entry, 0, sizeof(entry));
    entry.viewMode = app->viewMode;
    if (entry.viewMode == VIEWMODE_Search)
        historySnapshotSearch(&entry);

    entry.scrollY = 0;
    if (app->tootTimeline)
        GetAttr(TTIMELINE_ScrollY, app->tootTimeline, (ULONG *)&entry.scrollY);

    if (app->historyDepth >= FS3E_HISTORY_MAX) {
        /* Full: drop the oldest (slot 0), shift the rest down. */
        historyFreeEntry(&app->history[0]);
        memmove(&app->history[0], &app->history[1],
                sizeof(FS3EHistoryEntry) * (FS3E_HISTORY_MAX - 1));
        app->history[FS3E_HISTORY_MAX - 1] = entry;
    } else {
        app->history[app->historyDepth++] = entry;
    }
}

void FS3EApp_HistoryClear(void)
{
    UBYTE i;
    for (i = 0; i < app->historyDepth; i++)
        historyFreeEntry(&app->history[i]);
    app->historyDepth          = 0;
    app->historyPendingScrollY = -1;
    app->historyPendingReplies = 0;
}

/* Applies a pending Back-restore scroll position once viewMode's channel
 * has (more) content -- called from the reply handlers that populate a
 * re-fetched page. countsAsReply FALSE for a partial step that is always
 * followed by an FS3ENETQ_TIMELINE reply (the profile header, before the
 * profile's toots): re-applied, not consumed. Otherwise one expected
 * reply is consumed; the pending value is dropped after the last one. */
static void historyApplyPendingScroll(ULONG viewMode, BOOL countsAsReply)
{
    if (app->historyPendingScrollY < 0) return;
    if (app->historyPendingViewMode != viewMode) return;

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ScrollY,
                 (ULONG)app->historyPendingScrollY, TAG_DONE);

    if (!countsAsReply) return;
    if (app->historyPendingReplies > 0) app->historyPendingReplies--;
    if (app->historyPendingReplies == 0)
        app->historyPendingScrollY = -1;
}

/* Rebuilds a Search page by calling back into the entry point that made
 * it (all the usual clearing/fetching runs unchanged); returns the number
 * of FS3ENETQ_TIMELINE-or-equivalent replies its content arrives in, for
 * historyApplyPendingScroll. e's strings may be handed over (set NULL). */
static UBYTE historyReopenSearchPage(FS3EHistoryEntry *e)
{
    switch (e->searchMode) {
        case FS3ESEARCH_USER_PROFILE:
            FS3EApp_OpenProfile(e->profileAcct);
            return 1; /* header (not counted) + one toot page */
        case FS3ESEARCH_DISCUSSION:
            FS3EApp_OpenDiscussion(e->statusId, (BOOL)e->discussionUp);
            return (UBYTE)(e->discussionUp ? 3 : 2);
        case FS3ESEARCH_WORD:
        case FS3ESEARCH_ACCOUNT:
        case FS3ESEARCH_INSTANCE:
            if (app->searchWordEditor)
                FS3EApp_SetSearchBarAttrs(app->searchWordEditor, UTED_Text, (ULONG)e->queryText, TAG_END);
            if (app->searchWordTypeChooser)
                FS3EApp_SetSearchBarAttrs(app->searchWordTypeChooser, CHOOSER_Active, e->queryChooser, TAG_END);
            if (e->searchMode == FS3ESEARCH_ACCOUNT)       FS3EApp_SearchAccount(e->queryText);
            else if (e->searchMode == FS3ESEARCH_INSTANCE) FS3EApp_SearchInstance(e->queryText);
            else                                           FS3EApp_SearchWord(e->queryText);
            return 1;
        case FS3ESEARCH_FOLLOWERS:
        case FS3ESEARCH_FOLLOWING:
            /* ShowFollowers/ShowFollowing read app->searchProfileAcct/
             * AccountId directly: hand the saved identity over first. */
            if (app->searchProfileAcct)      FreeVec(app->searchProfileAcct);
            if (app->searchProfileAccountId) FreeVec(app->searchProfileAccountId);
            app->searchProfileAcct      = e->profileAcct;
            app->searchProfileAccountId = e->profileAccountId;
            e->profileAcct = e->profileAccountId = NULL;
            if (e->searchMode == FS3ESEARCH_FOLLOWERS) FS3EApp_ShowFollowers();
            else                                       FS3EApp_ShowFollowing();
            return 1;
        case FS3ESEARCH_FAVOURITED_BY:
            FS3EApp_ShowFavouritedBy(e->statusId);
            return 1;
        case FS3ESEARCH_REBLOGGED_BY:
            FS3EApp_ShowRebloggedBy(e->statusId);
            return 1;
        case FS3ESEARCH_BLOCKED_USERS:
            FS3EApp_ShowBlockedUsers();
            return 1;
        case FS3ESEARCH_BLOCKED_SERVERS:
            FS3EApp_ShowBlockedServers();
            return 1;
        default:
            /* FS3ESEARCH_NONE: the empty Search tab (before any search this
             * session) -- nothing to fetch, but the channel now holds a
             * later page, so empty it to really show that page again. */
            app->searchMode = FS3ESEARCH_NONE;
            fs3e_setViewModeEx(VIEWMODE_Search, FALSE);
            if (app->tootTimeline)
                SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);
            FS3EApp_CheckConnectionState();
            return 0;
    }
}

/* Back button / Delete key. Pops the newest history entry and reopens
 * that page at the scroll position it was left at:
 *  - a non-Search channel keeps its own content, so it's a plain view
 *    switch plus an immediate scroll (Bookmarks reloads on entry, so its
 *    scroll waits for the reload's reply instead);
 *  - a Search page still on screen in the Search channel (e.g. Search ->
 *    Home -> Back) is likewise just switched to;
 *  - any other Search page is rebuilt from its saved parameters, and the
 *    scroll is applied as its content arrives -- best effort, the content
 *    may have changed on the server meanwhile. */
void FS3EApp_HistoryBack(void)
{
    FS3EHistoryEntry e;
    BOOL immediate;

    if (app->historyDepth == 0) return;
    e = app->history[--app->historyDepth];

    app->historyPendingScrollY = -1;
    app->historyPendingReplies = 0;
    s_historyBackInProgress    = TRUE;

    if (e.viewMode == VIEWMODE_Search) {
        immediate = historySearchPageIsCurrent(&e);
        if (immediate) {
            fs3e_setViewModeEx(VIEWMODE_Search, FALSE);
        } else {
            UBYTE replies;
            /* Set before reopening: a reply can't land before we return to
             * the event loop, but keep the order obvious. */
            app->historyPendingViewMode = VIEWMODE_Search;
            app->historyPendingScrollY  = e.scrollY;
            app->historyPendingReplies  = 1;
            replies = historyReopenSearchPage(&e);
            if (replies == 0) {
                app->historyPendingScrollY = -1;
                immediate = TRUE;
            } else {
                app->historyPendingReplies = replies;
            }
        }
    } else if (e.viewMode == VIEWMODE_Bookmarks) {
        app->historyPendingViewMode = VIEWMODE_Bookmarks;
        app->historyPendingScrollY  = e.scrollY;
        app->historyPendingReplies  = 1;
        immediate = FALSE;
        fs3e_setViewModeEx(VIEWMODE_Bookmarks, FALSE);
    } else {
        immediate = TRUE;
        fs3e_setViewModeEx(e.viewMode, FALSE);
    }

    if (immediate && app->tootTimeline) {
        SetAttrs(app->tootTimeline, TTIMELINE_ScrollY, (ULONG)e.scrollY, TAG_DONE);
        FS3EApp_RefreshTimeline();
    }

    s_historyBackInProgress = FALSE;
    historyFreeEntry(&e);
}

/* Repeating FS3ETimer driving FS3EApp_PollNotifications -- see
 * FS3EApp_RestartNotifPollTimer below. A plain static instance, same
 * ownership convention as fs3eaction.c's s_playModeTimer (caller-owned
 * storage, no allocation in fs3etimer.c itself). */
static FS3ETimer s_notifPollTimer;

static void FS3ENotifPoll_Hook(FS3ETimer *t, ULONG ticks)
{
    (void)t;
    (void)ticks;
    FS3EApp_PollNotifications();
}

/* See fs3erequests.h's own doc comment. */
void FS3EApp_RestartNotifPollTimer(void)
{
    ULONG secs = (ULONG)app->settings.tootCheckIntervalSec;
    if (secs < 5) secs = 5; /* matches fs3esettingsview.c's own gadget clamp, defensive */
    FS3ETimer_Start(&s_notifPollTimer, FS3ENotifPoll_Hook, secs * FS3ETimer_Frequency(), 0);
}

/* See fs3erequests.h's own doc comment. Deliberately reuses
 * FS3ENetNotificationsReq_Alloc/FS3ENetNotificationsReply as-is (see
 * FS3ENETQ_NOTIF_POLL's doc comment in fs3enet.h) -- min_id=
 * app->accountLastSeenNotifId means the server itself only ever returns
 * notifications strictly newer than whatever this account was last marked
 * caught-up-to, so "the reply came back non-empty" is already exactly the
 * "does the user have anything unseen" answer, recomputed fresh from
 * scratch on every poll rather than tracked incrementally -- see the
 * FS3ENETQ_NOTIF_POLL reply case below. */
void FS3EApp_PollNotifications(void)
{
    FS3ENetNotificationsReq *nreq;

    if (!app->accountApiBaseUrl || !app->accountAccessToken) return;
    if (app->notifPollInFlight) return;

    nreq = FS3ENetNotificationsReq_Alloc(FS3ENETPAGE_INITIAL,
               app->accountGeneration, app->accountApiBaseUrl,
               app->accountAccessToken, NULL, app->accountLastSeenNotifId);
    if (!nreq) return;

    if (FS3EApp_NetSend(FS3ENETQ_NOTIF_POLL, nreq, sizeof(*nreq)))
        app->notifPollInFlight = TRUE;
}

/* Opens (or re-opens) a user's profile in the Search channel -- the
 * shared entry point for both TTL_HOT_AVATAR and TTL_HOT_MENTION clicks
 * (a toot author's avatar, or an @mention inside any toot/bio body).
 * acctOrHandle may or may not have a leading '@' (avatar-click data
 * never does, mention-click data always does -- see TTL_HOT_MENTION's
 * comment in fs3etoottimeline.h) -- stripped here so both paths converge
 * on the same acct string /api/v1/accounts/lookup expects.
 *
 * Only starts the lookup; the rest of the flow (header population,
 * avatar fetch, relationship + first toot page) continues in the
 * FS3ENETQ_ACCOUNT_LOOKUP reply handler once the account id is known. */
void FS3EApp_OpenProfile(const char *acctOrHandle)
{
    const char *acct = acctOrHandle;
    FS3ENetAccountLookupReq *req;

    if (!acct || !acct[0]) return;
    if (acct[0] == '@') acct++;
    if (!acct[0]) return;
    if (!app->accountApiBaseUrl) return;

    FS3EApp_HistoryPush();

    if (app->searchProfileAcct)      { FreeVec(app->searchProfileAcct);      app->searchProfileAcct      = NULL; }
    if (app->searchProfileAccountId) { FreeVec(app->searchProfileAccountId); app->searchProfileAccountId = NULL; }
    app->searchProfileAcct = NetStrDup(acct);
    app->searchMode        = FS3ESEARCH_USER_PROFILE;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    /* Mirror the opened profile into the search editor as "user@server" --
     * Mastodon's own "acct" field already has "@server" for remote users,
     * but is bare "user" for local ones (same instance as us), so fill in
     * our own instance's domain in that case. */
    if (app->searchWordEditor) {
        char handle[256];
        if (strchr(acct, '@')) {
            snprintf(handle, sizeof(handle), "%s", acct);
        } else {
            const char *domain = app->accountApiBaseUrl ? app->accountApiBaseUrl : "";
            if (strncmp(domain, "https://", 8) == 0) domain += 8;
            else if (strncmp(domain, "http://", 7) == 0) domain += 7;
            snprintf(handle, sizeof(handle), "%s@%s", acct, domain);
        }
        FS3EApp_SetSearchBarAttrs(app->searchWordEditor, UTED_Text, (ULONG)handle, TAG_END);
    }

    if (!app->searchProfileAcct) return;

    req = FS3ENetAccountLookupReq_Alloc(app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              app->searchProfileAcct);
    if (!req) return;

    FS3EApp_NetSend(FS3ENETQ_ACCOUNT_LOOKUP, req, sizeof(*req));
}

/* Seeds VIEWMODE_User's own profile header (avatar, display name, bio,
 * follower/following counts -- no Follow/Unfollow hot-spot, see
 * TTLProfileHeaderSetup.showFollow) the first time the User tab is shown
 * each session, mirroring FS3EApp_OpenProfile's flow but self-contained:
 * no searchMode/searchProfileAcct/search-stack/search-editor involvement
 * (VIEWMODE_User is its own channel, not a Search-channel navigation), and
 * no Relationship fetch (you can't follow yourself, same reasoning
 * FS3EApp_OpenProfile's own isSelf branch already uses).
 *
 * Called from fs3e_setViewMode() every time VIEWMODE_User is switched to;
 * accountProfileFetched/accountProfileLookupPending (reset on every real
 * account change, see FS3EApp_SetAccount) make repeat switches back to an
 * already-populated User tab a no-op, same role channelPopulatedMask/
 * timelineFetchedMask play for every other channel (User is excluded from
 * that generic mechanism -- see FS3EApp_FetchTimeline's own comment).
 *
 * Only starts the lookup; the header and the profile's own toot page (an
 * FS3ENETPAGE_OLDER page so it lands via TTIMELINE_AppendPost below the
 * header) are both applied from the FS3ENETQ_ACCOUNT_LOOKUP reply handler,
 * same split as FS3EApp_OpenProfile. */
void FS3EApp_ShowOwnProfileHeader(void)
{
    FS3ENetAccountLookupReq *req;

    if (app->accountProfileFetched || app->accountProfileLookupPending) return;
    if (!app->accountApiBaseUrl || !app->accountAcct || !app->accountAcct[0]) return;

    req = FS3ENetAccountLookupReq_Alloc(app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              app->accountAcct);
    if (!req) return;

    app->accountProfileLookupPending = TRUE;
    FS3EApp_NetSend(FS3ENETQ_ACCOUNT_LOOKUP, req, sizeof(*req));
}

/* "Discussion mode" -- shows statusId's toot as the first item in the
 * Search channel, followed by its replies (Mastodon's "descendants"),
 * each flagged isThreadReply (see TTLPostSetup.isThreadReply). Unlike
 * FS3EApp_OpenProfile there's no single atomic "clear + seed" tag, so the
 * channel is cleared proactively here, before any fetch's reply can land
 * (this also resets scrollY to 0 -- see ttl_clear_channel -- which both
 * branches below rely on instead of an explicit ScrollToNewest).
 *
 * includeAncestors FALSE (the common case: TTL_HOT_THREAD/NOTIF_STATUS/
 * QUOTECARD) -- deliberately simple, mirroring the user's own original
 * description: no ancestors (the chain this toot itself replied to), no
 * nested/threaded indentation, no pagination for long discussions -- just
 * "main toot, then its answers below," flat, in server order. Two
 * FS3ENETQ_TIMELINE requests, fired back to back: the main toot
 * (FS3ENET_TLSHAPE_SINGLE, FS3ENETPAGE_INITIAL, lands via AddPost as item 1
 * since the channel is already empty) then its replies
 * (FS3ENET_TLSHAPE_CONTEXT_DESCENDANTS, FS3ENETPAGE_OLDER so it lands via
 * AppendPost below -- same trick FS3EApp_OpenProfile's second request uses
 * for its header).
 *
 * includeAncestors TRUE (TTL_HOT_THREAD_UP) -- the WHOLE thread: this
 * toot's ancestors (the chain it replied to, root first), then the toot
 * itself, then its descendants. THREE requests, all fired as
 * FS3ENETPAGE_OLDER/AppendPost (unlike the FALSE branch's AddPost for the
 * main toot): AppendPost always adds to the tail, so firing ancestors
 * first, then the main toot, then descendants -- into the just-cleared,
 * scrollY==0 channel -- builds up top-to-bottom in exactly that order.
 * FS3ENETPAGE_INITIAL's AddPost (as the FALSE branch uses) would PREPEND
 * the main toot above whatever's already there, landing it above the
 * ancestors instead of after them, so it can't be reused here.
 *
 * Both branches rely on the network process being a single serialized task
 * (see the accountGeneration comment in FS3EApp_HandleNetReply's
 * FS3ENETQ_TIMELINE case) so each reply lands in the order its request was
 * sent, before the next one is even attempted. */
void FS3EApp_OpenDiscussion(const char *statusId, BOOL includeAncestors)
{
    char tl[128];
    FS3ENetTimelineReq *req;

    if (!statusId || !statusId[0]) return;
    if (!app->accountApiBaseUrl) return;

    FS3EApp_HistoryPush();

    if (app->searchDiscussionStatusId) { FreeVec(app->searchDiscussionStatusId); app->searchDiscussionStatusId = NULL; }
    app->searchDiscussionStatusId = NetStrDup(statusId);
    app->searchDiscussionUp       = includeAncestors;
    app->searchMode = FS3ESEARCH_DISCUSSION;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    if (!app->searchDiscussionStatusId) return;

    if (includeAncestors) {
        snprintf(tl, sizeof(tl), "statuses/%s/context", app->searchDiscussionStatusId);
        req = FS3ENetTimelineReq_Alloc(VIEWMODE_Search, FS3ENETPAGE_OLDER,
                  app->accountGeneration, FS3ENET_TLSHAPE_CONTEXT_ANCESTORS,
                  app->accountApiBaseUrl,
                  app->accountAccessToken ? app->accountAccessToken : "",
                  tl, "", "", NULL);
        if (req) FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req));

        snprintf(tl, sizeof(tl), "statuses/%s", app->searchDiscussionStatusId);
        req = FS3ENetTimelineReq_Alloc(VIEWMODE_Search, FS3ENETPAGE_OLDER,
                  app->accountGeneration, FS3ENET_TLSHAPE_SINGLE,
                  app->accountApiBaseUrl,
                  app->accountAccessToken ? app->accountAccessToken : "",
                  tl, "", "", NULL);
        if (req) FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req));

        snprintf(tl, sizeof(tl), "statuses/%s/context", app->searchDiscussionStatusId);
        req = FS3ENetTimelineReq_Alloc(VIEWMODE_Search, FS3ENETPAGE_OLDER,
                  app->accountGeneration, FS3ENET_TLSHAPE_CONTEXT_DESCENDANTS,
                  app->accountApiBaseUrl,
                  app->accountAccessToken ? app->accountAccessToken : "",
                  tl, "", "", NULL);
        if (req) FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req));
        return;
    }

    snprintf(tl, sizeof(tl), "statuses/%s", app->searchDiscussionStatusId);
    req = FS3ENetTimelineReq_Alloc(VIEWMODE_Search, FS3ENETPAGE_INITIAL,
              app->accountGeneration, FS3ENET_TLSHAPE_SINGLE,
              app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              tl, "", "", NULL);
    if (req) FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req));

    snprintf(tl, sizeof(tl), "statuses/%s/context", app->searchDiscussionStatusId);
    req = FS3ENetTimelineReq_Alloc(VIEWMODE_Search, FS3ENETPAGE_OLDER,
              app->accountGeneration, FS3ENET_TLSHAPE_CONTEXT_DESCENDANTS,
              app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              tl, "", "", NULL);
    if (req) FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req));
}

/* Re-fetches one status and patches it in place wherever it's displayed
 * (TTIMELINE_RefreshPost), same request as F5 below. For a change just
 * accepted by the server (edit, poll vote); no-op if it isn't displayed
 * anymore when the reply lands. */
static void FS3EApp_RefreshStatus(const char *statusId)
{
    char tl[128];
    FS3ENetTimelineReq *req;

    if (!statusId || !statusId[0] || !app->tootTimeline || !app->accountApiBaseUrl) return;

    snprintf(tl, sizeof(tl), "statuses/%s", statusId);
    req = FS3ENetTimelineReq_Alloc(app->viewMode, FS3ENETPAGE_INITIAL,
              app->accountGeneration, FS3ENET_TLSHAPE_SINGLE_REFRESH,
              app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              tl, "", statusId, NULL);
    if (req) FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req));
}

/* F5 -- see this function's doc comment in fs3erequests.h. One
 * FS3ENETQ_TIMELINE/SINGLE_REFRESH request per visible toot (Mastodon has
 * no bulk "get statuses by ids" endpoint); each queues at normal priority
 * (see FS3EApp_NetSend's comment) behind whatever's already in flight, and
 * its reply is patched into the timeline by FS3EApp_HandleNetReply's
 * FS3ENET_TLSHAPE_SINGLE_REFRESH branch -- this function never touches the
 * timeline itself, only fires the refetches. Also fires a NEWER-page fetch
 * (see the FS3EApp_FetchTimelinePage call at the end) so a toot posted
 * since this channel was last loaded actually shows up on F5, not just the
 * updated state of what was already visible. */
void FS3EApp_RefreshVisibleToots(void)
{
    TTLVisiblePosts vis;
    ULONG i;

    if (!app->tootTimeline || !app->accountApiBaseUrl) return;

    /* Bookmarks has nothing the loop below can do for it: a newly
     * bookmarked toot was never "visible" in this channel to begin with
     * (see FS3EApp_ReloadBookmarks's own doc comment), so there's no
     * SINGLE_REFRESH request that could ever surface it -- reload the
     * whole channel from scratch instead, same as re-entering the tab. */
    if (app->viewMode == VIEWMODE_Bookmarks) {
        FS3EApp_ReloadBookmarks();
        return;
    }

    memset(&vis, 0, sizeof(vis));
    SetAttrs(app->tootTimeline, TTIMELINE_GetVisiblePosts, (ULONG)&vis, TAG_DONE);

    for (i = 0; i < vis.count; i++) {
        if (vis.entries[i].statusId && vis.entries[i].statusId[0]) {
            char tl[128];
            FS3ENetTimelineReq *req;

            snprintf(tl, sizeof(tl), "statuses/%s", vis.entries[i].statusId);
            /* fs3et_MinId repurposed to carry the postId to patch on
             * reply -- see FS3ENetTimelineReq's doc comment in fs3enet.h. */
            req = FS3ENetTimelineReq_Alloc(app->viewMode, FS3ENETPAGE_INITIAL,
                      app->accountGeneration, FS3ENET_TLSHAPE_SINGLE_REFRESH,
                      app->accountApiBaseUrl,
                      app->accountAccessToken ? app->accountAccessToken : "",
                      tl, "", vis.entries[i].postId, NULL);
            if (req) FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req));
        }
        if (vis.entries[i].postId)   FreeVec(vis.entries[i].postId);
        if (vis.entries[i].statusId) FreeVec(vis.entries[i].statusId);
    }

    /* Also check for anything newer than the current top of this channel --
     * same FS3ENETPAGE_NEWER fetch the pinned "Look for something new" row
     * (TTL_HOT_LOAD_NEWER) fires, reused here so F5 actually surfaces a
     * toot posted since the channel was last loaded instead of only
     * refreshing the state (favs/boosts/edits) of what's already on
     * screen. FS3EApp_FetchTimelinePage already no-ops correctly per
     * channel on its own (News: no NEWER concept; Search word/hashtag
     * sub-mode: no timeline path; empty channel: no TTIMELINE_NewestPostId
     * to page from yet; already in flight: newerPageInFlightMask), so no
     * extra gating needed here. Bookmarks never reaches this line (see the
     * early return above) -- FS3EApp_ReloadBookmarks already does a full
     * reload, which covers the same "pick up anything new" need. */
    FS3EApp_FetchTimelinePage(app->viewMode, FS3ENETPAGE_NEWER);
}

/* TTL_HOT_TRANSLATE click, "not cached yet" branch (see that hot-spot's own
 * doc comment in fs3etoottimeline.h) -- fires FS3ENETQ_TRANSLATE_STATUS
 * targeting the OS's own preferred language. The "already cached, just
 * toggle" branch needs no network call at all -- see friendsh3ep.c's
 * TTL_HOT_TRANSLATE case, which calls TIMELINE_ApplyTranslation directly
 * instead of this function. postId is the status to translate (the
 * hot-spot's own targetId, see ttl_notify_hotspot). */
void FS3EApp_TranslateStatus(const char *postId)
{
    const char *osLang = FS3EOSLocale_LanguageCode();
    FS3ENetTranslateStatusReq *req;

    if (!postId || !postId[0]) return;
    if (!app->accountApiBaseUrl || !app->accountAccessToken || !app->accountAccessToken[0]) return;

    req = FS3ENetTranslateStatusReq_Alloc(app->accountApiBaseUrl, app->accountAccessToken,
                                          postId, osLang);
    if (!req) return;

    FS3EApp_NetSend(FS3ENETQ_TRANSLATE_STATUS, req, sizeof(*req));
}

/* Index into the MSG_SEARCHV_WAIT1..4 rotation -- bumped once per search
 * fired below, NOT on every FS3EApp_CheckConnectionState call (that runs on
 * all sorts of unrelated state changes too, e.g. login phase or account
 * changes; incrementing here would rotate the message mid-search for no
 * reason instead of picking one per search).
 *
 * Not static: FS3EApp_CheckConnectionState (friendsh3ep.c) reads this to
 * pick which wait message to show -- see the extern declaration there. */
ULONG s_searchWaitMsgIdx = 0;

/* Word/hashtag search -- the Enter-pressed handler on the search line (see
 * GID_SEARCH_WORD_EDITOR in the main event loop) calls this for any query
 * that doesn't look like a "name@server" user handle. Mirrors
 * FS3EApp_OpenDiscussion() exactly: clears the Search channel synchronously
 * (no profile header, just a flat status list, same as discussion mode),
 * then fires one FS3ENETQ_TIMELINE request through the
 * FS3ENET_TLSHAPE_SEARCH_STATUSES shape (GET /api/v2/search, see
 * FS3EMastodon_GetTimeline). query is raw UTF-8 text, NOT URL-encoded --
 * FS3ENet_HandleTimeline (network process) does that itself from
 * fs3et_SearchQuery. No pagination yet (single page, FS3ENETPAGE_INITIAL
 * only): TTIMELINE_LoadOlderNeeded/TTL_HOT_LOAD_NEWER route through ViewModeTimeline(), which
 * has no FS3ESEARCH_WORD case, so they're a harmless no-op for now. */
void FS3EApp_SearchWord(const char *query)
{
    char tl[64];
    FS3ENetTimelineReq *req;

    if (!query || !query[0]) return;
    if (!app->accountApiBaseUrl) return;

    FS3EApp_HistoryPush();

    if (app->searchProfileAcct)        { FreeVec(app->searchProfileAcct);        app->searchProfileAcct        = NULL; }
    if (app->searchProfileAccountId)   { FreeVec(app->searchProfileAccountId);   app->searchProfileAccountId   = NULL; }
    if (app->searchDiscussionStatusId) { FreeVec(app->searchDiscussionStatusId); app->searchDiscussionStatusId = NULL; }
    if (app->searchInstanceDomain)     { FreeVec(app->searchInstanceDomain);     app->searchInstanceDomain     = NULL; }
    app->searchInstanceBlocked = FALSE;
    if (app->searchLastQueryText)      { FreeVec(app->searchLastQueryText);      app->searchLastQueryText      = NULL; }
    app->searchLastQueryText = NetStrDup(query);
    app->searchMode = FS3ESEARCH_WORD;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    snprintf(tl, sizeof(tl), "search?type=statuses&limit=20");
    req = FS3ENetTimelineReq_Alloc(VIEWMODE_Search, FS3ENETPAGE_INITIAL,
              app->accountGeneration, FS3ENET_TLSHAPE_SEARCH_STATUSES,
              app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              tl, "", "", query);
    if (req && FS3EApp_NetSend(FS3ENETQ_TIMELINE, req, sizeof(*req))) {
        /* Marks the Search channel "fetching" so
         * FS3EApp_CheckConnectionState shows one of the search wait
         * messages instead of "Updating..." -- cleared the same way every
         * other channel's INITIAL fetch already is, in the generic
         * FS3ENETQ_TIMELINE reply handler. */
        app->timelineFetchedMask |= (1UL << VIEWMODE_Search);
        s_searchWaitMsgIdx++;
        FS3EApp_CheckConnectionState();
    }
}

/* Fuzzy account search -- "Search People" menu item, reusing whatever text
 * is currently in the search bar (see Action_SearchPeople in fs3eaction.c).
 * Mirrors FS3EApp_SearchWord exactly: no profile header, flat list, single
 * page -- just a different request type (FS3ENETQ_ACCOUNTS_LIST) and result
 * row kind (TTLAccountRow_Class instead of a toot). */
void FS3EApp_SearchAccount(const char *query)
{
    FS3ENetAccountsListReq *req;

    if (!query || !query[0]) return;
    if (!app->accountApiBaseUrl) return;

    FS3EApp_HistoryPush();

    if (app->searchProfileAcct)        { FreeVec(app->searchProfileAcct);        app->searchProfileAcct        = NULL; }
    if (app->searchProfileAccountId)   { FreeVec(app->searchProfileAccountId);   app->searchProfileAccountId   = NULL; }
    if (app->searchDiscussionStatusId) { FreeVec(app->searchDiscussionStatusId); app->searchDiscussionStatusId = NULL; }
    if (app->searchInstanceDomain)     { FreeVec(app->searchInstanceDomain);     app->searchInstanceDomain     = NULL; }
    app->searchInstanceBlocked = FALSE;
    if (app->searchLastQueryText)      { FreeVec(app->searchLastQueryText);      app->searchLastQueryText      = NULL; }
    app->searchLastQueryText = NetStrDup(query);
    app->searchMode = FS3ESEARCH_ACCOUNT;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    req = FS3ENetAccountsListReq_Alloc(FS3ENET_ACCLIST_SEARCH,
              app->accountGeneration, app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              "", query);
    if (req && FS3EApp_NetSend(FS3ENETQ_ACCOUNTS_LIST, req, sizeof(*req))) {
        app->timelineFetchedMask |= (1UL << VIEWMODE_Search);
        s_searchWaitMsgIdx++;
        FS3EApp_CheckConnectionState();
    }
}

/* Strips a leading '@'/whitespace and a trailing slash/whitespace from
 * user-typed server text, and adds the "https://" scheme if it's missing --
 * the common case is a bare domain ("mastodon.social"), not a full URL.
 * outUrl is a caller-owned buffer; truncates rather than overflows it (a
 * domain long enough to matter here isn't realistic). Shared by
 * FS3EApp_SearchInstance below. */
static void FS3EInstance_NormalizeUrl(const char *raw, char *outUrl, ULONG outUrlSize)
{
    const char *s = raw;
    ULONG len;

    while (*s == ' ' || *s == '\t' || *s == '@') s++;
    len = (ULONG)strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '/'))
        len--;

    if (strncmp(s, "https://", 8) == 0 || strncmp(s, "http://", 7) == 0)
        snprintf(outUrl, outUrlSize, "%.*s", (int)len, s);
    else
        snprintf(outUrl, outUrlSize, "https://%.*s", (int)len, s);
}

/* Appends a formatted fragment at *p (bounded by end), same "cursor +
 * remaining size" idiom snprintf-chaining elsewhere in this codebase uses,
 * just varargs so FS3EInstance_BuildInfoText below doesn't need a
 * strlen()+strncat() dance after every single field. Silently truncates
 * (never overruns) if the info text somehow runs past bufSize -- see that
 * function's own buffer size for how generous a margin that leaves in
 * practice. */
static void FS3EInstance_Appendf(char **p, char *end, const char *fmt, ...)
{
    va_list ap;
    int n;

    if (*p >= end) return;

    va_start(ap, fmt);
    n = vsnprintf(*p, (ULONG)(end - *p), fmt, ap);
    va_end(ap);

    if (n > 0) {
        if (*p + n > end) *p = end;
        else *p += n;
    }
}

/* Formats every FS3ENetInstanceDetailsReply field worth showing into one
 * plain-text blob for TTLInstanceHeaderSetup.body -- TootTimeline itself
 * doesn't interpret any of this, it just word-wraps and draws it like a
 * bio (see fs3etoottimeline_instance.c). Only server-CONFIRMED fields are
 * shown (the *Known flags) -- a field the server didn't answer (e.g. an
 * old server with no configuration.translation block) is simply omitted,
 * never presented as a confirmed "no" (same rule FS3ENETQ_INSTANCE_INFO's
 * own fs3eii_Known already follows for the char limit). */
static void FS3EInstance_BuildInfoText(char *buf, ULONG bufSize,
                                       const FS3ENetInstanceDetailsReply *r)
{
    char *p = buf;
    char *end = buf + bufSize;
    ULONG i;

    *p = '\0';

    if (r->fs3eid_Description && r->fs3eid_Description[0])
        FS3EInstance_Appendf(&p, end, "%s\n\n", r->fs3eid_Description);

    if (r->fs3eid_MaxCharsKnown) {
        FS3EInstance_Appendf(&p, end, LOC(MSG_INST_MAXLENGTH),
                              (unsigned long)r->fs3eid_MaxChars);
        FS3EInstance_Appendf(&p, end, "\n");
    }

    if (r->fs3eid_MaxMediaAttachments > 0) {
        FS3EInstance_Appendf(&p, end, LOC(MSG_INST_ATTACHMENTS),
                              (unsigned long)r->fs3eid_MaxMediaAttachments);
        if (r->fs3eid_ImageSizeLimit > 0) {
            FS3EInstance_Appendf(&p, end, ", ");
            FS3EInstance_Appendf(&p, end, LOC(MSG_INST_IMAGESIZE),
                                  (unsigned long)(r->fs3eid_ImageSizeLimit / (1024UL * 1024UL)));
        }
        if (r->fs3eid_VideoSizeLimit > 0) {
            FS3EInstance_Appendf(&p, end, ", ");
            FS3EInstance_Appendf(&p, end, LOC(MSG_INST_VIDEOSIZE),
                                  (unsigned long)(r->fs3eid_VideoSizeLimit / (1024UL * 1024UL)));
        }
        FS3EInstance_Appendf(&p, end, "\n");
    }

    if (r->fs3eid_PollMaxOptions > 0) {
        FS3EInstance_Appendf(&p, end, LOC(MSG_INST_POLLS),
                              (unsigned long)r->fs3eid_PollMaxOptions);
        if (r->fs3eid_PollMaxExpirationSecs > 0) {
            FS3EInstance_Appendf(&p, end, ", ");
            FS3EInstance_Appendf(&p, end, LOC(MSG_INST_POLLDAYS),
                                  (unsigned long)(r->fs3eid_PollMaxExpirationSecs / 86400UL));
        }
        FS3EInstance_Appendf(&p, end, "\n");
    }

    if (r->fs3eid_TranslationKnown)
        FS3EInstance_Appendf(&p, end, "%s\n",
                              LOC(r->fs3eid_TranslationEnabled ? MSG_INST_TRANSLATION_YES
                                                               : MSG_INST_TRANSLATION_NO));

    if (r->fs3eid_RegistrationsKnown)
        FS3EInstance_Appendf(&p, end, "%s\n",
                              LOC(!r->fs3eid_RegistrationsEnabled ? MSG_INST_REG_CLOSED
                                  : r->fs3eid_ApprovalRequired    ? MSG_INST_REG_APPROVAL
                                                                  : MSG_INST_REG_OPEN));

    if (r->fs3eid_UserCountKnown || r->fs3eid_ActiveMonthUsersKnown) {
        FS3EInstance_Appendf(&p, end, "%s ", LOC(MSG_INST_USERS));
        if (r->fs3eid_UserCountKnown)
            FS3EInstance_Appendf(&p, end, LOC(MSG_INST_USERS_TOTAL),
                                  (unsigned long)r->fs3eid_UserCount);
        if (r->fs3eid_ActiveMonthUsersKnown) {
            if (r->fs3eid_UserCountKnown) FS3EInstance_Appendf(&p, end, ", ");
            FS3EInstance_Appendf(&p, end, LOC(MSG_INST_USERS_ACTIVE),
                                  (unsigned long)r->fs3eid_ActiveMonthUsers);
        }
        FS3EInstance_Appendf(&p, end, "\n");
    }

    if (r->fs3eid_StatusCountKnown) {
        FS3EInstance_Appendf(&p, end, LOC(MSG_INST_STATUSES), (unsigned long)r->fs3eid_StatusCount);
        FS3EInstance_Appendf(&p, end, "\n");
    }

    if ((r->fs3eid_ContactEmail && r->fs3eid_ContactEmail[0]) ||
        (r->fs3eid_ContactAccount && r->fs3eid_ContactAccount[0]))
    {
        FS3EInstance_Appendf(&p, end, "\n%s", LOC(MSG_INST_CONTACT));
        if (r->fs3eid_ContactEmail && r->fs3eid_ContactEmail[0])
            FS3EInstance_Appendf(&p, end, " %s", r->fs3eid_ContactEmail);
        if (r->fs3eid_ContactAccount && r->fs3eid_ContactAccount[0])
            FS3EInstance_Appendf(&p, end, "%s@%s",
                                  (r->fs3eid_ContactEmail && r->fs3eid_ContactEmail[0]) ? "," : "",
                                  r->fs3eid_ContactAccount);
        FS3EInstance_Appendf(&p, end, "\n");
    }

    if (r->fs3eid_RuleCount > 0) {
        FS3EInstance_Appendf(&p, end, "\n%s\n", LOC(MSG_INST_RULES));
        for (i = 0; i < r->fs3eid_RuleCount; i++)
            FS3EInstance_Appendf(&p, end, "%lu. %s\n", (unsigned long)(i + 1), r->fs3eid_Rules[i]);
    }
}

/*
 * "Tell me about this server" lookup -- typing a bare domain (or a full
 * https://... URL) into the search bar with the "Server" chooser entry
 * selected (see FS3ESEARCHTYPE_SERVER, friendsh3ep.c), or invoked directly
 * for the connected account's own instance (see the "About This Server"
 * menu item). Works for ANY reachable Mastodon-API-compatible server, not
 * just the connected account's own -- FS3ENETQ_INSTANCE_DETAILS needs no
 * access token (see its own doc comment in fs3enet.h), so this works even
 * logged out.
 *
 * Mirrors FS3EApp_SearchWord/SearchAccount: pushes the search stack, clears
 * the Search channel (so the waiting screen shows while the lookup is in
 * flight, same as any other search mode), fires the request. The rest of
 * the flow -- formatting the info text and applying
 * TTIMELINE_ShowInstanceInfo -- happens in the FS3ENETQ_INSTANCE_DETAILS
 * reply handler (FS3EApp_HandleNetReply) once the server has answered.
 */
void FS3EApp_SearchInstance(const char *domainOrUrl)
{
    char apiBaseUrl[256];
    FS3ENetInstanceDetailsReq *req;

    if (!domainOrUrl || !domainOrUrl[0]) return;

    FS3EInstance_NormalizeUrl(domainOrUrl, apiBaseUrl, sizeof(apiBaseUrl));
    if (!apiBaseUrl[0]) return;

    FS3EApp_HistoryPush();

    if (app->searchProfileAcct)        { FreeVec(app->searchProfileAcct);        app->searchProfileAcct        = NULL; }
    if (app->searchProfileAccountId)   { FreeVec(app->searchProfileAccountId);   app->searchProfileAccountId   = NULL; }
    if (app->searchDiscussionStatusId) { FreeVec(app->searchDiscussionStatusId); app->searchDiscussionStatusId = NULL; }
    if (app->searchInstanceDomain)     { FreeVec(app->searchInstanceDomain);     app->searchInstanceDomain     = NULL; }
    app->searchInstanceBlocked = FALSE;
    if (app->searchLastQueryText)      { FreeVec(app->searchLastQueryText);      app->searchLastQueryText      = NULL; }
    app->searchLastQueryText = NetStrDup(domainOrUrl);
    app->searchMode = FS3ESEARCH_INSTANCE;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    req = FS3ENetInstanceDetailsReq_Alloc(apiBaseUrl);
    if (req && FS3EApp_NetSend(FS3ENETQ_INSTANCE_DETAILS, req, sizeof(*req))) {
        app->timelineFetchedMask |= (1UL << VIEWMODE_Search);
        s_searchWaitMsgIdx++;
        FS3EApp_CheckConnectionState();
    }
}

/* Followers/following list for whichever profile is currently open in the
 * Search channel (app->searchProfileAccountId), OR the connected account's
 * own block list (kind==FS3ENET_ACCLIST_BLOCKS, no profile involved --
 * there's no single "whose list" to name, it's always your own, so
 * searchProfileAccountId is neither required nor read for that kind).
 * Called from clicking "N Followers"/"N Following" on a profile
 * (TTL_HOT_FOLLOWERS_LIST/FOLLOWING_LIST, see
 * ttl_profile_header_build_hotspots) or from the FriendSh3ep menu's
 * "Blocked Users..." (Action_ShowBlockedUsers, fs3eaction.c). Unlike
 * FS3EApp_SearchWord/SearchAccount/OpenDiscussion, deliberately does NOT
 * clear searchProfileAcct/AccountId for the FOLLOWERS/FOLLOWING case --
 * both are still needed (to build this request, and because the user is
 * conceptually still "in" that profile, e.g. if they back out of the list). */
static void FS3EApp_ShowAccountsList(ULONG kind, ULONG searchMode)
{
    FS3ENetAccountsListReq *req;
    const char *accountId = "";

    if (kind == FS3ENET_ACCLIST_FOLLOWERS || kind == FS3ENET_ACCLIST_FOLLOWING) {
        if (!app->searchProfileAccountId || !app->searchProfileAccountId[0]) return;
        accountId = app->searchProfileAccountId;
    } else if (kind == FS3ENET_ACCLIST_BLOCKS) {
        /* Unlike a public followers/following list, GET /api/v1/blocks
         * always needs real credentials -- there is no anonymous "someone
         * else's blocks" to view. */
        if (!app->accountAccessToken || !app->accountAccessToken[0]) return;
    }
    if (!app->accountApiBaseUrl) return;

    FS3EApp_HistoryPush();

    app->searchMode = searchMode;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    req = FS3ENetAccountsListReq_Alloc(kind,
              app->accountGeneration, app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              accountId, "");
    if (req && FS3EApp_NetSend(FS3ENETQ_ACCOUNTS_LIST, req, sizeof(*req))) {
        app->timelineFetchedMask |= (1UL << VIEWMODE_Search);
        s_searchWaitMsgIdx++;
        FS3EApp_CheckConnectionState();
    }
}

void FS3EApp_ShowFollowers(void)
{
    FS3EApp_ShowAccountsList(FS3ENET_ACCLIST_FOLLOWERS, FS3ESEARCH_FOLLOWERS);
}

void FS3EApp_ShowFollowing(void)
{
    FS3EApp_ShowAccountsList(FS3ENET_ACCLIST_FOLLOWING, FS3ESEARCH_FOLLOWING);
}

void FS3EApp_ShowBlockedUsers(void)
{
    FS3EApp_ShowAccountsList(FS3ENET_ACCLIST_BLOCKS, FS3ESEARCH_BLOCKED_USERS);
}

/* Blocked servers -- unlike Blocked Users this is NOT an accounts list at
 * all (GET /api/v1/domain_blocks returns a bare array of domain strings,
 * not Account objects), so it can't go through FS3EApp_ShowAccountsList /
 * FS3ENET_ACCLIST_* -- it fires FS3ENETQ_DOMAIN_BLOCKS directly instead,
 * with its own reply handler below. */
void FS3EApp_ShowBlockedServers(void)
{
    FS3ENetDomainBlocksReq *req;

    if (!app->accountAccessToken || !app->accountAccessToken[0]) return;
    if (!app->accountApiBaseUrl) return;

    FS3EApp_HistoryPush();

    app->searchMode = FS3ESEARCH_BLOCKED_SERVERS;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    req = FS3ENetDomainBlocksReq_Alloc(app->accountGeneration,
              app->accountApiBaseUrl, app->accountAccessToken);
    if (req && FS3EApp_NetSend(FS3ENETQ_DOMAIN_BLOCKS, req, sizeof(*req))) {
        app->timelineFetchedMask |= (1UL << VIEWMODE_Search);
        s_searchWaitMsgIdx++;
        FS3EApp_CheckConnectionState();
    }
}

/* "Who favourited/boosted this toot" -- Timeline menu actions (see
 * Action_TimelineWhoFaved/WhoBoosted, fs3eaction.c), acting on whichever
 * toot is "selected" per TootTimeline's own TTIMELINE_SelectedPostId --
 * same "selected" concept Action_TimelineCopyText already reads via
 * TTIMELINE_CopySelectedText (whichever post the last mouse-down landed
 * on, or the topmost visible post before any click). Same flat account-row
 * list shape FS3EApp_ShowAccountsList already gives FOLLOWERS/FOLLOWING/
 * BLOCKS -- GET /api/v1/statuses/:id/favourited_by or .../reblogged_by,
 * single page only (see FS3ENET_ACCLIST_FAVOURITED_BY's own doc comment in
 * fs3enet.h), no profile header, pinned "Favourited by"/"Boosted by" title
 * instead of "Followers for @user" (see the FS3ENETQ_ACCOUNTS_LIST reply
 * handler's title-building block). Deliberately its own small function
 * rather than routed through FS3EApp_ShowAccountsList -- that helper's
 * FOLLOWERS/FOLLOWING/BLOCKS branches are all tied to profile-page or
 * connected-account state (searchProfileAccountId / "always your own"),
 * neither of which fits a request keyed by a STATUS id instead. */
static void FS3EApp_ShowInteractedBy(ULONG kind, ULONG searchMode, const char *statusId)
{
    FS3ENetAccountsListReq *req;

    if (!statusId || !statusId[0]) return;
    if (!app->accountApiBaseUrl) return;

    FS3EApp_HistoryPush();

    /* statusId may point into the history entry being restored (see
     * FS3EApp_HistoryBack), so copy before freeing the old one. */
    {
        char *copy = NetStrDup(statusId);
        if (app->searchInteractedStatusId) FreeVec(app->searchInteractedStatusId);
        app->searchInteractedStatusId = copy;
    }
    app->searchMode = searchMode;

    fs3e_setViewModeEx(VIEWMODE_Search, FALSE);

    if (app->tootTimeline)
        SetAttrs(app->tootTimeline, TTIMELINE_ClearPosts, TRUE, TAG_DONE);

    req = FS3ENetAccountsListReq_Alloc(kind,
              app->accountGeneration, app->accountApiBaseUrl,
              app->accountAccessToken ? app->accountAccessToken : "",
              statusId, "");
    if (req && FS3EApp_NetSend(FS3ENETQ_ACCOUNTS_LIST, req, sizeof(*req))) {
        app->timelineFetchedMask |= (1UL << VIEWMODE_Search);
        s_searchWaitMsgIdx++;
        FS3EApp_CheckConnectionState();
    }
}

void FS3EApp_ShowFavouritedBy(const char *statusId)
{
    FS3EApp_ShowInteractedBy(FS3ENET_ACCLIST_FAVOURITED_BY, FS3ESEARCH_FAVOURITED_BY, statusId);
}

void FS3EApp_ShowRebloggedBy(const char *statusId)
{
    FS3EApp_ShowInteractedBy(FS3ENET_ACCLIST_REBLOGGED_BY, FS3ESEARCH_REBLOGGED_BY, statusId);
}

/* GID_LOGIN_LOGIN_BUTTON -- start a fresh OAuth flow for whatever server is
 * typed into the login window. With multi-account support this means "add
 * another account", not "log out of the current one", so only the interim
 * login state (any half-finished previous flow) is discarded here; the
 * currently active account (app->accountXXX) is left untouched. Switching
 * to an already-known account is the acclistGroup listbrowser's job
 * (FS3EApp_SwitchAccount), not this button. */
void FS3EApp_LoginStart(void)
{
    char serverBuf[256];
    const char *server = NormalizeServerUrl(
        FS3ELoginView_GetANSIServer(&app->loginView),
        serverBuf, sizeof(serverBuf));

    FS3EApp_FreeLoginState(); /* also sets loginPhase = IDLE */
    if (server && server[0]) {
        FS3ENetLoginStartReq *req = FS3ENetLoginStartReq_Alloc(server);
        if (req) {
            if (app->loginApiBaseUrl) FreeVec(app->loginApiBaseUrl);
            app->loginApiBaseUrl = NetStrDup(server);
            if (FS3EApp_NetSend(FS3ENETQ_LOGIN_START, req, sizeof(*req))) {
                app->loginPhase = FS3ELOGIN_WAITING_START;
                FS3EApp_CheckConnectionState();
            }
        }
    }
}

/* GID_LOGIN_ANON_BUTTON -- connect to whatever server is typed into the
 * login window with no OAuth round-trip at all: apiBaseUrl is set,
 * accessToken is deliberately left "" (see FS3EACCOUNT_ANON_ACCT's doc
 * comment in fs3eaccounts.h for why this is the app-wide "not logged in"
 * convention, not NULL). Mirrors FS3EApp_LoginStart()'s "add another
 * account, don't touch the current one's session" semantics -- switching
 * to an already-known row is still the acclistGroup listbrowser's job. No
 * server round-trip happens here at all (nothing to authenticate), so this
 * is instant; FS3EApp_SetAccount()'s own account-change side effects
 * (FS3ENETQ_INSTANCE_INFO fetch, clearing stale per-account state) double
 * as a lightweight "does this even look like a real server" signal without
 * a dedicated check. */
void FS3EApp_ConnectAnonymously(void)
{
    char serverBuf[256];
    const char *server = NormalizeServerUrl(
        FS3ELoginView_GetANSIServer(&app->loginView),
        serverBuf, sizeof(serverBuf));

    if (!server || !server[0]) return;

    FS3EApp_FreeLoginState(); /* discard any half-finished OAuth flow, same as LoginStart */

    FS3EApp_SetAccount(server, "", "", FS3EACCOUNT_ANON_ACCT, "", "");
    FS3EApp_SaveAccount();

    /* Without this, the previous account's timelineFetchedMask/
     * channelPopulatedMask bits are still set, so FS3EApp_FetchTimeline()
     * below (via fs3e_setViewMode) silently no-ops thinking Local/Fed
     * already have their first page -- the old server's toots just sit
     * there, looking like the connection never changed even though
     * accountApiBaseUrl/accountAccessToken (and the list's highlighted
     * row) already did. Same reset FS3EApp_SwitchAccount()/
     * FS3EApp_DeleteSelectedAccount() apply for the exact same reason. */
    FS3EApp_ResetPerAccountState();

    FS3EApp_RefreshLoginAccountsList();
    FS3ELoginView_ClearFields(&app->loginView);
    FS3ELoginView_Close(&app->loginView);

    /* Home would just show "No account." forever under an anonymous
     * token -- Local is the channel that actually works with one. No
     * history push: the page being left belonged to the previous account
     * (its history was just cleared by FS3EApp_ResetPerAccountState). */
    fs3e_setViewModeEx(VIEWMODE_Local, FALSE);
}

/* GID_LOGIN_SUBMIT_CODE_BUTTON -- exchange the pasted OOB code for an access
 * token, completing the OAuth flow FS3EApp_LoginStart() began. */
void FS3EApp_LoginSubmitCode(void)
{
    const char *code = FS3ELoginView_GetANSICode(&app->loginView);
    if (app->loginPhase == FS3ELOGIN_WAITING_CODE &&
        code && code[0] &&
        app->loginApiBaseUrl &&
        app->loginClientId && app->loginClientSecret)
    {
        FS3ENetLoginFinishReq *req =
            FS3ENetLoginFinishReq_Alloc(
                app->loginApiBaseUrl,
                app->loginClientId,
                app->loginClientSecret,
                code);
        if (req) {
            if (FS3EApp_NetSend(FS3ENETQ_LOGIN_FINISH, req, sizeof(*req))) {
                app->loginPhase = FS3ELOGIN_WAITING_FINISH;
                FS3EApp_CheckConnectionState();
            }
        }
    }
}

/* Maps one FS3ENetStatus's fields into post -- shared by FS3ENETQ_TIMELINE's
 * normal per-status AddPost/AppendPost loop and its FS3ENET_TLSHAPE_SINGLE_REFRESH
 * branch below, so the mapping is never hand-duplicated. Caller must
 * memset *post to 0 first, and is responsible for post->isThreadReply and
 * post->viewModeBits (neither is a property of the status itself) -- and,
 * for a REFRESH reply, for overriding post->postId afterward (see
 * FS3ENetTimelineReply.fs3et_RefreshPostId's doc comment in fs3enet.h). */
/* ---- Custom emoji substitution for mapped posts -------------------------
 *
 * Every user-written text shown in the timeline (toot body, display names
 * of the author / booster / quoted author / notification actor, profile
 * bio) gets its ":shortcode:" replaced by private codepoints (see
 * fs3ecustomemoji.h), each with the emoji table of the JSON object it came
 * from -- shortcodes are per server, and a booster or a quoted author may
 * be on another server than the toot.
 *
 * TootTimeline copies every string of a TTLPostSetup / TTLProfileHeaderSetup
 * when it's applied, which every caller does before mapping the next one:
 * so the substituted copies only live until the next emojiScratchReset(),
 * called at the start of each mapping. */
#define FS3E_EMOJI_SCRATCH_MAX 8
static char *s_emojiScratch[FS3E_EMOJI_SCRATCH_MAX];

static void emojiScratchReset(void)
{
    int i;
    for (i = 0; i < FS3E_EMOJI_SCRATCH_MAX; i++) {
        if (s_emojiScratch[i]) { FreeVec(s_emojiScratch[i]); s_emojiScratch[i] = NULL; }
    }
}

/* text with its custom emojis from table (packed "shortcode\0url\0...")
 * substituted, or text itself if there's nothing to substitute (or no free
 * scratch slot). Valid until the next emojiScratchReset(). */
static const char *emojiSub(const char *text, const char *table)
{
    int   i;
    char *r;

    if (!text || !text[0] || !table || !table[0]) return text;
    for (i = 0; i < FS3E_EMOJI_SCRATCH_MAX && s_emojiScratch[i]; i++) ;
    if (i >= FS3E_EMOJI_SCRATCH_MAX) return text;

    r = FS3ECustomEmoji_Substitute(text, table);
    if (!r) return text;
    s_emojiScratch[i] = r;
    return r;
}

/* See fs3erequests.h. */
void FS3EApp_FreeEmojiScratch(void)
{
    emojiScratchReset();
}

static void FS3EApp_MapStatusToPostSetup(TTLPostSetup *post, const FS3ENetStatus *st)
{
    ULONG mi;

    emojiScratchReset();

    post->username = st->fmas_DisplayName[0] ? st->fmas_DisplayName : st->fmas_Acct;
    post->acct     = st->fmas_Acct;
    /* Compares the ORIGINAL author's acct, not the booster's
     * (fmas_BoostByAcct) -- boosting someone else's toot must not grant
     * Modify/Delete on it. See TTLPostSetup.isOwn. */
    post->isOwn       = (st->fmas_Acct && app->accountAcct &&
                          !strcmp(st->fmas_Acct, app->accountAcct));
    post->body        = emojiSub(st->fmas_Content, st->fmas_Emojis);
    if (st->fmas_DisplayName[0])
        post->username = emojiSub(st->fmas_DisplayName, st->fmas_Emojis);
    post->timestamp   = st->fmas_CreatedAt;
    post->boostBy     = emojiSub(st->fmas_BoostBy, st->fmas_BoostByEmojis);
    post->boostByAcct = st->fmas_BoostByAcct;
    post->avatarURL   = st->fmas_AvatarURL;
    post->postId      = st->fmas_Id;
    post->targetId    = st->fmas_TargetId;
    post->repliesCount    = st->fmas_RepliesCount;
    post->reblogsCount    = st->fmas_ReblogsCount;
    post->favouritesCount = st->fmas_FavouritesCount;
    post->favourited      = st->fmas_Favourited;
    post->reblogged       = st->fmas_Reblogged;
    post->bookmarked      = st->fmas_Bookmarked;
    post->quotable        = st->fmas_Quotable;
    post->isReply         = st->fmas_IsReply;
    post->sensitive       = st->fmas_Sensitive;

    /* "Translate" hot-spot -- offered only when the CONNECTED account's own
     * server confirmed it supports server-side translation (see
     * app->accountTranslationEnabled/Known, FS3ENETQ_INSTANCE_INFO) AND the
     * server told us this status' own language AND we could detect the
     * OS's preferred language (FS3EOSLocale_LanguageCode) AND the two
     * differ -- a toot already in the reader's own language has nothing
     * useful to translate. Case-sensitive compare is fine: both sides are
     * server/OS-supplied lowercase ISO 639 codes ("en", "fr", ...), never
     * user-typed text. */
    {
        const char *osLang = FS3EOSLocale_LanguageCode();
        post->language     = st->fmas_Language;
        post->canTranslate = (app->accountTranslationKnown && app->accountTranslationEnabled &&
                               st->fmas_Language && st->fmas_Language[0] &&
                               osLang && osLang[0] &&
                               strcmp(st->fmas_Language, osLang) != 0);
    }

    post->hasQuote        = st->fmas_HasQuote;
    post->quoteId         = st->fmas_QuoteId;
    post->quoteAuthorName = emojiSub(st->fmas_QuoteAuthorName, st->fmas_QuoteEmojis);
    post->quoteAuthorAcct = st->fmas_QuoteAuthorAcct;
    post->quoteAvatarURL  = st->fmas_QuoteAvatarURL;
    post->quoteBody       = emojiSub(st->fmas_QuoteContent, st->fmas_QuoteEmojis);
    post->quoteTimestamp  = st->fmas_QuoteCreatedAt;

    for (mi = 0; mi < st->fmas_MediaCount && mi < TTL_POST_MAX_MEDIA; mi++) {
        post->mediaUrls[mi]      = st->fmas_MediaUrls[mi];
        post->mediaAudioUrls[mi] = st->fmas_MediaAudioUrls[mi];
        post->mediaVideoUrls[mi] = st->fmas_MediaVideoUrls[mi];
        post->mediaIds[mi]  = st->fmas_MediaIds[mi];
        post->mediaBlurhash[mi] = st->fmas_MediaBlurhash[mi];
        switch (st->fmas_MediaKind[mi]) {
            case FS3ENET_MEDIAKIND_IMAGE: post->mediaKinds[mi] = TTL_MEDIA_KIND_IMAGE; break;
            case FS3ENET_MEDIAKIND_VIDEO: post->mediaKinds[mi] = TTL_MEDIA_KIND_VIDEO; break;
            case FS3ENET_MEDIAKIND_GIFV:  post->mediaKinds[mi] = TTL_MEDIA_KIND_GIFV;  break;
            case FS3ENET_MEDIAKIND_AUDIO: post->mediaKinds[mi] = TTL_MEDIA_KIND_AUDIO; break;
            default:                       post->mediaKinds[mi] = TTL_MEDIA_KIND_UNKNOWN; break;
        }
    }
    post->mediaCount = st->fmas_MediaCount;

    for (mi = 0; mi < st->fmas_PollOptionCount && mi < TTL_POST_MAX_POLL_OPTIONS; mi++) {
        post->pollOptionTitles[mi] = st->fmas_PollOptionTitles[mi];
        post->pollOptionVotes[mi]  = st->fmas_PollOptionVotes[mi];
    }
    post->pollOptionCount = st->fmas_PollOptionCount;
    post->pollVotesCount  = st->fmas_PollVotesCount;
    post->pollExpired     = st->fmas_PollExpired;
    post->pollMultiple    = st->fmas_PollMultiple;
    post->pollId          = st->fmas_PollId;
    post->pollExpiresAt   = st->fmas_PollExpiresAt;
    post->pollVoted       = st->fmas_PollVoted;

    post->hasCard          = st->fmas_HasCard;
    post->cardUrl          = st->fmas_CardUrl;
    post->cardTitle        = st->fmas_CardTitle;
    post->cardDescription  = st->fmas_CardDescription;
    post->cardProviderName = st->fmas_CardProviderName;
    post->cardImageUrl     = st->fmas_CardImageUrl;
}

/* Triggers a link-preview card image's FETCH_IMAGE download, if it isn't
 * already requested -- own cache subdir/pool (see
 * FS3E_CACHE_SUBDIR_CARDIMAGES/AvatarImages_IsCardRequested), kept separate
 * from real attachment thumbnails so a card's image URL can never collide
 * with an actual attachment's cache entry. Shared by
 * FS3EApp_TriggerMediaFetchesForStatus below (a toot's own embedded card)
 * and the FS3ENETQ_NEWS reply handler (a trending-link card IS the whole
 * item, not embedded in anything) -- same image, same cache pool, same
 * dedup guard either way. */
static void FS3EApp_TriggerCardImageFetch(const char *imageUrl)
{
    ULONG reqSize;
    FS3ENetFetchImageReq *req;

    if (!app->avatarImages || !imageUrl || !imageUrl[0]) return;
    if (AvatarImages_IsCardRequested(app->avatarImages, imageUrl)) return;

    reqSize = sizeof(FS3ENetFetchImageReq)
            + strlen(imageUrl) + 1
            + strlen(imageUrl) + 1
            + strlen(FS3E_CACHE_SUBDIR_CARDIMAGES) + 1;
    req = FS3ENetFetchImageReq_Alloc(imageUrl, imageUrl,
                                     FS3E_CACHE_SUBDIR_CARDIMAGES,
                                     (BOOL)(!app->settings.minifyThumbnails ||
                                            app->settings.keepBigThumbnails),
                                     FALSE);
    if (req) {
        if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
            AvatarImages_MarkCardRequested(app->avatarImages, imageUrl);
        else
            FreeVec(req);
    }
}

/* Triggers the avatar/thumbnail FETCH_IMAGE downloads for one status, same
 * dedup guards (AvatarImages_IsRequested/IsMediaRequested) as the normal
 * per-status loop -- shared with FS3ENETQ_TIMELINE's SINGLE_REFRESH branch
 * below, where it's a no-op unless the avatar/media URL actually changed. */
static void FS3EApp_TriggerMediaFetchesForStatus(const FS3ENetStatus *st)
{
    /* Trigger avatar download for this user if not already requested. */
    if (app->avatarImages &&
        st->fmas_AvatarURL && st->fmas_AvatarURL[0] &&
        st->fmas_Acct &&
        !AvatarImages_IsRequested(app->avatarImages, st->fmas_Acct))
    {
        ULONG reqSize = sizeof(FS3ENetFetchImageReq)
                      + strlen(st->fmas_AvatarURL) + 1
                      + strlen(st->fmas_Acct) + 1
                      + strlen(FS3E_CACHE_SUBDIR_USERICONS) + 1;
        FS3ENetFetchImageReq *req =
            FS3ENetFetchImageReq_Alloc(st->fmas_AvatarURL, st->fmas_Acct,
                                       FS3E_CACHE_SUBDIR_USERICONS,
                                       (BOOL)app->settings.keepBigUserIcons,
                                       FALSE);
        if (req) {
            if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
                AvatarImages_MarkRequested(app->avatarImages, st->fmas_Acct);
            else
                FreeVec(req);
        }
    }

    /* Trigger a thumbnail download for each attachment not already
     * requested -- same pipeline as avatars above, just a different cache
     * subdir/pool (see AvatarImages_IsMediaRequested and the file header
     * comment in avatarimages.h). KeepOriginal is forced TRUE whenever
     * minifyThumbnails is off (regardless of keepBigThumbnails): with no
     * minify step, the downloaded original itself *is* the thumbnail, so
     * it must land straight in the persistent cache, not RAM:T -- see
     * FS3EApp_UseRawAsThumbnail() in the FS3ENETQ_FETCH_IMAGE reply below. */
    if (app->avatarImages) {
        ULONG mi;
        for (mi = 0; mi < st->fmas_MediaCount && mi < TTL_POST_MAX_MEDIA; mi++) {
            const char *url = st->fmas_MediaUrls[mi];
            if (!url || !url[0]) continue;
            /* Audio has no thumbnail to fetch UNLESS it has separate cover
             * art -- TootTimeline draws a play button for it instead (see
             * TTL_HOT_PLAY_AUDIO), and without a distinct preview_url, url
             * here is the (fallback) actual media file, not a picture (see
             * fmas_MediaAudioUrls' doc comment in fs3enet.h). But when a
             * cover WAS set, url is that cover image and IS worth fetching
             * as a normal thumbnail -- detected by comparing against
             * fmas_MediaAudioUrls[mi] (the real file, always): equal means
             * no distinct cover (skip), different means real cover art. */
            if (st->fmas_MediaKind[mi] == FS3ENET_MEDIAKIND_AUDIO) {
                const char *audioUrl = st->fmas_MediaAudioUrls[mi];
                if (!audioUrl || !audioUrl[0] || strcmp(url, audioUrl) == 0)
                    continue;
            }
            /* Deferred until the user actually opens this attachment --
             * see FS3EApp_TriggerMediaThumbFetch, called from friendsh3ep.c
             * when TTL_HOT_IMAGE opens FS3EMediaView -- and
             * fs3esettings.h's thumbnailsOnlyOnClick doc comment. Until
             * then ttl_toot_render draws the blurhash placeholder. */
            if (app->settings.thumbnailsOnlyOnClick) continue;
            if (AvatarImages_IsMediaRequested(app->avatarImages, url)) continue;
            {
                ULONG reqSize = sizeof(FS3ENetFetchImageReq)
                              + strlen(url) + 1
                              + strlen(url) + 1
                              + strlen(FS3E_CACHE_SUBDIR_THUMBNAILS) + 1;
                FS3ENetFetchImageReq *req =
                    FS3ENetFetchImageReq_Alloc(url, url,
                                               FS3E_CACHE_SUBDIR_THUMBNAILS,
                                               (BOOL)(!app->settings.minifyThumbnails ||
                                                      app->settings.keepBigThumbnails),
                                               FALSE);
                if (req) {
                    if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
                        AvatarImages_MarkMediaRequested(app->avatarImages, url);
                    else
                        FreeVec(req);
                }
            }
        }
    }

    /* Trigger the link preview card's image download, if it has one. */
    if (st->fmas_HasCard)
        FS3EApp_TriggerCardImageFetch(st->fmas_CardImageUrl);

    /* Trigger the embedded quote's author avatar download, same pipeline
     * and cache pool as the main avatar above (keyed by the quote
     * author's OWN acct, a different account than st->fmas_Acct) -- if
     * that author has posted elsewhere in the timeline too, this shares
     * the exact same cache entry for free. */
    if (app->avatarImages &&
        st->fmas_HasQuote &&
        st->fmas_QuoteAvatarURL && st->fmas_QuoteAvatarURL[0] &&
        st->fmas_QuoteAuthorAcct && st->fmas_QuoteAuthorAcct[0] &&
        !AvatarImages_IsRequested(app->avatarImages, st->fmas_QuoteAuthorAcct))
    {
        ULONG reqSize = sizeof(FS3ENetFetchImageReq)
                      + strlen(st->fmas_QuoteAvatarURL) + 1
                      + strlen(st->fmas_QuoteAuthorAcct) + 1
                      + strlen(FS3E_CACHE_SUBDIR_USERICONS) + 1;
        FS3ENetFetchImageReq *req =
            FS3ENetFetchImageReq_Alloc(st->fmas_QuoteAvatarURL, st->fmas_QuoteAuthorAcct,
                                       FS3E_CACHE_SUBDIR_USERICONS,
                                       (BOOL)app->settings.keepBigUserIcons,
                                       FALSE);
        if (req) {
            if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
                AvatarImages_MarkRequested(app->avatarImages, st->fmas_QuoteAuthorAcct);
            else
                FreeVec(req);
        }
    }
}

/* Explicitly triggers a timeline-thumbnail fetch for one attachment URL,
 * bypassing settings.thumbnailsOnlyOnClick's gate in
 * FS3EApp_TriggerMediaFetchesForStatus above -- called from friendsh3ep.c
 * when the user actually opens that attachment in FS3EMediaView (TTL_HOT_
 * IMAGE/PLAY_AUDIO), so the next time this post scrolls back into view
 * the real thumbnail is what gets drawn instead of leaving the blurhash
 * placeholder (see fs3eblurhash.h) up forever. Same dedup/no-op-if-
 * already-requested behavior as that loop; safe to call unconditionally
 * on every click regardless of the setting, since it's a no-op once the
 * fetch already happened (on its own, when the setting is off; via this
 * function, when it's on). */
void FS3EApp_TriggerMediaThumbFetch(const char *url)
{
    ULONG reqSize;
    FS3ENetFetchImageReq *req;

    if (!app->avatarImages || !url || !url[0]) return;
    if (AvatarImages_IsMediaRequested(app->avatarImages, url)) return;

    reqSize = sizeof(FS3ENetFetchImageReq)
            + strlen(url) + 1 + strlen(url) + 1
            + strlen(FS3E_CACHE_SUBDIR_THUMBNAILS) + 1;
    req = FS3ENetFetchImageReq_Alloc(url, url,
                                      FS3E_CACHE_SUBDIR_THUMBNAILS,
                                      (BOOL)(!app->settings.minifyThumbnails ||
                                             app->settings.keepBigThumbnails),
                                      FALSE);
    if (req) {
        if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
            AvatarImages_MarkMediaRequested(app->avatarImages, url);
        else
            FreeVec(req);
    }
}

/* Mirrors fs3enet.c's own private MAX_STATUSES_TIMELINE cap on a single
 * FS3ENETQ_ACCOUNTS_LIST page -- sized so the id array built below to fire
 * a follow-up FS3ENETQ_RELATIONSHIPS batch can never need to truncate
 * before the server's own page limit already did. */
#define FS3E_RELBATCH_MAX 40

/* Handle one reply message from the network process. */
void FS3EApp_HandleNetReply(FS3ENetMessage *msg)
{
    /* FS3ENETQ_FETCH_PROGRESS is an interim ping for a download whose
     * original request is still outstanding (its own FS3EApp_NetSend()
     * increment hasn't been matched by a real completion yet) -- see
     * netRequestsPending's doc comment in friendsh3ep.h. Every other type
     * here is a genuine completion. */
    if (msg->fs3em_Type != FS3ENETQ_FETCH_PROGRESS) {
        if (app->netRequestsPending > 0) app->netRequestsPending--;
        FS3EApp_UpdateNetworkLed();
    }

    /* Opportunistic clock sync -- see fs3em_ServerEpoch's doc comment in
     * fs3enet.h and serverClockOffset's in friendsh3ep.h. Any reply can
     * carry one, not just timeline/poll-related ones, so this is checked
     * unconditionally rather than inside the switch below. Pushed to
     * TootTimeline right away (cheap: one instance field, no forced
     * redraw) so a poll already on screen picks up a just-corrected clock
     * the next time it naturally redraws. */
    if (msg->fs3em_ServerEpoch != 0) {
        app->serverClockOffset = msg->fs3em_ServerEpoch - (LONG)time(NULL);
        app->serverClockKnown  = TRUE;
        if (app->tootTimeline)
            SetAttrs(app->tootTimeline,
                     TTIMELINE_ServerClockOffset, (ULONG)app->serverClockOffset,
                     TAG_DONE);
    }

    switch (msg->fs3em_Type)
    {
    case FS3ENETQ_LOGIN_START:
        if (msg->fs3em_Result == FS3ENETR_OK) {
            FS3ENetLoginStartReply *reply = (FS3ENetLoginStartReply *)msg->fs3em_Data;
            /* Save client credentials for phase 2 */
            if (app->loginClientId)     FreeVec(app->loginClientId);
            if (app->loginClientSecret) FreeVec(app->loginClientSecret);
            app->loginClientId     = NetStrDup(reply->fs3enl_ClientId);
            app->loginClientSecret = NetStrDup(reply->fs3enl_ClientSecret);
            app->loginPhase = FS3ELOGIN_WAITING_CODE;


            /* Show the URL in the login window and enable phase-2 widgets. */
            FS3ELoginView_SetAuthorizeUrl(&app->loginView, reply->fs3enl_AuthorizeUrl);
        } else {
            FS3EApp_FreeLoginState();
        }
        break;

    case FS3ENETQ_LOGIN_FINISH:
        if (msg->fs3em_Result == FS3ENETR_OK) {
            FS3ENetLoginFinishReply *reply = (FS3ENetLoginFinishReply *)msg->fs3em_Data;
            FS3EApp_SetAccount(app->loginApiBaseUrl,
                               reply->fs3enl_AccessToken,
                               reply->fs3enl_Account.fma_DisplayName,
                               reply->fs3enl_Account.fma_Acct,
                               reply->fs3enl_Account.fma_AvatarURL,
                               reply->fs3enl_Account.fma_Id);
            /* Keep what's needed to renew the token later without a
             * browser round-trip (servers with expiring tokens only --
             * see FS3EApp_VerifyStoredAccount). Before FreeLoginState,
             * which frees loginClientId/Secret. */
            FS3EApp_SetAccountOAuth(app->loginClientId, app->loginClientSecret,
                                    reply->fs3enl_RefreshToken,
                                    reply->fs3enl_ExpiresAt);
            bdbprintf("[token] login %s: refreshToken=%s expiresAt=%lu%s\n",
                          app->accountAcct ? app->accountAcct : "?",
                          reply->fs3enl_RefreshToken[0] ? "yes" : "no",
                          (unsigned long)reply->fs3enl_ExpiresAt,
                          reply->fs3enl_ExpiresAt ? "" : " (never expires)");
            FS3EApp_SaveAccount();
            FS3EApp_FreeLoginState();
            app->loginPhase = FS3ELOGIN_DONE;
            /* Fetch the current view mode timeline */
            app->timelineFetchedMask  = 0; /* reset so new account fetches fresh */
            app->channelPopulatedMask = 0;
            app->channelEmptyMask     = 0;
            app->newsLoadedCount      = 0;
            app->bookmarksLoadedCount = 0;
            FS3EApp_FetchTimeline(app->viewMode);
            /* Credentials just confirmed -- empty the fields so there's
             * nothing to accidentally resubmit later (see the matching
             * clear at startup, right after FS3ELoginView_Create). */
            FS3ELoginView_ClearFields(&app->loginView);
            FS3EApp_RefreshLoginAccountsList(); /* new/refreshed row, mark current */
            FS3ELoginView_Close(&app->loginView);
        } else {
            FS3ERequester_Show(CurrentMainWindow, LOC(MSG_REQ_LOGINERROR_TITLE),
                LOC(MSG_REQ_LOGINERROR_BODY),
                LOC(MSG_REQ_OK_GADGETS), FS3EREQ_ERROR);
            ExpungeMessages();
            app->loginPhase = FS3ELOGIN_WAITING_CODE; /* let user retry code */
        }
        break;

    case FS3ENETQ_VERIFY_ACCOUNT:
        /* FS3EApp_VerifyStoredAccount()'s reply -- fired once at startup
         * (right after FS3EApp_LoadAccount()) and again on every
         * FS3EApp_SwitchAccount(), proactively re-confirming a locally-
         * trusted saved token against the server. On success this also
         * backfills accountId for an account.dat saved before it existed
         * (resyncing display name/acct/avatar too, same as a fresh login --
         * apiBaseUrl/accessToken are unchanged, only the account fields
         * are new). */
        if (msg->fs3em_Result == FS3ENETR_OK) {
            FS3ENetVerifyAccountReply *reply = (FS3ENetVerifyAccountReply *)msg->fs3em_Data;
            /* The account switch may have moved on while this was in
             * flight -- only touch app->accountXXX if this reply is still
             * about the active account's token. */
            BOOL isActive = app->accountAccessToken &&
                            !strcmp(app->accountAccessToken, reply->fs3eva_OldAccessToken);

            if (reply->fs3eva_NewAccessToken[0]) {
                /* The network side renewed the token (about to expire, or
                 * already rejected) -- see FS3ENetVerifyAccountReq. The
                 * server may have spent the old refresh token, so this
                 * must reach account.dat no matter what. */
                if (isActive) {
                    FS3EApp_SetAccount(app->accountApiBaseUrl,
                                       reply->fs3eva_NewAccessToken,
                                       app->accountDisplayName,
                                       app->accountAcct,
                                       app->accountAvatarURL,
                                       app->accountId);
                    FS3EApp_SetAccountOAuth(app->accountClientId, app->accountClientSecret,
                                            reply->fs3eva_NewRefreshToken[0]
                                                ? reply->fs3eva_NewRefreshToken
                                                : app->accountRefreshToken,
                                            reply->fs3eva_ExpiresAt);
                    bdbprintf("[token] renewed token applied to active account %s: "
                                  "newRefreshToken=%s expiresAt=%lu\n",
                                  app->accountAcct ? app->accountAcct : "?",
                                  reply->fs3eva_NewRefreshToken[0] ? "yes" : "no (kept old)",
                                  (unsigned long)app->accountTokenExpiresAt);
                    FS3EApp_CheckConnectionState();
                } else {
                    FS3EApp_UpdateStoredToken(reply->fs3eva_OldAccessToken,
                                              reply->fs3eva_NewAccessToken,
                                              reply->fs3eva_NewRefreshToken,
                                              reply->fs3eva_ExpiresAt);
                }
                FS3EApp_SaveAccount();
            }

            /* fma_Id "" = token renewed but not verified (network hiccup
             * right after the refresh) -- nothing to update the profile
             * from. */
            bdbprintf("[token] verify OK (active=%s renewed=%s)\n",
                      isActive ? "yes" : "no (account switched meanwhile)",
                      reply->fs3eva_NewAccessToken[0] ? "yes" : "no");
            if (isActive && reply->fs3eva_Account.fma_Id[0]) {
                FS3EApp_SetAccount(app->accountApiBaseUrl,
                                   app->accountAccessToken,
                                   reply->fs3eva_Account.fma_DisplayName,
                                   reply->fs3eva_Account.fma_Acct,
                                   reply->fs3eva_Account.fma_AvatarURL,
                                   reply->fs3eva_Account.fma_Id);
                FS3EApp_SaveAccount();
                FS3EApp_RefreshLoginAccountsList();
                /* In case the user is already sitting on a channel that
                 * couldn't fetch without an id (VIEWMODE_User). */
                FS3EApp_FetchTimeline(app->viewMode);
            }
        } else if (msg->fs3em_Result == FS3ENETR_AUTH_ERROR &&
                   app->accountAccessToken &&
                   !strcmp(app->accountAccessToken,
                           ((FS3ENetVerifyAccountReq *)msg->fs3em_Data)->fs3eva_AccessToken)) {
            /* A real response came back rejecting this exact token (see
             * FS3EMastodon_VerifyCredentials' outRejected) -- not just
             * "couldn't reach the server". Tell the user plainly instead
             * of silently leaving "Account connected." showing forever;
             * FS3EApp_CheckConnectionState() picks this up from every
             * channel until a fresh login clears it (FS3EApp_SetAccount). */
            bdbprintf("[token] verify: token rejected and could not be renewed -- login needed\n");
            app->accountTokenRejected = TRUE;
            FS3EApp_CheckConnectionState();
        } else {
            bdbprintf("[token] verify: inconclusive (result=%ld), token left as is\n",
                          (long)msg->fs3em_Result);
            /* Inconclusive (offline right now, DNS hiccup, ...) -- don't
             * claim the token is dead over that; just leave whatever
             * accountTokenRejected already was. A later channel switch's
             * own timeline fetch will show the ordinary connection-error
             * text if it's genuinely offline. */
        }
        break;

    case FS3ENETQ_INSTANCE_INFO:
        /* Always OK (see FS3ENet_HandleInstanceInfo -- a fetch failure on
         * the network side is reported via fs3eii_Known, not fs3em_Result),
         * but guard anyway rather than assume. Only a server-confirmed
         * value (fs3eii_Known) is shown -- a failed fetch leaves
         * accountMaxChars at 0 ("Max: -"), never presenting
         * FS3EMastodon_GetInstanceInfo's internal fallback guess as fact. */
        if (msg->fs3em_Result == FS3ENETR_OK) {
            FS3ENetInstanceInfoReply *reply = (FS3ENetInstanceInfoReply *)msg->fs3em_Data;
            if (reply->fs3eii_Known) {
                app->accountMaxChars = reply->fs3eii_MaxChars;
                FS3ETootView_UpdateCharCount(&app->tootView);
            }
            if (reply->fs3eii_TranslationKnown) {
                app->accountTranslationEnabled = reply->fs3eii_TranslationEnabled;
                app->accountTranslationKnown   = TRUE;
            }
        } else {
		/* tell instance info failed to wait state message */
	}
        break;

    case FS3ENETQ_CUSTOM_EMOJIS:
        /* fs3em_Data IS the catalog block on success. Keep it only if it
         * belongs to the server still active: an account switch while the
         * request was in flight makes it stale, and it's then freed by the
         * generic FreeVec() after this switch like any reply. */
        if (msg->fs3em_Result == FS3ENETR_OK && msg->fs3em_Data && app->accountApiBaseUrl) {
            FS3EEmojiCat *cat = (FS3EEmojiCat *)msg->fs3em_Data;
            if (strcmp(FS3EEmojiCat_Server(cat), app->accountApiBaseUrl) == 0) {
                if (app->customEmojis) FS3EEmojiCat_Free(app->customEmojis);
                app->customEmojis = cat;
                msg->fs3em_Data = NULL;  /* ownership taken */
                /* emoji box open: new categories (nothing there
                 * points into the old block, already freed) */
                FS3EEmojiBoxWindow_CatalogChanged(&app->emojiBoxWindow);
                FS3EEmojiSearch_CatalogChanged(&app->tootView.emojiSearch,
                                               app->tootView.window);
            }
        }
        break;

    case FS3ENETQ_INSTANCE_DETAILS:
        /* See FS3EApp_SearchInstance's own doc comment -- fired for both
         * the "type a domain" search flow and the "About This Server" menu
         * item, always into the Search channel. Clears the same wait-state
         * bit FS3EApp_SearchInstance set, whether the lookup succeeded or
         * the server was simply unreachable (a typo'd domain is common
         * here, unlike a normal timeline fetch) -- same "no special error
         * requester, just stop waiting" choice FS3ENETQ_TIMELINE/
         * ACCOUNTS_LIST's own Search-mode failures already make. */
        app->timelineFetchedMask &= ~(1UL << VIEWMODE_Search);

        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetInstanceDetailsReply *reply = (FS3ENetInstanceDetailsReply *)msg->fs3em_Data;
            TTLInstanceHeaderSetup setup;
            char subtitle[160];
            char bodyText[4096];
            const char *domain = (reply->fs3eid_Domain && reply->fs3eid_Domain[0])
                                ? reply->fs3eid_Domain
                                : (app->searchLastQueryText ? app->searchLastQueryText : "");

            subtitle[0] = '\0';
            if (reply->fs3eid_Title && reply->fs3eid_Title[0]) {
                if (reply->fs3eid_Version && reply->fs3eid_Version[0])
                    snprintf(subtitle, sizeof(subtitle), "%s (v%s)",
                             reply->fs3eid_Title, reply->fs3eid_Version);
                else
                    snprintf(subtitle, sizeof(subtitle), "%s", reply->fs3eid_Title);
            } else if (reply->fs3eid_Version && reply->fs3eid_Version[0]) {
                snprintf(subtitle, sizeof(subtitle), "v%s", reply->fs3eid_Version);
            }

            FS3EInstance_BuildInfoText(bodyText, sizeof(bodyText), reply);

            /* Own copy, not just a pointer into this reply's fs3em_Data --
             * needed once the reply below is freed, same "before either
             * reply lands" timing as searchProfileAcct. Resolved here
             * (not app->searchLastQueryText) since what the user typed may
             * have been a full URL, not the bare domain the block/unblock
             * endpoints need. */
            if (app->searchInstanceDomain) FreeVec(app->searchInstanceDomain);
            app->searchInstanceDomain  = NetStrDup(domain);
            app->searchInstanceBlocked = FALSE; /* unknown until the FS3ENETQ_DOMAIN_BLOCK_STATE reply */

            memset(&setup, 0, sizeof(setup));
            setup.channel   = TTL_SEARCH_CHANNEL;
            setup.domain    = domain;
            setup.subtitle  = subtitle;
            setup.body      = bodyText;
            setup.blocked   = FALSE; /* unknown until the FS3ENETQ_DOMAIN_BLOCK_STATE reply */
            setup.showBlock = (app->accountAccessToken && app->accountAccessToken[0]); /* can't block anonymously */

            SetAttrs(app->tootTimeline, TTIMELINE_ShowInstanceInfo, (ULONG)&setup, TAG_DONE);

            /* Back-restore scroll position -- see FS3EApp_HistoryBack. */
            historyApplyPendingScroll(VIEWMODE_Search, TRUE);

            /* Resolve the actual Block/Unblock button state, same "fire the
             * relationship-style check right after the header goes up"
             * timing FS3ENETQ_ACCOUNT_LOOKUP's own Search branch uses for
             * FS3ENETQ_RELATIONSHIP. */
            if (setup.showBlock && app->searchInstanceDomain && app->searchInstanceDomain[0]) {
                FS3ENetDomainBlockStateReq *dbReq = FS3ENetDomainBlockStateReq_Alloc(
                    app->accountApiBaseUrl, app->accountAccessToken,
                    app->searchInstanceDomain);
                if (dbReq)
                    FS3EApp_NetSend(FS3ENETQ_DOMAIN_BLOCK_STATE, dbReq, sizeof(*dbReq));
            }

            FS3EApp_RefreshTimeline();
        }
        break;

    case FS3ENETQ_DOMAIN_BLOCK_STATE:
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
            app->searchInstanceDomain)
        {
            FS3ENetDomainBlockStateReply *reply = (FS3ENetDomainBlockStateReply *)msg->fs3em_Data;
            if (strcmp(app->searchInstanceDomain, reply->fs3edbs_Domain) == 0) {
                TTLInstanceBlockedUpdate upd;
                app->searchInstanceBlocked = reply->fs3edbs_Blocked;
                upd.channel = TTL_SEARCH_CHANNEL;
                upd.domain  = reply->fs3edbs_Domain;
                upd.blocked = reply->fs3edbs_Blocked;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateInstanceBlocked, (ULONG)&upd, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_DOMAIN_BLOCK_TOGGLE:
        /* No error requester on failure -- same "transient, just try again"
         * treatment FS3ENETQ_UNBLOCK/FOLLOW give a failed toggle; the
         * button just keeps showing its pre-click label, one more click
         * retries. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
            app->searchInstanceDomain)
        {
            FS3ENetDomainBlockToggleReply *reply = (FS3ENetDomainBlockToggleReply *)msg->fs3em_Data;
            if (strcmp(app->searchInstanceDomain, reply->fs3edbt_Domain) == 0) {
                TTLInstanceBlockedUpdate upd;
                app->searchInstanceBlocked = reply->fs3edbt_Blocked;
                upd.channel = TTL_SEARCH_CHANNEL;
                upd.domain  = reply->fs3edbt_Domain;
                upd.blocked = reply->fs3edbt_Blocked;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateInstanceBlocked, (ULONG)&upd, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_TIMELINE:
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetTimelineReply *reply = (FS3ENetTimelineReply *)msg->fs3em_Data;
            FS3ENetStatus *statuses = (FS3ENetStatus *)(reply + 1);
            BOOL  older = (reply->fs3et_PageDirection == FS3ENETPAGE_OLDER);
            ULONG addAttr = older ? TTIMELINE_AppendPost : TTIMELINE_AddPost;
            ULONG i;

            /* This request was sent for whichever account was active back
             * when it went out -- the network process is one serialized
             * task, so it can still reply after the user has since
             * switched accounts (see accountGeneration's comment in
             * friendsh3ep.h). Applying it now would splice a stale
             * account's posts into the *new* account's channel and/or
             * re-clear timelineFetchedMask, restarting a fetch that
             * belongs to no one currently active -- discard outright
             * without touching any mask, exactly as if it was never sent;
             * the request that actually matches the current account
             * (fired by FS3EApp_SwitchAccount/SetAccount) owns this
             * channel's bookkeeping instead. */
            if (reply->fs3et_AccountGeneration != app->accountGeneration) {
                break;
            }
/*
            printf("timeline reply: viewMode=%u dir=%u count=%u\n",
                   (unsigned)reply->fs3et_ViewModeBit,
                   (unsigned)reply->fs3et_PageDirection, (unsigned)reply->fs3et_Count);
*/
            /* F5 "refresh visible toots" reply for one already-displayed
             * toot -- patch it in place via TTIMELINE_RefreshPost and stop
             * here, before any of the paging/in-flight-mask/AddPost logic
             * below, none of which applies to a background per-post
             * refresh (see FS3EApp_RefreshVisibleToots()). */
            if (reply->fs3et_ResponseShape == FS3ENET_TLSHAPE_SINGLE_REFRESH) {
                if (reply->fs3et_Count > 0 &&
                    reply->fs3et_RefreshPostId && reply->fs3et_RefreshPostId[0])
                {
                    TTLPostSetup post;
                    memset(&post, 0, sizeof(post));
                    FS3EApp_MapStatusToPostSetup(&post, &statuses[0]);
                    /* Override: the match key is the ORIGINAL displayed
                     * post's id, not statuses[0].fmas_Id -- they differ in
                     * the notifications view (see fs3et_RefreshPostId's
                     * doc comment in fs3enet.h). */
                    post.postId = reply->fs3et_RefreshPostId;
                    SetAttrs(app->tootTimeline, TTIMELINE_RefreshPost, (ULONG)&post, TAG_DONE);
                    FS3EApp_TriggerMediaFetchesForStatus(&statuses[0]);
                }
                FS3EApp_RefreshTimeline();
                break;
            }

            switch (reply->fs3et_PageDirection) {
                case FS3ENETPAGE_OLDER:
                    app->olderPageInFlightMask &= ~(1UL << reply->fs3et_ViewModeBit);
                    break;
                case FS3ENETPAGE_NEWER:
                    app->newerPageInFlightMask &= ~(1UL << reply->fs3et_ViewModeBit);
                    break;
                default:
                    /* Fetch is complete — clear the in-flight bit so
                     * CheckConnectionState can show the "connected" idle
                     * message instead of "Updating…", AND mark the channel
                     * as populated so FS3EApp_FetchTimeline won't fire
                     * another INITIAL fetch (and re-insert a duplicate
                     * first page) next time this channel is entered --
                     * see channelPopulatedMask's doc comment for the bug
                     * this fixes. Also track emptiness -- see
                     * channelEmptyMask's own doc comment. */
                    app->timelineFetchedMask   &= ~(1UL << reply->fs3et_ViewModeBit);
                    app->channelPopulatedMask  |=  (1UL << reply->fs3et_ViewModeBit);
                    if (reply->fs3et_Count == 0)
                        app->channelEmptyMask  |=  (1UL << reply->fs3et_ViewModeBit);
                    else
                        app->channelEmptyMask  &= ~(1UL << reply->fs3et_ViewModeBit);
                    break;
            }

            /* A profile can be replaced (see FS3EApp_OpenProfile) while an
             * older/newer page fetched for the PREVIOUS profile is still
             * in flight -- this reply has no field saying "which profile"
             * it was for beyond the statuses themselves, so for Search
             * specifically, cross-check the first status's own OWNER
             * against whichever profile is CURRENTLY loaded and discard
             * the whole page if it doesn't match. accounts/{id}/statuses
             * only ever returns that one account's own statuses, so this
             * is a reliable check, not a heuristic -- but "own statuses"
             * includes boosts, and fmas_Acct is always the CONTENT's
             * author (src), not who posted it into this timeline -- for a
             * boost those differ (fmas_Acct is the ORIGINAL author,
             * fmas_BoostByAcct is the booster). Using fmas_Acct alone here
             * made every reply for a boost-only profile look "stale" and
             * get silently discarded, even on the very first, entirely
             * legitimate page -- see fmas_BoostByAcct's own comment in
             * fs3enet.h. This is exactly the kind of stale transient data
             * (a pointer into a reply block for a profile the user already
             * navigated away from) that must never be applied to whatever
             * now-different content actually occupies the Search channel,
             * so the check itself still needs to stay -- it just needs
             * the right field. The in-flight bookkeeping above still runs
             * unconditionally either way, so a stale reply doesn't leave
             * olderPageInFlightMask/etc. permanently stuck for the new
             * profile. Gated on FS3ESEARCH_USER_PROFILE specifically --
             * discussion mode (see FS3EApp_OpenDiscussion) also uses the
             * Search channel but never sets searchProfileAcct, so without
             * this guard every discussion-mode reply would look "stale"
             * (searchProfileAcct NULL) and get discarded outright. */
            if (reply->fs3et_ViewModeBit == VIEWMODE_Search &&
                app->searchMode == FS3ESEARCH_USER_PROFILE) {
                const char *statusOwnerAcct = NULL;
                if (reply->fs3et_Count > 0) {
                    statusOwnerAcct = (statuses[0].fmas_BoostByAcct && statuses[0].fmas_BoostByAcct[0])
                                    ? statuses[0].fmas_BoostByAcct : statuses[0].fmas_Acct;
                }
                if (!app->searchProfileAcct ||
                    (reply->fs3et_Count > 0 &&
                     (!statusOwnerAcct || strcmp(statusOwnerAcct, app->searchProfileAcct) != 0)))
                {
                    break;
                }
            }

            /* Mastodon always returns each page newest-first. An older
             * page (max_id) is appended below existing content, so it
             * must walk forward (newest-of-page lands right below what's
             * already there, oldest-of-page ends up at the very bottom).
             * An initial/newer page is prepended above existing content,
             * so it walks in reverse (oldest-of-page first, so the
             * overall newest -- index 0 -- ends up prepended last, at the
             * very top) -- see TTIMELINE_AddPost/AppendPost. */
            for (i = 0; i < reply->fs3et_Count; i++) {
                ULONG idx = older ? i : (reply->fs3et_Count - 1 - i);
                TTLPostSetup post;
                memset(&post, 0, sizeof(post));
                FS3EApp_MapStatusToPostSetup(&post, &statuses[idx]);
                /* Every status in a CONTEXT_DESCENDANTS or CONTEXT_ANCESTORS
                 * reply is, by definition, part of the discussion's thread
                 * (not the main toot itself, which is its own SINGLE-shape
                 * reply) -- see TTLPostSetup.isThreadReply /
                 * FS3EApp_OpenDiscussion. */
                post.isThreadReply = (reply->fs3et_ResponseShape == FS3ENET_TLSHAPE_CONTEXT_DESCENDANTS ||
                                       reply->fs3et_ResponseShape == FS3ENET_TLSHAPE_CONTEXT_ANCESTORS);

                FS3EApp_TriggerMediaFetchesForStatus(&statuses[idx]);

                post.viewModeBits = (1UL << reply->fs3et_ViewModeBit);
                SetAttrs(app->tootTimeline, addAttr, (ULONG)&post, TAG_DONE);
            }

            /* Open a channel scrolled to its newest post, not wherever it
             * happened to be after AddHead's "scrollY stays fixed"
             * behavior -- only for the very first page, pagination must
             * never move the user's scroll position. */
            if (reply->fs3et_PageDirection == FS3ENETPAGE_INITIAL)
                SetAttrs(app->tootTimeline, TTIMELINE_ScrollToNewest, TRUE, TAG_DONE);

            /* Back-restore scroll position -- see FS3EApp_HistoryBack.
             * Any page direction: a discussion's replies and a profile's
             * toots arrive as OLDER pages. Only for the channel the
             * restore is pending on, so a concurrent fetch on another
             * channel can't consume it. */
            historyApplyPendingScroll(reply->fs3et_ViewModeBit, TRUE);

            FS3EApp_RefreshTimeline();
        } else if (msg->fs3em_Result != FS3ENETR_OK) {
            FS3ENetTimelineReq *req = (FS3ENetTimelineReq *)msg->fs3em_Data;
            ULONG bit = req ? (1UL << req->fs3et_ViewModeBit) : 0;

            /* Same stale-generation guard as the success branch above --
             * a failure for an account we've since switched away from
             * must not touch the current account's in-flight/error masks
             * (see accountGeneration's comment in friendsh3ep.h). */
            if (req && req->fs3et_AccountGeneration != app->accountGeneration) {
                break;
            }

            /* Best-effort background refresh (see the success branch's
             * early-exit above) -- a failed chunk just means that one toot
             * didn't update this time; no retry bookkeeping, no channel
             * error indicator. */
            if (req && req->fs3et_ResponseShape == FS3ENET_TLSHAPE_SINGLE_REFRESH) {
                break;
            }

            if (req && req->fs3et_PageDirection == FS3ENETPAGE_OLDER) {
                app->olderPageInFlightMask &= ~bit; /* allow retry next time the user hits bottom */
            } else if (req && req->fs3et_PageDirection == FS3ENETPAGE_NEWER) {
                app->newerPageInFlightMask &= ~bit; /* allow retry on next click */
            } else {
                app->timelineErrorMask   |= bit;
                app->timelineFetchedMask &= ~bit; /* allow retry on next view switch */
                app->lastTimelineResult   = msg->fs3em_Result;
            }
        }
        break;

    case FS3ENETQ_NOTIFICATIONS:
        /* Mirrors FS3ENETQ_TIMELINE's reply handling closely (same
         * accountGeneration staleness guard, same older/AddPost-vs-
         * AppendPost dispatch, same avatar/thumbnail prefetch pipeline) --
         * see that case's comments for the reasoning, not repeated here.
         * Genuinely different: no fs3et_ViewModeBit to read (this queue
         * only ever targets VIEWMODE_Notifs, see FS3ENetNotificationsReq's
         * doc comment), and each entry is a Notification, not a bare
         * Status -- FOLLOW/FOLLOW_REQUEST carry no status at all
         * (fen_HasStatus FALSE), routed to TTLNotifFollow_Class purely by
         * TTLPostSetup.notifType (see fs3etoottimeline_attribs.c's
         * TTIMELINE_AddPost/AppendPost). */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetNotificationsReply *reply = (FS3ENetNotificationsReply *)msg->fs3em_Data;
            FS3ENetNotification *notifs = (FS3ENetNotification *)(reply + 1);
            BOOL  older = (reply->fs3en_PageDirection == FS3ENETPAGE_OLDER);
            ULONG addAttr = older ? TTIMELINE_AppendPost : TTIMELINE_AddPost;
            ULONG bit = (1UL << VIEWMODE_Notifs);
            ULONG i;

            if (reply->fs3en_AccountGeneration != app->accountGeneration) {
                break;
            }


            switch (reply->fs3en_PageDirection) {
                case FS3ENETPAGE_OLDER:
                    app->olderPageInFlightMask &= ~bit;
                    break;
                case FS3ENETPAGE_NEWER:
                    app->newerPageInFlightMask &= ~bit;
                    break;
                default:
                    /* See channelPopulatedMask's doc comment -- same fix
                     * as FS3ENETQ_TIMELINE's equivalent switch. Also
                     * tracks emptiness -- see channelEmptyMask. */
                    app->timelineFetchedMask  &= ~bit;
                    app->channelPopulatedMask |=  bit;
                    if (reply->fs3en_Count == 0) app->channelEmptyMask |=  bit;
                    else                          app->channelEmptyMask &= ~bit;
                    break;
            }

            /* Same walk-order reasoning as FS3ENETQ_TIMELINE -- see its
             * comment just above its own equivalent loop. */
            for (i = 0; i < reply->fs3en_Count; i++) {
                ULONG idx = older ? i : (reply->fs3en_Count - 1 - i);
                FS3ENetNotification *n = &notifs[idx];
                TTLPostSetup post;
                memset(&post, 0, sizeof(post));
                emojiScratchReset(); /* see emojiSub */

                switch (n->fen_Type) {
                    case FS3ENOTIF_MENTION:        post.notifType = TTL_NOTIF_MENTION;        break;
                    case FS3ENOTIF_REBLOG:         post.notifType = TTL_NOTIF_REBLOG;         break;
                    case FS3ENOTIF_FAVOURITE:      post.notifType = TTL_NOTIF_FAVOURITE;      break;
                    case FS3ENOTIF_FOLLOW:         post.notifType = TTL_NOTIF_FOLLOW;         break;
                    case FS3ENOTIF_FOLLOW_REQUEST: post.notifType = TTL_NOTIF_FOLLOW_REQUEST; break;
                    case FS3ENOTIF_POLL:           post.notifType = TTL_NOTIF_POLL;           break;
                    case FS3ENOTIF_UPDATE:         post.notifType = TTL_NOTIF_UPDATE;         break;
                    default:
                        /* Admin-only types (sign-up, report, severed
                         * relationships, moderation warning) and anything
                         * else this app doesn't specifically handle --
                         * skip rather than render a broken row (see
                         * FS3ENetNotifType's comment in fs3enet.h). */
                        continue;
                }
                /* The NOTIFICATION's own id, NOT the embedded status' --
                 * see TTLPostSetup.notifStatusId's comment on why this
                 * distinction matters for pagination. */
                post.postId = n->fen_Id;

                if (!n->fen_HasStatus) {
                    post.username  = n->fen_ActorDisplayName[0]
                                   ? emojiSub(n->fen_ActorDisplayName, n->fen_ActorEmojis)
                                   : n->fen_ActorAcct;
                    post.acct      = n->fen_ActorAcct;
                    post.avatarURL = n->fen_ActorAvatarURL;
                } else {
                    FS3ENetStatus *st = &n->fen_Status;
                    post.username = st->fmas_DisplayName[0]
                                  ? emojiSub(st->fmas_DisplayName, st->fmas_Emojis)
                                  : st->fmas_Acct;
                    post.acct      = st->fmas_Acct;
                    post.isOwn     = (st->fmas_Acct && app->accountAcct &&
                                       !strcmp(st->fmas_Acct, app->accountAcct));
                    post.body      = emojiSub(st->fmas_Content, st->fmas_Emojis);
                    post.timestamp = st->fmas_CreatedAt;
                    post.avatarURL = st->fmas_AvatarURL;
                    post.repliesCount    = st->fmas_RepliesCount;
                    post.reblogsCount    = st->fmas_ReblogsCount;
                    post.favouritesCount = st->fmas_FavouritesCount;
                    post.favourited      = st->fmas_Favourited;
                    post.reblogged       = st->fmas_Reblogged;
                    post.bookmarked      = st->fmas_Bookmarked;
                    post.quotable        = st->fmas_Quotable;
                    post.isReply         = st->fmas_IsReply;
                    post.targetId        = st->fmas_TargetId;
                    post.hasQuote        = st->fmas_HasQuote;
                    post.quoteId         = st->fmas_QuoteId;
                    post.quoteAuthorName = emojiSub(st->fmas_QuoteAuthorName, st->fmas_QuoteEmojis);
                    post.quoteAuthorAcct = st->fmas_QuoteAuthorAcct;
                    post.quoteAvatarURL  = st->fmas_QuoteAvatarURL;
                    post.quoteBody       = emojiSub(st->fmas_QuoteContent, st->fmas_QuoteEmojis);
                    post.quoteTimestamp  = st->fmas_QuoteCreatedAt;
                    post.notifActorName  = emojiSub(n->fen_ActorDisplayName, n->fen_ActorEmojis);
                    post.notifActorAcct  = n->fen_ActorAcct;
                    post.notifStatusId   = st->fmas_Id;
                    {
                        ULONG mi;
                        for (mi = 0; mi < st->fmas_MediaCount && mi < TTL_POST_MAX_MEDIA; mi++) {
                            post.mediaUrls[mi]      = st->fmas_MediaUrls[mi];
                            post.mediaAudioUrls[mi] = st->fmas_MediaAudioUrls[mi];
                            post.mediaVideoUrls[mi] = st->fmas_MediaVideoUrls[mi];
                            post.mediaIds[mi]  = st->fmas_MediaIds[mi];
                            post.mediaBlurhash[mi] = st->fmas_MediaBlurhash[mi];
                            switch (st->fmas_MediaKind[mi]) {
                                case FS3ENET_MEDIAKIND_IMAGE: post.mediaKinds[mi] = TTL_MEDIA_KIND_IMAGE; break;
                                case FS3ENET_MEDIAKIND_VIDEO: post.mediaKinds[mi] = TTL_MEDIA_KIND_VIDEO; break;
                                case FS3ENET_MEDIAKIND_GIFV:  post.mediaKinds[mi] = TTL_MEDIA_KIND_GIFV;  break;
                                case FS3ENET_MEDIAKIND_AUDIO: post.mediaKinds[mi] = TTL_MEDIA_KIND_AUDIO; break;
                                default:                       post.mediaKinds[mi] = TTL_MEDIA_KIND_UNKNOWN; break;
                            }
                        }
                        post.mediaCount = st->fmas_MediaCount;
                    }
                    {
                        ULONG oi;
                        for (oi = 0; oi < st->fmas_PollOptionCount && oi < TTL_POST_MAX_POLL_OPTIONS; oi++) {
                            post.pollOptionTitles[oi] = st->fmas_PollOptionTitles[oi];
                            post.pollOptionVotes[oi]  = st->fmas_PollOptionVotes[oi];
                        }
                        post.pollOptionCount = st->fmas_PollOptionCount;
                        post.pollVotesCount  = st->fmas_PollVotesCount;
                        post.pollExpired     = st->fmas_PollExpired;
                        post.pollMultiple    = st->fmas_PollMultiple;
                        post.pollId          = st->fmas_PollId;
                        post.pollExpiresAt   = st->fmas_PollExpiresAt;
                        post.pollVoted       = st->fmas_PollVoted;
                    }

                    /* Media thumbnail prefetch -- same pipeline as
                     * FS3ENETQ_TIMELINE's. */
                    if (app->avatarImages) {
                        ULONG mi;
                        for (mi = 0; mi < st->fmas_MediaCount && mi < TTL_POST_MAX_MEDIA; mi++) {
                            const char *url = st->fmas_MediaUrls[mi];
                            if (!url || !url[0]) continue;
                            /* See the matching block in
                             * FS3EApp_TriggerMediaFetchesForStatus() above
                             * for why this checks fmas_MediaAudioUrls too. */
                            if (st->fmas_MediaKind[mi] == FS3ENET_MEDIAKIND_AUDIO) {
                                const char *audioUrl = st->fmas_MediaAudioUrls[mi];
                                if (!audioUrl || !audioUrl[0] || strcmp(url, audioUrl) == 0)
                                    continue;
                            }
                            /* See the matching block in
                             * FS3EApp_TriggerMediaFetchesForStatus() above. */
                            if (app->settings.thumbnailsOnlyOnClick) continue;
                            if (AvatarImages_IsMediaRequested(app->avatarImages, url)) continue;
                            {
                                ULONG reqSize = sizeof(FS3ENetFetchImageReq)
                                              + strlen(url) + 1 + strlen(url) + 1
                                              + strlen(FS3E_CACHE_SUBDIR_THUMBNAILS) + 1;
                                FS3ENetFetchImageReq *req =
                                    FS3ENetFetchImageReq_Alloc(url, url,
                                                               FS3E_CACHE_SUBDIR_THUMBNAILS,
                                                               (BOOL)(!app->settings.minifyThumbnails ||
                                                                      app->settings.keepBigThumbnails),
                                                               FALSE);
                                if (req) {
                                    if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
                                        AvatarImages_MarkMediaRequested(app->avatarImages, url);
                                    else
                                        FreeVec(req);
                                }
                            }
                        }
                    }
                }

                /* Avatar download prefetch, keyed by post.acct regardless
                 * of which branch set it (toot author for status-bearing
                 * rows, the actor themselves for follow rows) -- same
                 * pipeline as FS3ENETQ_TIMELINE's. */
                if (app->avatarImages && post.avatarURL && post.avatarURL[0] &&
                    post.acct && post.acct[0] &&
                    !AvatarImages_IsRequested(app->avatarImages, post.acct))
                {
                    ULONG reqSize = sizeof(FS3ENetFetchImageReq)
                                  + strlen(post.avatarURL) + 1
                                  + strlen(post.acct) + 1
                                  + strlen(FS3E_CACHE_SUBDIR_USERICONS) + 1;
                    FS3ENetFetchImageReq *req =
                        FS3ENetFetchImageReq_Alloc(post.avatarURL, post.acct,
                                                   FS3E_CACHE_SUBDIR_USERICONS,
                                                   (BOOL)app->settings.keepBigUserIcons,
                                                   FALSE);
                    if (req) {
                        if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
                            AvatarImages_MarkRequested(app->avatarImages, post.acct);
                        else
                            FreeVec(req);
                    }
                }

                /* Embedded quote's author avatar prefetch -- same pipeline
                 * as FS3EApp_TriggerMediaFetchesForStatus's own quote-avatar
                 * block. */
                if (app->avatarImages && post.hasQuote &&
                    post.quoteAvatarURL && post.quoteAvatarURL[0] &&
                    post.quoteAuthorAcct && post.quoteAuthorAcct[0] &&
                    !AvatarImages_IsRequested(app->avatarImages, post.quoteAuthorAcct))
                {
                    ULONG reqSize = sizeof(FS3ENetFetchImageReq)
                                  + strlen(post.quoteAvatarURL) + 1
                                  + strlen(post.quoteAuthorAcct) + 1
                                  + strlen(FS3E_CACHE_SUBDIR_USERICONS) + 1;
                    FS3ENetFetchImageReq *req =
                        FS3ENetFetchImageReq_Alloc(post.quoteAvatarURL, post.quoteAuthorAcct,
                                                   FS3E_CACHE_SUBDIR_USERICONS,
                                                   (BOOL)app->settings.keepBigUserIcons,
                                                   FALSE);
                    if (req) {
                        if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, req, reqSize))
                            AvatarImages_MarkRequested(app->avatarImages, post.quoteAuthorAcct);
                        else
                            FreeVec(req);
                    }
                }

                post.viewModeBits = bit;
                SetAttrs(app->tootTimeline, addAttr, (ULONG)&post, TAG_DONE);
            }

            if (reply->fs3en_PageDirection == FS3ENETPAGE_INITIAL)
                SetAttrs(app->tootTimeline, TTIMELINE_ScrollToNewest, TRUE, TAG_DONE);

            FS3EApp_RefreshTimeline();
        } else if (msg->fs3em_Result != FS3ENETR_OK) {
            FS3ENetNotificationsReq *req = (FS3ENetNotificationsReq *)msg->fs3em_Data;
            ULONG bit = (1UL << VIEWMODE_Notifs);

            if (req && req->fs3en_AccountGeneration != app->accountGeneration) {
                break;
            }

            if (req && req->fs3en_PageDirection == FS3ENETPAGE_OLDER) {
                app->olderPageInFlightMask &= ~bit;
            } else if (req && req->fs3en_PageDirection == FS3ENETPAGE_NEWER) {
                app->newerPageInFlightMask &= ~bit;
            } else {
                app->timelineErrorMask   |= bit;
                app->timelineFetchedMask &= ~bit;
                app->lastTimelineResult   = msg->fs3em_Result;
            }
        }
        break;

    case FS3ENETQ_NOTIF_POLL:
        /* Deliberately does NOT touch app->tootTimeline/timelineFetchedMask/
         * channelPopulatedMask at all -- see FS3ENETQ_NOTIF_POLL's own doc
         * comment in fs3enet.h for why a background poll must stay
         * completely separate from the real Notifications-channel content
         * pipeline just above. A failed poll is silently dropped (no error
         * indicator, no retry bookkeeping) -- same "best-effort background
         * refresh" reasoning as FS3ENET_TLSHAPE_SINGLE_REFRESH above; the
         * next timer tick tries again on its own. */
        app->notifPollInFlight = FALSE;
        if (msg->fs3em_Result == FS3ENETR_OK) {
            FS3ENetNotificationsReply *reply = (FS3ENetNotificationsReply *)msg->fs3em_Data;

            /* Stale reply for an account we've since switched away from --
             * same accountGeneration guard as every other queue type. */
            if (reply->fs3en_AccountGeneration == app->accountGeneration) {
                /* Recomputed fresh from this poll's own result, not
                 * tracked incrementally -- see FS3EApp_PollNotifications'
                 * own doc comment for why min_id=accountLastSeenNotifId
                 * already makes "count > 0" the right answer on its own. */
                app->notifHasUnseen = (reply->fs3en_Count > 0);

                if (reply->fs3en_Count > 0) {
                    /* notifs[0] is the newest -- Mastodon returns
                     * notifications newest-first, see FS3ENETQ_NOTIFICATIONS'
                     * own reply-walk comment just above. Cached so
                     * fs3e_setViewMode can stamp accountLastSeenNotifId
                     * the instant the user switches INTO VIEWMODE_Notifs,
                     * without waiting on a fresh fetch. */
                    FS3ENetNotification *notifs = (FS3ENetNotification *)(reply + 1);
                    if (app->notifNewestKnownId) FreeVec(app->notifNewestKnownId);
                    app->notifNewestKnownId = NetStrDup(notifs[0].fen_Id);
                }

                FS3EApp_UpdateNotifBadge();
            }
        }
        break;

    case FS3ENETQ_NEWS:
        /* Paginated via ?offset= (see FS3ENetNewsReq's own doc comment in
         * fs3enet.h) -- OLDER only, no NEWER, so this mirrors
         * FS3ENETQ_TIMELINE's own PageDirection handling minus the NEWER
         * branch. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetNewsReply *reply = (FS3ENetNewsReply *)msg->fs3em_Data;
            FS3ENetNewsItem  *items = (FS3ENetNewsItem *)(reply + 1);
            BOOL  older = (reply->fs3enw_PageDirection == FS3ENETPAGE_OLDER);
            ULONG addAttr = older ? TTIMELINE_AppendPost : TTIMELINE_AddPost;
            ULONG bit = (1UL << VIEWMODE_News);
            ULONG i;

            /* Same stale-generation guard as FS3ENETQ_TIMELINE -- an
             * account switch mid-flight must not splice a stale account's
             * trending links into the new account's News channel. */
            if (reply->fs3enw_AccountGeneration != app->accountGeneration) {
                break;
            }

            if (older) {
                app->olderPageInFlightMask &= ~bit;
            } else {
                app->timelineFetchedMask  &= ~bit;
                app->channelPopulatedMask |=  bit;
                if (reply->fs3enw_Count == 0) app->channelEmptyMask |=  bit;
                else                          app->channelEmptyMask &= ~bit;
            }
            app->newsLoadedCount += reply->fs3enw_Count;

            /* Same walk-order reasoning as FS3ENETQ_TIMELINE: an OLDER page
             * appends below existing content, so it walks forward; an
             * INITIAL page prepends, so it walks in reverse (server's own
             * order -- item 0 = most trending -- ends up top-to-bottom). */
            for (i = 0; i < reply->fs3enw_Count; i++) {
                ULONG idx = older ? i : (reply->fs3enw_Count - 1 - i);
                FS3ENetNewsItem *it = &items[idx];
                TTLPostSetup post;
                memset(&post, 0, sizeof(post));

                post.isNewsCard      = TRUE;
                post.cardUrl         = it->fnn_Url;
                post.cardTitle       = it->fnn_Title;
                post.cardDescription = it->fnn_Description;
                post.cardProviderName= it->fnn_ProviderName;
                post.cardImageUrl    = it->fnn_ImageUrl;
                post.timestamp       = it->fnn_PublishedAt;
                post.viewModeBits    = bit;

                FS3EApp_TriggerCardImageFetch(it->fnn_ImageUrl);

                SetAttrs(app->tootTimeline, addAttr, (ULONG)&post, TAG_DONE);
            }

            /* Pinned explanatory header, same "isListTitle, added last so
             * it lands above even index-0's own AddPost" trick as the
             * followers/following list's "Followers for @user" row above
             * -- see MSG_NEWS_HEADER's own comment in fs3elocale.h for why
             * the wording says "neighbourhood", not just "this server".
             * Only on the initial page: an OLDER page appends below
             * existing content, so re-adding this here would misplace it
             * (and it's already pinned at the top from the first page). */
            if (!older) {
                TTLPostSetup title;
                memset(&title, 0, sizeof(title));
                title.isListTitle  = TRUE;
                title.body         = LOC(MSG_NEWS_HEADER);
                title.viewModeBits = bit;
                SetAttrs(app->tootTimeline, TTIMELINE_AddPost, (ULONG)&title, TAG_DONE);
            }

            /* Only the very first page should jump the scroll position --
             * pagination must never move it, same as FS3ENETQ_TIMELINE. */
            if (!older)
                SetAttrs(app->tootTimeline, TTIMELINE_ScrollToNewest, TRUE, TAG_DONE);

            FS3EApp_RefreshTimeline();
        } else if (msg->fs3em_Result != FS3ENETR_OK) {
            FS3ENetNewsReq *req = (FS3ENetNewsReq *)msg->fs3em_Data;
            ULONG bit = (1UL << VIEWMODE_News);

            if (req && req->fs3enw_AccountGeneration != app->accountGeneration) {
                break;
            }

            if (req && req->fs3enw_PageDirection == FS3ENETPAGE_OLDER) {
                app->olderPageInFlightMask &= ~bit; /* allow retry next time the user hits bottom */
            } else {
                app->timelineErrorMask   |= bit;
                app->timelineFetchedMask &= ~bit; /* allow retry on next view switch */
                app->lastTimelineResult   = msg->fs3em_Result;
            }
        }
        break;

    case FS3ENETQ_ACCOUNTS_LIST:
        /* Account search results / followers / following -- see
         * FS3EApp_SearchAccount/ShowFollowers/ShowFollowing. Single page
         * only (see FS3ENetAccountsListReq's doc comment in fs3enet.h), so
         * always TTIMELINE_AddPost, never AppendPost, and no older/newer
         * in-flight mask bookkeeping. Deliberately NO avatar/thumbnail
         * prefetch -- see TTLAccountRow_Class's own comment on why: these
         * lists can be long, and this is the whole point of skipping the
         * avatar. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetAccountsListReply *reply = (FS3ENetAccountsListReply *)msg->fs3em_Data;
            FS3EMastodonAccount *accounts = (FS3EMastodonAccount *)(reply + 1);
            ULONG bit = (1UL << VIEWMODE_Search);
            ULONG i;

            if (reply->fs3eal_AccountGeneration != app->accountGeneration) {
                break;
            }

            app->timelineFetchedMask  &= ~bit;
            app->channelPopulatedMask |=  bit;
            /* See channelEmptyMask's doc comment. Harmless/inert for a
             * FOLLOWERS/FOLLOWING reply with zero accounts -- the "list
             * title" row added below is real content either way, so
             * TootTimeline's own waiting mode already clears regardless
             * of this bit's value in that case. */
            if (reply->fs3eal_Count == 0) app->channelEmptyMask |=  bit;
            else                          app->channelEmptyMask &= ~bit;

            /* The server returns these best-match/most-recent-follow
             * first (index 0 = best), but TTIMELINE_AddPost always
             * prepends -- walking front-to-back would prepend the LAST
             * (least relevant) entry last, landing it at the very top.
             * Walk in reverse instead, so index 0 is prepended last and
             * ends up on top -- same reasoning FS3ENETQ_TIMELINE/
             * NOTIFICATIONS's own reply handlers already apply to their
             * own AddPost loops. */
            for (i = 0; i < reply->fs3eal_Count; i++) {
                ULONG idx = reply->fs3eal_Count - 1 - i;
                TTLPostSetup post;
                memset(&post, 0, sizeof(post));
                emojiScratchReset(); /* see emojiSub */
                post.isAccountRow = TRUE;
                post.username = accounts[idx].fma_DisplayName[0]
                              ? emojiSub(accounts[idx].fma_DisplayName, accounts[idx].fma_Emojis)
                              : accounts[idx].fma_Acct;
                post.acct     = accounts[idx].fma_Acct;
                post.postId   = accounts[idx].fma_Id;
                post.viewModeBits = bit;
                SetAttrs(app->tootTimeline, TTIMELINE_AddPost, (ULONG)&post, TAG_DONE);
            }

            /* Pinned "Followers for @user" / "Followed by @user" / "Blocked
             * users" / "Favourited by" / "Boosted by" title, so it's clear
             * whose list is being shown -- searchProfileAcct is still set
             * here for FOLLOWERS/FOLLOWING (FS3EApp_ShowAccountsList
             * deliberately never clears it, see its own comment); BLOCKS/
             * FAVOURITED_BY/REBLOGGED_BY need no @handle at all -- BLOCKS is
             * always the connected account's own list, FAVOURITED_BY/
             * REBLOGGED_BY are about a TOOT, not a person (see
             * FS3EApp_ShowFavouritedBy/RebloggedBy). Deliberately the LAST
             * AddPost of this batch: AddPost always prepends, and the loop
             * above already lands account index 0 on top in reverse-index
             * order, so one more AddPost after it puts this title above
             * even that, at the very top of the list -- no special "pin
             * above content" glue needed (contrast
             * ttl_channel_add_boundaries), the insertion order alone does
             * it. Not shown for plain account search (SEARCH kind) --
             * there's no single "whose list" to name there. */
            if (((reply->fs3eal_Kind == FS3ENET_ACCLIST_FOLLOWERS ||
                  reply->fs3eal_Kind == FS3ENET_ACCLIST_FOLLOWING) &&
                 app->searchProfileAcct && app->searchProfileAcct[0]) ||
                reply->fs3eal_Kind == FS3ENET_ACCLIST_BLOCKS ||
                reply->fs3eal_Kind == FS3ENET_ACCLIST_FAVOURITED_BY ||
                reply->fs3eal_Kind == FS3ENET_ACCLIST_REBLOGGED_BY)
            {
                char titleBuf[192];
                TTLPostSetup title;
                if (reply->fs3eal_Kind == FS3ENET_ACCLIST_BLOCKS)
                    snprintf(titleBuf, sizeof(titleBuf), "%s", LOC(MSG_LIST_BLOCKEDUSERS));
                else if (reply->fs3eal_Kind == FS3ENET_ACCLIST_FAVOURITED_BY)
                    snprintf(titleBuf, sizeof(titleBuf), "%s", LOC(MSG_LIST_FAVOURITEDBY));
                else if (reply->fs3eal_Kind == FS3ENET_ACCLIST_REBLOGGED_BY)
                    snprintf(titleBuf, sizeof(titleBuf), "%s", LOC(MSG_LIST_BOOSTEDBY));
                else
                    snprintf(titleBuf, sizeof(titleBuf),
                        LOC(reply->fs3eal_Kind == FS3ENET_ACCLIST_FOLLOWERS
                            ? MSG_LIST_FOLLOWERS : MSG_LIST_FOLLOWING),
                        app->searchProfileAcct);
                memset(&title, 0, sizeof(title));
                title.isListTitle  = TRUE;
                title.body         = titleBuf;
                title.viewModeBits = bit;
                SetAttrs(app->tootTimeline, TTIMELINE_AddPost, (ULONG)&title, TAG_DONE);
            }

            SetAttrs(app->tootTimeline, TTIMELINE_ScrollToNewest, TRUE, TAG_DONE);
            historyApplyPendingScroll(VIEWMODE_Search, TRUE);

            /* Batch-fetch following/followed-by state for every row just
             * added, so TTLAccountRow_Class can show a "Follows you"
             * badge (see TTL_POSTUPD_RELATIONSHIP) -- skip our own
             * account id if present, same "can't have a relationship
             * with yourself" reasoning the profile header's own singular
             * FS3ENETQ_RELATIONSHIP fetch already applies via its isSelf
             * skip (FS3ENETQ_ACCOUNT_LOOKUP handler above). Also skipped
             * outright for BLOCKS -- Mastodon auto-unfollows both
             * directions on block, so a "Follows you"/"Following" badge on
             * a blocked account is never meaningful, just a wasted
             * request. */
            if (reply->fs3eal_Kind != FS3ENET_ACCLIST_BLOCKS &&
                app->accountAccessToken && app->accountAccessToken[0]) {
                char *ids[FS3E_RELBATCH_MAX];
                ULONG idCount = 0;

                for (i = 0; i < reply->fs3eal_Count && idCount < FS3E_RELBATCH_MAX; i++) {
                    if (app->accountId && accounts[i].fma_Id[0] &&
                        strcmp(app->accountId, accounts[i].fma_Id) == 0)
                        continue;
                    ids[idCount++] = accounts[i].fma_Id;
                }

                if (idCount > 0) {
                    FS3ENetRelationshipsReq *relsReq = FS3ENetRelationshipsReq_Alloc(
                        app->accountGeneration, app->accountApiBaseUrl,
                        app->accountAccessToken,
                        (const char *const *)ids, idCount);
                    if (relsReq)
                        FS3EApp_NetSend(FS3ENETQ_RELATIONSHIPS, relsReq, sizeof(*relsReq));
                }
            }

            FS3EApp_RefreshTimeline();
        } else if (msg->fs3em_Result != FS3ENETR_OK) {
            FS3ENetAccountsListReq *req = (FS3ENetAccountsListReq *)msg->fs3em_Data;
            ULONG bit = (1UL << VIEWMODE_Search);

            if (req && req->fs3eal_AccountGeneration != app->accountGeneration) {
                break;
            }

            app->timelineErrorMask   |= bit;
            app->timelineFetchedMask &= ~bit;
            app->lastTimelineResult   = msg->fs3em_Result;
        }
        break;

    case FS3ENETQ_DOMAIN_BLOCKS:
        /* Blocked servers -- see FS3EApp_ShowBlockedServers. Bare domain
         * strings, not accounts, so this is its own reply shape/handler
         * rather than reusing FS3ENETQ_ACCOUNTS_LIST above. Same single-
         * page, no avatar-prefetch, no relationship-batch reasoning as
         * that case -- a domain has no relationship to fetch at all. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetDomainBlocksReply *reply = (FS3ENetDomainBlocksReply *)msg->fs3em_Data;
            char **domains = (char **)(reply + 1);
            ULONG bit = (1UL << VIEWMODE_Search);
            ULONG i;

            if (reply->fs3edb_AccountGeneration != app->accountGeneration) {
                break;
            }

            app->timelineFetchedMask  &= ~bit;
            app->channelPopulatedMask |=  bit;
            if (reply->fs3edb_Count == 0) app->channelEmptyMask |=  bit;
            else                          app->channelEmptyMask &= ~bit;

            /* Reverse-order prepend, same reasoning as the FOLLOWERS/
             * FOLLOWING loop above -- index 0 ends up on top. */
            for (i = 0; i < reply->fs3edb_Count; i++) {
                ULONG idx = reply->fs3edb_Count - 1 - i;
                TTLPostSetup post;
                memset(&post, 0, sizeof(post));
                post.isDomainRow  = TRUE;
                post.body         = domains[idx];
                post.viewModeBits = bit;
                SetAttrs(app->tootTimeline, TTIMELINE_AddPost, (ULONG)&post, TAG_DONE);
            }

            {
                TTLPostSetup title;
                memset(&title, 0, sizeof(title));
                title.isListTitle  = TRUE;
                title.body         = LOC(MSG_LIST_BLOCKEDSERVERS);
                title.viewModeBits = bit;
                SetAttrs(app->tootTimeline, TTIMELINE_AddPost, (ULONG)&title, TAG_DONE);
            }

            SetAttrs(app->tootTimeline, TTIMELINE_ScrollToNewest, TRUE, TAG_DONE);
            historyApplyPendingScroll(VIEWMODE_Search, TRUE);

            FS3EApp_RefreshTimeline();
        } else if (msg->fs3em_Result != FS3ENETR_OK) {
            FS3ENetDomainBlocksReq *req = (FS3ENetDomainBlocksReq *)msg->fs3em_Data;
            ULONG bit = (1UL << VIEWMODE_Search);

            if (req && req->fs3edb_AccountGeneration != app->accountGeneration) {
                break;
            }

            app->timelineErrorMask   |= bit;
            app->timelineFetchedMask &= ~bit;
            app->lastTimelineResult   = msg->fs3em_Result;
        }
        break;

    case FS3ENETQ_FETCH_IMAGE:
        /* Custom emoji images: own subdir, own handling. */
        if (FS3ECustomEmoji_OnFetchReply(msg)) break;
        if (msg->fs3em_Result == FS3ENETR_OK && app->avatarImages) {
            FS3ENetFetchImageReply *reply = (FS3ENetFetchImageReply *)msg->fs3em_Data;
            BOOL isMedia = reply && reply->fs3enf_Subdir &&
                           strcmp(reply->fs3enf_Subdir, FS3E_CACHE_SUBDIR_THUMBNAILS) == 0;
            BOOL isCard  = reply && reply->fs3enf_Subdir &&
                           strcmp(reply->fs3enf_Subdir, FS3E_CACHE_SUBDIR_CARDIMAGES) == 0;
            /* Full-size user icon for the media viewer: no thumbnail to
             * make, and the viewer owns (and deletes) the RAM:T file --
             * the thumbnail process must not get it too. */
            BOOL isAudio = reply && reply->fs3enf_Subdir &&
                           (strcmp(reply->fs3enf_Subdir, FS3E_CACHE_SUBDIR_AUDIO) == 0 ||
                            strcmp(reply->fs3enf_Subdir, FS3E_CACHE_SUBDIR_AVATARFULL) == 0);
            /* fs3enf_ExactLocalPath downloads (fs3emanageurl.c's archive
             * download, via FS3ENetFetchImageReq_AllocDownload) always come
             * back with an empty fs3enf_CachePath -- see FS3ENet_
             * HandleFetchImage()'s isExactPath branch in fs3enet.c, the
             * only path that ever leaves it empty. Same "not a thumbnail-
             * able image, don't fall into the avatar-thumbnail else branch"
             * reasoning as isAudio -- there is nothing further to do here,
             * the file is already at its final user-chosen destination. */
            BOOL isDownload = reply && (!reply->fs3enf_CachePath || !reply->fs3enf_CachePath[0]);

            /* Marks the Network window's row (if any -- a no-op for any
             * fetch that never sent a progress ping, see
             * FS3ENetworkView_OnFinished's doc comment) OK. Covers every
             * wantProgress fetch, not just isDownload ones -- e.g.
             * fs3emediaview.c's "click to view full image" also tracks
             * progress and deserves the same row update. */
            if (reply && reply->fs3enf_Key)
                FS3ENetworkView_OnFinished(&app->networkView, reply->fs3enf_Key, TRUE);

            if (reply && reply->fs3enf_Key && reply->fs3enf_LocalPath && !isAudio && !isDownload) {
                /* Hand the (possibly large, original-size) downloaded file
                 * to the thumbnail process instead of decoding/scaling it
                 * here -- see fs3ethumb.h. Its reply lands in
                 * FS3EApp_HandleThumbReply(), which uses fs3etmy_Kind to
                 * tell the three apart again. fs3enf_CachePath/IsTemp (see
                 * their doc comments in fs3enet.h) make sure the resized
                 * thumbnail always lands under a name stable across runs
                 * and that a RAM:T download gets cleaned up afterwards,
                 * regardless of whether the original itself was kept.
                 *
                 * Media/card thumbnails additionally honor minifyThumbnails
                 * (fs3esettings.h) -- but ALWAYS via the thumbnail process
                 * either way now: TRUE asks it to box-fit-scale to a BMP on
                 * disk (fs3etmr_RawDecode FALSE), FALSE asks it to decode at
                 * (capped) native size and hand the RGB24 pixels straight
                 * back in the reply instead (fs3etmr_RawDecode TRUE) -- see
                 * fs3ethumb.h's FS3EThumbMakeReq.fs3etmr_RawDecode and
                 * FS3EThumbMakeReply.fs3etmy_RawPixels doc comments. Nothing
                 * here decodes/reads a picture.datatype object on the GUI
                 * task any more; FS3EApp_HandleThumbReply() dispatches
                 * whichever reply shape comes back. Avatars/user icons
                 * always minify (never RawDecode) -- useful there since one
                 * user's icon is reused across many toots, unlike a
                 * thumbnail. */
                if (isMedia) {
                    if (!AvatarImages_IsMediaThumbRequested(app->avatarImages, reply->fs3enf_Key) &&
                        app->thumbRequestPort && app->thumbReplyPort &&
                        FS3EThumb_Request(app->thumbRequestPort, app->thumbReplyPort,
                            reply->fs3enf_LocalPath, reply->fs3enf_Key, FS3ETHUMB_KIND_MEDIA,
                            reply->fs3enf_CachePath, reply->fs3enf_IsTemp,
                            FS3ETHUMB_MEDIA_WIDTH, FS3ETHUMB_MEDIA_HEIGHT_CAP,
                            !app->settings.minifyThumbnails))
                    {
                        AvatarImages_MarkMediaThumbRequested(app->avatarImages, reply->fs3enf_Key);
                    }
                } else if (isCard) {
                    /* Reuses MEDIA's box-fit size cap -- a card image is
                     * the same kind of arbitrary-aspect photo a media
                     * attachment is, just tracked in its own pool (see
                     * FS3ETHUMB_KIND_CARD's doc comment). */
                    if (!AvatarImages_IsCardThumbRequested(app->avatarImages, reply->fs3enf_Key) &&
                        app->thumbRequestPort && app->thumbReplyPort &&
                        FS3EThumb_Request(app->thumbRequestPort, app->thumbReplyPort,
                            reply->fs3enf_LocalPath, reply->fs3enf_Key, FS3ETHUMB_KIND_CARD,
                            reply->fs3enf_CachePath, reply->fs3enf_IsTemp,
                            FS3ETHUMB_MEDIA_WIDTH, FS3ETHUMB_MEDIA_HEIGHT_CAP,
                            !app->settings.minifyThumbnails))
                    {
                        AvatarImages_MarkCardThumbRequested(app->avatarImages, reply->fs3enf_Key);
                    }
                } else if (app->thumbRequestPort && app->thumbReplyPort) {
                    if (!AvatarImages_IsThumbRequested(app->avatarImages, reply->fs3enf_Key) &&
                        FS3EThumb_Request(app->thumbRequestPort, app->thumbReplyPort,
                            reply->fs3enf_LocalPath, reply->fs3enf_Key, FS3ETHUMB_KIND_AVATAR,
                            reply->fs3enf_CachePath, reply->fs3enf_IsTemp,
                            FS3ETHUMB_AVATAR_SIZE, FS3ETHUMB_AVATAR_SIZE, FALSE))
                        AvatarImages_MarkThumbRequested(app->avatarImages, reply->fs3enf_Key);
                }
            }

            /* fs3emanageurl.c's archive download landed successfully --
             * see isDownload's doc comment above. Nothing else consumes
             * this reply (it skipped the whole thumbnail dispatch above),
             * so this is the only place a success ever gets surfaced. */
            if (isDownload && reply && reply->fs3enf_LocalPath) {
                char note[300];
                snprintf(note, sizeof(note), LOC(MSG_NETWORKV_DOWNLOADED), reply->fs3enf_LocalPath);
                notifyMessage(note, FS3ENOTIFY_OK);
            }
        } else if (msg->fs3em_Result != FS3ENETR_OK) {
            /* The network process's own fetch failed (bad HTTP status, a
             * chunked-download retry giving up, a stalled/dead connection
             * timing out, ...) -- msg->fs3em_Data on failure is still the
             * original FS3ENetFetchImageReq, not a reply, but fs3enf_Key/
             * Subdir sit at the same struct offset in both (see the
             * FS3EMediaView_OnFetchReply comment below), so reading them
             * through the Reply type here is the same established trick.
             * Previously silent: this request's key/url stays latched
             * "requested" forever with nothing logged, so the corresponding
             * tile is stuck showing a placeholder until something else
             * (a slot eviction, an app restart) clears that flag and lets
             * it be tried again. */
            const FS3ENetFetchImageReply *failedReply =
                (const FS3ENetFetchImageReply *)msg->fs3em_Data;
            /* Unlike failedReply's Key/Subdir above, fs3enf_Url/
             * fs3enf_ExactLocalPath have no Reply-side counterpart at all
             * (Reply has no 6th field to alias) -- this failure path's
             * fs3em_Data really is still the original FS3ENetFetchImageReq,
             * so read those two through the real type instead of pretending
             * it's still a Reply. */
            const FS3ENetFetchImageReq *failedReq =
                (const FS3ENetFetchImageReq *)msg->fs3em_Data;
            BOOL failedIsDownload = failedReq && failedReq->fs3enf_ExactLocalPath &&
                                     failedReq->fs3enf_ExactLocalPath[0];

/*            bdbprintf("FS3EApp: FETCH_IMAGE failed result=%ld key=%s subdir=%s\n",
                      (long)msg->fs3em_Result,
                      (failedReply && failedReply->fs3enf_Key) ? failedReply->fs3enf_Key : "?",
                      (failedReply && failedReply->fs3enf_Subdir) ? failedReply->fs3enf_Subdir : "?");
*/
            /* Same "no-op if no row" rule as the success path above. */
            if (failedReply && failedReply->fs3enf_Key)
                FS3ENetworkView_OnFinished(&app->networkView, failedReply->fs3enf_Key, FALSE);

            if (failedIsDownload) {
                char note[300];
                snprintf(note, sizeof(note), LOC(MSG_NETWORKV_FAILED),
                         failedReq->fs3enf_Url ? failedReq->fs3enf_Url : "?");
                notifyMessage(note, FS3ENOTIFY_ERROR);
            }
        }

        /* Same reply, independent consumer: FS3EMediaView_ShowUrl() may be
         * waiting on this exact URL (see fs3emediaview.h) -- ignores it if
         * not. No-op on failure beyond clearing its own pending/loading
         * state (msg->fs3em_Data on failure is the original request block,
         * not a reply -- fs3enf_Key sits at the same offset in both, see
         * FS3ENetFetchImageReq/Reply in fs3enet.h, so this is still safe). */
        FS3EMediaView_OnFetchReply(&app->mediaView, msg->fs3em_Result,
                                    (const FS3ENetFetchImageReply *)msg->fs3em_Data);
        break;

    case FS3ENETQ_FETCH_PROGRESS:
        /* Net-process-originated only -- never a real completed request
         * (see its doc comment in fs3enet.h). Does NOT touch any
         * request-completed state; the real FS3ENETQ_FETCH_IMAGE reply for
         * this download still arrives exactly once, handled above. */
        {
            FS3ENetFetchProgress *prog = (FS3ENetFetchProgress *)msg->fs3em_Data;
            if (prog && prog->fs3efp_Key) {
                FS3EMediaView_OnFetchProgress(&app->mediaView, prog->fs3efp_Key,
                                              prog->fs3efp_BytesSoFar, prog->fs3efp_TotalBytes);
                FS3ENetworkView_OnProgress(&app->networkView, prog->fs3efp_Key,
                                           prog->fs3efp_BytesSoFar, prog->fs3efp_TotalBytes);
            }
        }
        break;

    case FS3ENETQ_POST_STATUS:
        if (msg->fs3em_Result == FS3ENETR_OK) {
            /* If this was a reply, the parent toot's thread indicator
             * (short vertical bar + "..." -- see TTL_HOT_THREAD) should
             * appear right away instead of only after the timeline next
             * naturally refreshes. composeKind/composePostId are still
             * the reply's target here -- FS3ETootView_Close() below
             * doesn't touch either; they're only replaced by the next
             * SetComposeContext call (see fs3etootview.h). Same
             * "may have scrolled out of every channel by now" no-op
             * guard as FS3ENETQ_FAVORITE. Harmless if we're about to
             * navigate to that same discussion below (ClearPosts wipes
             * this patch's effect a moment later either way) -- kept
             * unconditional rather than special-cased on that, since
             * FS3EApp_OpenDiscussion itself bails out early on a bad/
             * missing statusId and this patch should still happen then. */
            if (app->tootView.composeKind == FS3ETOOT_KIND_REPLY &&
                app->tootView.composePostId && app->tootTimeline)
            {
                TTLPostUpdate upd;
                memset(&upd, 0, sizeof(upd));
                upd.postId = app->tootView.composePostId;
                upd.flags  = TTL_POSTUPD_REPLIES;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdatePost, (ULONG)&upd, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }

            /* Just replied -- jump straight to that discussion, same as
             * clicking the parent's "Follow discussion •••" affordance
             * (TTL_HOT_THREAD) would, so the freshly-posted reply is
             * immediately visible in context instead of just sitting
             * wherever the current channel happens to be. */
            if (app->tootView.composeKind == FS3ETOOT_KIND_REPLY &&
                app->tootView.composePostId)
            {
                FS3EApp_OpenDiscussion(app->tootView.composePostId, FALSE);
            }

            FS3ETootView_Close(&app->tootView);
        } else {
            /* Previously silent: the window just sat there with no clue
             * why nothing happened. Text/attachment/choosers are left
             * exactly as they were so the user can just retry -- most
             * failures here are transient (network) or, when this toot
             * carried a still-processing video/audio attachment, the
             * server 422ing because it isn't ready yet (see
             * FS3EMastodon_UploadMedia's doc comment in fs3enet_mastodon.h
             * for why that isn't polled around). */
            FS3ERequester_Show(app->tootView.window, LOC(MSG_REQ_TOOTERROR_TITLE),
                LOC(MSG_REQ_TOOTERROR_POST),
                LOC(MSG_REQ_OK_GADGETS), FS3EREQ_ERROR);
            ExpungeMessages();
        }
        break;

    case FS3ENETQ_EDIT_STATUS:
        /* Re-fetch the edited toot so the displayed one changes right
         * away, rather than patching in the text that was sent: mentions,
         * links and media come back as the server formatted them. */
        if (msg->fs3em_Result == FS3ENETR_OK) {
            if (msg->fs3em_Data)
                FS3EApp_RefreshStatus(((FS3ENetEditStatusReply *)msg->fs3em_Data)->fs3ee_StatusId);
            FS3ETootView_Close(&app->tootView);
        } else {
            FS3ERequester_Show(app->tootView.window, LOC(MSG_REQ_TOOTERROR_TITLE),
                LOC(MSG_REQ_TOOTERROR_EDIT),
                LOC(MSG_REQ_OK_GADGETS), FS3EREQ_ERROR);
            ExpungeMessages();
        }
        break;

    case FS3ENETQ_UPDATE_BIO:
        /* FS3ETOOT_KIND_MODIFY_BIO's submit path (FS3EApp_SubmitBioUpdate)
         * -- unlike EDIT_STATUS this DOES patch the live view in place
         * (TTIMELINE_UpdateProfileBio), since a profile header's own bio is
         * always on-screen right now if this window was even reachable
         * (see TTL_HOT_MODIFY_BIO). Sent to both VIEWMODE_User and
         * TTL_SEARCH_CHANNEL rather than picking one -- MODIFY_BIO is only
         * ever reachable on the connected user's OWN header (see
         * TTLPost.isOwn/TTLProfileHeaderSetup.isSelf), which can be showing
         * in either channel (own tab, or Search landing on yourself), and
         * the handler already no-ops on a channel with no header or a
         * mismatched account id. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline && app->accountId) {
            FS3ENetUpdateBioReply *reply = (FS3ENetUpdateBioReply *)msg->fs3em_Data;
            const char *newBio = (reply && reply->fs3eub_Note) ? reply->fs3eub_Note : "";
            TTLProfileBioUpdate upd;

            /* custom :shortcode: emojis, same as the header's first bio
             * (see emojiSub); copied by TTIMELINE_UpdateProfileBio */
            emojiScratchReset();
            if (reply) newBio = emojiSub(newBio, reply->fs3eub_Emojis);

            upd.accountId = app->accountId;
            upd.bio       = newBio;

            upd.channel = VIEWMODE_User;
            SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileBio, (ULONG)&upd, TAG_DONE);
            upd.channel = TTL_SEARCH_CHANNEL;
            SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileBio, (ULONG)&upd, TAG_DONE);

            FS3EApp_RefreshTimeline();

            FS3ETootView_Close(&app->tootView);
        } else {
            FS3ERequester_Show(app->tootView.window, LOC(MSG_REQ_PROFILEERROR_TITLE),
                LOC(MSG_REQ_PROFILEERROR_BODY),
                LOC(MSG_REQ_OK_GADGETS), FS3EREQ_ERROR);
            ExpungeMessages();
        }
        break;

    case FS3ENETQ_UPLOAD_MEDIA:
        /* Cancelled meanwhile -- the connection changed to another
         * account/server (see FS3EApp_FlushComposeState in fs3eaccounts.c):
         * this upload belongs to the old server, never submit or chain it. */
        if (!app->tootUploadPending) break;

        if (msg->fs3em_Result == FS3ENETR_OK) {
            FS3ENetUploadMediaReply *reply = (FS3ENetUploadMediaReply *)msg->fs3em_Data;
            const char *mediaId = (reply && reply->fs3eum_MediaId) ? reply->fs3eum_MediaId : NULL;

            /* Stash this upload's id into the next free pending slot --
             * AllocVec'd copy, since reply (and mediaId with it) is freed
             * right after this handler returns. */
            if (mediaId && mediaId[0] && app->pendingTootMediaCount < 2)
                app->pendingTootMediaIds[app->pendingTootMediaCount++] = NetStrDup(mediaId);

            if (app->pendingTootMedia2Path[0]) {
                /* A second attachment is queued behind this one (see its
                 * comment in friendsh3ep.h) -- fire its upload now instead
                 * of submitting yet; tootUploadPending stays TRUE. */
                FS3ENetUploadMediaReq *req = FS3ENetUploadMediaReq_Alloc(
                    app->accountApiBaseUrl, app->accountAccessToken,
                    app->pendingTootMedia2Path, app->pendingTootMedia2MimeType);

                app->pendingTootMedia2Path[0]  = '\0'; /* queue drained -- next reply submits */
                app->pendingTootMedia2MimeType = NULL;

                FS3EApp_NetSend(FS3ENETQ_UPLOAD_MEDIA, req, sizeof(*req));
                break;
            }

            /* No more uploads queued -- GID_TOOT_SEND_BUTTON's deferred
             * PUT/POST fires now, whether this was the only attachment or
             * the last of two. See app->tootUploadPending's doc comment in
             * friendsh3ep.h. */
            app->tootUploadPending = FALSE;
            FS3ETootView_UpdateSendEnabled(&app->tootView);

            {
                /* Ownership of pendingTootBody moves into FS3EApp_SubmitToot(),
                 * which FreeVec()s it -- clear our own pointer right after so
                 * nothing else could ever double-free it. */
                char *pendingBody = app->pendingTootBody;
                ULONG i;

                app->pendingTootBody = NULL;
                FS3EApp_SubmitToot(pendingBody, app->pendingTootVisibility,
                                    app->pendingTootQuotePolicy, app->pendingTootSensitive,
                                    app->pendingTootLanguage,
                                    (const char *const *)app->pendingTootMediaIds,
                                    app->pendingTootMediaCount,
                                    NULL, 0, 0, FALSE);

                for (i = 0; i < app->pendingTootMediaCount; i++) {
                    FreeVec(app->pendingTootMediaIds[i]);
                    app->pendingTootMediaIds[i] = NULL;
                }
                app->pendingTootMediaCount = 0;
            }
        } else {
            ULONG i;

            /* Whole toot is abandoned on any upload failure (whichever
             * attachment it was) -- same as before, just also draining
             * whatever the multi-attachment queue/collection above had. */
            app->tootUploadPending = FALSE;
            FS3ETootView_UpdateSendEnabled(&app->tootView);

            FS3ERequester_Show(app->tootView.window, LOC(MSG_REQ_ATTACHERROR_TITLE),
                LOC(MSG_REQ_ATTACH_UPLOAD),
                LOC(MSG_REQ_OK_GADGETS), FS3EREQ_ERROR);
            ExpungeMessages();
            if (app->pendingTootBody) {
                FreeVec(app->pendingTootBody);
                app->pendingTootBody = NULL;
            }
            for (i = 0; i < app->pendingTootMediaCount; i++) {
                FreeVec(app->pendingTootMediaIds[i]);
                app->pendingTootMediaIds[i] = NULL;
            }
            app->pendingTootMediaCount = 0;
            app->pendingTootMedia2Path[0]  = '\0';
            app->pendingTootMedia2MimeType = NULL;
        }
        break;

    case FS3ENETQ_DELETE_STATUS:
        /* Unlike EDIT_STATUS, a delete's effect on the timeline IS worth
         * reflecting immediately -- the toot is simply gone, no relayout-
         * height-cascade risk the way patching edited body text in place
         * would have (see EDIT_STATUS's comment above): TTIMELINE_RemovePost
         * unlinks+frees the post and rebuilds Y positions itself. Same
         * "may have already scrolled out of every channel" race as
         * FS3ENETQ_FAVORITE -- silently a no-op then. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetDeleteStatusReply *reply = (FS3ENetDeleteStatusReply *)msg->fs3em_Data;
            if (reply && reply->fs3ed_StatusId) {
                SetAttrs(app->tootTimeline, TTIMELINE_RemovePost,
                         (ULONG)reply->fs3ed_StatusId, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_FAVORITE:
        /* The toot may have scrolled out of every channel (evicted, or the
         * user cleared/switched away) by the time this reply lands --
         * TTIMELINE_UpdatePost is a silent no-op in that case, same as any
         * other async reply racing a list change. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetFavouriteReply *reply = (FS3ENetFavouriteReply *)msg->fs3em_Data;
            TTLPostUpdate upd;
            memset(&upd, 0, sizeof(upd));
            upd.postId     = reply->fs3efa_StatusId;
            upd.flags      = TTL_POSTUPD_FAVOURITED;
            upd.favourited = reply->fs3efa_Favourited;
            SetAttrs(app->tootTimeline, TTIMELINE_UpdatePost, (ULONG)&upd, TAG_DONE);
            FS3EApp_RefreshTimeline();
        }
        break;

    case FS3ENETQ_BOOKMARK:
        /* Same reasoning as FS3ENETQ_FAVORITE above. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetBookmarkReply *reply = (FS3ENetBookmarkReply *)msg->fs3em_Data;
            TTLPostUpdate upd;
            memset(&upd, 0, sizeof(upd));
            upd.postId     = reply->fs3ebk_StatusId;
            upd.flags      = TTL_POSTUPD_BOOKMARKED;
            upd.bookmarked = reply->fs3ebk_Bookmarked;
            SetAttrs(app->tootTimeline, TTIMELINE_UpdatePost, (ULONG)&upd, TAG_DONE);
            FS3EApp_RefreshTimeline();
        }
        break;

    case FS3ENETQ_VOTE_POLL:
        /* The vote itself carries back nothing but the status id it was
         * cast on (see FS3ENetVotePollReply's own doc comment) -- fire the
         * exact same single-status SINGLE_REFRESH fetch
         * FS3EApp_RefreshVisibleToots (F5) uses, so the poll's own bars/
         * "Already voted" show up as soon as the server confirms, without
         * waiting for a general refresh. Silently drops a failed vote
         * (network/HTTP error, already voted, poll closed meanwhile,
         * etc.) -- no explicit error requester, same "transient, just try
         * again" treatment TTL_HOT_FAVORITE/BOOST/BOOKMARK already give a
         * failed toggle. May have scrolled out of every channel by the
         * time this lands -- TIMELINE_RefreshPost is a silent no-op then,
         * same as every other async reply racing a list change. */
        if (msg->fs3em_Result == FS3ENETR_OK && msg->fs3em_Data)
            FS3EApp_RefreshStatus(((FS3ENetVotePollReply *)msg->fs3em_Data)->fs3evp_StatusId);
        break;

    case FS3ENETQ_BOOKMARKS_SYNC:
        /* Fire-and-forget backfill (see FS3ENetBookmarksSyncReq's own doc
         * comment) -- whatever it found (or didn't, including a network
         * failure: offline browsing should still show whatever's already
         * on disk), now fetch the first local page for real display. Not
         * gated on msg->fs3em_Result at all, deliberately. */
        FS3EApp_FetchBookmarksLocalPage(TRUE);
        break;

    case FS3ENETQ_BOOKMARKS_LOCAL:
        /* Local-cache equivalent of FS3ENETQ_NEWS's own reply handler --
         * same PageDirection-driven AddPost/AppendPost dispatch and walk-
         * order reasoning (see that case's comments), but entries are real
         * Status objects (FS3ENetStatus, not FS3ENetNewsItem), so this
         * reuses FS3EApp_MapStatusToPostSetup/TriggerMediaFetchesForStatus
         * verbatim, same as FS3ENETQ_TIMELINE. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetBookmarksLocalReply *reply = (FS3ENetBookmarksLocalReply *)msg->fs3em_Data;
            FS3ENetStatus *statuses = (FS3ENetStatus *)(reply + 1);
            BOOL  older = (reply->fs3ebl_PageDirection == FS3ENETPAGE_OLDER);
            ULONG addAttr = older ? TTIMELINE_AppendPost : TTIMELINE_AddPost;
            ULONG bit = (1UL << VIEWMODE_Bookmarks);
            ULONG i;

            if (reply->fs3ebl_AccountGeneration != app->accountGeneration) {
                break;
            }

            if (older) {
                app->olderPageInFlightMask &= ~bit;
            } else {
                app->timelineFetchedMask  &= ~bit;
                app->channelPopulatedMask |=  bit;
                if (reply->fs3ebl_Count == 0) app->channelEmptyMask |=  bit;
                else                          app->channelEmptyMask &= ~bit;
            }
            app->bookmarksLoadedCount += reply->fs3ebl_Count;

            for (i = 0; i < reply->fs3ebl_Count; i++) {
                ULONG idx = older ? i : (reply->fs3ebl_Count - 1 - i);
                TTLPostSetup post;
                memset(&post, 0, sizeof(post));
                FS3EApp_MapStatusToPostSetup(&post, &statuses[idx]);
                post.viewModeBits = bit;

                FS3EApp_TriggerMediaFetchesForStatus(&statuses[idx]);

                SetAttrs(app->tootTimeline, addAttr, (ULONG)&post, TAG_DONE);
            }

            if (!older)
                SetAttrs(app->tootTimeline, TTIMELINE_ScrollToNewest, TRUE, TAG_DONE);

            FS3EApp_RefreshTimeline();
        } else if (msg->fs3em_Result != FS3ENETR_OK) {
            FS3ENetBookmarksLocalReq *req = (FS3ENetBookmarksLocalReq *)msg->fs3em_Data;
            ULONG bit = (1UL << VIEWMODE_Bookmarks);

            if (req && req->fs3ebl_AccountGeneration != app->accountGeneration) {
                break;
            }

            if (req && req->fs3ebl_PageDirection == FS3ENETPAGE_OLDER) {
                app->olderPageInFlightMask &= ~bit;
            } else {
                app->timelineErrorMask   |= bit;
                app->timelineFetchedMask &= ~bit;
                app->lastTimelineResult   = msg->fs3em_Result;
            }
        }
        break;

    case FS3ENETQ_REBLOG:
        /* Same reasoning as FS3ENETQ_FAVORITE above. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetReblogReply *reply = (FS3ENetReblogReply *)msg->fs3em_Data;
            TTLPostUpdate upd;
            memset(&upd, 0, sizeof(upd));
            upd.postId    = reply->fs3ere_StatusId;
            upd.flags     = TTL_POSTUPD_REBLOGGED;
            upd.reblogged = reply->fs3ere_Reblogged;
            SetAttrs(app->tootTimeline, TTIMELINE_UpdatePost, (ULONG)&upd, TAG_DONE);
            FS3EApp_RefreshTimeline();
        }
        break;

    case FS3ENETQ_ACCOUNT_LOOKUP:
        /* VIEWMODE_User's own-profile header lookup (see
         * FS3EApp_ShowOwnProfileHeader) -- checked first since it fires the
         * exact same request type/shape as the Search-flow lookup below and
         * only accountProfileLookupPending tells them apart (both could
         * plausibly resolve to "the same account" if the user searches for
         * themselves via Search too, so the acct string alone can't be
         * trusted to disambiguate -- see accountProfileLookupPending's own
         * comment in friendsh3ep.h). Always clears the pending flag,
         * whether or not the account actually matches self, so it can never
         * get stuck TRUE. */
        if (app->accountProfileLookupPending) {
            app->accountProfileLookupPending = FALSE;

            if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
                app->accountId && app->accountId[0])
            {
                FS3ENetAccountLookupReply *reply = (FS3ENetAccountLookupReply *)msg->fs3em_Data;
                FS3EMastodonAccount *acc = &reply->fs3eal_Account;

                if (acc->fma_Id[0] && strcmp(app->accountId, acc->fma_Id) == 0) {
                    TTLProfileHeaderSetup setup;

                    app->accountProfileFetched = TRUE;

                    memset(&setup, 0, sizeof(setup));
                    setup.channel        = VIEWMODE_User;
                    setup.accountId      = acc->fma_Id;
                    emojiScratchReset(); /* see emojiSub */
                    setup.username       = acc->fma_DisplayName[0]
                                         ? emojiSub(acc->fma_DisplayName, acc->fma_Emojis)
                                         : acc->fma_Acct;
                    setup.acct           = acc->fma_Acct;
                    setup.avatarURL      = acc->fma_AvatarURL;
                    setup.bio            = emojiSub(acc->fma_Note, acc->fma_Emojis);
                    setup.followersCount = acc->fma_FollowersCount;
                    setup.followingCount = acc->fma_FollowingCount;
                    setup.following      = FALSE;
                    setup.showFollow     = FALSE; /* can't follow yourself */
                    setup.isSelf         = TRUE;

                    SetAttrs(app->tootTimeline, TTIMELINE_ShowProfile, (ULONG)&setup, TAG_DONE);

                    /* Own toots, as an "older" page so they land via
                     * TTIMELINE_AppendPost below the header -- same trick
                     * the Search branch below uses. */
                    {
                        char tl[128];
                        if (ViewModeTimeline(VIEWMODE_User, tl, sizeof(tl))) {
                            FS3ENetTimelineReq *tlReq = FS3ENetTimelineReq_Alloc(
                                VIEWMODE_User, FS3ENETPAGE_OLDER,
                                app->accountGeneration, FS3ENET_TLSHAPE_ARRAY,
                                app->accountApiBaseUrl,
                                app->accountAccessToken ? app->accountAccessToken : "",
                                tl, "", "", NULL);
                            if (tlReq)
                                FS3EApp_NetSend(FS3ENETQ_TIMELINE, tlReq, sizeof(FS3ENetTimelineReq));
                        }
                    }

                    FS3EApp_RefreshTimeline();
                }
            }
            break;
        }

        /* Stale-reply guard: the user may have clicked a second
         * avatar/mention before this lookup came back for the first
         * one -- only apply it if it's still the profile we last asked
         * for. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
            app->searchProfileAcct)
        {
            FS3ENetAccountLookupReply *reply = (FS3ENetAccountLookupReply *)msg->fs3em_Data;
            FS3EMastodonAccount *acc = &reply->fs3eal_Account;

            if (strcmp(app->searchProfileAcct, acc->fma_Acct) == 0) {
                TTLProfileHeaderSetup setup;
                BOOL isSelf = (app->accountId && acc->fma_Id[0] &&
                               strcmp(app->accountId, acc->fma_Id) == 0);

                if (app->searchProfileAccountId) FreeVec(app->searchProfileAccountId);
                app->searchProfileAccountId = NetStrDup(acc->fma_Id);

                memset(&setup, 0, sizeof(setup));
                setup.channel        = TTL_SEARCH_CHANNEL;
                setup.accountId      = acc->fma_Id;
                emojiScratchReset(); /* see emojiSub */
                setup.username       = acc->fma_DisplayName[0]
                                     ? emojiSub(acc->fma_DisplayName, acc->fma_Emojis)
                                     : acc->fma_Acct;
                setup.acct           = acc->fma_Acct;
                setup.avatarURL      = acc->fma_AvatarURL;
                setup.bio            = emojiSub(acc->fma_Note, acc->fma_Emojis);
                setup.followersCount = acc->fma_FollowersCount;
                setup.followingCount = acc->fma_FollowingCount;
                setup.following      = FALSE; /* unknown until the FS3ENETQ_RELATIONSHIP reply */
                setup.blocked        = FALSE; /* unknown until the FS3ENETQ_RELATIONSHIP reply */
                setup.showFollow     = !isSelf;
                setup.isSelf         = isSelf;

                SetAttrs(app->tootTimeline, TTIMELINE_ShowProfile, (ULONG)&setup, TAG_DONE);
                /* Back-restore scroll position -- see FS3EApp_HistoryBack.
                 * Not consumed here: the profile's toots (requested just
                 * below) land in a later FS3ENETQ_TIMELINE reply, which
                 * re-applies it once the content is actually tall enough. */
                historyApplyPendingScroll(VIEWMODE_Search, FALSE);

                /* Avatar fetch -- same cache/pipeline as a toot's own
                 * avatar, mirrors FS3EApp_SetAccount's own-avatar fetch
                 * block; a transparent cache hit if this acct's avatar
                 * was already fetched while scrolling a timeline. */
                if (app->avatarImages && acc->fma_Acct[0] &&
                    acc->fma_AvatarURL[0] &&
                    !AvatarImages_IsRequested(app->avatarImages, acc->fma_Acct))
                {
                    ULONG reqSize = sizeof(FS3ENetFetchImageReq)
                                  + strlen(acc->fma_AvatarURL) + 1
                                  + strlen(acc->fma_Acct) + 1
                                  + strlen(FS3E_CACHE_SUBDIR_USERICONS) + 1;
                    FS3ENetFetchImageReq *imgReq =
                        FS3ENetFetchImageReq_Alloc(acc->fma_AvatarURL, acc->fma_Acct,
                                                   FS3E_CACHE_SUBDIR_USERICONS,
                                                   (BOOL)app->settings.keepBigUserIcons,
                                                   FALSE);
                    if (imgReq) {
                        if (FS3EApp_NetSend(FS3ENETQ_FETCH_IMAGE, imgReq, reqSize))
                            AvatarImages_MarkRequested(app->avatarImages, acc->fma_Acct);
                        else
                            FreeVec(imgReq);
                    }
                }

                /* Relationship (skipped for a self-profile -- you can't
                 * follow yourself) + the profile's first toot page,
                 * always requested as an "older" page (even though it's
                 * the first one) so it lands via TTIMELINE_AppendPost
                 * below the header instead of the AddPost/prepend path
                 * FS3ENETPAGE_INITIAL would take -- see
                 * TTIMELINE_ShowProfile's comment in fs3etoottimeline.h. */
                if (!isSelf && app->accountAccessToken && app->accountAccessToken[0]) {
                    FS3ENetRelationshipReq *relReq = FS3ENetRelationshipReq_Alloc(
                        app->accountApiBaseUrl, app->accountAccessToken,
                        app->searchProfileAccountId);
                    if (relReq)
                        FS3EApp_NetSend(FS3ENETQ_RELATIONSHIP, relReq, sizeof(*relReq));
                }
                {
                    char tl[128];
                    if (ViewModeTimeline(VIEWMODE_Search, tl, sizeof(tl))) {
                        FS3ENetTimelineReq *tlReq = FS3ENetTimelineReq_Alloc(
                            VIEWMODE_Search, FS3ENETPAGE_OLDER,
                            app->accountGeneration, FS3ENET_TLSHAPE_ARRAY,
                            app->accountApiBaseUrl,
                            app->accountAccessToken ? app->accountAccessToken : "",
                            tl, "", "", NULL);
                        if (tlReq)
                            FS3EApp_NetSend(FS3ENETQ_TIMELINE, tlReq, sizeof(FS3ENetTimelineReq));
                    }
                }

                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_RELATIONSHIP:
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
            app->searchProfileAccountId)
        {
            FS3ENetRelationshipReply *reply = (FS3ENetRelationshipReply *)msg->fs3em_Data;
            if (strcmp(app->searchProfileAccountId, reply->fs3erl_AccountId) == 0) {
                TTLProfileFollowUpdate upd;
                TTLProfileBlockedUpdate bupd;
                upd.channel   = TTL_SEARCH_CHANNEL;
                upd.accountId = reply->fs3erl_AccountId;
                upd.following = reply->fs3erl_Following;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileFollow, (ULONG)&upd, TAG_DONE);
                bupd.channel   = TTL_SEARCH_CHANNEL;
                bupd.accountId = reply->fs3erl_AccountId;
                bupd.blocked   = reply->fs3erl_Blocking;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileBlocked, (ULONG)&bupd, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_RELATIONSHIPS:
        /* Batch "Follows you" badge fetch for an account-row list -- see
         * the FS3ENETQ_ACCOUNTS_LIST case above, which fires this
         * follow-up request. Each entry patches one row in place via
         * TTL_POSTUPD_RELATIONSHIP, matched by postId (the row's account
         * id) across whichever channel(s) still have it -- silently a
         * no-op for any row that scrolled out/got replaced in the
         * meantime, same as every other TTIMELINE_UpdatePost caller. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetRelationshipsReply *reply = (FS3ENetRelationshipsReply *)msg->fs3em_Data;
            FS3ENetRelationshipEntry *entries = (FS3ENetRelationshipEntry *)(reply + 1);
            ULONG i;

            if (reply->fs3erls_AccountGeneration != app->accountGeneration) {
                break;
            }

            for (i = 0; i < reply->fs3erls_Count; i++) {
                TTLPostUpdate upd;
                memset(&upd, 0, sizeof(upd));
                upd.postId     = entries[i].fs3erle_AccountId;
                upd.flags      = TTL_POSTUPD_RELATIONSHIP;
                upd.following  = entries[i].fs3erle_Following;
                upd.followedBy = entries[i].fs3erle_FollowedBy;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdatePost, (ULONG)&upd, TAG_DONE);
            }

            FS3EApp_RefreshTimeline();
        }
        break;

    case FS3ENETQ_FOLLOW:
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
            app->searchProfileAccountId)
        {
            FS3ENetFollowReply *reply = (FS3ENetFollowReply *)msg->fs3em_Data;
            if (strcmp(app->searchProfileAccountId, reply->fs3efo_AccountId) == 0) {
                TTLProfileFollowUpdate upd;
                upd.channel   = TTL_SEARCH_CHANNEL;
                upd.accountId = reply->fs3efo_AccountId;
                upd.following = reply->fs3efo_Following;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileFollow, (ULONG)&upd, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_BLOCK:
        /* No error requester on failure -- same "transient, just try again"
         * treatment FS3ENETQ_UNBLOCK/FOLLOW/FAVORITE/BOOST/BOOKMARK already
         * give a failed toggle. Unlike FS3ENETQ_UNBLOCK, also patches
         * following -- Mastodon auto-unfollows both directions on block, so
         * a still-showing "Following" state (from before the block) needs
         * clearing too, see FS3EMastodon_Block's own comment. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
            app->searchProfileAccountId)
        {
            FS3ENetBlockReply *reply = (FS3ENetBlockReply *)msg->fs3em_Data;
            if (strcmp(app->searchProfileAccountId, reply->fs3eblk_AccountId) == 0) {
                TTLProfileBlockedUpdate bupd;
                TTLProfileFollowUpdate  fupd;
                bupd.channel   = TTL_SEARCH_CHANNEL;
                bupd.accountId = reply->fs3eblk_AccountId;
                bupd.blocked   = reply->fs3eblk_Blocking;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileBlocked, (ULONG)&bupd, TAG_DONE);
                fupd.channel   = TTL_SEARCH_CHANNEL;
                fupd.accountId = reply->fs3eblk_AccountId;
                fupd.following = reply->fs3eblk_Following;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileFollow, (ULONG)&fupd, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_UNBLOCK:
        /* No error requester on failure -- same "transient, just try again"
         * treatment FS3ENETQ_FOLLOW/FAVORITE/BOOST/BOOKMARK already give a
         * failed toggle; the Unblock button just stays visible, one more
         * click retries. On success, the resulting state is always
         * "not blocked" (see FS3EMastodon_Unblock's own comment), so this
         * doesn't need to read anything back from the reply beyond which
         * account it was for. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline &&
            app->searchProfileAccountId)
        {
            FS3ENetUnblockReply *reply = (FS3ENetUnblockReply *)msg->fs3em_Data;
            if (strcmp(app->searchProfileAccountId, reply->fs3eub_AccountId) == 0) {
                TTLProfileBlockedUpdate bupd;
                bupd.channel   = TTL_SEARCH_CHANNEL;
                bupd.accountId = reply->fs3eub_AccountId;
                bupd.blocked   = FALSE;
                SetAttrs(app->tootTimeline, TTIMELINE_UpdateProfileBlocked, (ULONG)&bupd, TAG_DONE);
                FS3EApp_RefreshTimeline();
            }
        }
        break;

    case FS3ENETQ_TRANSLATE_STATUS:
        /* No error requester on failure -- see FS3ENETQ_TRANSLATE_STATUS's
         * own doc comment in fs3enet.h: the toot simply keeps showing its
         * original text, same as if the Translate row had never been
         * clicked. */
        if (msg->fs3em_Result == FS3ENETR_OK && app->tootTimeline) {
            FS3ENetTranslateStatusReply *reply = (FS3ENetTranslateStatusReply *)msg->fs3em_Data;
            TTLTranslationSetup setup;
            setup.postId         = reply->fs3ets_StatusId;
            setup.translatedText = reply->fs3ets_TranslatedContent;
            SetAttrs(app->tootTimeline, TTIMELINE_ApplyTranslation, (ULONG)&setup, TAG_DONE);
            FS3EApp_RefreshTimeline();
        }
        break;

    default:
        break;
    }

    FS3EApp_CheckConnectionState();
}

/* FS3ETHUMBQ_MAKE reply -- the thumbnail process has finished decoding and
 * box-fit-scaling one avatar's or media attachment's original download
 * down to a small BMP (see fs3ethumb.h); fs3etmy_Kind says which. All that
 * remains on the GUI task is a cheap direct read of that already-small
 * file's pixels; scaling to the live display size happens at draw time
 * (RgbImage_DrawScaled), not here. */
/* See fs3erequests.h: set by FS3EApp_RefreshTimeline(), consumed (passed
 * as TTLPF_REDRAW) by the next FS3EApp_TimelineStep(). */
BOOL fs3eTimelineRedrawRequested = FALSE;

void FS3EApp_RefreshTimeline(void)
{
    fs3eTimelineRedrawRequested = TRUE;
    /* Guarantees a main-loop round even when called outside one (e.g.
     * before the first Wait()). Own task, so this just sets the bit. */
    if (myTask) Signal(myTask, SIGBREAKF_CTRL_F);
}

void FS3EApp_TimelineStep(void)
{
    ULONG r;

    if (!app || !app->tootTimeline || !CurrentMainWindow) return;

    r = DoMethod(app->tootTimeline, TTLM_Prepare, (ULONG)CurrentMainWindow,
                 fs3eTimelineRedrawRequested ? TTLPF_REDRAW : 0);
    /* The gadget latched the request (TTLPF_REDRAW), even if it could not
     * act on it yet. */
    fs3eTimelineRedrawRequested = FALSE;

    if (r & TTLPR_REDRAW)
        RefreshGList((struct Gadget *)app->tootTimeline, CurrentMainWindow, NULL, 1);

    /* More dirty tiles: wake the loop again right away. Wait() returns at
     * once, the next round first handles every message that arrived
     * (IDCMP, network/thumb/audio replies, BOOPSI queue), then comes back
     * here for the next tile. */
    if ((r & TTLPR_MORE) && myTask)
        Signal(myTask, SIGBREAKF_CTRL_F);
}

BOOL FS3EApp_HandleThumbReply(FS3EThumbMessage *msg)
{
    FS3EThumbMakeReply *reply = (FS3EThumbMakeReply *)msg->fs3etm_Data;

    /* NULL only if FS3EThumb_BuildReply()'s own reply allocation failed on
     * the thumbnail process side -- nothing left to identify which entry
     * this was for, so there's nothing to do but drop it (same best-effort
     * "an allocation failure isn't worth failing over" precedent as
     * network_fs3e/fs3enet.c's FS3ENet_SendProgress). */
    if (!reply) return FALSE;

    /* Custom emoji image: ARGB pixels (NULL if decoding failed), not for
     * the avatar/media pools. The emoji module takes the buffer over. */
    if (reply->fs3etmy_Kind == FS3ETHUMB_KIND_EMOJI) {
        UBYTE *argb = reply->fs3etmy_RawPixels;
        reply->fs3etmy_RawPixels = NULL;
        return FS3ECustomEmoji_OnDecoded(reply->fs3etmy_Key, argb,
                                         reply->fs3etmy_RawWidth, reply->fs3etmy_RawHeight);
    }

    /* A raw-decode reply (fs3etmy_RawPixels non-NULL) has an empty
     * fs3etmy_ThumbPath -- nothing was written to disk (see
     * fs3ethumb.h's doc comments) -- so the "is there something to use"
     * check has to accept either shape, not just a non-empty path. */
    if (msg->fs3etm_Result == FS3ETHUMBR_OK && app->avatarImages &&
        reply->fs3etmy_Key[0] &&
        (reply->fs3etmy_ThumbPath[0] || reply->fs3etmy_RawPixels))
    {
        /* Pixels already read (either a true fs3etmr_RawDecode reply, or
         * the thumbnail process reading its own minified BMP back before
         * replying -- see fs3etmy_RawPixels's doc comment in fs3ethumb.h,
         * either way this applies regardless of Kind now): adopt the
         * buffer directly via the *ThumbReadyRgb() calls, no GUI-side
         * file I/O or datatype call at all. NULL the field out
         * immediately after adopting -- ownership transfers to
         * RgbImage_AdoptBuffer(), and FS3EThumb_FreeMessage()'s safety-
         * net free (see its doc comment) must not double-free it.
         * Otherwise (that read-back failed -- see fs3etmy_RawPixels's
         * "best-effort" doc comment) fall back to the *ThumbReady() path
         * calls that load fs3etmy_ThumbPath themselves, same as before
         * this all existed. */
        if (reply->fs3etmy_Kind == FS3ETHUMB_KIND_MEDIA) {
            if (reply->fs3etmy_RawPixels) {
                AvatarImages_MediaThumbReadyRgb(app->avatarImages, reply->fs3etmy_Key,
                    reply->fs3etmy_RawPixels, reply->fs3etmy_RawWidth, reply->fs3etmy_RawHeight);
                reply->fs3etmy_RawPixels = NULL;
            } else {
                AvatarImages_MediaThumbReady(app->avatarImages, reply->fs3etmy_Key,
                                              reply->fs3etmy_ThumbPath);
            }
        } else if (reply->fs3etmy_Kind == FS3ETHUMB_KIND_CARD) {
            if (reply->fs3etmy_RawPixels) {
                AvatarImages_CardThumbReadyRgb(app->avatarImages, reply->fs3etmy_Key,
                    reply->fs3etmy_RawPixels, reply->fs3etmy_RawWidth, reply->fs3etmy_RawHeight);
                reply->fs3etmy_RawPixels = NULL;
            } else {
                AvatarImages_CardThumbReady(app->avatarImages, reply->fs3etmy_Key,
                                             reply->fs3etmy_ThumbPath);
            }
        } else {
            if (reply->fs3etmy_RawPixels) {
                AvatarImages_ThumbReadyRgb(app->avatarImages, reply->fs3etmy_Key,
                    reply->fs3etmy_RawPixels, reply->fs3etmy_RawWidth, reply->fs3etmy_RawHeight);
                reply->fs3etmy_RawPixels = NULL;
            } else {
                AvatarImages_ThumbReady(app->avatarImages, reply->fs3etmy_Key,
                                         reply->fs3etmy_ThumbPath);
            }
            if (app->accountAcct && strcmp(reply->fs3etmy_Key, app->accountAcct) == 0)
                FS3EApp_UpdateUserIcon();
        }
        if (app->tootTimeline) {
            /* This image just became available in the cache -- one-shot
             * event, not a poll: invalidate only the tiles whose rows
             * use this key (see TTIMELINE_InvalidateImageKey), so they
             * get redrawn with the real image instead of the placeholder.
             * No redraw here: the main loop's drain does one
             * FS3EApp_RefreshTimeline() for the whole burst. */
            SetAttrs(app->tootTimeline, TTIMELINE_InvalidateImageKey,
                     (ULONG)reply->fs3etmy_Key, TAG_DONE);
            return TRUE;
        }
    }
    else if (msg->fs3etm_Result == FS3ETHUMBR_ERROR && app->avatarImages &&
             reply->fs3etmy_Key[0])
    {
        /* Previously silently dropped: a failed decode left the entry's
         * .requested flag latched forever with no distinction from
         * "still pending", so AvatarImages_Get(Media)() returned NULL
         * forever and the placeholder redrew with nothing to explain why.
         * Latch it explicitly instead, with the sniffed format (see
         * FS3EThumb_HandleMake/BmImage_SniffFormat) so the tile renderer
         * can show e.g. "webp" instead of a bare box. */
        UBYTE fmt = (UBYTE)reply->fs3etmy_DetectedFormat;
        /* bdbprintf("FS3EApp: thumbnail process failed key=%s src=%s kind=%ld fmt=%ld\n",
                   reply->fs3etmy_Key, reply->fs3etmy_SrcPath, (long)reply->fs3etmy_Kind, (long)fmt);
        */
        if (reply->fs3etmy_Kind == FS3ETHUMB_KIND_MEDIA)
            AvatarImages_MarkMediaFailed(app->avatarImages, reply->fs3etmy_Key, fmt);
        else if (reply->fs3etmy_Kind == FS3ETHUMB_KIND_CARD)
            AvatarImages_MarkCardFailed(app->avatarImages, reply->fs3etmy_Key, fmt);
        else
            AvatarImages_MarkFailed(app->avatarImages, reply->fs3etmy_Key, fmt);

        if (app->tootTimeline) {
            SetAttrs(app->tootTimeline, TTIMELINE_InvalidateImageKey,
                     (ULONG)reply->fs3etmy_Key, TAG_DONE);
            return TRUE;
        }
    }
    return FALSE;
}

