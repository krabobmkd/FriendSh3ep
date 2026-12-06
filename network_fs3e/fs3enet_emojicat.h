#ifndef FS3ENET_EMOJICAT_H
#define FS3ENET_EMOJICAT_H

/*
 * FriendSh3ep - custom emoji catalog of one Mastodon server.
 *
 * Mastodon servers have their own non-Unicode emojis, written as
 * :shortcode: in toot text and listed by GET /api/v1/custom_emojis as
 *   [{ "shortcode", "url", "static_url", "visible_in_picker", "category" }]
 * -- anything from a few dozen to several thousand entries. This module
 * turns that JSON array, parsed ONCE, into a compact read-only index used by
 * the emoji picker (browse by category) and by the toot editor's
 * ":bl..." autocomplete (prefix lookup on every keystroke), and stores it
 * on disk so it is never re-parsed either.
 *
 * ONE BLOCK, NO POINTERS. A catalog is a single AllocVec'd block, laid out
 * exactly as its disk file (header, then tables, then a string pool), and
 * every reference inside it is an offset from the block start. So:
 *   - Load = one Read() of the whole file, no parsing and no pointer fixups.
 *   - Handing it to another task (network process -> GUI) is just passing
 *     the pointer; the receiver owns it and frees it with
 *     FS3EEmojiCat_Free() (a plain FreeVec()).
 *
 * LAYOUT
 *   FS3EEmojiCatHeader
 *   FS3EEmojiCatEntry  entries[count]     sorted by shortcode, see ORDER
 *   UWORD              prefix2[N*N+1]     2-char prefix -> first entry index
 *   ULONG              catStart[catCount+1]  ranges into catPerm
 *   ULONG              catNameOff[catCount]
 *   UWORD              catPerm[permCount] visible entries grouped by category
 *   char               pool[]             NUL-terminated strings
 *
 * ORDER. Entries are sorted case-insensitively. Each character maps to a
 * class: 0 = end of string, 1 = any other byte, 2..11 = '0'..'9',
 * 12 = '_', 13..38 = 'a'..'z' (and 'A'..'Z'). Two "other" bytes compare
 * by their raw value, and names that differ only in case are ordered with
 * strcmp() (Mastodon shortcodes are case-sensitive, so ":Blob:" and
 * ":blob:" can both exist). As a result every name starting with a given
 * prefix sits in ONE contiguous range [lo, hi) of entries[]:
 *   - prefix2[c0*N + c1] is the first entry whose first two characters have
 *     classes (c0, c1), so a 2-letter prefix finds its range in O(1);
 *   - each further letter narrows that range with a binary search inside
 *     it (FS3EEmojiCat_Narrow), so typing ":blobc" never rescans.
 *
 * URLS. Static URLs on one server nearly always share a long prefix
 * ("https://files.server/custom_emojis/images/..."). It is stored once
 * (header urlPrefixOff, trimmed to its last '/') and entries keep only the
 * rest; FS3EEmojiCat_GetUrl() puts the full URL back together. Each entry
 * also stores urlHash = FS3ECache_HashUrl(full static_url): the emoji's
 * disk cache file name and the key for the GUI image pool, with no string
 * needed. static_url is used (url only as a fallback) because it is a still
 * PNG even when the original is an animated GIF/APNG/WebP.
 *
 * HIDDEN EMOJIS. Entries with visible_in_picker=false are kept in entries[]
 * (typing their shortcode still works on the server) but are left out of
 * catPerm, and Collect() can skip them, so neither the picker nor the
 * suggestion list offers them.
 *
 * TASKS. Build/Save/Load do the I/O and allocation and are meant for the
 * network process (keeping file I/O off the GUI task). Every query
 * function only reads the block: callable from any task holding it.
 */

#include <exec/types.h>

struct cJSON;

#define FS3EEMOJICAT_MAGIC    0x46534543UL  /* 'FSEC' */
#define FS3EEMOJICAT_VERSION  1UL

/* Number of character classes (see ORDER above). */
#define FS3EEMOJICAT_NCLASS   39

