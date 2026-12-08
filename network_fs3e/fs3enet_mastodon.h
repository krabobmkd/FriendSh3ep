#ifndef FS3ENET_MASTODON_H
#define FS3ENET_MASTODON_H

/*
 * FriendSh3ep network process - Mastodon REST API calls.
 *
 * Mirrors the sequence of calls brutaldon makes via Mastodon.py (see
 * ~/Code/Amiga/brutaldon/brutaldon/views.py and ../ARCHITECTURE.md section
 * 3/4): app registration, the out-of-band OAuth code exchange, account
 * verification, timeline fetch and posting a status.
 *
 * All functions are blocking and must be called from the network process
 * after FS3EHttp_Init(). apiBaseUrl is the instance's base URL, e.g.
 * "https://mastodon.social" (no trailing slash).
 */

#include <exec/types.h>

#include "cjson/cJSON.h"

/* Out-of-band redirect URI - see ARCHITECTURE.md section 4.4. The user
 * authorizes in any browser and is shown a code to paste back into
 * FriendSh3ep, so no local HTTP listener is needed. */
#define FS3EMASTODON_OOB_REDIRECT_URI "urn:ietf:wg:oauth:2.0:oob"

/* Scopes requested for the whole app. */
#define FS3EMASTODON_SCOPES "read write follow"

/* Account fields needed after login (see verify_credentials). Avatar URLs
 * point at images the GUI will fetch/cache separately (FS3ENETQ_FETCH_IMAGE,
 * Phase 2).
 *
 * All char * fields are either:
 *   a) individually AllocVec'd (temporary use inside FS3EMastodon_VerifyCredentials
 *      callers) — free with FS3EMastodonAccount_Free(); or
 *   b) pointing into a surrounding flat IPC block — do NOT call
 *      FS3EMastodonAccount_Free() on those; FreeVec the enclosing block instead.
 */
typedef struct FS3EMastodonAccount
{
    char *fma_Id;
    char *fma_Username;
    char *fma_Acct;
    char *fma_DisplayName;
    char *fma_AvatarURL;

    /* Profile-view fields -- unset ("" / 0) by FS3EMastodon_VerifyCredentials,
     * which has no reason to fetch them; only FS3EMastodon_LookupAccount
     * fills these in. */
    char  *fma_Note;            /* bio, HTML-stripped */
    ULONG  fma_FollowersCount;
    ULONG  fma_FollowingCount;

    /* Custom emojis usable in fma_DisplayName/fma_Note (the account's own
     * "emojis" array), packed like FS3ENetStatus.fmas_Emojis:
     * "shortcode\0static_url\0...\0". NULL if none or not fetched --
     * filled only by FS3EMastodon_LookupAccount and the accounts lists. */
    char  *fma_Emojis;
} FS3EMastodonAccount;

/* Frees each individually-AllocVec'd string field. Only call this on an
 * account whose fields were set by FS3EMastodon_VerifyCredentials() directly
 * (i.e. not part of a flat IPC block). */
void FS3EMastodonAccount_Free(FS3EMastodonAccount *acc);

/*
 * POST /api/v1/apps - register FriendSh3ep as an OAuth app on apiBaseUrl.
 * On success fills outClientId/outClientSecret (NUL-terminated) and
 * returns TRUE.
 */
BOOL FS3EMastodon_CreateApp(const char *apiBaseUrl, const char *clientName,
                           char *outClientId, ULONG clientIdSize,
                           char *outClientSecret, ULONG clientSecretSize);

/*
 * Builds the "GET /oauth/authorize?..." URL the user should open in a
 * browser to authorize FriendSh3ep. Does not perform any request.
 */
void FS3EMastodon_BuildAuthorizeURL(const char *apiBaseUrl, const char *clientId,
                                   char *outUrl, ULONG outUrlSize);

/*
 * POST /oauth/token - exchanges the code the user pasted back (after
 * authorizing via the URL from FS3EMastodon_BuildAuthorizeURL()) for an
 * access token. On success fills outAccessToken and returns TRUE.
 * outRefreshToken/outExpiresIn are filled too when the server sends them
 * ("" / 0 otherwise -- real Mastodon tokens never expire and come with no
 * refresh token; Pleroma/Akkoma tokens expire after 30 days by default
 * and must be renewed with FS3EMastodon_RefreshToken()).
 */
BOOL FS3EMastodon_ExchangeCode(const char *apiBaseUrl, const char *clientId,
                              const char *clientSecret, const char *code,
                              char *outAccessToken, ULONG outAccessTokenSize,
                              char *outRefreshToken, ULONG outRefreshTokenSize,
                              ULONG *outExpiresIn);

