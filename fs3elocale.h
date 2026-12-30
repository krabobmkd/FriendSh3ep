/*
 * fs3elocale.h - localization support for FriendSh3ep.
 *
 * Uses locale.library catalog if available, falls back to built-in
 * English strings. LocaleBase must be declared in friendsh3ep.c.
 *
 * Pattern adapted from EmojiGear/eglocale.h.
 *
 * Translations are in catalogs/<language>/FriendSh3ep.ct, compiled by
 * catalogs/mkcatalogs.py, which reads this file and fs3elocale.c.
 *
 * Most texts are drawn by the system (menus, window titles, label.image,
 * button.gadget, chooser, listbrowser, requesters...), so they are in the
 * 8-bit charset of the language. Only the texts shown by the Unicode gadgets
 * (UniButton, UniButtonBGBM, UniButtonP9, TootTimeline) are in UTF-8: they
 * have [UTF8] in their comment, mkcatalogs.py reads it. Never use the same
 * message on both sides.
 */

#ifndef FS3ELOCALE_H
#define FS3ELOCALE_H

#include <exec/types.h>

/* Version of the .catalog files, must match exactly (OC_Version). To increase
 * when the number of an existing message changes: older catalogs are then
 * ignored, instead of giving the wrong texts. Add new messages at the end. */
#define FS3E_CATALOG_VERSION 1

/* String IDs - must stay in the same order as defaultStrings[] in fs3elocale.c */
enum {
    /* Main window */
    MSG_WINDOW_TITLE = 0,
    MSG_LOGIN_BUTTON,
    MSG_NEWTOOT_BUTTON,

    /* Login window (fs3eloginview.c) */
    MSG_LOGIN_TITLE,    /* window title and group label */
    MSG_LOGIN_SERVER,
    MSG_LOGIN_USER,
    MSG_LOGIN_USERORMAIL,
    MSG_LOGIN_CODE,
    MSG_LOGIN_LOGIN,
    MSG_LOGIN_DELETE_SERVER,   /* "Delete Server" button, below the accounts list --
                                 * see GID_LOGIN_DELETE_SERVER_BUTTON */

