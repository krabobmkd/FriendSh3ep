#ifndef FS3ECUSTOMEMOJI_H
#define FS3ECUSTOMEMOJI_H

/*
 * fs3ecustomemoji.h - Mastodon custom emojis (:shortcode:) drawn inline in
 * toot text, through utf8rastport.library's image glyphs (library v7+).
 *
 * HOW. Each distinct emoji image met in a toot gets a codepoint of the
 * Supplementary Private Use Area (URP_PUA_FIRST + n), keyed by its image
 * URL, for the whole session. When a status is mapped for TootTimeline,
 * FS3ECustomEmoji_Substitute() replaces every ":name:" found in that
 * status's OWN emoji table (FS3ENetStatus.fmas_Emojis -- shortcodes are
 * per server, so the same :blob: can be another image in another toot) by
 * that one character. The glyph set attached to the style DCs then draws
 * the image wherever the character is measured, wrapped or drawn: no
 * special case anywhere in the text code.
 *
 * LOADING. A new codepoint is registered at once with a transparent square
 * placeholder, so text layout is final from the start, and its image is
 * requested (FETCH_IMAGE, cache subdir FS3E_CACHE_SUBDIR_EMOJIS). The
 * downloaded file -- PNG, GIF, WebP: anything a datatype is installed for --
 * is decoded by the thumbnail process (fs3ethumb.h, FS3ETHUMB_KIND_EMOJI)
 * through picture.datatype, to 32-bit ARGB at its original size. That
 * buffer is kept here for the session and linked to the glyph set, which
 * doesn't copy it: each draw context scales and remaps it into its own
 * glyph cache. Images are fitted in a square cell (URPIMF_SQUARE) to keep
 * the placeholder's metrics (wide emojis are drawn smaller); the timeline
 * tiles are then invalidated and redrawn.
 *
 * BACK TO TEXT. Text that leaves the app (clipboard, the editor when
 * modifying an own toot) must carry ":name:" again, never the private
 * characters: FS3ECustomEmoji_ToText().
 *
 * With utf8rastport.library older than v7 everything here is a no-op and
 * toots keep showing ":name:" as text.
 *
 * GUI task only.
 */

#include <exec/types.h>

struct FS3ENetMessage;

/* FS3ECache subdirectory for custom emoji images. */
#define FS3E_CACHE_SUBDIR_EMOJIS  "emojis"

/* Most distinct custom emoji images per session (codepoints handed out). */
#define FS3ECUSTOMEMOJI_MAX  4096

/* Call once after utf8rastport.library is opened, before the style DCs are
 * created. Creates the glyph set if the library is v7+. */
void FS3ECustomEmoji_Init(void);

/* Unlinks and frees the images, the table, and this module's reference to
 * the glyph set.
 * Call before closing utf8rastport.library. */
void FS3ECustomEmoji_Cleanup(void);

/* The glyph set to attach to every DC that draws toot text
 * (URPDCA_GlyphSet), or NULL if image glyphs aren't available. */
struct URPGlyphSet *FS3ECustomEmoji_GlyphSet(void);

/* Returns an AllocVec'd copy of text with each ":name:" found in emojis
 * (a packed fmas_Emojis table) replaced by its private codepoint, fetching
 * images seen for the first time. NULL if nothing was replaced (or no
 * image glyphs, or out of memory): use text as is. FreeVec() the result. */
char *FS3ECustomEmoji_Substitute(const char *text, const char *emojis);

/* Returns an AllocVec'd copy of text with every private codepoint handed
 * out here turned back into ":name:". NULL if text holds none: use it as
 * is. FreeVec() the result. */
char *FS3ECustomEmoji_ToText(const char *text);

/* ---------------------------------------------------------------------
 * Emoji picker (fs3eemojibox.c)
 *
 * The picker browses the server catalog (fs3enet_emojicat.h), whose
 * entries carry urlHash = FS3ECache_HashUrl(static_url): the same key this
 * module uses for toot emojis, so an emoji already seen in a toot is shown
 * in the picker at once, and one loaded from the picker is shared with
 * the timeline. Browsing registers nothing: only a click or "Load images"
 * calls FS3ECustomEmoji_Request().
 * ------------------------------------------------------------------- */

/* State of an image, as FS3ECustomEmoji_Find() reports it. */
#define FS3ECUSTOMEMOJI_NONE     0  /* never requested this session */
#define FS3ECUSTOMEMOJI_PENDING  1  /* requested, not arrived yet */
#define FS3ECUSTOMEMOJI_LOADED   2  /* glyph holds the image */
#define FS3ECUSTOMEMOJI_FAILED   3  /* download or decoding failed */

/* Codepoint already handed out for the image with this URL hash, or 0
 * (*state then FS3ECUSTOMEMOJI_NONE). Lookup only, cheap enough for
 * GM_RENDER. state may be NULL. */
ULONG FS3ECustomEmoji_Find(ULONG urlHash, ULONG *state);

/* Registers the image at url for shortcode (if not yet) and requests it.
 * An image already pending or loaded is left alone; a failed one is asked
 * again only if retryFailed. Returns its codepoint, or 0 if none can be
 * given (no image glyphs, table full, out of memory). */
ULONG FS3ECustomEmoji_Request(const char *shortcode, const char *url, BOOL retryFailed);

/* FETCH_IMAGE reply/failure hook: TRUE if msg was one of ours (subdir
 * FS3E_CACHE_SUBDIR_EMOJIS) and has been handled: on success the file has
 * been passed to the thumbnail process for decoding. */
BOOL FS3ECustomEmoji_OnFetchReply(struct FS3ENetMessage *msg);

/* Thumbnail process reply hook (FS3ETHUMB_KIND_EMOJI): argb is the decoded
 * image at url, AllocVec'd, or NULL if decoding failed. Takes ownership of
 * argb in every case. TRUE if the timeline needs a refresh (left to the
 * caller, so a burst of images costs one). */
BOOL FS3ECustomEmoji_OnDecoded(const char *url, UBYTE *argb, UWORD width, UWORD height);

#endif /* FS3ECUSTOMEMOJI_H */