/*
 * POST /oauth/token with grant_type=refresh_token - trades a refresh token
 * (from ExchangeCode or a previous refresh) for a new access token, no
 * browser round-trip. Same out params as ExchangeCode; outRefreshToken may
 * come back "" (server kept the old one valid -- caller should then keep
 * using it). outRejected (may be NULL) is TRUE only when the server
 * answered without a token (refresh token revoked/expired too), FALSE on
 * no response at all. Returns FALSE immediately if any input is empty.
 */
BOOL FS3EMastodon_RefreshToken(const char *apiBaseUrl, const char *clientId,
                              const char *clientSecret, const char *refreshToken,
                              char *outAccessToken, ULONG outAccessTokenSize,
                              char *outRefreshToken, ULONG outRefreshTokenSize,
                              ULONG *outExpiresIn, BOOL *outRejected);

/*
 * GET /api/v1/accounts/verify_credentials - confirms accessToken is valid
 * and returns the logged-in account's basic info.
 *
 * outRejected (may be NULL if the caller doesn't care) is set TRUE only
 * when the server actually answered but the answer wasn't a valid account
 * (a Doorkeeper-style {"error":"The access token is invalid"} body -- any
 * {"error":...} object except the rate limiter's "Too many requests") --
 * i.e. a confirmed rejection of
 * THIS token, not just "couldn't reach the server". Left FALSE (never set
 * TRUE) when the request didn't get a response at all (FS3EHttp_Get
 * itself failed -- DNS/connect/TLS failure, no internet, ...), since that
 * says nothing about the token's own validity. Always FALSE when this
 * function returns TRUE. Callers that need to tell "your token was
 * revoked" apart from "we're offline right now" (see
 * FS3EApp_VerifyStoredAccount() in fs3eaccounts.c) should pass a non-NULL
 * pointer; FS3ENET_HandleLoginFinish doesn't bother, both cases already
 * show the same "couldn't log in" message there.
 */
BOOL FS3EMastodon_VerifyCredentials(const char *apiBaseUrl, const char *accessToken,
                                   FS3EMastodonAccount *outAccount, BOOL *outRejected);

/*
 * GET /api/v1/{timeline} (or /api/v2/{timeline} -- see
 * FS3ENET_TLSHAPE_SEARCH_STATUSES below) -- timeline is the full path
 * relative to that, e.g. "timelines/home?limit=20",
 * "accounts/123/statuses?limit=20" (a user's own toots), "statuses/123"
 * (one status), "statuses/123/context" (that status' replies), or
 * "search?type=statuses&limit=20&q=..." (word/hashtag search). On success
 * *outJson is a cJSON array of Status objects owned by the caller, who
 * must cJSON_Delete() it -- regardless of responseShape, always a plain
 * array, never the raw shape the endpoint itself returned.
 *
 * responseShape is a `enum FS3ENetTimelineShape` value from fs3enet.h,
 * passed as a plain ULONG here since that header is the one including
 * this one, not the reverse (same reasoning TootTimeline keeps its own
 * TTL_MEDIA_KIND_* defines instead of including fs3enet.h directly):
 *   FS3ENET_TLSHAPE_ARRAY (0)        -- endpoint already returns Status[]
 *   FS3ENET_TLSHAPE_SINGLE (1)       -- endpoint returns one Status object;
 *                                        wrapped into a 1-element array
 *   FS3ENET_TLSHAPE_CONTEXT_DESCENDANTS (2) -- endpoint returns
 *                                        {"ancestors":[...],"descendants":[...]};
 *                                        only descendants is unwrapped and
 *                                        returned, ancestors is discarded
 *   FS3ENET_TLSHAPE_SEARCH_STATUSES (3) -- GET /api/v2/{timeline} (not v1);
 *                                        endpoint returns
 *                                        {"accounts":[...],"statuses":[...],
 *                                        "hashtags":[...]}; only statuses is
 *                                        unwrapped and returned, the rest
 *                                        discarded -- word and hashtag
 *                                        search both go through this same
 *                                        shape/endpoint (Mastodon's own
 *                                        search treats a leading '#' in q
 *                                        as a hashtag match)
 *   FS3ENET_TLSHAPE_SINGLE_REFRESH (4)  -- identical wire shape to SINGLE
 *                                        (GET .../statuses/:id, one Status
 *                                        object); only the GUI's reply
 *                                        handling differs (F5 refresh patch
 *                                        vs. new-toot insert), so it's
 *                                        normalized the same way here
 *   FS3ENET_TLSHAPE_SEARCH_ACCOUNTS (5) -- GET /api/v2/{timeline} (not v1);
 *                                        same {"accounts":[...],"statuses":[...],
 *                                        "hashtags":[...]} wrapper as
 *                                        SEARCH_STATUSES, just unwrapping
 *                                        "accounts" instead -- used by
 *                                        FS3ENETQ_ACCOUNTS_LIST, not
 *                                        FS3ENETQ_TIMELINE
 *   FS3ENET_TLSHAPE_CONTEXT_ANCESTORS (6) -- same endpoint/JSON shape as
 *                                        CONTEXT_DESCENDANTS above, just
 *                                        unwrapping "ancestors" instead;
 *                                        appended last (not grouped next to
 *                                        CONTEXT_DESCENDANTS) so this file's
 *                                        own plain-int mirror of the enum
 *                                        stays numbered the same as
 *                                        fs3enet.h's real one
 *
 * outAuthRequired (may be NULL if the caller doesn't care) is set TRUE only
 * when the server answered but refused the request outright with
 * {"error":"This method requires an authenticated user"} -- Mastodon's
 * "timeline preview" admin setting turned off, which some instances now do
 * even for nominally-public endpoints like timelines/public (seen on
 * mastodon.social). Distinct from a plain parse/shape failure: this is a
 * confirmed, deliberate server policy, not a transient error -- see
 * FS3ENETR_AUTH_REQUIRED in fs3enet.h, which callers use it to select.
 * Left FALSE (never set TRUE) for every other failure. Always FALSE when
 * this function returns TRUE.
 */