    /* New toot window (fs3etootview.c) */
    MSG_TOOT_TITLE,
    MSG_TOOT_CONTEXT_NEW, /* [UTF8] */          /* FS3ETOOT_KIND_NEW contextMessage text */
    MSG_TOOT_CONTEXT_MODIFY, /* [UTF8] */       /* FS3ETOOT_KIND_MODIFY contextMessage text */
    MSG_TOOT_CONTEXT_MODIFY_BIO, /* [UTF8] */   /* FS3ETOOT_KIND_MODIFY_BIO contextMessage text */
    MSG_TOOT_CONTEXT_POLL, /* [UTF8] */         /* FS3ETOOT_KIND_POLL contextMessage text */
    MSG_TOOT_CONTEXT_REPLY_FORMAT, /* [UTF8] */ /* FS3ETOOT_KIND_REPLY contextMessage format: "Reply to %s's
                                     * toot" + a second line reminding to stay civil -- UniButton
                                     * renders the embedded \n\n as real line breaks */
    MSG_TOOT_CONTEXT_QUOTE_FORMAT, /* [UTF8] */ /* FS3ETOOT_KIND_QUOTE contextMessage format: "Quoting %s's toot" */
    MSG_TOOT_CONTEXT_MESSAGE_FORMAT, /* [UTF8] */ /* FS3ETOOT_KIND_MESSAGE contextMessage format: "Messaging %s" */
    MSG_TOOT_ATTACH_MEDIA, /* "Attach Media" -- label above the attachMediaGF/attachMediaClearBtn row,
                             * reused as-is for the attachMedia2GF/attachMedia2ClearBtn row below it */
    MSG_TOOT_POLL_OPTION_FORMAT, /* format: "Option %d" -- label beside each of the four
                                   * poll-answer rows in fs3etootview.c's pollExtrasLayout */
    MSG_TOOT_POLL_EXPIRATION, /* "Expiration time" -- label beside pollExpirationChooser,
                                * pollExtrasLayout's last row */
    MSG_TOOT_POLL_TYPE,       /* "Type" -- label beside pollMultipleChooser, same row as
                                * pollExpirationChooser (fs3etootview.c's pollExpirationRow) */
    MSG_TOOT_POLL_TYPE_SINGLE,   /* pollMultipleChooser entry 0: "Single choice" */
    MSG_TOOT_POLL_TYPE_MULTIPLE, /* pollMultipleChooser entry 1: "Multiple choice" */
    MSG_TOOT_SENSITIVE,    /* "Sensitive content" -- label next to sensitiveCheck in bottomBar */
    MSG_TOOT_LANGUAGE,     /* "Language" -- label next to languageChooser, same column as sensitiveCheck */
    MSG_TOOT_VISIBILITY_PUBLIC,
    MSG_TOOT_VISIBILITY_UNLISTED,
    MSG_TOOT_VISIBILITY_PRIVATE,
    MSG_TOOT_VISIBILITY_DIRECT,
    /* tv->visibilityMeaning's text, explaining what the currently selected
     * visibility choice means -- see FS3ETootView_UpdateVisibilityMeaning.
     * Order must match visibilityMsgIds. */
    MSG_TOOT_VISIBILITY_MEANING_PUBLIC, /* [UTF8] */
    MSG_TOOT_VISIBILITY_MEANING_UNLISTED, /* [UTF8] */
    MSG_TOOT_VISIBILITY_MEANING_PRIVATE, /* [UTF8] */
    MSG_TOOT_VISIBILITY_MEANING_DIRECT, /* [UTF8] */
    /* "Who can quote you" chooser -- POST .../statuses' quote_approval_policy
     * ("public"/"followers"/"nobody"), see FS3ETootView_GetQuotePolicy. */
    MSG_TOOT_QUOTEPOLICY_PUBLIC,
    MSG_TOOT_QUOTEPOLICY_FOLLOWERS,
    MSG_TOOT_QUOTEPOLICY_NOBODY,
    /* tv->visibilityMeaning's second line, explaining what the currently
     * selected quote-policy choice means -- see
     * FS3ETootView_UpdateVisibilityMeaning. Order must match
     * quotePolicyMsgIds. */
    MSG_TOOT_QUOTEPOLICY_MEANING_PUBLIC, /* [UTF8] */
    MSG_TOOT_QUOTEPOLICY_MEANING_FOLLOWERS, /* [UTF8] */
    MSG_TOOT_QUOTEPOLICY_MEANING_NOBODY, /* [UTF8] */
    MSG_TOOT_SEND,        /* tootBtn label for FS3ETOOT_KIND_NEW/POLL */
    MSG_TOOT_SEND_MODIFY, /* tootBtn label for FS3ETOOT_KIND_MODIFY */
    MSG_TOOT_SEND_REPLY,  /* tootBtn label for FS3ETOOT_KIND_REPLY */
    MSG_TOOT_SEND_QUOTE,  /* tootBtn label for FS3ETOOT_KIND_QUOTE */
    MSG_TOOT_CHARS_FORMAT, /* format: "%lu / Max: %s" -- typed chars, then
                             * either the active account's server-confirmed
                             * per-toot limit as a decimal string, or "-" if
                             * not confirmed yet (see App.accountMaxChars in
                             * friendsh3ep.h and FS3ETootView_UpdateCharCount) */

    /* Toot window's own menu (fs3etootview.c) */
    MSG_TOOTMENU_TOOT,     /* title */
    MSG_TOOTMENU_CLEAR,
    MSG_TOOTMENU_UNDO,
    MSG_TOOTMENU_REDO,
    MSG_TOOTMENU_CUT,
    MSG_TOOTMENU_COPY,
    MSG_TOOTMENU_PASTE,
    MSG_TOOTMENU_EMOJIBOX,

    /* "Unicode Tricks" menu (fs3etootview.c), sibling of the "Toot" menu
     * above -- fake bold/monospace/upside-down look-alikes applied to
     * bodyEditor's current selection, see fs3eunicodetricks.h and
     * FS3EACTION_TOOT_UNICODE_* in fs3eaction.h. */
    MSG_TOOTMENU_UNICODE,         /* title */
    MSG_TOOTMENU_UNICODE_BOLD,
    MSG_TOOTMENU_UNICODE_BOLD2,   /* Mathematical Sans-Serif Bold variant, see
                                    * FS3EUnicodeTricks_BoldSansSerif */
    MSG_TOOTMENU_UNICODE_COURRIER,
    MSG_TOOTMENU_UNICODE_ITALIC,  /* Mathematical Italic, see FS3EUnicodeTricks_Italic */
    MSG_TOOTMENU_UNICODE_REVERSE,

