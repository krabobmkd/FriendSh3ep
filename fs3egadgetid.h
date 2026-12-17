#ifndef FS3EGADGETID_H
#define FS3EGADGETID_H

/*
 * Gadget ID definitions for FriendSh3ep.
 *
 * These IDs identify specific gadget instances for event routing through
 * the BoopsiDelay message queue (see fs3eboopsimessage.c).
 */

/* Login window (fs3eloginview.c) */
#define GID_LOGIN_SERVER_EDITOR      10
#define GID_LOGIN_USER_EDITOR        11
#define GID_LOGIN_CODE_EDITOR        12
#define GID_LOGIN_LOGIN_BUTTON       13  /* phase 1: connect / register app */
#define GID_LOGIN_URL_EDITOR         14  /* read-only display of authorize URL */
#define GID_LOGIN_SUBMIT_CODE_BUTTON 15  /* phase 2: submit the auth code */
#define GID_LOGIN_ACCOUNTS_LIST      16  /* listbrowser.gadget: known accounts, click to switch */
#define GID_LOGIN_ANON_BUTTON        17  /* phase 1: connect to the typed server anonymously, no OAuth */
#define GID_LOGIN_DELETE_SERVER_BUTTON 18 /* below the accounts list: forget the currently active account */

/* New toot window (fs3etootview.c) */
#define GID_TOOT_BODY_EDITOR     21
#define GID_TOOT_VISIBILITY      22
#define GID_TOOT_EMOJI_BUTTON    23
#define GID_TOOT_SEND_BUTTON     24
#define GID_TOOT_QUOTEPOLICY     25
#define GID_TOOT_ATTACH_MEDIA       26
#define GID_TOOT_ATTACH_MEDIA_CLEAR 27
#define GID_MEDIAVIEW_TAPEDECK      28
#define GID_MEDIAVIEW_SLIDER        29

/* Title bar (Part A, TitleBarLayout) */
#define GID_TITLEBAR_CLOSE       30
#define GID_TITLEBAR_ICONIFY     31
#define GID_TITLEBAR_ALTPOS      32
#define GID_TITLEBAR_DEPTH       33

/* These ones move to Title Bar layout */
#define GID_TITLEBAR_SETTINGS    34
#define GID_TITLEBAR_ACCOUNTS    35
#define GID_TITLEBAR_NEWTOOT     36

/* Title bar row 2, right cluster, packed left of accounts/newtoot -- image
 * from btdeck.iff, see FS3ESTYLE_BTDECK_* in fs3estyle.h. */
#define GID_TITLEBAR_NETWORKLED  37  /* read-only status indicator, GA_ReadOnly */
#define GID_TITLEBAR_SCROLLUP    38  /* momentary: Action_TimelineTop */
#define GID_TITLEBAR_PLAYMODE    39  /* toggle (BUTTON_PushButton): Action_TimelineAutoscrollPlay/Stop */

/* Navigation bar (Part B, NavBarLayout) */
#define GID_NAV_USER             40
#define GID_NAV_HOME             41
#define GID_NAV_LOCAL            42
#define GID_NAV_FEDERATED        43

#define GID_NAV_SEARCH           44
#define GID_NAV_NOTIFICATIONS    45
#define GID_NAV_BOOKMARKS        46
#define GID_NAV_NEWS             47

/* Search bar (Part C: searchBarRow, child of mainlayout in VIEWMODE_Search only) */
#define GID_SEARCH_WORD_EDITOR       90
#define GID_SEARCH_WORD_TYPE_CHOOSER 91  /* "Word" / "People" / "Server" mode picker, right of the editor */
#define GID_TITLEBAR_BACK            92  /* title bar row 2, left of accounts: momentary, FS3EApp_HistoryBack (history back) */
#define GID_TITLEBAR_REFRESH         94  /* title bar row 2, between back and accounts: momentary, Action_Refresh (like F5) */
#define GID_TITLEBAR_USERICON        93  /* title bar row 2, far left: connected user's avatar (TBUserIconClass), momentary, user view like F1 */


/* The whole Toot TimeLine (part C) */
#define GID_TTIMELINE         100

/* Font & Theme settings window (fs3ethemeview.c) */
#define GID_THEMEV_ANTIALIAS        200
#define GID_THEMEV_EMOJIQUALITY     201
#define GID_THEMEV_PRIMARY_FONT     202
#define GID_THEMEV_FALLBACK1_FONT   203
#define GID_THEMEV_FALLBACK2_FONT   204
#define GID_THEMEV_EMOJI_FONT         205
#define GID_THEMEV_COLOR_EMOJI_FONT   206
#define GID_THEMEV_PRIMARY_CLEAR      207
#define GID_THEMEV_FALLBACK1_CLEAR    208
#define GID_THEMEV_FALLBACK2_CLEAR    209
#define GID_THEMEV_EMOJI_CLEAR        210
#define GID_THEMEV_COLOR_EMOJI_CLEAR  211
#define GID_THEMEV_PRESET_LOW         212
#define GID_THEMEV_PRESET_HQ          213
#define GID_THEMEV_PRESET_MONO        214
#define GID_THEMEV_THEME_CHOOSER      215
#define GID_THEMEV_SCAN_THEMES        216
#define GID_THEMEV_FALLBACK3_FONT     217
#define GID_THEMEV_FALLBACK3_CLEAR    218