BOOL FS3EMastodon_GetTimeline(const char *apiBaseUrl, const char *accessToken,
                             const char *timeline, ULONG responseShape,
                             cJSON **outJson, BOOL *outAuthRequired);

/* application/x-www-form-urlencoded percent-encoding -- see the definition
 * in fs3enet_mastodon.c for the exact rule. Exposed so FS3ENet_HandleTimeline
 * (fs3enet.c) can encode a search query's raw user text before folding it
 * into the timeline string GetTimeline above receives. */
void FS3EMastodon_UrlEncode(const char *src, char *dst, ULONG dstSize);

/*
 * POST /api/v1/statuses - publishes a new status. On success fills
 * outStatusId (the new status' id, NUL-terminated) and returns TRUE.
 * visibility is one of "public", "unlisted", "private", "direct".
 * sensitive maps straight to Mastodon's `sensitive` flag -- applies to the
 * whole status (and every attachment in it, if any); always sent, TRUE or
 * FALSE, not omitted (see FS3ETootView's sensitiveCheck in fs3etootview.h).
 * inReplyToId is the status this is a reply to, or NULL/"" for a
 * standalone toot -- this is what actually threads the reply on the
 * server (Mastodon also auto-notifies/mentions the parent's author from
 * this alone, regardless of whether the body text visibly @-mentions them).
 * quoteApprovalPolicy is one of "public"/"followers"/"nobody" (Mastodon
 * 4.5+'s quote_approval_policy -- who's allowed to quote this status; the
 * server silently ignores it on older instances that don't support quote
 * posts yet). Server also forces it to "nobody" itself when visibility is
 * private/direct, so no client-side special-casing needed here.
 * quotedStatusId, if non-NULL/non-empty, makes this a quote post of that
 * status (Mastodon 4.5+'s quoted_status_id) -- omitted from the request
 * entirely when NULL/"" rather than sent empty, since an empty string is
 * NOT the same as "no quote" to the server. The server itself enforces
 * whether quoting is actually allowed (target's quote_approval_policy,
 * follow relationship, visibility) -- see FS3ENetStatus.fmas_Quotable for
 * the read-side signal used to decide whether to even offer Quote in the
 * UI, but this call doesn't re-check any of that itself.
 * mediaIds/mediaCount, if mediaCount>0, attaches the given (already
 * uploaded -- see FS3EMastodon_UploadMedia) media ids to the new status,
 * same media_ids key FS3EMastodon_EditStatus sends; omitted entirely when
 * mediaCount==0, same "don't send an empty key" reasoning.
 * language, if non-NULL/non-empty, is an ISO 639 code (e.g. "en", "fr" --
 * see FS3ETootView_GetLanguage) sent as Mastodon's `language` field, telling
 * the server (and other clients) what language this toot is written in.
 * Omitted entirely when NULL/"" (FS3ETootView's "(Unspecified)" choice),
 * same "don't send an empty key" reasoning as quotedStatusId -- an omitted
 * language lets the server fall back to its own guess/the account's default,
 * which an explicit empty string would not.
 * pollOptions/pollOptionCount/pollExpiresIn/pollMultiple, if
 * pollOptionCount>0, attach a poll to the new status: a nested "poll"
 * object with an "options" array, "expires_in" (seconds) and "multiple"
 * (Mastodon's poll[multiple], TRUE = voters may pick more than one
 * option), same shape whether sent as JSON (this function's own request
 * body) or form-encoded (Mastodon accepts both). Omitted entirely when
 * pollOptionCount==0 -- same "don't send an empty key" reasoning as
 * quotedStatusId/language above. Caller (friendsh3ep.c's
 * GID_TOOT_SEND_BUTTON) is responsible for never setting both this and
 * mediaCount>0 -- Mastodon itself rejects a status carrying both a poll and
 * attached media, this function doesn't re-check it.
 */