    /* Menu: FriendSh3ep */
    MSG_MENU_FRIENDSH3EP,
    MSG_MENU_ACCOUNTS,
    MSG_MENU_NEW_TOOT,
    MSG_MENU_NEW_POLL, /* opens the toot window pre-configured in poll mode
                         * (FS3ETOOT_KIND_POLL) -- see Action_NewPoll */
    MSG_MENU_BLOCKED_USERS,   /* "Blocked Users..." -- see Action_ShowBlockedUsers */
    MSG_MENU_BLOCKED_SERVERS, /* "Blocked Servers..." -- see Action_ShowBlockedServers */
    MSG_MENU_ABOUT,
    MSG_MENU_QUIT,

    /* Menu: View */
    MSG_MENU_VIEW,

    MSG_VIEW_USER,
    MSG_VIEW_HOME,
    MSG_VIEW_LOCAL,
    MSG_VIEW_FEDERATED,
    MSG_VIEW_SEARCH,

    MSG_VIEW_NOTIFICATIONS,
    MSG_VIEW_BOOKMARK,
    MSG_VIEW_NEWS,

    MSG_VIEW_REFRESH,
    MSG_MENU_ABOUT_SERVER, /* "About This Server" -- see FS3EACTION_VIEW_ABOUT_SERVER */

    /* News channel (VIEWMODE_News) pinned header row, added via
     * TTLPostSetup.isListTitle same as the followers/following list's own
     * "Followers for @user" row -- see fs3erequests.c's FS3ENETQ_NEWS reply
     * handler. Explains what GET /api/v1/trends/links actually shows:
     * Mastodon collates trends from every public status the server is
     * aware of via federation, not just ones posted locally, so this is
     * genuinely "this server and its federated neighbourhood", not just
     * the local server alone. */
    MSG_NEWS_HEADER, /* [UTF8] */

    /* Menu: Timeline -- navigation/action shortcuts for whichever toot
     * list is currently on screen (see FS3EACTION_TIMELINE_* in
     * fs3eaction.h). Space is intentionally reused for two different
     * items: NEXT_TOOT and AUTOSCROLL_STOP are mutually exclusive by
     * runtime state (autoscroll off vs. on), same "one physical key,
     * meaning depends on mode" convention a media player's Space/
     * Play-Pause key uses -- not a real key-equivalent collision, see
     * the WMHI_RAWKEY handling in friendsh3ep.c. */
    MSG_MENU_TIMELINE,
    MSG_TIMELINE_NEXT_TOOT,
    MSG_TIMELINE_TOP,
    MSG_TIMELINE_AUTOSCROLL_PLAY,
    MSG_TIMELINE_AUTOSCROLL_STOP,
    MSG_TIMELINE_BACK,     /* "Back" -- page history, see FS3EACTION_TIMELINE_BACK */
    MSG_TIMELINE_COPY_TEXT,
    MSG_TIMELINE_WHO_FAVED,
    MSG_TIMELINE_WHO_BOOSTED,

    /* Menu: User -- actions on whichever profile is currently open in the
     * Search view's FS3ESEARCH_USER_PROFILE sub-mode (see
     * FS3EACTION_USER_* in fs3eaction.h). Follow/Unfollow menu entries
     * call into the same toggle Action_ToggleFollow already backs the
     * profile header's own Follow/Unfollow button -- not reimplemented
     * here. */
    MSG_MENU_USER,
    MSG_USER_COPY_URL,
    MSG_USER_FOLLOW,
    MSG_USER_UNFOLLOW,
    MSG_USER_BLOCK,
    MSG_USER_UNBLOCK,
    MSG_USER_BLOCK_SERVER,
    MSG_USER_UNBLOCK_SERVER,

    /* Menu: Settings */
    MSG_MENU_SETTINGS,
    MSG_SETTINGS_THEME,
    MSG_SETTINGS_GENERAL,
    MSG_SETTINGS_FONTSIZEM,  /* "Font size -" */
    MSG_SETTINGS_FONTSIZEP,  /* "Font size +" */