/* Catalog files are NOT kept in the FS3ECache directory: that one is often
 * set to RAM:T, so a few KB of catalog would be lost at every boot and
 * fetched again. They live in the user data directory instead, one file per
 * server -- see FS3EApp_EmojiCatalogPath in fs3eaccounts.c. */

/* After this age, a catalog loaded from disk is still used, but a fresh
 * one should be fetched in the background. */
#define FS3EEMOJICAT_MAX_AGE_SECS  (24UL * 60UL * 60UL)

/* Entry flags */
#define FS3EEMOJI_F_VISIBLE   0x01  /* visible_in_picker */

/* Limits. More entries than this are dropped (UWORD indices). */
#define FS3EEMOJICAT_MAX_ENTRIES  65000UL
#define FS3EEMOJICAT_MAX_NAMELEN  255UL

typedef struct FS3EEmojiCatHeader {
    ULONG magic;          /* FS3EEMOJICAT_MAGIC */
    ULONG version;        /* FS3EEMOJICAT_VERSION */
    ULONG totalSize;      /* size of the whole block / file in bytes */
    ULONG fetchTime;      /* seconds since 1978-01-01 (DateStamp) at Build() */
    ULONG count;          /* number of entries */
    ULONG catCount;       /* number of categories ("" = no category, first if present) */
    ULONG permCount;      /* entries in catPerm (visible ones only) */
    ULONG nclass;         /* FS3EEMOJICAT_NCLASS, guards against format drift */
    ULONG entriesOff;
    ULONG prefix2Off;
    ULONG catStartOff;
    ULONG catNameOffOff;
    ULONG catPermOff;
    ULONG poolOff;
    ULONG serverOff;      /* pool offset of the server base URL it was built for */
    ULONG urlPrefixOff;   /* pool offset of the shared URL prefix */
    ULONG urlPrefixLen;
} FS3EEmojiCatHeader;

typedef struct FS3EEmojiCatEntry {
    ULONG urlHash;        /* FS3ECache_HashUrl(full static_url) */
    ULONG nameOff;        /* pool offset: shortcode, without the colons */
    ULONG urlSuffixOff;   /* pool offset: full URL = url prefix + this */
    UWORD category;       /* index into the category tables */
    UBYTE nameLen;
    UBYTE flags;          /* FS3EEMOJI_F_... */
} FS3EEmojiCatEntry;

/* The catalog is just its header: the rest of the block follows it. */
typedef FS3EEmojiCatHeader FS3EEmojiCat;

/* ---------------------------------------------------------------------
 * Building, saving, loading (network process)
 * ------------------------------------------------------------------- */

/*
 * Build a catalog from the parsed array /api/v1/custom_emojis returned.
 * serverBaseUrl is recorded for sanity checks (may be NULL). Entries with
 * no shortcode or no URL, with a shortcode longer than
 * FS3EEMOJICAT_MAX_NAMELEN, or repeating an exact shortcode already seen,
 * are skipped. Returns NULL on allocation failure or if json isn't an
 * array; an empty array gives a valid catalog with count 0.
 */
FS3EEmojiCat *FS3EEmojiCat_Build(const struct cJSON *json, const char *serverBaseUrl);

/* Write the block to path as-is (through a temporary file, so a failed
 * write never leaves a truncated catalog behind). */
BOOL FS3EEmojiCat_Save(const FS3EEmojiCat *cat, const char *path);

/* Read a catalog saved by FS3EEmojiCat_Save(). Returns NULL if the file is
 * missing, unreadable, of another version, or fails the consistency checks
 * (sizes and offsets all inside the block). */
FS3EEmojiCat *FS3EEmojiCat_Load(const char *path);

/* FreeVec() the block. NULL is fine. */
void FS3EEmojiCat_Free(FS3EEmojiCat *cat);

/* Current time in the unit of header fetchTime. */
ULONG FS3EEmojiCat_Now(void);

/* TRUE if older than FS3EEMOJICAT_MAX_AGE_SECS (or dated in the future,
 * i.e. the clock was changed). */
BOOL FS3EEmojiCat_IsStale(const FS3EEmojiCat *cat);

/* ---------------------------------------------------------------------
 * Queries (any task, read-only)
 * ------------------------------------------------------------------- */