BOOL FS3EMastodon_PostStatus(const char *apiBaseUrl, const char *accessToken,
                            const char *statusText, const char *visibility,
                            BOOL sensitive,
                            const char *inReplyToId,
                            const char *quoteApprovalPolicy,
                            const char *quotedStatusId,
                            const char *const *mediaIds, ULONG mediaCount,
                            const char *language,
                            const char *const *pollOptions, ULONG pollOptionCount,
                            ULONG pollExpiresIn, BOOL pollMultiple,
                            char *outStatusId, ULONG outStatusIdSize);

/*
 * PUT /api/v1/statuses/:id -- edits an existing status' text (and, if
 * mediaCount>0, resends its existing media_ids so they survive the edit --
 * Mastodon's real server-side UpdateStatusService only touches attachments
 * "if @options.key?(:media_ids)" at all, so omitting the key here when
 * mediaCount==0 is correct, not just "empty"). Does NOT send visibility --
 * Mastodon's edit endpoint doesn't accept changing it. Success = the
 * server responded 200 OK; unlike FS3EMastodon_PostStatus this doesn't
 * need to infer success from a parsed field, since FS3EHttp_Put() (unlike
 * Get/Post) exposes a real HTTP status code.
 */
BOOL FS3EMastodon_EditStatus(const char *apiBaseUrl, const char *accessToken,
                            const char *statusId, const char *statusText,
                            const char *const *mediaIds, ULONG mediaCount);

/*
 * PATCH /api/v1/accounts/update_credentials -- sets the connected user's
 * own bio (Mastodon's "note" field on that endpoint; nothing else about
 * the account is touched -- avatar/display name/etc. aren't wired up
 * here). Only PATCH-capable of the raw-BIO verbs (see FS3EHttp_Patch),
 * same reasoning as FS3EMastodon_EditStatus's PUT.
 *
 * On success, outNote is filled with the server's echoed note text --
 * RAW HTML, same convention as FS3EMastodonAccount.fma_Note/
 * FS3EMastodon_LookupAccount (the caller is responsible for stripping it
 * before showing it anywhere, e.g. FS3ENet_HandleUpdateBio in fs3enet.c) --
 * and returns TRUE. Reading it back from the response (rather than just
 * trusting the request's own `note` text) matters because Mastodon may
 * normalize it (e.g. collapsing blank lines) server-side.
 * *outEmojis (if outEmojis non-NULL) gets an AllocVec'd packed emoji table
 * of the returned account (see FS3EMastodon_PackEmojis), the custom emojis
 * usable in that note, or NULL if none; caller FreeVec()s it.
 */
BOOL FS3EMastodon_UpdateBio(const char *apiBaseUrl, const char *accessToken,
                            const char *note,
                            char *outNote, ULONG outNoteSize,
                            char **outEmojis);

/*
 * DELETE /api/v1/statuses/:id -- deletes an existing status (own toots
 * only). No request body. Success = the server responded 200 OK, same
 * "real status code, not a parsed field" reasoning as FS3EMastodon_EditStatus.
 */
BOOL FS3EMastodon_DeleteStatus(const char *apiBaseUrl, const char *accessToken,
                              const char *statusId);

/*
 * POST /api/v2/media -- uploads fileBytes/fileLen as a new media
 * attachment, multipart/form-data (the only encoding this endpoint
 * accepts), a single "file" part named fileName with Content-Type
 * mimeType. On success fills outMediaId (the new attachment's id, needed
 * by a following FS3EMastodon_PostStatus's mediaIds) and returns TRUE.
 *
 * Doesn't poll for processing to finish itself: Mastodon returns 200
 * immediately for ordinary images (processing is synchronous server-side
 * for those), but can return 202 Accepted for audio/video still being
 * transcoded -- the id is usable right away but attaching it to a status
 * before processing finishes 422s. Callers uploading audio/video should
 * follow a successful call with FS3EMastodon_WaitMediaReady() before
 * attaching outMediaId to a status -- see FS3ENet_HandleUploadMedia
 * (fs3enet.c) for the one caller that does.
 */
BOOL FS3EMastodon_UploadMedia(const char *apiBaseUrl, const char *accessToken,
                              const void *fileBytes, ULONG fileLen,
                              const char *fileName, const char *mimeType,
                              char *outMediaId, ULONG outMediaIdSize);

/*
 * GET /api/v1/media/:id, polled in a loop (bounded attempts, ~1s apart via
 * dos.library's Delay()) until the server answers 200 (fully processed)
 * instead of 206 (still transcoding). Returns TRUE once ready; FALSE if
 * the poll budget runs out, the server answers with anything other than
 * 200/206, or the request fails outright.
 */