    /* Font & Theme view (fs3ethemeview.c) */
    MSG_THEMEV_TITLE,
    MSG_THEMEV_OPTIONS_GROUP,
    MSG_THEMEV_ANTIALIAS,
    MSG_THEMEV_EMOJIQUALITY,
    MSG_THEMEV_EMOJIQ_LOW,        /* MSG_THEMEV_EMOJIQ_*: chooser entries, */
    MSG_THEMEV_EMOJIQ_SCALING,    /* same order as FS3E_EMOJIQ_* */
    MSG_THEMEV_EMOJIQ_FULLBLEND,
    MSG_THEMEV_FONTS_GROUP,
    MSG_THEMEV_PRIMARY,
    MSG_THEMEV_FALLBACK1,
    MSG_THEMEV_FALLBACK2,
    MSG_THEMEV_FALLBACK3,
    MSG_THEMEV_EMOJIFONT,       /* UI emoji font label (buttons/navbar) */
    MSG_THEMEV_COLOREMOJIFONT,  /* color emoji font label (timeline)    */
    MSG_THEMEV_PRESETS_GROUP,
    MSG_THEMEV_PRESET_LOW,
    MSG_THEMEV_PRESET_HQ,
    MSG_THEMEV_PRESET_MONO,
    MSG_THEMEV_THEME_GROUP,
    MSG_THEMEV_THEME_NAME,
    MSG_THEMEV_THEME_NONE,      /* "-" -- first chooser entry, no theme */
    MSG_THEMEV_SCAN_THEMES,     /* "Scan Themes" button */

    /* General Settings view (fs3esettingsview.c) */
    MSG_SETTINGSV_TITLE,
    MSG_SETTINGSV_PATHS_GROUP,
    MSG_SETTINGSV_CACHE_PATH,
    MSG_SETTINGSV_CACHE_PATH_APPLY,     /* "Apply" button next to the cache path gadget --
                                          * applies a typed-in-place path without opening
                                          * the requester (see GID_SETTINGSV_CACHE_PATH_APPLY) */
    MSG_SETTINGSV_USERDATA_PATH,
    MSG_SETTINGSV_CACHE_GROUP,
    MSG_SETTINGSV_MAX_CACHE_SIZE,
    MSG_SETTINGSV_FLUSH_CACHE,
    MSG_SETTINGSV_SERVERCHECK_GROUP, /* was "Server", now "Server Check" */
    MSG_SETTINGSV_CHECK_INTERVAL,
    MSG_SETTINGSV_KEEP_BIG_USERICONS,
    MSG_SETTINGSV_KEEP_BIG_THUMBNAILS,
    MSG_SETTINGSV_THUMBNAILS_GROUP,
    MSG_SETTINGSV_BIGGER_THUMBNAILS,
    MSG_SETTINGSV_MINIFY_THUMBNAILS,
    MSG_SETTINGSV_THUMBS_ONLY_ON_CLICK, /* replaces MSG_SETTINGSV_MINIFY_THUMBNAILS's
                                          * checkbox in the "Thumbnails & icons" group,
                                          * see fs3esettings.h's thumbnailsOnlyOnClick */
    MSG_SETTINGSV_SCALING_QUALITY,
    MSG_SETTINGSV_SCALEQ_FAST,
    MSG_SETTINGSV_SCALEQ_BILINEAR,
    MSG_SETTINGSV_SCALEQ_TRILINEAR,
    MSG_SETTINGSV_RGB_DRAW_FUNCTION,
    MSG_SETTINGSV_RGBDRAW_SCALEPIXELARRAY,
    MSG_SETTINGSV_RGBDRAW_INTERNAL_BILINEAR,
    /* Read-only note under the 4 thumbnail/icon-scaling controls above
     * (biggerThumbnailsCheck/minifyThumbnailsCheck/scalingQualityChooser/
     * rgbDrawFunctionChooser) -- unlike every other setting in this window,
     * changing those 4 doesn't retroactively redecode/rescale thumbnails
     * already fetched this session, so the change won't visibly take
     * effect until FriendSh3ep is restarted. */
    MSG_SETTINGSV_THUMBNAILS_RESTART_NOTE,
    MSG_SETTINGSV_TOOTPLAYBACK_GROUP, /* was "Playback", now "Toot Timeline Playback" */
    MSG_SETTINGSV_PLAY_TOOT_TIME,
    MSG_SETTINGSV_SMOOTH_AUTO_SCROLL,
    MSG_SETTINGSV_URLLINK_GROUP, /* "URL Link" group label */
    MSG_SETTINGSV_URLLINK_ACTION,       /* "URL Link Action" chooser label */
    MSG_SETTINGSV_URLLINK_ASK,          /* chooser entry: "Ask" */
    MSG_SETTINGSV_URLLINK_OPENURL,      /* chooser entry: "Use OpenURL" */
    MSG_SETTINGSV_URLLINK_CLIPBOARD,    /* chooser entry: "Copy to Clipboard" */
    MSG_SETTINGSV_DIRECT_DL_ARCHIVES,   /* "Direct download .zip,.lha" checkbox label */
    MSG_SETTINGSV_DOWNLOAD_PATH,        /* "Download directory" getfile label */
    MSG_SETTINGSV_TOOT_ACTIONS_DBLCLICK, /* "Toot actions need double click" checkbox label */

