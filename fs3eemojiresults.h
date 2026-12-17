#ifndef FS3EEMOJIRESULTS_H
#define FS3EEMOJIRESULTS_H
/*
 * fs3eemojiresults.h - private BOOPSI gadget: up to 8 clickable emojis, the
 * results of the emoji search field of the toot window (fs3eemojisearch.c).
 *
 * Forked from EmojiGear/egstatusbar.c, without the status text: the buttons
 * start at the left edge, next to the search field. The size asked to the
 * layout doesn't depend on the emojis shown, so that the layout never changes
 * when they come and go.
 *
 * The input methods run on the input.device task: they never draw, they only
 * send the FS3EERN_ messages to ICA_TARGET. The main task answers by setting
 * FS3EER_Pressed, which redraws the button.
 *
 * A result can also be a custom emoji of the Mastodon server (urlHash not
 * 0): its image is drawn through the custom emoji glyph set of the draw
 * context (fs3ecustomemoji.h) once loaded, a hollow square until then, "?"
 * if it failed. FS3EER_RedrawHash redraws it when its image arrives.
 *
 * An emoji that the fonts also have with skin tones (utf8rastport.library V7,
 * URPDC_IsSingleGlyphUTF8) gets a 1.25 times wider button, with the 5 tones
 * drawn as a vertical strip on its right: clicking a tone sends it with
 * FS3EERN_Tone.
 */
#include <exec/types.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/intuition.h>
#include <utility/tagitem.h>

#define FS3EEMOJIRESULTS_MAX_EMOJIS 8

typedef struct FS3EEmojiResultList {
    ULONG count;
    struct {
        ULONG id;       /* sent back by FS3EERN_Clicked, not 0 */
        ULONG urlHash;  /* server emoji: key of its image (FS3ECustomEmoji_
                         * Find), utf8 unused. 0: a Unicode emoji. */
        char  utf8[32]; /* zero-terminated: one emoji, maybe a sequence */
    } emojis[FS3EEMOJIRESULTS_MAX_EMOJIS];   /* the first one is at the left */
} FS3EEmojiResultList;

#define FS3EER_Dummy           (TAG_USER | 0x7520)
/* (const FS3EEmojiResultList *) [IS] copied, NULL for none */
#define FS3EER_Emojis          (FS3EER_Dummy + 2)
/* (ULONG) [S] which emoji is drawn pressed: index + 1, or 0 for none */
#define FS3EER_Pressed         (FS3EER_Dummy + 3)
/* (struct URPDrawContext *) [I] with the emoji font and the custom emoji
 * glyph set. Retained. */
#define FS3EER_URPDrawContext  (FS3EER_Dummy + 4)
/* (ULONG) [S] urlHash of a custom emoji image that arrived (or failed):
 * redraws its button if shown */
#define FS3EER_RedrawHash      (FS3EER_Dummy + 5)

/* Messages to ICA_TARGET, with GA_ID */
/* (ULONG) value to set to FS3EER_Pressed */
#define FS3EERN_Pressed        (FS3EER_Dummy + 0x40)
/* (ULONG) id of the emoji that was clicked */
#define FS3EERN_Clicked        (FS3EER_Dummy + 0x41)
/* (ULONG) sent with FS3EERN_Clicked: 0 for the emoji alone, 1 to 5 when a
 * skin tone was clicked: U+1F3FB (light) to U+1F3FF (dark) */
#define FS3EERN_Tone           (FS3EER_Dummy + 0x42)

/* The emoji utf8 with skin tone 1 to 5 (U+1F3FB to U+1F3FF) written in out:
 * the tone goes right after the first codepoint, in place of a U+FE0F there,
 * the rest of a sequence follows (singer + dark: U+1F9D1 U+1F3FF U+200D
 * U+1F3A4). FALSE if out is too small. Whether the fonts have the result is
 * another matter: see URPDC_IsSingleGlyphUTF8(). */
BOOL FS3EEmojiResults_AddTone(char *out, ULONG outSize, const char *utf8, ULONG tone);

/* NULL if it can't be created. Created at the first call. */
Class *FS3EEmojiResults_GetClass(void);
/* Once the gadget is disposed */
void FS3EEmojiResults_FreeClass(void);

/* Call it from the main task at SIGBREAKF_CTRL_F: does the drawing that was
 * asked from another task. window may be NULL (closed): nothing is drawn. */
void FS3EEmojiResults_FlushPendingRender(Object *o, struct Window *window);

#endif