BOOL FS3EMastodon_WaitMediaReady(const char *apiBaseUrl, const char *accessToken,
                                 const char *mediaId);

/*
 * POST /api/v1/statuses/:id/favourite or .../unfavourite. On success fills
 * outFavourited from the server's response and returns TRUE.
 *
 * Deliberately does NOT also hand back replies_count/reblogs_count/
 * favourites_count from that same response: those are easy to assume are
 * always present on the full Status object this endpoint returns, but
 * aren't reliably so in practice (seen in the wild: an instance whose
 * favourite/unfavourite response carries a trimmed-down status missing
 * those counters) -- a caller that blindly copied them across would
 * silently stomp this toot's OTHER counts (Reply/Boost) with zeros on
 * every single favourite toggle. The favourited boolean is the one thing
 * this call needs confirmed from the server (the request could be
 * rejected, or already be in that state); the resulting favourites_count
 * is a local +1/-1 delta the caller applies itself -- see
 * TTIMELINE_UpdatePost/TTL_POSTUPD_FAVOURITED in fs3etoottimeline.h.
 */
BOOL FS3EMastodon_Favourite(const char *apiBaseUrl, const char *accessToken,
                           const char *statusId, BOOL favourite,
                           BOOL *outFavourited);

/*
 * POST /api/v1/statuses/:id/reblog or .../unreblog. On success fills
 * outReblogged from the server's response and returns TRUE. Same "only the
 * confirmed boolean, never the echoed counts" reasoning as
 * FS3EMastodon_Favourite above.
 */
BOOL FS3EMastodon_Reblog(const char *apiBaseUrl, const char *accessToken,
                         const char *statusId, BOOL reblog,
                         BOOL *outReblogged);

/*
 * POST /api/v1/statuses/:id/bookmark or .../unbookmark. On success fills
 * outBookmarked from the server's response and returns TRUE. Same "only
 * the confirmed boolean" reasoning as FS3EMastodon_Favourite above --
 * moot here anyway, since bookmarks carry no public count to protect.
 *
 * outRawStatusJson, if non-NULL, receives the AllocVec'd raw JSON response
 * body (ownership transferred to the caller, must FreeVec it) on success --
 * both bookmark and unbookmark return the full Status object, same as
 * favourite/reblog do, and FS3ENet_HandleBookmark's own caller wants the
 * bookmark=TRUE case verbatim to seed the local offline bookmarks cache
 * (see fs3enet.h's own FS3ENETQ_BOOKMARK doc comment) without a second
 * request. Set to NULL if the caller passes outRawStatusJson but this
 * returns FALSE, or the caller passes NULL for it outright.
 */
BOOL FS3EMastodon_Bookmark(const char *apiBaseUrl, const char *accessToken,
                           const char *statusId, BOOL bookmark,
                           BOOL *outBookmarked, char **outRawStatusJson);

/*
 * POST /api/v1/polls/:id/votes -- casts a vote. choiceIndex is the 0-based
 * option index; sent as a single-element JSON array ("choices":[N]), since
 * this app's poll UI is single-choice only (see FS3ENetVotePollReq's own
 * doc comment in fs3enet.h). Success = the server responded 200 OK -- the
 * returned updated Poll object isn't parsed here at all (the caller
 * re-fetches the whole status instead, see FS3ENetVotePollReply), so
 * unlike Favourite/Reblog/Bookmark above this doesn't need to pull
 * anything out of the response body.
 */
BOOL FS3EMastodon_VotePoll(const char *apiBaseUrl, const char *accessToken,
                           const char *pollId, ULONG choiceIndex);

/*
 * GET /api/v1/accounts/lookup?acct=<acct> -- resolves an acct string
 * ("user" or "user@instance", no leading '@') to a full account. The entry
 * point for opening a profile view: nothing else carries an account id,
 * only an acct string scraped off a toot's author or an @mention token.
 * outAccount->fma_Note is the RAW (HTML) bio -- unlike VerifyCredentials,
 * which has no caller that cares, this one's caller (fs3enet.c) strips it
 * the same way toot content already is, via the same StripHTML() helper;
 * doing that here would need HTML-stripping logic duplicated into this
 * file, which is otherwise pure "talk to the Mastodon API", not text
 * processing.
 */
BOOL FS3EMastodon_LookupAccount(const char *apiBaseUrl, const char *accessToken,
                                const char *acct, FS3EMastodonAccount *outAccount);

/*
 * GET /api/v1/accounts/relationships?id[]=<accountId> -- the connected
 * user's own "following" state (profile view's Follow/Unfollow button
 * label) and "blocking" state (profile view's Unblock button, see
 * TTL_HOT_UNBLOCK) for one account. The rest of the Relationship object
 * (muting, ...) isn't used yet. See FS3EMastodon_GetRelationships
 * (plural) below for the batch form, which also reads followed_by (but
 * not blocking -- that batch form only ever badges account-row list
 * items with a "Follows you" label, never an Unblock button).
 */
