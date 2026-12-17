#ifndef FS3EEMOJISEARCH_H
#define FS3EEMOJISEARCH_H
/*
 * fs3eemojisearch.h - one-line emoji search field of the toot window, and
 * its results (fs3eemojiresults.c). Forked from EmojiGear/egemojisearch.c.
 *
 * Emojis are searched while typing (EmojiNames indexes, ../EmojiGear/
 * EmojiNames), and shown by the results gadget. Return inserts the best one
 * in the target editor and clears the field. A click inserts any of them,
 * with a skin tone if it was clicked on its tone strip, and keeps the search
 * and its results.
 *
 * The index is the one of the user's preferred language, else English. When
 * it's not English, the English results are mixed in: best of the first,
 * best of English, second of the first...
 *
 * The custom emojis of the Mastodon server (app->customEmojis, the catalog
 * of the emoji box) are mixed in the same way: shortcodes starting with the
 * word, then containing it, an exact shortcode first of all (":" around the
 * word are ignored). Their images are requested when shown; a click inserts
 * " :shortcode: ", only turned into the image when a toot is drawn.
 *
 * Indexes: PROGDIR:locale/EmojiNames/<lang>.emojidx, else
 * LOCALE:EmojiNames/<lang>.emojidx (installed there by EmojiGear 7).
 */
#include <exec/types.h>
#include <intuition/classusr.h>
#include <intuition/intuition.h>
#include <utility/tagitem.h>
#include <libraries/utf8rastport.h>

#include "emojinames.h"
#include "fs3eemojiresults.h"

#define FS3EEMOJISEARCH_MAX_MATCHES FS3EEMOJIRESULTS_MAX_EMOJIS

/* What was found: a Unicode emoji or a custom emoji of the server */
typedef struct FS3EEmojiSearchMatch {
    ULONG urlHash;   /* custom emoji: catalog urlHash of its image, else 0 */
    char  text[64];  /* the emoji in UTF-8, or the shortcode without ':' */
} FS3EEmojiSearchMatch;

typedef struct FS3EEmojiSearch {
    Object *editor;          /* one-line UniTextEditor */
    Object *results;         /* FS3EEmojiResults gadget */
    struct URPDrawContext *dc;

    /* Loaded at first use, and only tried once */
    EmojiNames *names;       /* index of the user's language, else English, or NULL */
    BOOL        namesTried;
    BOOL        namesAreEnglish;
    EmojiNames *englishNames; /* mixed in when names is another language */
    BOOL        englishTried;

    char                 text[64]; /* what matches[] was searched for */
    FS3EEmojiSearchMatch matches[FS3EEMOJISEARCH_MAX_MATCHES];  /* best first */
    int                  matchCount;
} FS3EEmojiSearch;

/* Creates the editor and the results gadget, both sending their messages to
 * TargetInstance with these GA_IDs. They must be attached to a layout, which
 * disposes them. dc has the fonts of both, emoji font included. */
BOOL FS3EEmojiSearch_Create(FS3EEmojiSearch *es, struct URPDrawContext *dc,
                            ULONG editorId, ULONG resultsId);

/* Frees the indexes. The gadgets are disposed by their layout. */
void FS3EEmojiSearch_Close(FS3EEmojiSearch *es);

/* Width of the editor in layout, its parent, from the size of the fonts.
 * Only while the window is closed. */
void FS3EEmojiSearch_UpdateWidth(FS3EEmojiSearch *es, Object *layout);

/* Empty field, no results. window may be NULL. */
void FS3EEmojiSearch_Clear(FS3EEmojiSearch *es, struct Window *window);

/* For the delayed messages of editorId. Keys are left to the caller
 * (UTED_InternalRawKey_Code). Return inserts the best emoji in target:
 * TRUE then, to give it back the keyboard. */
BOOL FS3EEmojiSearch_HandleEditorMessages(FS3EEmojiSearch *es, struct TagItem *msg,
                                          struct Window *window, Object *target);

/* For the delayed messages of resultsId: TRUE if an emoji was inserted in
 * target. */
BOOL FS3EEmojiSearch_HandleResultsMessages(FS3EEmojiSearch *es, struct TagItem *msg,
                                           struct Window *window, Object *target);

/* A custom emoji image arrived or failed (fs3ecustomemoji.c): redraws its
 * result if shown. window may be NULL. */
void FS3EEmojiSearch_ImageArrived(FS3EEmojiSearch *es, struct Window *window,
                                  ULONG urlHash);

/* app->customEmojis was replaced: search again. window may be NULL. */
void FS3EEmojiSearch_CatalogChanged(FS3EEmojiSearch *es, struct Window *window);

/* From the main task at SIGBREAKF_CTRL_F */
void FS3EEmojiSearch_FlushPendingRender(FS3EEmojiSearch *es, struct Window *window);

#endif