    /* clicktab labels for the settings window's 3 tabs -- the 3rd tab
     * reuses MSG_SETTINGSV_THUMBNAILS_GROUP's text (that tab's sole page
     * is the "Thumbnails & icons" group itself, so both read the same). */
    MSG_SETTINGSV_TAB_USEREXP,
    MSG_SETTINGSV_TAB_PATHSCACHE,

    /* Search channel (VIEWMODE_Search) TTIMELINE_WaitText, shown while a
     * word/hashtag search request is in flight (see
     * FS3EApp_CheckConnectionState, FS3EApp_SearchWord) instead of the
     * generic "Updating..." every other channel gets. One is picked per
     * search fired, round-robin. Must stay exactly 4 -- see
     * FS3EApp_CheckConnectionState's modulo. */
    MSG_SEARCHV_WAIT1, /* [UTF8] */
    MSG_SEARCHV_WAIT2, /* [UTF8] */
    MSG_SEARCHV_WAIT3, /* [UTF8] */
    MSG_SEARCHV_WAIT4, /* [UTF8] */

    /* searchWordTypeChooser entries (friendsh3ep.c) -- must stay in the
     * same order as FS3ESearchTypeChoice. */
    MSG_SEARCH_TYPE_WORD,
    MSG_SEARCH_TYPE_PEOPLE,
    MSG_SEARCH_TYPE_SERVER,

    /* Network downloads window (fs3enetworkview.c) */
    MSG_NETWORKV_TITLE,          /* window title, and Settings menu entry */
    MSG_NETWORKV_COL_NAME,       /* listbrowser column: file name */
    MSG_NETWORKV_COL_PROGRESS,   /* listbrowser column: "NN%" or "NNN KB" */
    MSG_NETWORKV_COL_STATUS,     /* listbrowser column: status word */
    MSG_NETWORKV_STATUS_ON,      /* status word: still downloading */
    MSG_NETWORKV_STATUS_OK,      /* status word: finished */
    MSG_NETWORKV_STATUS_ERROR,   /* status word: failed */
    MSG_NETWORKV_IDLE,           /* default status-bar text, no activity yet */
    MSG_NETWORKV_DOWNLOADING,    /* status-bar text while >=1 row is still ACTIVE --
                                    * sprintf'd with the active row count (%lu),
                                    * see networkview_update_status() */

    /* First-use disk-cache-usage warning (friendsh3ep.c, main()) -- shown
     * once via EasyRequestArgs before the network process starts and before
     * the main window opens (NULL window, screen-wide requester), gated on
     * app->settings.warningDone (fs3esettings.h). The 3 gadgets double as
     * the cache directory picker: the two non-Quit choices are directory
     * paths, written straight into app->settings.cachePath before
     * FS3ENet_Start() ever runs. */
    MSG_FIRSTUSE_TITLE,          /* window title */
    MSG_FIRSTUSE_TEXT,           /* body text, \n-separated lines */
    MSG_FIRSTUSE_GADGETS,        /* es_GadgetFormat: "PROGDIR:.cache|Ram:T/FriendSh3ep|Quit" --
                                   * left-to-right numbering is 1,...,N-1,0: PROGDIR:.cache=1,
                                   * Ram:T/FriendSh3ep=2, Quit(rightmost)=0 */

    /* Shown instead of a bare placeholder when a media attachment's
     * download succeeds but the bytes decode to nothing recognizable
     * (BmImage_SniffFormat returns BMFMT_UNKNOWN after a decode failure) --
     * the diagnosed cause is a stale proxy URL baked into an old bookmark's
     * cached status JSON: the server (piaille.fr and presumably others)
     * only proxies/caches a REMOTE post's media for a limited time, and a
     * bookmark's raw JSON can outlive that window, unlike a live/Search
     * fetch which always gets a fresh URL. See fs3emediaview.c's
     * FS3EMediaView_OnFetchReply and TootTimeline/fs3etoottimeline_tiles.c's
     * TTL_HOT_IMAGE failed-thumbnail case. */
    MSG_MEDIA_CACHE_EXPIRED,