#define FS3EEMOJICAT_ENTRIES(cat) \
    ((const FS3EEmojiCatEntry *)((const UBYTE *)(cat) + (cat)->entriesOff))
#define FS3EEMOJICAT_POOL(cat) \
    ((const char *)(cat) + (cat)->poolOff)

static inline ULONG FS3EEmojiCat_Count(const FS3EEmojiCat *cat)
{ return cat ? cat->count : 0; }

static inline const FS3EEmojiCatEntry *FS3EEmojiCat_Entry(const FS3EEmojiCat *cat, ULONG i)
{ return &FS3EEMOJICAT_ENTRIES(cat)[i]; }

/* Shortcode of entry i, without the colons, NUL-terminated. */
static inline const char *FS3EEmojiCat_Name(const FS3EEmojiCat *cat, ULONG i)
{ return FS3EEMOJICAT_POOL(cat) + FS3EEMOJICAT_ENTRIES(cat)[i].nameOff; }

static inline const char *FS3EEmojiCat_Server(const FS3EEmojiCat *cat)
{ return FS3EEMOJICAT_POOL(cat) + cat->serverOff; }

/* Writes the full static URL of entry i into buf. Returns FALSE (buf holds
 * a truncated, still NUL-terminated URL) if bufSize is too small. */
BOOL FS3EEmojiCat_GetUrl(const FS3EEmojiCat *cat, ULONG i, char *buf, ULONG bufSize);

/* Range [*lo, *hi) of every entry whose shortcode starts with prefix
 * (case-insensitive, len bytes, no leading ':'). len 0 = everything.
 * Empty range: *lo == *hi. */
void FS3EEmojiCat_FindPrefix(const FS3EEmojiCat *cat, const char *prefix, ULONG len,
                             ULONG *lo, ULONG *hi);

/* Narrow [*lo, *hi) to the entries starting with prefix. The range given
 * must already hold every match, i.e. come from FindPrefix/Narrow for a
 * SHORTER beginning of the same prefix -- the case of typing one more
 * letter. After a backspace, call FindPrefix again instead. */
void FS3EEmojiCat_Narrow(const FS3EEmojiCat *cat, const char *prefix, ULONG len,
                         ULONG *lo, ULONG *hi);

/* Index of the entry whose shortcode is exactly name (case-sensitive),
 * or -1. */
LONG FS3EEmojiCat_FindExact(const FS3EEmojiCat *cat, const char *name, ULONG len);

/* Copies up to max entry indices from [lo, hi) to out, skipping hidden
 * entries if skipHidden. Returns how many were written. */
ULONG FS3EEmojiCat_Collect(const FS3EEmojiCat *cat, ULONG lo, ULONG hi,
                           UWORD *out, ULONG max, BOOL skipHidden);

/* Second-chance search: entries whose shortcode CONTAINS needle
 * (ASCII case-insensitive) but that are outside [excludeLo, excludeHi)
 * -- pass the prefix range already shown, so ":cat" can also offer
 * "blobcat" after the "cat..." matches. Linear scan, stops after max hits.
 * Returns how many indices were written to out. */
ULONG FS3EEmojiCat_CollectContains(const FS3EEmojiCat *cat, const char *needle, ULONG len,
                                   ULONG excludeLo, ULONG excludeHi,
                                   UWORD *out, ULONG max, BOOL skipHidden);

/* Categories, for the picker. Category c's name ("" = no category); its
 * visible entries, sorted by shortcode, are catPerm[*first .. *end). */
static inline ULONG FS3EEmojiCat_CategoryCount(const FS3EEmojiCat *cat)
{ return cat ? cat->catCount : 0; }

const char *FS3EEmojiCat_CategoryName(const FS3EEmojiCat *cat, ULONG c);
void FS3EEmojiCat_CategoryRange(const FS3EEmojiCat *cat, ULONG c, ULONG *first, ULONG *end);

/* Entry index at position p of catPerm (p from CategoryRange). */
static inline ULONG FS3EEmojiCat_PermEntry(const FS3EEmojiCat *cat, ULONG p)
{ return ((const UWORD *)((const UBYTE *)cat + cat->catPermOff))[p]; }

#endif /* FS3ENET_EMOJICAT_H */