/* New toot window (fs3etootview.c), continued -- appended here rather than
 * next to GID_TOOT_ATTACH_MEDIA_CLEAR above, since 26-29 already run
 * straight into the title-bar block below with no room to keep growing
 * in place. */
#define GID_TOOT_SENSITIVE            220 /* "Sensitive content" checkbox, in bottomBar right before tootBtn */
#define GID_TOOT_ATTACH_MEDIA2        221 /* second [getfile][X] attach-media row, below the first */
#define GID_TOOT_ATTACH_MEDIA2_CLEAR  222
#define GID_TOOT_LANGUAGE             223 /* language chooser, same column as GID_TOOT_SENSITIVE */

/* Poll-answer rows (fs3etootview.c's pollExtrasLayout) -- one-line
 * UniTextEditor per row, see fs3etootview.c's pollOptionEditor[]. */
#define GID_TOOT_POLL_OPTION1         224
#define GID_TOOT_POLL_OPTION2         225
#define GID_TOOT_POLL_OPTION3         226
#define GID_TOOT_POLL_OPTION4         227
#define GID_TOOT_POLL_EXPIRATION      228 /* fifth poll row: expiration-time combobox chooser */
#define GID_TOOT_POLL_TYPE            229 /* same row: single/multiple-choice combobox chooser */

/* Emoji search, right of GID_TOOT_EMOJI_BUTTON (fs3eemojisearch.c) */
#define GID_TOOT_EMOJISEARCH          230 /* one-line UniTextEditor: the word */
#define GID_TOOT_EMOJIRESULTS         231 /* FS3EEmojiResults gadget: found emojis */

/* General settings window (fs3esettingsview.c) */
#define GID_SETTINGSV_CACHE_PATH      300
#define GID_SETTINGSV_USERDATA_PATH   301
#define GID_SETTINGSV_MAX_CACHE_SIZE  302
#define GID_SETTINGSV_FLUSH_CACHE     303
#define GID_SETTINGSV_CHECK_INTERVAL  304
#define GID_SETTINGSV_KEEP_BIG_USERICONS  305
#define GID_SETTINGSV_KEEP_BIG_THUMBNAILS 306
#define GID_SETTINGSV_BIGGER_THUMBNAILS   307
#define GID_SETTINGSV_SCALING_QUALITY     308
#define GID_SETTINGSV_RGB_DRAW_FUNCTION   309
#define GID_SETTINGSV_PLAY_TOOT_TIME      310
#define GID_SETTINGSV_SMOOTH_AUTO_SCROLL  311
#define GID_SETTINGSV_MINIFY_THUMBNAILS      312
#define GID_SETTINGSV_TABS                   313
#define GID_SETTINGSV_URLLINK_ACTION          314
#define GID_SETTINGSV_DIRECT_DL_ARCHIVES       315
#define GID_SETTINGSV_DOWNLOAD_PATH            316
#define GID_SETTINGSV_TOOT_ACTIONS_DBLCLICK    317
#define GID_SETTINGSV_CACHE_PATH_APPLY         318
#define GID_SETTINGSV_THUMBS_ONLY_ON_CLICK     319

/* Network downloads window (fs3enetworkview.c) */
#define GID_NETWORKV_LIST                      318

/* Emoji picker window (fs3eemojibox.c), opened from GID_TOOT_EMOJI_BUTTON */
#define GID_EMOJIBOX_CHOOSER    400  /* emoji-set popup chooser */
#define GID_EMOJIBOX_GRID       401  /* private grid gadget: click a cell to pick */
#define GID_EMOJIBOX_HEXEDITOR  402  /* string.gadget: Unicode hex codepoint */
#define GID_EMOJIBOX_HEXBUTTON  403  /* UniButton: preview of the hex field, click to insert */
/* ... its server custom emoji section (account's own server catalog) */
#define GID_EMOJIBOX_SRV_LABEL    404  /* read-only button: "<server> emojis:" */
#define GID_EMOJIBOX_SRV_CHOOSER  405  /* server emoji category chooser */
#define GID_EMOJIBOX_SRV_LOAD     406  /* "Load images": fetch the visible ones */
#define GID_EMOJIBOX_SRV_GRID     407  /* private table gadget: click inserts :name: */
#define GID_EMOJIBOX_SRV_SCROLLER 408  /* scroller.gadget for the table */

#endif /* FS3EGADGETID_H */