    /* Navigation bar buttons (UniButtonBGBM) and title bar buttons
     * (UniButtonP9), friendsh3ep.c: 9 characters at most, there is no more
     * room. Without their emoji, added by FS3EApp_EmojiLabel(). */
    MSG_NAV_USER, /* [UTF8] */
    MSG_NAV_HOME, /* [UTF8] */
    MSG_NAV_LOCAL, /* [UTF8] */
    MSG_NAV_FEDERATED, /* [UTF8] */
    MSG_NAV_SEARCH, /* [UTF8] */
    MSG_NAV_NOTIFICATIONS, /* [UTF8] */
    MSG_NAV_BOOKMARKS, /* [UTF8] */
    MSG_NAV_NEWS, /* [UTF8] */
    MSG_TITLEBAR_ACCOUNTS, /* [UTF8] */
    MSG_TITLEBAR_NEWTOOT, /* [UTF8] */

    /* Timeline (TootTimeline): placeholder of an empty channel */
    MSG_WAIT_LOADING, /* [UTF8] */
    MSG_WAIT_CONNECTING, /* [UTF8] */
    MSG_WAIT_OPENURL, /* [UTF8] */
    MSG_WAIT_VERIFYING, /* [UTF8] */
    MSG_WAIT_NOCONNECTION, /* [UTF8] */
    MSG_WAIT_NOACCOUNT, /* [UTF8] */
    MSG_WAIT_TOKENEXPIRED, /* [UTF8] */
    MSG_WAIT_ANONYMOUS, /* [UTF8] */
    MSG_WAIT_NOINTERNET, /* [UTF8] */
    MSG_WAIT_LISTUNAVAILABLE, /* [UTF8] */
    MSG_WAIT_SERVERERROR, /* [UTF8] */
    MSG_WAIT_AUTHFAILED, /* [UTF8] */
    MSG_WAIT_LOGINREQUIRED, /* [UTF8] */
    MSG_WAIT_CONNECTIONERROR, /* [UTF8] */
    MSG_WAIT_UPDATING, /* [UTF8] */
    MSG_WAIT_NOTHINGFOUND, /* [UTF8] */
    MSG_WAIT_CONNECTED, /* [UTF8] */
    MSG_WAIT_BROWSINGANON, /* [UTF8] */

    /* Timeline: rows and toots */
    MSG_TL_FOLLOWSYOU, /* [UTF8] */
    MSG_TL_LOADNEWER, /* [UTF8] */
    MSG_TL_LOADOLDER, /* [UTF8] */
    MSG_TL_BLOCKSERVER, /* [UTF8] */
    MSG_TL_UNBLOCKSERVER, /* [UTF8] */
    MSG_TL_FOLLOWREQUEST, /* [UTF8] */
    MSG_TL_FOLLOWEDYOU, /* [UTF8] */
    MSG_TL_HIDESENSITIVE, /* [UTF8] */
    MSG_TL_SHOWSENSITIVE, /* [UTF8] */
    MSG_TL_VOTE, /* [UTF8] */
    MSG_TL_NFOLLOWERS, /* [UTF8] */
    MSG_TL_NFOLLOWING, /* [UTF8] */
    MSG_TL_FOLLOWING, /* [UTF8] */
    MSG_TL_FOLLOW, /* [UTF8] */
    MSG_TL_UNBLOCK, /* [UTF8] */
    MSG_TL_MESSAGE, /* [UTF8] */
    MSG_TL_MODIFY, /* [UTF8] */
    MSG_TL_DELETE, /* [UTF8] */
    MSG_TL_BOOSTEDYOURS, /* [UTF8] */
    MSG_TL_FAVEDYOURS, /* [UTF8] */
    MSG_TL_POLLENDED, /* [UTF8] */
    MSG_TL_EDITED, /* [UTF8] */
    MSG_TL_REPLY, /* [UTF8] */
    MSG_TL_BOOST, /* [UTF8] */
    MSG_TL_BOOKMARK, /* [UTF8] */
    MSG_TL_POLLCLOSED, /* [UTF8] */
    MSG_TL_DAYLEFT, /* [UTF8] */
    MSG_TL_DAYSLEFT, /* [UTF8] */
    MSG_TL_HOURLEFT, /* [UTF8] */
    MSG_TL_HOURSLEFT, /* [UTF8] */
    MSG_TL_MINUTELEFT, /* [UTF8] */
    MSG_TL_MINUTESLEFT, /* [UTF8] */
    MSG_TL_NVOTES, /* [UTF8] */
    MSG_TL_ALREADYVOTED, /* [UTF8] */
    MSG_TL_BOOSTED, /* [UTF8] */
    MSG_TL_SOMEONE, /* [UTF8] */
    MSG_TL_IMAGEEXPIRED, /* [UTF8] */
    MSG_TL_THREADUP, /* [UTF8] */
    MSG_TL_THREADDOWN, /* [UTF8] */
    MSG_TL_ORIGINALTEXT, /* [UTF8] */
    MSG_TL_TRANSLATE, /* [UTF8] */

