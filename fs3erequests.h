#ifndef FS3EREQUESTS_H
#define FS3EREQUESTS_H

/*
 * fs3erequests.c - network/thumbnail request construction and async reply
 * dispatch, split out of friendsh3ep.c. See friendsh3ep.h for struct App
 * and the shared application state these functions read/write.
 */

#include "network_fs3e/fs3enet.h"
#include "fs3ethumb.h"

/* Send a pre-allocated request block to the network process asynchronously.
 * See fs3erequests.c for the full doc comment. */
BOOL FS3EApp_NetSend(ULONG type, APTR data, ULONG dataLen);

/* Fire the initial fetch for viewMode, if credentials are available and one
 * hasn't already been started for that channel. */
void FS3EApp_FetchTimeline(ULONG viewMode);

/* Fire an older/newer pagination fetch for viewMode. */
void FS3EApp_FetchTimelinePage(ULONG viewMode, ULONG direction);

/* Fires one FS3ENETQ_NOTIF_POLL check ("anything newer than
 * app->accountLastSeenNotifId?") if an account is connected and no poll is
 * already in flight. See its reply case (FS3ENETQ_NOTIF_POLL) in
 * fs3erequests.c for what happens on success -- updates
 * app->notifHasUnseen/notifNewestKnownId and the nav button badge (see
 * FS3EApp_UpdateNotifBadge in friendsh3ep.c). Not normally called
 * directly -- see FS3EApp_RestartNotifPollTimer below, which drives this
 * on a repeating timer. */
void FS3EApp_PollNotifications(void);

/* (Re)starts the repeating FS3ETimer that calls FS3EApp_PollNotifications
 * every app->settings.tootCheckIntervalSec seconds (see fs3etimer.h's
 * "repeating timer" idiom -- same one Action_TimelineAutoscrollPlay uses
 * in fs3eaction.c). Called once at startup (main(), right after
 * FS3ETimer_Init()) and again whenever the user changes the interval in
 * Settings (fs3esettingsview.c) so the new value takes effect immediately
 * instead of only on next launch. Safe to call before an account is
 * connected -- FS3EApp_PollNotifications itself no-ops without one, same
 * as FS3EApp_FetchTimeline's own credential guards. */
void FS3EApp_RestartNotifPollTimer(void);

/* Open (or re-open) a user's profile in the Search channel. */
void FS3EApp_OpenProfile(const char *acctOrHandle);

/* Seed VIEWMODE_User's own profile header the first time the User tab is
 * shown each session -- see its own doc comment in fs3erequests.c. */
void FS3EApp_ShowOwnProfileHeader(void);

/* "Discussion mode" -- show statusId's toot plus its replies in the Search
 * channel. includeAncestors FALSE: just the toot + its descendants (see
 * TTL_HOT_THREAD). TRUE: the whole thread -- ancestors, the toot, and its
 * descendants (see TTL_HOT_THREAD_UP). */
void FS3EApp_OpenDiscussion(const char *statusId, BOOL includeAncestors);

/* F5 "refresh visible toots" -- re-fetches, one at a time, every toot
 * currently on screen in the active TootTimeline channel and patches its
 * data in place (see TTIMELINE_GetVisiblePosts/RefreshPost), AND checks for
 * anything posted since the channel's current top (same FS3ENETPAGE_NEWER
 * fetch the pinned "Look for something new" row fires) so a brand new toot
 * (e.g. one you just posted yourself) actually appears on F5 instead of
 * only updating what was already shown. */
void FS3EApp_RefreshVisibleToots(void);

/* Clears and re-fetches VIEWMODE_Bookmarks from scratch (local cache page 0
 * + a fresh server backfill sync) -- unlike every other channel, Bookmarks
 * doesn't just fetch once per session: bookmarking a toot is a purely local
 * action (see FS3ENETQ_BOOKMARK's own cache write), so re-entering the tab
 * or hitting F5 while on it should always pick up anything bookmarked since
 * the channel was last loaded, not silently stay stale for the rest of the
 * session. Called from fs3e_setViewMode (switching INTO Bookmarks) and
 * FS3EApp_RefreshVisibleToots (F5 while already on it). Safe no-op if
 * app->tootTimeline doesn't exist yet. */
void FS3EApp_ReloadBookmarks(void);

/* TTL_HOT_TRANSLATE click ("not cached yet" branch) -- fires
 * FS3ENETQ_TRANSLATE_STATUS for postId, targeting the OS's own preferred
 * language (FS3EOSLocale_LanguageCode()). See fs3erequests.c. */
void FS3EApp_TranslateStatus(const char *postId);

/* Word/hashtag search in the Search channel. */
void FS3EApp_SearchWord(const char *query);

/* Fuzzy account search in the Search channel (flat list of TTLAccountRow_Class
 * rows, no profile header) -- single page only, see FS3ENETQ_ACCOUNTS_LIST's
 * doc comment in fs3enet.h. */
void FS3EApp_SearchAccount(const char *query);

/* "Tell me about this server" lookup in the Search channel -- domainOrUrl
 * may be a bare domain ("mastodon.social") or a full "https://..." URL;
 * works for ANY reachable Mastodon-API-compatible server, not just the
 * connected account's own (no access token needed, see
 * FS3ENETQ_INSTANCE_DETAILS' doc comment in fs3enet.h). See fs3erequests.c
 * for the full doc comment. */
