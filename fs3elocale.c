/*
 * fs3elocale.c - localization support for FriendSh3ep.
 *
 * Pattern adapted from EmojiGear/eglocale.c.
 */

#include "fs3elocale.h"
#include <proto/locale.h>
#include <libraries/locale.h>

/*
 * Default English strings - MUST stay in the same order as the MSG_* enum.
 */
static const char *defaultStrings[MSG_COUNT] = {
    /* MSG_WINDOW_TITLE */
    "FriendSh3ep - Mastodon client (work in progress)",
    /* MSG_LOGIN_BUTTON */
    "Login...",
    /* MSG_NEWTOOT_BUTTON */
    "New toot...",

    /* MSG_LOGIN_TITLE */
    "Login to Mastodon",
    /* MSG_LOGIN_SERVER */
    "Server",
    /* MSG_LOGIN_USER */
    "User",
    "User or mail",
    /* MSG_LOGIN_CODE */
    "Code",
    /* MSG_LOGIN_LOGIN */
    "Login",
    /* MSG_LOGIN_DELETE_SERVER */
    "Delete Server",

    /* MSG_TOOT_TITLE */
    "Toot",
    /* MSG_TOOT_CONTEXT_NEW */
    "Creating a new toot",
    /* MSG_TOOT_CONTEXT_MODIFY */
    "Modify your toot",
    /* MSG_TOOT_CONTEXT_MODIFY_BIO */
    "Modifying your bio",
    /* MSG_TOOT_CONTEXT_POLL */
    "Creating a new poll",
    /* MSG_TOOT_CONTEXT_REPLY_FORMAT */
    "Reply to %s's toot\n\nRemember to stay polite and calm,\n and avoid sarcasm.\n -- tone doesn't always come across in text.\nRemember you can be a better person.\xE2\x9D\xA4",
    /* MSG_TOOT_CONTEXT_QUOTE_FORMAT */
    "Quoting %s's toot",
    /* MSG_TOOT_CONTEXT_MESSAGE_FORMAT */
    "Messaging %s",
    /* MSG_TOOT_ATTACH_MEDIA */
    "Attach Media",
    /* MSG_TOOT_POLL_OPTION_FORMAT */
    "Option %d",
    /* MSG_TOOT_POLL_EXPIRATION */
    "Expiration time",
    /* MSG_TOOT_POLL_TYPE */
    "Type",
    /* MSG_TOOT_POLL_TYPE_SINGLE */
    "Single choice",
    /* MSG_TOOT_POLL_TYPE_MULTIPLE */
    "Multiple choice",
    /* MSG_TOOT_SENSITIVE */
    "Sensitive content",
    /* MSG_TOOT_LANGUAGE */
    "Language",
    /* MSG_TOOT_VISIBILITY_PUBLIC */
    "Public",
    /* MSG_TOOT_VISIBILITY_UNLISTED -- API value "unlisted", shown with the
     * official app's newer label */
    "Public (Quiet)",
    /* MSG_TOOT_VISIBILITY_PRIVATE -- API value "private" */
    "Followers",
    /* MSG_TOOT_VISIBILITY_DIRECT -- API value "direct" */
    "Private mention",
    /* MSG_TOOT_VISIBILITY_MEANING_PUBLIC */
    "Visible to everyone, shown in public timelines",
    /* MSG_TOOT_VISIBILITY_MEANING_UNLISTED */
    "Visible to everyone, but hidden from public timelines",
    /* MSG_TOOT_VISIBILITY_MEANING_PRIVATE */
    "Visible only to your followers",
    /* MSG_TOOT_VISIBILITY_MEANING_DIRECT */
    "Visible only to @mentioned accounts - like a PM",
    /* MSG_TOOT_QUOTEPOLICY_PUBLIC -- API value "public" */
    "Everybody",
    /* MSG_TOOT_QUOTEPOLICY_FOLLOWERS -- API value "followers" */
    "Followers only",
    /* MSG_TOOT_QUOTEPOLICY_NOBODY -- API value "nobody" */
    "Me only",
    /* MSG_TOOT_QUOTEPOLICY_MEANING_PUBLIC */
    "Can be quoted by anyone",
    /* MSG_TOOT_QUOTEPOLICY_MEANING_FOLLOWERS */
    "Can be quoted by followers",
    /* MSG_TOOT_QUOTEPOLICY_MEANING_NOBODY */
    "Cannot be quoted",
    /* MSG_TOOT_SEND */
    "Toot",
    /* MSG_TOOT_SEND_MODIFY */
    "Modify",
    /* MSG_TOOT_SEND_REPLY */
    "Reply",
    /* MSG_TOOT_SEND_QUOTE */
    "Quote",
    /* MSG_TOOT_CHARS_FORMAT */
    "%lu / Max: %s",

    /* MSG_TOOTMENU_TOOT */
    "Toot",
    /* MSG_TOOTMENU_CLEAR */
    "Clear",
    /* MSG_TOOTMENU_UNDO */
    "Undo",
    /* MSG_TOOTMENU_REDO */
    "Redo",
    /* MSG_TOOTMENU_CUT */
    "Cut",
    /* MSG_TOOTMENU_COPY */
    "Copy UTF8",
    /* MSG_TOOTMENU_PASTE */
    "Paste UTF8",
    /* MSG_TOOTMENU_EMOJIBOX */
    "Emoji Box",

    /* MSG_TOOTMENU_UNICODE */
    "Unicode Tricks",
    /* MSG_TOOTMENU_UNICODE_BOLD */
    "Make selection bold",
    /* MSG_TOOTMENU_UNICODE_BOLD2 */
    "Make selection bold 2",
    /* MSG_TOOTMENU_UNICODE_COURRIER */
    "Make selection Courrier",
    /* MSG_TOOTMENU_UNICODE_ITALIC */
    "Make selection italic",
    /* MSG_TOOTMENU_UNICODE_REVERSE */
    "Make selection reverse",

    /* MSG_MENU_FRIENDSH3EP */
    "FriendSh3ep",
    /* MSG_MENU_ACCOUNTS */
    "Accounts...",
    /* MSG_MENU_NEW_TOOT */
    "New Toot...",
    /* MSG_MENU_NEW_POLL */
    "New poll...",
    /* MSG_MENU_BLOCKED_USERS */
    "Blocked Users...",
    /* MSG_MENU_BLOCKED_SERVERS */
    "Blocked Servers...",
    /* MSG_MENU_ABOUT */
    "About...",
    /* MSG_MENU_QUIT */
    "Quit",

    /* MSG_MENU_VIEW */
    "View",
    /* MSG_VIEW_USER */
    "User (Your posts)",
    /* MSG_VIEW_HOME */
    "Home (Friends & their re-toots)",
    /* MSG_VIEW_LOCAL */
    "Local (Your server & re-toots)",
    /* MSG_VIEW_FEDERATED */
    "Federated (around the world)",
    /* MSG_VIEW_SEARCH */
    "Search",

    "Notifications",
    "Bookmarks",
    "News",
    "Refresh",
    /* MSG_MENU_ABOUT_SERVER */
    "About This Server",

    /* MSG_NEWS_HEADER */
    "\xF0\x9F\x93\xB0 Trending news shared in federation",

    /* MSG_MENU_TIMELINE */
    "Timeline",
    /* MSG_TIMELINE_NEXT_TOOT */
    "Next toot",
    /* MSG_TIMELINE_TOP */
    "Move to Top",
    /* MSG_TIMELINE_AUTOSCROLL_PLAY */
    "Autoscroll Play",
    /* MSG_TIMELINE_AUTOSCROLL_STOP */
    "Autoscroll Stop",
    /* MSG_TIMELINE_BACK */
    "Back in history",
    /* MSG_TIMELINE_COPY_TEXT */
    "Copy Toot Text (UTF-8)",
    /* MSG_TIMELINE_WHO_FAVED */
    "Who Faved that Toot",
    /* MSG_TIMELINE_WHO_BOOSTED */
    "Who Boosted that Toot",

    /* MSG_MENU_USER */
    "User",
    /* MSG_USER_COPY_URL */
    "Copy profile URL",
    /* MSG_USER_FOLLOW */
    "Follow",
    /* MSG_USER_UNFOLLOW */
    "Unfollow",
    /* MSG_USER_BLOCK */
    "Block user",
    /* MSG_USER_UNBLOCK */
    "Unblock user",
    /* MSG_USER_BLOCK_SERVER */
    "Block server",
    /* MSG_USER_UNBLOCK_SERVER */
    "Unblock server",

    /* MSG_MENU_SETTINGS */
    "Settings",
    /* MSG_SETTINGS_THEME */
    "Theme Settings",
    /* MSG_SETTINGS_GENERAL */
    "General Settings",
    /* MSG_SETTINGS_FONTSIZEM */
    "Font size -",
    /* MSG_SETTINGS_FONTSIZEP */
    "Font size +",

    /* MSG_THEMEV_TITLE */
    "Font & Theme Settings",
    /* MSG_THEMEV_OPTIONS_GROUP */
    "Options",
    /* MSG_THEMEV_ANTIALIAS */
    "Antialias when possible",
    /* MSG_THEMEV_EMOJIQUALITY */
    "Emoji quality",
    /* MSG_THEMEV_EMOJIQ_LOW */
    "Low",
    /* MSG_THEMEV_EMOJIQ_SCALING */
    "Better scaling",
    /* MSG_THEMEV_EMOJIQ_FULLBLEND */
    "Better & Full blend",
    /* MSG_THEMEV_FONTS_GROUP */
    "Fonts",
    /* MSG_THEMEV_PRIMARY */
    "Primary font",
    /* MSG_THEMEV_FALLBACK1 */
    "Fallback font 1",
    /* MSG_THEMEV_FALLBACK2 */
    "Fallback font 2",
    /* MSG_THEMEV_FALLBACK3 */
    "Fallback font 3",
    /* MSG_THEMEV_EMOJIFONT */
    "UI emoji font",
    /* MSG_THEMEV_COLOREMOJIFONT */
    "Color emoji font",
    /* MSG_THEMEV_PRESETS_GROUP */
    "Presets",
    /* MSG_THEMEV_PRESET_LOW */
    "Low quality",
    /* MSG_THEMEV_PRESET_HQ */
    "High quality",
    /* MSG_THEMEV_PRESET_MONO */
    "Monospace",
    /* MSG_THEMEV_THEME_GROUP */
    "Theme",
    /* MSG_THEMEV_THEME_NAME */
    "Theme",
    /* MSG_THEMEV_THEME_NONE */
    "-",
    /* MSG_THEMEV_SCAN_THEMES */
    "Scan Themes",

    /* MSG_SETTINGSV_TITLE */
    "General Settings",
    /* MSG_SETTINGSV_PATHS_GROUP */
    "Paths",
    /* MSG_SETTINGSV_CACHE_PATH */
    "Cache directory",
    /* MSG_SETTINGSV_CACHE_PATH_APPLY */
    "Apply",
    /* MSG_SETTINGSV_USERDATA_PATH */
    "User data directory",
    /* MSG_SETTINGSV_CACHE_GROUP */
    "Cache",
    /* MSG_SETTINGSV_MAX_CACHE_SIZE */
    "Max cache size (MB)",
    /* MSG_SETTINGSV_FLUSH_CACHE */
    "Flush cache",
    /* MSG_SETTINGSV_SERVERCHECK_GROUP */
    "Server Check",
    /* MSG_SETTINGSV_CHECK_INTERVAL */
    "Check interval (seconds)",
    /* MSG_SETTINGSV_KEEP_BIG_USERICONS */
    "Keep big user icons",
    /* MSG_SETTINGSV_KEEP_BIG_THUMBNAILS */
    "Keep big thumbnails",
    /* MSG_SETTINGSV_THUMBNAILS_GROUP */
    "Thumbnails & icons",
    /* MSG_SETTINGSV_BIGGER_THUMBNAILS */
    "Bigger Thumbnails",
    /* MSG_SETTINGSV_MINIFY_THUMBNAILS -> this is disabled */
    "Minify thumbnails source",
    /* MSG_SETTINGSV_THUMBS_ONLY_ON_CLICK */
    "Thumbnails only on click",
    /* MSG_SETTINGSV_SCALING_QUALITY */
    "Scaling Quality",
    /* MSG_SETTINGSV_SCALEQ_FAST */
    "Fast linear (68020)",
    /* MSG_SETTINGSV_SCALEQ_BILINEAR */
    "Quick Bilinear (68030)",
    /* MSG_SETTINGSV_SCALEQ_TRILINEAR */
    "Full Trilinear (>=68060)",
    /* MSG_SETTINGSV_RGB_DRAW_FUNCTION */
    "RGB Draw function",
    /* MSG_SETTINGSV_RGBDRAW_SCALEPIXELARRAY */
    "ScalePixelArray()",
    /* MSG_SETTINGSV_RGBDRAW_INTERNAL_BILINEAR */
    "Internal Bilinear (>=68060)",
    /* MSG_SETTINGSV_THUMBNAILS_RESTART_NOTE */
    "( These settings need restart)",
    /* MSG_SETTINGSV_TOOTPLAYBACK_GROUP */
    "Toot Timeline Playback",
    /* MSG_SETTINGSV_PLAY_TOOT_TIME */
    "Play toot time (seconds)",
    /* MSG_SETTINGSV_SMOOTH_AUTO_SCROLL */
    "Smooth auto scroll",
    /* MSG_SETTINGSV_URLLINK_GROUP */
    "URL Link",
    /* MSG_SETTINGSV_URLLINK_ACTION */
    "URL Link Action",
    /* MSG_SETTINGSV_URLLINK_ASK */
    "Ask",
    /* MSG_SETTINGSV_URLLINK_OPENURL */
    "Use OpenURL",
    /* MSG_SETTINGSV_URLLINK_CLIPBOARD */
    "Copy to Clipboard",
    /* MSG_SETTINGSV_DIRECT_DL_ARCHIVES */
    "Direct download .zip,.lha",
    /* MSG_SETTINGSV_DOWNLOAD_PATH */
    "Download directory",
    /* MSG_SETTINGSV_TOOT_ACTIONS_DBLCLICK */
    "Toot actions need double click",
    /* MSG_SETTINGSV_TAB_USEREXP */
    "User experience",
    /* MSG_SETTINGSV_TAB_PATHSCACHE */
    "Paths & Cache",

    /* MSG_SEARCHV_WAIT1 */
    "\xF0\x9F\x90\x98 Casting the net across the fediverse...",
    /* MSG_SEARCHV_WAIT2 */
    "Chasing toots through the herd...",
    /* MSG_SEARCHV_WAIT3 */
    "Searching the elephant's memory...",
    /* MSG_SEARCHV_WAIT4 */
    "Combing timelines, one toot at a time...",

    /* MSG_SEARCH_TYPE_WORD */
    "Word",
    /* MSG_SEARCH_TYPE_PEOPLE */
    "People",
    /* MSG_SEARCH_TYPE_SERVER */
    "Server",

    /* MSG_NETWORKV_TITLE */
    "Network",
    /* MSG_NETWORKV_COL_NAME */
    "Name",
    /* MSG_NETWORKV_COL_PROGRESS */
    "Progress",
    /* MSG_NETWORKV_COL_STATUS */
    "Status",
    /* MSG_NETWORKV_STATUS_ON */
    "Active",
    /* MSG_NETWORKV_STATUS_OK */
    "OK",
    /* MSG_NETWORKV_STATUS_ERROR */
    "Error",
    /* MSG_NETWORKV_IDLE */
    "No downloads",
    /* MSG_NETWORKV_DOWNLOADING */
    "Downloading %lu file(s)",
    /* MSG_FIRSTUSE_TITLE */
    "FriendSh3ep - First Use Warning",
    /* MSG_FIRSTUSE_TEXT */
    "\n"
    " FIRST USE WARNING!\n"
    "\n"
    " This app continuously writes tens of megabytes to a cache.\n"
    " This is dangerous if your disk configuration is not 100% reliable.\n"
    "\n"
    " If your Amiga has frequent disk validation (slow boot) or\n"
    " recurrent HD troubles, you're strongly advised to contact\n"
    " a qualified repair technician to service your machine.\n"
    "\n"
    " You may also configure the cache directory on a\n"
    " non-sensitive drive. 80Mb is minimum. If you have more than 128Mb,\n"
    " RAM:T/cache will let your disk safe and speed up FriendSh3ep.\n\n"
    " You may delete the whole .cache dir at any moment.\n"
    " Note PROGDIR: is just your installation directory.\n"
    "\n"
    " Configure the cache directory in:\n"
    "\n",
    /* MSG_FIRSTUSE_GADGETS */
    "PROGDIR:.cache|Ram:T/FriendSh3ep|Quit",

    /* MSG_MEDIA_CACHE_EXPIRED */
    "Image cache has expired.",

    /* MSG_NAV_USER */
    "User",
    /* MSG_NAV_HOME */
    "Home",
    /* MSG_NAV_LOCAL */
    "Local",
    /* MSG_NAV_FEDERATED */
    "Fed.",
    /* MSG_NAV_SEARCH */
    "Search",
    /* MSG_NAV_NOTIFICATIONS */
    "Notif.",
    /* MSG_NAV_BOOKMARKS */
    "Bookmark",
    /* MSG_NAV_NEWS */
    "News",
    /* MSG_TITLEBAR_ACCOUNTS */
    "Accounts",
    /* MSG_TITLEBAR_NEWTOOT */
    "Toot+",

    /* MSG_WAIT_LOADING */
    "Loading\xE2\x80\xA6",
    /* MSG_WAIT_CONNECTING */
    "Connecting to server...",
    /* MSG_WAIT_OPENURL */
    "Open the URL in your browser,\n"
    "then paste the code and click Login.",
    /* MSG_WAIT_VERIFYING */
    "Verifying account...",
    /* MSG_WAIT_NOCONNECTION */
    "No connection.\n"
    "Need internet and AmiSSLv5.",
    /* MSG_WAIT_NOACCOUNT */
    "No account.\n"
    "Open the Login window to connect.",
    /* MSG_WAIT_TOKENEXPIRED */
    "Your token has expired.\n"
    "You must restart the URL login.",
    /* MSG_WAIT_ANONYMOUS */
    "Anonymous connection.\n"
    "Open the Login window to add an account.",
    /* MSG_WAIT_NOINTERNET */
    "No internet connection.",
    /* MSG_WAIT_LISTUNAVAILABLE */
    "This list may not be available (server error, or hidden by privacy settings).",
    /* MSG_WAIT_SERVERERROR */
    "Server error.",
    /* MSG_WAIT_AUTHFAILED */
    "Authentication failed.",
    /* MSG_WAIT_LOGINREQUIRED */
    "This server requires login to view this.\n"
    "Try a different server, or log in.",
    /* MSG_WAIT_CONNECTIONERROR */
    "Connection error.",
    /* MSG_WAIT_UPDATING */
    "Updating...",
    /* MSG_WAIT_NOTHINGFOUND */
    "Nothing found.",
    /* MSG_WAIT_CONNECTED */
    "Account connected.",
    /* MSG_WAIT_BROWSINGANON */
    "Browsing anonymously.",

    /* MSG_TL_FOLLOWSYOU */
    "Follows you",
    /* MSG_TL_LOADNEWER */
    "Look for something new",
    /* MSG_TL_LOADOLDER */
    "Load more\xE2\x80\xA6",
    /* MSG_TL_BLOCKSERVER */
    "Block server",
    /* MSG_TL_UNBLOCKSERVER */
    "Unblock server",
    /* MSG_TL_FOLLOWREQUEST */
    "requested to follow you",
    /* MSG_TL_FOLLOWEDYOU */
    "followed you",
    /* MSG_TL_HIDESENSITIVE */
    "Hide sensitive content",
    /* MSG_TL_SHOWSENSITIVE */
    "Show sensitive content",
    /* MSG_TL_VOTE */
    "Vote",
    /* MSG_TL_NFOLLOWERS */
    "%lu Followers",
    /* MSG_TL_NFOLLOWING */
    "%lu Following",
    /* MSG_TL_FOLLOWING */
    "Following",
    /* MSG_TL_FOLLOW */
    "Follow",
    /* MSG_TL_UNBLOCK */
    "Unblock",
    /* MSG_TL_MESSAGE */
    "Message",
    /* MSG_TL_MODIFY */
    "Modify",
    /* MSG_TL_DELETE */
    "Delete",
    /* MSG_TL_BOOSTEDYOURS */
    "%s boosted your toot",
    /* MSG_TL_FAVEDYOURS */
    "%s favourited your toot",
    /* MSG_TL_POLLENDED */
    "%s's poll has ended",
    /* MSG_TL_EDITED */
    "A toot by %s you interacted with was edited",
    /* MSG_TL_REPLY */
    "Reply",
    /* MSG_TL_BOOST */
    "Boost",
    /* MSG_TL_BOOKMARK */
    "Bookmark",
    /* MSG_TL_POLLCLOSED */
    "Poll closed",
    /* MSG_TL_DAYLEFT */
    "%ld day left",
    /* MSG_TL_DAYSLEFT */
    "%ld days left",
    /* MSG_TL_HOURLEFT */
    "%ld hour left",
    /* MSG_TL_HOURSLEFT */
    "%ld hours left",
    /* MSG_TL_MINUTELEFT */
    "%ld minute left",
    /* MSG_TL_MINUTESLEFT */
    "%ld minutes left",
    /* MSG_TL_NVOTES */
    "%lu votes",
    /* MSG_TL_ALREADYVOTED */
    "Already voted",
    /* MSG_TL_BOOSTED */
    "%s boosted",
    /* MSG_TL_SOMEONE */
    "Someone",
    /* MSG_TL_IMAGEEXPIRED */
    "Image cache has expired.",
    /* MSG_TL_THREADUP */
    "Follow discussion up",
    /* MSG_TL_THREADDOWN */
    "Follow discussion",
    /* MSG_TL_ORIGINALTEXT */
    "Original Text",
    /* MSG_TL_TRANSLATE */
    "Translate",

    /* MSG_LIST_BLOCKEDUSERS */
    "Blocked users",
    /* MSG_LIST_BLOCKEDSERVERS */
    "Blocked servers",
    /* MSG_LIST_FAVOURITEDBY */
    "Favourited by",
    /* MSG_LIST_BOOSTEDBY */
    "Boosted by",
    /* MSG_LIST_FOLLOWERS */
    "Followers for @%s",
    /* MSG_LIST_FOLLOWING */
    "Followed by @%s",

    /* MSG_INST_MAXLENGTH */
    "Max post length: %lu characters",
    /* MSG_INST_ATTACHMENTS */
    "Attachments: up to %lu per post",
    /* MSG_INST_IMAGESIZE */
    "images up to %lu MB",
    /* MSG_INST_VIDEOSIZE */
    "video up to %lu MB",
    /* MSG_INST_POLLS */
    "Polls: up to %lu options",
    /* MSG_INST_POLLDAYS */
    "up to %lu days",
    /* MSG_INST_TRANSLATION_YES */
    "Translation: Supported",
    /* MSG_INST_TRANSLATION_NO */
    "Translation: Not supported",
    /* MSG_INST_REG_OPEN */
    "Registrations: Open",
    /* MSG_INST_REG_APPROVAL */
    "Registrations: Open (approval required)",
    /* MSG_INST_REG_CLOSED */
    "Registrations: Closed",
    /* MSG_INST_USERS */
    "Users:",
    /* MSG_INST_USERS_TOTAL */
    "%lu total",
    /* MSG_INST_USERS_ACTIVE */
    "%lu active this month",
    /* MSG_INST_STATUSES */
    "Statuses: %lu",
    /* MSG_INST_CONTACT */
    "Contact:",
    /* MSG_INST_RULES */
    "Rules:",

    /* MSG_LOGIN_HELP_START */
    "Fill server & user, then click Login\n"
    " to get the authorization URL.",
    /* MSG_LOGIN_HELP_CODE */
    "URL copied to clipboard.\n"
    " Open it in a browser, authenticate App,\n"
    "then paste the code back below and submit.",
    /* MSG_LOGIN_ANONYMOUS */
    "Anonymous",
    /* MSG_LOGIN_SUBMITCODE */
    "Submit Code",

    /* MSG_REQ_OK_GADGETS */
    "OK",
    /* MSG_REQ_OKCANCEL_GADGETS */
    "OK|Cancel",
    /* MSG_REQ_POLLERROR_TITLE */
    "FriendSh3ep - Poll Error",
    /* MSG_REQ_POLLERROR_BODY */
    "A poll needs at least 2 answers (Option 1 and Option 2).",
    /* MSG_REQ_ATTACHERROR_TITLE */
    "FriendSh3ep - Attachment Error",
    /* MSG_REQ_ATTACH_BADTYPE */
    "Unsupported attachment type.",
    /* MSG_REQ_ATTACH_MISSING */
    "Could not find the attached file.",
    /* MSG_REQ_ATTACH_TOOBIG */
    "The attached file is too large.",
    /* MSG_REQ_ATTACH_UPLOAD */
    "Could not upload the attached file.\n"
    "Check your connection and try again, or remove the attachment to post without it.",
    /* MSG_REQ_LOGINERROR_TITLE */
    "FriendSh3ep - Login Error",
    /* MSG_REQ_LOGINERROR_BODY */
    "Could not exchange the authorization code.\n"
    "Check the code and try again.",
    /* MSG_REQ_TOOTERROR_TITLE */
    "FriendSh3ep - Toot Error",
    /* MSG_REQ_TOOTERROR_POST */
    "Could not post the toot.\n"
    "Check your connection and try again.",
    /* MSG_REQ_TOOTERROR_EDIT */
    "Could not save the edit.\n"
    "Check your connection and try again.",
    /* MSG_REQ_PROFILEERROR_TITLE */
    "FriendSh3ep - Profile Error",
    /* MSG_REQ_PROFILEERROR_BODY */
    "Could not update your bio.\n"
    "Check your connection and try again.",
    /* MSG_REQ_REALACCOUNT */
    "Connect to a real account to toot.",
    /* MSG_REQ_UNBLOCKUSER_TITLE */
    "FriendSh3ep - Unblock User",
    /* MSG_REQ_UNBLOCKUSER_BODY */
    "Unblock this user?",
    /* MSG_REQ_UNBLOCK_GADGETS */
    "Unblock|Cancel",
    /* MSG_REQ_BLOCKSERVER_TITLE */
    "FriendSh3ep - Block Server",
    /* MSG_REQ_BLOCKSERVER_BODY */
    "Block this server?\n"
    "You will no longer see posts from it.",
    /* MSG_REQ_BLOCK_GADGETS */
    "Block|Cancel",
    /* MSG_REQ_UNBLOCKSERVER_TITLE */
    "FriendSh3ep - Unblock Server",
    /* MSG_REQ_UNBLOCKSERVER_BODY */
    "Unblock this server?",
    /* MSG_REQ_SHARE_TITLE */
    "FriendSh3ep - Share Toot",
    /* MSG_REQ_SHARE_BODY */
    "Share this toot?",
    /* MSG_REQ_SHARE_GADGETS */
    "Boost|Quote|Cancel",
    /* MSG_REQ_DELETE_TITLE */
    "FriendSh3ep - Delete Toot",
    /* MSG_REQ_DELETE_BODY */
    "Delete this toot?\n"
    "This cannot be undone.",
    /* MSG_REQ_DELETE_GADGETS */
    "Delete|Cancel",
    /* MSG_REQ_VOTE_TITLE */
    "FriendSh3ep - Vote",
    /* MSG_REQ_VOTE_ONE */
    "Vote entry %s?",
    /* MSG_REQ_VOTE_MANY */
    "Vote entries %s?",
    /* MSG_REQ_OPENLINK_TITLE */
    "FriendSh3ep - Open Link",
    /* MSG_REQ_OPENLINK_BODY */
    "Open with ?",
    /* MSG_REQ_OPENLINK_GADGETS */
    "Copy to Clipboard|Open with OpenURL|Cancel",
    /* MSG_REQ_COPYLINK_GADGETS */
    "Copy to Clipboard|Cancel",
    /* MSG_REQ_DOWNLOADTO */
    "Download file to",
    /* MSG_ABOUT_TITLE */
    "About FriendSh3ep",
    /* MSG_ABOUT_INTRO */
    "A Mastodon client for AmigaOS\n"
    " by krb.\n"
    " License LGPL - sources at:",
    /* MSG_ABOUT_VERSION */
    "Version %s",
    /* MSG_ABOUT_BUILTWITH */
    "Built with",

    /* MSG_NETWORKV_DOWNLOADED */
    "Downloaded: %s",
    /* MSG_NETWORKV_FAILED */
    "Download failed: %s",

    /* MSG_MEDIA_TITLE */
    "FriendSh3ep Media",
    /* MSG_MEDIAMENU_MEDIA */
    "Media",
    /* MSG_MEDIAMENU_CLOSE */
    "Close",
    /* MSG_MEDIAMENU_SAVEIMAGE */
    "Save Image...",
    /* MSG_MEDIAMENU_SAVEAUDIO */
    "Save Audio...",
    /* MSG_MEDIAMENU_GETVIDEO */
    "Download full video...",
    /* MSG_MEDIA_SAVEIMAGE_TITLE */
    "Save Image",
    /* MSG_MEDIA_SAVEAUDIO_TITLE */
    "Save Audio",
    /* MSG_MEDIA_LOADING */
    "Loading media...",
    /* MSG_MEDIA_LOADINGAUDIO */
    "Loading audio...",
    /* MSG_MEDIA_LOADFAILED */
    "Couldn't load media.",
    /* MSG_MEDIA_AUDIOFAILED */
    "Couldn't load audio.",
    /* MSG_MEDIA_STARTING */
    "Starting playback...",
    /* MSG_MEDIA_STARTFAILED */
    "Couldn't start playback.",
    /* MSG_MEDIA_BADAUDIOFORMAT */
    "This audio format isn't supported yet.",
    /* MSG_MEDIA_IMAGEFAILED */
    "Couldn't display this image.",
    /* MSG_MEDIA_PLAYING */
    "Playing...",
    /* MSG_MEDIA_STOPPED */
    "Stopped.",
    /* MSG_MEDIA_PAUSED */
    "Paused.",
    /* MSG_MEDIA_NEEDSAHI */
    "Needs AHI & mpega.library to play mp3.",
    /* MSG_MEDIA_PLAYFAILED */
    "Couldn't play this audio.",
    /* MSG_MEDIA_FINISHED */
    "Finished.",

    /* MSG_EMOJIBOX_SET */
    "Set:",
    /* MSG_EMOJIBOX_UNICODEHEX */
    "Unicode Hex:",
    /* MSG_EMOJISET_POPULAR */
    "Popular Emojis",
    /* MSG_EMOJISET_URBAN */
    "Urban Emojis",
    /* MSG_EMOJISET_NATURE */
    "Nature Emojis",
    /* MSG_EMOJISET_SYMBOLS */
    "Symbols",
    /* MSG_EMOJISET_SPORTS */
    "Sports",
    /* MSG_EMOJISET_KATAKANA */
    "Katakana",
    /* MSG_EMOJISET_COOKING */
    "Cooking",
    /* MSG_EMOJISET_CULTURE */
    "Culture",
    /* MSG_EMOJISET_YEAREVENTS */
    "Year Events",
    /* MSG_EMOJISET_BUSINESS */
    "Business",
    /* MSG_EMOJISET_ANIMALS */
    "Animals",
    /* MSG_EMOJISET_DIACRITICS */
    "Diacritics",
    /* MSG_EMOJIBOX_NOEMOJI */
    "(no emoji in this category)",
    /* MSG_EMOJIBOX_NOLIST */
    "(no custom emoji list from this server)",
    /* MSG_EMOJIBOX_OTHER */
    "(other)",
    /* MSG_EMOJIBOX_NONE */
    "(none)",
    /* MSG_EMOJIBOX_SERVEREMOJIS_FORMAT */
    "%s emojis:",
    /* MSG_EMOJIBOX_SERVEREMOJIS */
    "Server emojis:",
    /* MSG_EMOJIBOX_LOADIMAGES */
    "Load images",

    /* MSG_POLLTIME_30MIN */
    "30 minutes",
    /* MSG_POLLTIME_1H */
    "1 hour",
    /* MSG_POLLTIME_3H */
    "3 hours",
    /* MSG_POLLTIME_5H */
    "5 hours",
    /* MSG_POLLTIME_1D */
    "1 day",
    /* MSG_POLLTIME_2D */
    "2 days",
    /* MSG_POLLTIME_3D */
    "3 days",
    /* MSG_POLLTIME_5D */
    "5 days",
    /* MSG_POLLTIME_7D */
    "7 days",
    /* MSG_POLLTIME_14D */
    "14 days",
    /* MSG_TOOTMENU_EMOJISEARCH */
    "Emoji Search",
};