BOOL FS3EMastodon_GetRelationship(const char *apiBaseUrl, const char *accessToken,
                                  const char *accountId, BOOL *outFollowing,
                                  BOOL *outBlocking);

/*
 * GET /api/v1/accounts/relationships?id[]=<id>&id[]=<id>... -- batch form
 * of FS3EMastodon_GetRelationship above, one repeated id[] per account, for
 * badging account-row list items ("Follows you") without one HTTP round
 * trip per row. Unlike the singular form, this one also reads followed_by
 * -- the singular caller only ever needs the connected user's OWN following
 * state, but a list of other accounts needs to know if THEY follow back.
 * *outJson is the raw parsed Relationship array (caller walks it and
 * cJSON_Delete()s it), not pre-extracted into out-params, since the caller
 * needs to match each entry back to its account id itself.
 */
BOOL FS3EMastodon_GetRelationships(const char *apiBaseUrl, const char *accessToken,
                                   const char *const *accountIds, ULONG count,
                                   cJSON **outJson);

/*
 * POST /api/v1/accounts/:id/follow or .../unfollow. On success fills
 * outFollowing from the server's response (a Relationship object, which
 * carries no follower/following counts to accidentally trust -- same
 * "only the confirmed boolean" rule as FS3EMastodon_Favourite).
 */
BOOL FS3EMastodon_Follow(const char *apiBaseUrl, const char *accessToken,
                         const char *accountId, BOOL follow,
                         BOOL *outFollowing);

/*
 * POST /api/v1/accounts/:id/block -- from the User menu's "Block user" item
 * (see Action_UserBlock/Action_ToggleBlock). On success fills
 * outFollowing/outBlocking from the server's response (a Relationship
 * object) -- Mastodon auto-unfollows both directions on block, so
 * outFollowing lets the caller correctly clear a still-showing "Following"
 * state too (see the FS3ENETQ_BLOCK reply handler), same "only the
 * confirmed booleans" rule as FS3EMastodon_Follow.
 */
BOOL FS3EMastodon_Block(const char *apiBaseUrl, const char *accessToken,
                        const char *accountId,
                        BOOL *outFollowing, BOOL *outBlocking);

/*
 * POST /api/v1/accounts/:id/unblock -- lifts a block, from the profile
 * header's "Unblock" button (see TTL_HOT_UNBLOCK) or the User menu's
 * "Unblock user" item (Action_UserUnblock/Action_ToggleBlock). No state to
 * echo back beyond success/failure -- the caller already knows the
 * resulting state is "not blocked" (and unblocking never restores a
 * following relationship block already severed, so there's nothing to
 * re-derive for a following flag either, unlike FS3EMastodon_Block above).
 */
BOOL FS3EMastodon_Unblock(const char *apiBaseUrl, const char *accessToken,
                          const char *accountId);

/*
 * GET /api/v1/domain_blocks -- checks whether the connected account
 * currently blocks one specific domain, for the "about this server" page's
 * Block/Unblock button (see TTL_HOT_BLOCK_SERVER). There is no per-domain
 * lookup endpoint, so this fetches the same first page
 * FS3ENET_ACCLIST_BLOCKS/FS3ENetDomainBlocksReq already does and scans it
 * for a match -- same single-page limitation that request's own doc
 * comment already documents (a block beyond the first page/~200 entries
 * simply won't be detected here either).
 */
BOOL FS3EMastodon_IsDomainBlocked(const char *apiBaseUrl, const char *accessToken,
                                  const char *domain, BOOL *outBlocked);

/*
 * POST /api/v1/domain_blocks?domain=<domain> (block=TRUE) or
 * DELETE /api/v1/domain_blocks?domain=<domain> (block=FALSE), from the
 * instance header's Block/Unblock server button. Same "toggle direction
 * chosen by the caller, nothing to echo back beyond success/failure" shape
 * as FS3EMastodon_Unblock -- Mastodon returns an empty {} either way.
 */
BOOL FS3EMastodon_ToggleDomainBlock(const char *apiBaseUrl, const char *accessToken,
                                    const char *domain, BOOL block);