void FS3EApp_SearchInstance(const char *domainOrUrl);

/* Show app->searchProfileAccountId's followers/following list in the Search
 * channel, same flat account-row list as FS3EApp_SearchAccount -- called
 * from clicking "N Followers"/"N Following" in an open profile view. No-op
 * if no profile is currently open. */
void FS3EApp_ShowFollowers(void);
void FS3EApp_ShowFollowing(void);

/* Show the connected account's own GET /api/v1/blocks in the Search
 * channel, same flat account-row list as FS3EApp_ShowFollowers/Following
 * above but with no profile involved (there's no single "whose list" to
 * name -- it's always your own) -- called from the FriendSh3ep menu's
 * "Blocked Users..." (Action_ShowBlockedUsers, fs3eaction.c), not a
 * profile-header button. No-op if not logged in with a real account. */
void FS3EApp_ShowBlockedUsers(void);
void FS3EApp_ShowBlockedServers(void);
void FS3EApp_ShowFavouritedBy(const char *statusId);
void FS3EApp_ShowRebloggedBy(const char *statusId);

/* Back history (see App.history in friendsh3ep.h).
 * FS3EApp_HistoryPush snapshots the page currently shown (view mode,
 * scroll position, Search page parameters) -- called by fs3e_setViewMode
 * and by every Search page entry point, right before the page changes.
 * No-op while FS3EApp_HistoryBack is restoring a page.
 * FS3EApp_HistoryBack (back button, Delete key) pops the newest entry and
 * reopens that page at its saved scroll position; no-op if empty.
 * FS3EApp_HistoryClear frees every entry (account switch, shutdown). */
void FS3EApp_HistoryPush(void);

/* Frees the last custom-emoji substituted strings kept by the post mapping
 * (see emojiSub in fs3erequests.c). Call once at shutdown. */
void FS3EApp_FreeEmojiScratch(void);
void FS3EApp_HistoryBack(void);
void FS3EApp_HistoryClear(void);

/* GID_LOGIN_LOGIN_BUTTON -- start a fresh OAuth flow for the server typed
 * into the login window. */
void FS3EApp_LoginStart(void);

/* GID_LOGIN_SUBMIT_CODE_BUTTON -- exchange the pasted OOB code for an
 * access token. */
void FS3EApp_LoginSubmitCode(void);

/* GID_LOGIN_ANON_BUTTON -- connect to the server typed into the login
 * window with no OAuth at all (accessToken left empty, see
 * FS3EACCOUNT_ANON_ACCT in fs3eaccounts.h). Local/Federated (and a
 * profile's own public statuses) work under this; Home/Notifications/
 * Search/posting stay disabled until a real login. */
void FS3EApp_ConnectAnonymously(void);

/* Explicitly triggers a timeline-thumbnail fetch for one attachment URL,
 * bypassing settings.thumbnailsOnlyOnClick's gate -- call when the user
 * opens that attachment in FS3EMediaView (TTL_HOT_IMAGE/PLAY_AUDIO), so
 * the blurhash placeholder (fs3eblurhash.h) gets replaced by the real
 * thumbnail next time the post is drawn. Safe to call unconditionally. */
void FS3EApp_TriggerMediaThumbFetch(const char *url);

/* Handle one reply message from the network process. */
void FS3EApp_HandleNetReply(FS3ENetMessage *msg);

/* Handle one reply message from the thumbnail process. Only invalidates
 * the timeline tiles that use the arrived image; returns TRUE when the
 * timeline needs a redraw, so the main loop's drain can do a single
 * FS3EApp_RefreshTimeline() for a whole burst of replies instead of one
 * full redraw per image. */
BOOL FS3EApp_HandleThumbReply(FS3EThumbMessage *msg);

/* Ask for a toot timeline redraw. Deferred and coalesced: only sets a
 * flag (and self-signals the main loop), the work happens in
 * FS3EApp_TimelineStep() at the end of the current main-loop round -- so
 * any number of calls in one round cost one redraw. Use this instead of a
 * bare RefreshGList() on app->tootTimeline, or the tile work lands back
 * inside GM_RENDER under the layer lock and freezes the pointer on slow
 * CPUs. Main task only; safe with no window/timeline. */
void FS3EApp_RefreshTimeline(void);

/* Once per main-loop round, after every message of the round was handled:
 * one TTLM_Prepare step (renders at most ONE dirty tile -- see
 * fs3etoottimeline.h), RefreshGList when it says the visible picture is
 * complete, and a self-signal when tiles remain so the next round (after
 * whatever messages arrived meanwhile) continues the work. */
void FS3EApp_TimelineStep(void);

/* Set by FS3EApp_RefreshTimeline(), consumed by FS3EApp_TimelineStep(). */
extern BOOL fs3eTimelineRedrawRequested;

/* Main loop test, no call: is FS3EApp_TimelineStep() worth running this
 * round? TRUE on a pending FS3EApp_RefreshTimeline() or when the timeline
 * gadget raised its prepareWanted flag (TTIMELINE_PrepareWantedPtr). */
#define FS3EApp_TimelineStepNeeded() \
    (fs3eTimelineRedrawRequested || \
     (app->tootTimelinePrepareWanted && *app->tootTimelinePrepareWanted))

#endif /* FS3EREQUESTS_H */