/* LocaleBase declared in friendsh3ep.c */
extern struct LocaleBase *LocaleBase;

static struct Catalog *catalog = NULL;

/* The texts of the catalog, all looked up by FS3ELocale_Init(): GetCatalogStr()
 * would be called at each drawing of the timeline. NULL: use the default. */
static const char *strings[MSG_COUNT];

BOOL FS3ELocale_Init(const char *catalogName, ULONG version)
{
    if (LocaleBase && catalogName) {
        catalog = OpenCatalog(NULL, (STRPTR)catalogName,
                              OC_Version, version,
                              OC_BuiltInLanguage, (ULONG)"english",
                              TAG_DONE);
    }
    if (catalog) {
        ULONG i;
        for (i = 0; i < MSG_COUNT; i++)
            strings[i] = (const char *)GetCatalogStr(catalog, i, (STRPTR)defaultStrings[i]);
    }
    return TRUE;
}

void FS3ELocale_Close(void)
{
    if (catalog) {
        ULONG i;
        for (i = 0; i < MSG_COUNT; i++) strings[i] = NULL;
        CloseCatalog(catalog);
        catalog = NULL;
    }
}

const char *FS3ELocale_GetString(ULONG stringID)
{
    if (stringID >= MSG_COUNT) return "???";

    return strings[stringID] ? strings[stringID] : defaultStrings[stringID];
}