    /* Timeline: titles of lists */
    MSG_LIST_BLOCKEDUSERS, /* [UTF8] */
    MSG_LIST_BLOCKEDSERVERS, /* [UTF8] */
    MSG_LIST_FAVOURITEDBY, /* [UTF8] */
    MSG_LIST_BOOSTEDBY, /* [UTF8] */
    MSG_LIST_FOLLOWERS, /* [UTF8] */
    MSG_LIST_FOLLOWING, /* [UTF8] */

    /* Timeline: about a server */
    MSG_INST_MAXLENGTH, /* [UTF8] */
    MSG_INST_ATTACHMENTS, /* [UTF8] */
    MSG_INST_IMAGESIZE, /* [UTF8] */
    MSG_INST_VIDEOSIZE, /* [UTF8] */
    MSG_INST_POLLS, /* [UTF8] */
    MSG_INST_POLLDAYS, /* [UTF8] */
    MSG_INST_TRANSLATION_YES, /* [UTF8] */
    MSG_INST_TRANSLATION_NO, /* [UTF8] */
    MSG_INST_REG_OPEN, /* [UTF8] */
    MSG_INST_REG_APPROVAL, /* [UTF8] */
    MSG_INST_REG_CLOSED, /* [UTF8] */
    MSG_INST_USERS, /* [UTF8] */
    MSG_INST_USERS_TOTAL, /* [UTF8] */
    MSG_INST_USERS_ACTIVE, /* [UTF8] */
    MSG_INST_STATUSES, /* [UTF8] */
    MSG_INST_CONTACT, /* [UTF8] */
    MSG_INST_RULES, /* [UTF8] */

    /* Login window */
    MSG_LOGIN_HELP_START, /* [UTF8] */
    MSG_LOGIN_HELP_CODE, /* [UTF8] */
    MSG_LOGIN_ANONYMOUS,
    MSG_LOGIN_SUBMITCODE,

    /* Requesters */
    MSG_REQ_OK_GADGETS,
    MSG_REQ_OKCANCEL_GADGETS,
    MSG_REQ_POLLERROR_TITLE,
    MSG_REQ_POLLERROR_BODY,
    MSG_REQ_ATTACHERROR_TITLE,
    MSG_REQ_ATTACH_BADTYPE,
    MSG_REQ_ATTACH_MISSING,
    MSG_REQ_ATTACH_TOOBIG,
    MSG_REQ_ATTACH_UPLOAD,
    MSG_REQ_LOGINERROR_TITLE,
    MSG_REQ_LOGINERROR_BODY,
    MSG_REQ_TOOTERROR_TITLE,
    MSG_REQ_TOOTERROR_POST,
    MSG_REQ_TOOTERROR_EDIT,
    MSG_REQ_PROFILEERROR_TITLE,
    MSG_REQ_PROFILEERROR_BODY,
    MSG_REQ_REALACCOUNT,
    MSG_REQ_UNBLOCKUSER_TITLE,
    MSG_REQ_UNBLOCKUSER_BODY,
    MSG_REQ_UNBLOCK_GADGETS,
    MSG_REQ_BLOCKSERVER_TITLE,
    MSG_REQ_BLOCKSERVER_BODY,
    MSG_REQ_BLOCK_GADGETS,
    MSG_REQ_UNBLOCKSERVER_TITLE,
    MSG_REQ_UNBLOCKSERVER_BODY,
    MSG_REQ_SHARE_TITLE,
    MSG_REQ_SHARE_BODY,
    MSG_REQ_SHARE_GADGETS,
    MSG_REQ_DELETE_TITLE,
    MSG_REQ_DELETE_BODY,
    MSG_REQ_DELETE_GADGETS,
    MSG_REQ_VOTE_TITLE,
    MSG_REQ_VOTE_ONE,
    MSG_REQ_VOTE_MANY,
    MSG_REQ_OPENLINK_TITLE,
    MSG_REQ_OPENLINK_BODY,
    MSG_REQ_OPENLINK_GADGETS,
    MSG_REQ_COPYLINK_GADGETS,
    MSG_REQ_DOWNLOADTO,
    MSG_ABOUT_TITLE,
    MSG_ABOUT_INTRO,
    MSG_ABOUT_VERSION,
    MSG_ABOUT_BUILTWITH,