/*
 * POST /api/v1/statuses/:id/translate (Mastodon 4.0+) -- asks the SERVER to
 * translate statusId's content into targetLang (an ISO 639 code, e.g. "en"
 * -- see FS3EOSLocale_LanguageCode()); "lang" is omitted from the request
 * entirely when targetLang is NULL/"" (server falls back to its own
 * default target), same "don't send an empty key" reasoning as
 * FS3EMastodon_PostStatus's quotedStatusId. Requires the connected
 * account's own server to have translation configured -- see
 * FS3EMastodon_GetInstanceInfo's outTranslationEnabled/Known, checked
 * client-side before this is ever called (fs3erequests.c's canTranslate
 * computation) so a "not supported" 404/422 here should be rare in
 * practice, not something this call retries or works around.
 *
 * On success, outContent is filled with the translation's "content" field
 * -- RAW HTML, same convention as FS3EMastodonAccount.fma_Note/
 * FS3EMastodon_UpdateBio's outNote (the caller, FS3ENet_HandleTranslateStatus
 * in fs3enet.c, strips it the same way toot content already is) -- and
 * returns TRUE. Deliberately does not surface detected_source_language or
 * provider: neither is shown anywhere in the UI yet.
 */
BOOL FS3EMastodon_TranslateStatus(const char *apiBaseUrl, const char *accessToken,
                                  const char *statusId, const char *targetLang,
                                  char *outContent, ULONG outContentSize);

/* Mastodon's own historical per-toot character limit -- used as
 * outMaxChars' fallback value by FS3EMastodon_GetInstanceInfo() when
 * neither the v2 nor v1 instance endpoint hands back a usable number, so
 * callers never have to special-case "unknown". */
#define FS3EMASTODON_DEFAULT_MAX_CHARS 500

/*
 * GET /api/v2/instance -- reads configuration.statuses.max_characters,
 * the server's per-toot character limit (varies per instance: some raise
 * it well past Mastodon's 500 default, e.g. many Fediverse forks default
 * to a few thousand). Falls back to GET /api/v1/instance's legacy
 * top-level max_toot_chars field (older Mastodon versions, some forks)
 * if v2 is unreachable or doesn't carry the field, and to
 * FS3EMASTODON_DEFAULT_MAX_CHARS if neither does.
 *
 * outMaxChars is always set to something usable. Returns TRUE only if a
 * real value came back from the server (FALSE means outMaxChars is the
 * fallback default) -- callers that don't care about that distinction can
 * ignore the return value and just use outMaxChars either way.
 * No accessToken needed; both endpoints are public.
 *
 * outTranslationEnabled/outTranslationKnown read the SAME v2 response's
 * configuration.translation.enabled (Mastodon 4.0+) -- no extra request.
 * *outTranslationKnown is TRUE only when the server actually answered that
 * field (v1-only servers, or v2 responses predating that field, leave it
 * FALSE) -- callers must not treat outTranslationEnabled as a confirmed
 * "no" when Known is FALSE, same "unknown isn't a negative" rule
 * outMaxChars/return-value already follows above.
 */
BOOL FS3EMastodon_GetInstanceInfo(const char *apiBaseUrl, ULONG *outMaxChars,
                                  BOOL *outTranslationEnabled, BOOL *outTranslationKnown);

/*
 * GET /api/v1/custom_emojis -- the server's whole custom emoji list, an
 * array of { shortcode, url, static_url, visible_in_picker, category }.
 * Public endpoint, no access token. On success sets *outJson to the parsed
 * array (caller cJSON_Delete()s it; see FS3EEmojiCat_Build in
 * fs3enet_emojicat.h, which turns it into the compact catalog) and returns
 * TRUE. FALSE if unreachable, unparseable, or not an array (e.g. an error
 * object from a server without the endpoint); *outJson is then NULL.
 * Can be large on emoji-heavy servers (thousands of entries, ~1 MB).
 */
BOOL FS3EMastodon_GetCustomEmojis(const char *apiBaseUrl, cJSON **outJson);

/* Most custom emojis kept in one packed table (FS3EMastodon_PackEmojis). */
#define FS3EMASTODON_MAX_EMOJIS 32

/*
 * Packs the {shortcode, static_url} pairs of the Mastodon "emojis" arrays
 * arr1 then arr2 (either may be NULL) as "shortcode\0url\0...\0", ended by
 * an empty shortcode. out NULL = size pass. At most FS3EMASTODON_MAX_EMOJIS,
 * first one wins on a repeated shortcode. Returns the bytes used, final
 * '\0' included (1 = no emoji).
 */
ULONG FS3EMastodon_PackEmojis(const cJSON *arr1, const cJSON *arr2, char *out);

/* Max rules kept by FS3EMastodon_GetInstanceDetails() below -- mirrored as
 * FS3ENET_MAX_INSTANCE_RULES in fs3enet.h (that header can't include this
 * one's definition site without a circular include, same "self-contained
 * plain mirror" convention TootTimeline's TTL_MEDIA_KIND_xxx /
 * FS3ENetMediaKind pair already uses across this codebase's module
 * boundaries -- see fs3etoottimeline.h's own comment on that). Both MUST
 * stay numerically equal. */
#define FS3E_MASTODON_MAX_RULES 16