    /* Network window: result of a download */
    MSG_NETWORKV_DOWNLOADED,
    MSG_NETWORKV_FAILED,

    /* Media window */
    MSG_MEDIA_TITLE,
    MSG_MEDIAMENU_MEDIA,
    MSG_MEDIAMENU_CLOSE,
    MSG_MEDIAMENU_SAVEIMAGE,
    MSG_MEDIAMENU_SAVEAUDIO,
    MSG_MEDIAMENU_GETVIDEO,
    MSG_MEDIA_SAVEIMAGE_TITLE,
    MSG_MEDIA_SAVEAUDIO_TITLE,
    MSG_MEDIA_LOADING,
    MSG_MEDIA_LOADINGAUDIO,
    MSG_MEDIA_LOADFAILED,
    MSG_MEDIA_AUDIOFAILED,
    MSG_MEDIA_STARTING,
    MSG_MEDIA_STARTFAILED,
    MSG_MEDIA_BADAUDIOFORMAT,
    MSG_MEDIA_IMAGEFAILED,
    MSG_MEDIA_PLAYING,
    MSG_MEDIA_STOPPED,
    MSG_MEDIA_PAUSED,
    MSG_MEDIA_NEEDSAHI,
    MSG_MEDIA_PLAYFAILED,
    MSG_MEDIA_FINISHED,

    /* Emoji Box */
    MSG_EMOJIBOX_SET,
    MSG_EMOJIBOX_UNICODEHEX,
    MSG_EMOJISET_POPULAR,
    MSG_EMOJISET_URBAN,
    MSG_EMOJISET_NATURE,
    MSG_EMOJISET_SYMBOLS,
    MSG_EMOJISET_SPORTS,
    MSG_EMOJISET_KATAKANA,
    MSG_EMOJISET_COOKING,
    MSG_EMOJISET_CULTURE,
    MSG_EMOJISET_YEAREVENTS,
    MSG_EMOJISET_BUSINESS,
    MSG_EMOJISET_ANIMALS,
    MSG_EMOJISET_DIACRITICS,
    MSG_EMOJIBOX_NOEMOJI,
    MSG_EMOJIBOX_NOLIST,
    MSG_EMOJIBOX_OTHER,
    MSG_EMOJIBOX_NONE,
    MSG_EMOJIBOX_SERVEREMOJIS_FORMAT,
    MSG_EMOJIBOX_SERVEREMOJIS,
    MSG_EMOJIBOX_LOADIMAGES,

    /* Toot window: poll expiration choices, in the order of fs3eTootPollExpirations */
    MSG_POLLTIME_30MIN,
    MSG_POLLTIME_1H,
    MSG_POLLTIME_3H,
    MSG_POLLTIME_5H,
    MSG_POLLTIME_1D,
    MSG_POLLTIME_2D,
    MSG_POLLTIME_3D,
    MSG_POLLTIME_5D,
    MSG_POLLTIME_7D,
    MSG_POLLTIME_14D,

    /* From here, in order of addition. The numbers are those of the
     * catalogs already installed: a new text always goes at the very end of
     * the list, even if it belongs to a group above. Never insert,
     * move or remove one. */
    MSG_TOOTMENU_EMOJISEARCH,

    /* Must be last */
    MSG_COUNT
};

/* Initialize locale system. catalogName may be NULL (English only). */
BOOL FS3ELocale_Init(const char *catalogName, ULONG version);

/* Close catalog and free resources. */
void FS3ELocale_Close(void);

/* Return localized string by ID. Falls back to built-in English. Just reads a
 * table: can be called from any process, also when rendering. */
const char *FS3ELocale_GetString(ULONG stringID);

/* Convenience macro */
#define LOC(id) FS3ELocale_GetString(id)

#endif /* FS3ELOCALE_H */