/*
 * Richer sibling of FS3EMastodon_GetInstanceInfo() above -- everything a
 * "tell me about this server" display wants, not just the compose-time
 * character limit. Used by FS3EApp_SearchInstance() (fs3erequests.c) to
 * look up ANY server the user types a domain for, not just the connected
 * account's own instance -- every field here comes from Mastodon's public
 * instance endpoints, so no access token is needed and the target server
 * doesn't need to be one the user has an account on.
 *
 * All char * fields are individually AllocVec'd (NULL if the server didn't
 * provide that field) -- free with FS3EMastodonInstanceDetails_Free(). The
 * *Known BOOL siblings distinguish "the server told us FALSE/0" from "we
 * couldn't determine this at all" (e.g. an older server with no
 * configuration.translation block) -- callers must not present an unknown
 * field as a confirmed negative (same reasoning FS3EMastodon_GetInstanceInfo's
 * own outMaxChars/return-value pair already follows for max chars).
 */
typedef struct FS3EMastodonInstanceDetails
{
    char *fmid_Domain;         /* "" if the server didn't echo its own domain */
    char *fmid_Title;
    char *fmid_Version;
    char *fmid_Description;    /* plain text (v2's "description"); raw HTML only
                                 * on the v1-only fallback path (old/uncommon
                                 * servers unreachable via v2) -- not stripped,
                                 * see FS3EMastodon_GetInstanceDetails' comment */
    char *fmid_ContactEmail;
    char *fmid_ContactAccount; /* acct string, NULL if none given */

    ULONG fmid_MaxChars;
    BOOL  fmid_MaxCharsKnown;
    ULONG fmid_MaxMediaAttachments;
    ULONG fmid_ImageSizeLimit;   /* bytes, 0 = unknown */
    ULONG fmid_VideoSizeLimit;   /* bytes, 0 = unknown */
    ULONG fmid_PollMaxOptions;
    ULONG fmid_PollMaxExpirationSecs;

    BOOL  fmid_TranslationEnabled; /* configuration.translation.enabled (v2, Mastodon
                                     * 4.0+) -- whether THIS server offers server-side
                                     * toot translation at all */
    BOOL  fmid_TranslationKnown;

    BOOL  fmid_RegistrationsEnabled;
    BOOL  fmid_RegistrationsKnown;
    BOOL  fmid_ApprovalRequired;   /* meaningful only if RegistrationsKnown && Enabled */

    ULONG fmid_UserCount;          /* v1-only "stats" -- v2 dropped totals in favor of
                                     * ActiveMonthUsers below, so this is fetched via a
                                     * supplemental v1 GET even when v2 succeeded */
    BOOL  fmid_UserCountKnown;
    ULONG fmid_StatusCount;
    BOOL  fmid_StatusCountKnown;
    ULONG fmid_ActiveMonthUsers;   /* v2's usage.users.active_month */
    BOOL  fmid_ActiveMonthUsersKnown;

    ULONG fmid_RuleCount;
    char *fmid_Rules[FS3E_MASTODON_MAX_RULES]; /* server rules' "text", in order */
} FS3EMastodonInstanceDetails;

/* Frees every individually-AllocVec'd field, including fmid_Rules[0..RuleCount).
 * Safe to call on an all-zero (memset) struct, same convention as
 * FS3EMastodonAccount_Free(). */
void FS3EMastodonInstanceDetails_Free(FS3EMastodonInstanceDetails *details);

/*
 * GET /api/v2/instance, falling back to GET /api/v1/instance in full if v2
 * is unreachable or unparseable (mirrors FS3EMastodon_GetInstanceInfo's own
 * fallback). When v2 DOES succeed, a supplemental GET /api/v1/instance is
 * still made afterward purely for its "stats" object (user_count/
 * status_count) -- v2 no longer exposes those totals, only the monthly
 * active count -- best-effort: a failure of that second call is silently
 * ignored, leaving fmid_UserCountKnown/StatusCountKnown FALSE rather than
 * failing the whole lookup over a field this call's caller may not even
 * display.
 *
 * *out is memset to zero before anything else, so every field is in a
 * defined (NULL/0/FALSE) state even on total failure.
 *
 * Returns TRUE if at least one instance endpoint answered with parseable
 * JSON (i.e. *out carries real, if partial, server data) -- FALSE means the
 * server was unreachable outright (DNS/connect/TLS failure, or neither
 * endpoint returned anything cJSON could parse), same "confirmed reachable
 * vs. never got an answer" distinction FS3EMastodon_VerifyCredentials'
 * outRejected already draws elsewhere in this file.
 */
BOOL FS3EMastodon_GetInstanceDetails(const char *apiBaseUrl,
                                     FS3EMastodonInstanceDetails *out);

#endif /* FS3ENET_MASTODON_H */
