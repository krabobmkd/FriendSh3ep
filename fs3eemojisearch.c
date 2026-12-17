/*
 * fs3eemojisearch.c - one-line emoji search field of the toot window.
 * See fs3eemojisearch.h. Forked from EmojiGear/egemojisearch.c.
 */
#include <string.h>
#include <stdio.h>

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/alib.h>
#include <proto/locale.h>

#include <dos/dosextens.h>
#include <libraries/locale.h>

#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>

#include <proto/layout.h>
#include <gadgets/layout.h>
#include <images/bevel.h>

#include <proto/unitexteditor.h>
#include <gadgets/unitexteditor.h>

#include <proto/utf8rastport.h>

#include "fs3eboopsimessage.h"
#include "fs3eboopsimainwindow.h"
#include "fs3eemojisearch.h"
#include "fs3ecustomemoji.h"
#include "friendsh3ep.h"
#include "network_fs3e/fs3enet_emojicat.h"

#define VISIBLE_LETTERS 10
#define SIDE_MARGIN     2

/* Start of the language names of locale.library, native or English. Only the
 * ASCII start, because of the accents. */
static const struct { const char *start; const char *code; } languages[] = {
    { "english", "en" },
    { "fran",    "fr" }, { "french",  "fr" },
    { "deutsch", "de" }, { "german",  "de" },
    { "espa",    "es" }, { "spanish", "es" },
    { "italian", "it" },
    { "pols",    "pl" }, { "polish",  "pl" },
};

static const char *LanguageCode(const char *language)
{
    unsigned int i;

    for (i = 0; i < sizeof(languages) / sizeof(languages[0]); i++)
        if (Strnicmp((STRPTR)language, (STRPTR)languages[i].start,
                     strlen(languages[i].start)) == 0)
            return languages[i].code;
    return NULL;
}

/* The program's own drawer first, like OpenCatalog() */
static EmojiNames *LoadLanguage(const char *code)
{
    static const char *const drawers[] = { "PROGDIR:locale/", "LOCALE:" };
    EmojiNames *names = NULL;
    char        path[64];
    int         i;

    for (i = 0; i < 2 && !names; i++) {
        sprintf(path, "%sEmojiNames/%s.emojidx", drawers[i], code);
        names = EmojiNames_Load(path);
    }
    return names;
}

/* First of the user's preferred languages that has an index, else English */
static void LoadMainNames(FS3EEmojiSearch *es)
{
    struct Locale *locale = LocaleBase ? OpenLocale(NULL) : NULL;
    const char    *code = NULL;

    if (locale) {
        int i;
        for (i = 0; i < 10 && locale->loc_PrefLanguages[i] && !es->names; i++) {
            code = LanguageCode((char *)locale->loc_PrefLanguages[i]);
            if (code) es->names = LoadLanguage(code);
        }
        CloseLocale(locale);
    }
    if (!es->names) {
        code = "en";
        es->names = LoadLanguage(code);
    }
    es->namesAreEnglish = (BOOL)(strcmp(code, "en") == 0);
}

/* Load what is needed and was not tried yet */
static void LoadNames(FS3EEmojiSearch *es)
{
    struct Process *process = (struct Process *)FindTask(NULL);
    APTR            oldWindowPtr = process->pr_WindowPtr;

    /* no "please insert volume" requester if LOCALE: doesn't exist */
    process->pr_WindowPtr = (APTR)-1;

    if (!es->namesTried) {
        es->namesTried = TRUE;
        LoadMainNames(es);
    }
    if (!es->namesAreEnglish && !es->englishTried) {
        es->englishTried = TRUE;
        es->englishNames = LoadLanguage("en");
    }

    process->pr_WindowPtr = oldWindowPtr;
}

/* a[0], b[0], a[1], b[1]... without the emojis already there. Returns how many
 * were written. */
static int MixMatches(const EmojiNameMatch *a, int aCount,
                      const EmojiNameMatch *b, int bCount,
                      EmojiNameMatch *out, int maxOut)
{
    int i, j, count = 0;

    for (i = 0; i < 2 * maxOut && count < maxOut; i++) {
        const EmojiNameMatch *from  = (i & 1) ? b : a;
        int                   fromCount = (i & 1) ? bCount : aCount;

        if (i / 2 >= fromCount) continue;
        from += i / 2;
        for (j = 0; j < count && strcmp(out[j].utf8, from->utf8) != 0; j++)
            ;
        if (j == count) out[count++] = *from;
    }
    return count;
}

/* Id of a match for the results gadget: the same emoji has another number in
 * each index, and the results may change before a click arrives. Not 0. */
static ULONG MatchId(const FS3EEmojiSearchMatch *match)
{
    const UBYTE *p = (const UBYTE *)match->text;
    ULONG        h = 2166136261UL;         /* FNV-1a */

    /* a shortcode isn't the emoji of the same text */
    if (match->urlHash) h = (h ^ ':') * 16777619UL;
    while (*p) h = (h ^ *p++) * 16777619UL;
    return h ? h : 1;
}

/* SetGadgetAttrs() if the window is open, else SetAttrs() */
static void SetGadget(Object *o, struct Window *window, ULONG tag, ULONG data)
{
    if (!o) return;
    if (window)
        SetGadgetAttrs((struct Gadget *)o, window, NULL, tag, data, TAG_END);
    else
        SetAttrs(o, tag, data, TAG_END);
}

static void ShowMatches(FS3EEmojiSearch *es, struct Window *window)
{
    FS3EEmojiResultList shown;
    int                 i;

    /* the gadget compares the whole structure */
    memset(&shown, 0, sizeof(shown));
    shown.count = es->matchCount;
    for (i = 0; i < es->matchCount; i++) {
        shown.emojis[i].id      = MatchId(&es->matches[i]);
        shown.emojis[i].urlHash = es->matches[i].urlHash;
        if (!es->matches[i].urlHash) {
            strncpy(shown.emojis[i].utf8, es->matches[i].text,
                    sizeof(shown.emojis[i].utf8) - 1);
        }
    }
    SetGadget(es->results, window, FS3EER_Emojis, (ULONG)&shown);
}

/* Unicode emojis named by word: es->names, mixed with English */
static int SearchNames(FS3EEmojiSearch *es, const char *word, int length,
                       EmojiNameMatch *out)
{
    int count;

    LoadNames(es);
    count = EmojiNames_Search(es->names, word, length, out,
                              FS3EEMOJISEARCH_MAX_MATCHES);
    if (es->englishNames) {
        EmojiNameMatch first[FS3EEMOJISEARCH_MAX_MATCHES];
        EmojiNameMatch english[FS3EEMOJISEARCH_MAX_MATCHES];
        int            englishCount;

        memcpy(first, out, sizeof(first));
        englishCount = EmojiNames_Search(es->englishNames, word, length,
                                         english, FS3EEMOJISEARCH_MAX_MATCHES);
        count = MixMatches(first, count, english, englishCount,
                           out, FS3EEMOJISEARCH_MAX_MATCHES);
    }
    return count;
}

/* Visible custom emojis of the server for word: exact shortcode first, then
 * those starting with word, then those containing it. Their images are
 * asked for, to be drawn by the results gadget when they come. Returns how
 * many were written; *exact is TRUE if out[0] is word itself. */
static int SearchServer(const char *word, ULONG length,
                        FS3EEmojiSearchMatch *out, BOOL *exact)
{
    const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
    UWORD idx[FS3EEMOJISEARCH_MAX_MATCHES + 1];
    ULONG lo, hi, n = 0, i;
    LONG  ex;
    int   count = 0;

    *exact = FALSE;
    if (!cat || !length) return 0;

    ex = FS3EEmojiCat_FindExact(cat, word, length);
    if (ex >= 0) idx[n++] = (UWORD)ex;
    FS3EEmojiCat_FindPrefix(cat, word, length, &lo, &hi);
    n += FS3EEmojiCat_Collect(cat, lo, hi, idx + n,
                              FS3EEMOJISEARCH_MAX_MATCHES + 1 - n, TRUE);
    if (n < FS3EEMOJISEARCH_MAX_MATCHES + 1)
        n += FS3EEmojiCat_CollectContains(cat, word, length, lo, hi, idx + n,
                                          FS3EEMOJISEARCH_MAX_MATCHES + 1 - n, TRUE);

    for (i = 0; i < n && count < FS3EEMOJISEARCH_MAX_MATCHES; i++) {
        const char *name = FS3EEmojiCat_Name(cat, idx[i]);
        ULONG       nameLen = strlen(name);
        char        url[512];

        /* the exact one is also found by the prefix */
        if (i > 0 && ex >= 0 && idx[i] == (UWORD)ex) continue;
        if (nameLen >= sizeof(out[0].text)) continue;
        out[count].urlHash = FS3EEmojiCat_Entry(cat, idx[i])->urlHash;
        if (!out[count].urlHash) out[count].urlHash = 1;
        strcpy(out[count].text, name);
        if (FS3ECustomEmoji_Find(out[count].urlHash, NULL) == 0 &&
            FS3EEmojiCat_GetUrl(cat, idx[i], url, sizeof(url)))
            FS3ECustomEmoji_Request(name, url, FALSE);
        if (i == 0 && ex >= 0) *exact = TRUE;
        count++;
    }
    return count;
}

/* Search es->text */
static void Search(FS3EEmojiSearch *es, struct Window *window)
{
    EmojiNameMatch       names[FS3EEMOJISEARCH_MAX_MATCHES];
    FS3EEmojiSearchMatch server[FS3EEMOJISEARCH_MAX_MATCHES];
    const char *p, *word = es->text;
    int  letters = 0, length, nameCount = 0, serverCount = 0, i;
    BOOL exact = FALSE;

    /* ":masto" or ":mastodon:" as written in a toot */
    while (*word == ':') word++;
    length = strlen(word);
    while (length > 0 && word[length - 1] == ':') length--;

    es->matchCount = 0;
    for (p = word; p < word + length; p++)
        if ((*p & 0xC0) != 0x80) letters++;

    if (letters >= EMOJINAMES_MIN_LETTERS) {
        char wordCopy[sizeof(es->text)];

        memcpy(wordCopy, word, length);
        wordCopy[length] = 0;
        nameCount   = SearchNames(es, wordCopy, length, names);
        serverCount = SearchServer(wordCopy, (ULONG)length, server, &exact);
    }

    /* the exact shortcode first, then one of each */
    i = 0;
    if (exact) es->matches[es->matchCount++] = server[i++];
    {
        int n = 0;
        while (es->matchCount < FS3EEMOJISEARCH_MAX_MATCHES &&
               (n < nameCount || i < serverCount)) {
            if (n < nameCount) {
                FS3EEmojiSearchMatch *m = &es->matches[es->matchCount++];
                m->urlHash = 0;
                strncpy(m->text, names[n].utf8, sizeof(m->text) - 1);
                m->text[sizeof(m->text) - 1] = 0;
                n++;
            }
            if (i < serverCount && es->matchCount < FS3EEMOJISEARCH_MAX_MATCHES)
                es->matches[es->matchCount++] = server[i++];
        }
    }
    ShowMatches(es, window);
}

/* Search again if the text has changed */
static void UpdateMatches(FS3EEmojiSearch *es, struct Window *window)
{
    const char *text = NULL;

    /* this is the buffer of the gadget: don't keep the pointer */
    SetAttrs(es->editor, UTED_LineTextToGet, 0, TAG_END);
    GetAttr(UTED_LineUTF8TextBuffer, es->editor, (ULONG *)&text);
    /* too long to be a word */
    if (!text || strlen(text) >= sizeof(es->text)) text = "";

    /* cursor moves send messages too */
    if (strcmp(text, es->text) == 0) return;
    strcpy(es->text, text);
    Search(es, window);
}

/* Insert a found emoji in target.
 * tone: 0 for the emoji alone, 1 to 5 for skin tone U+1F3FB to U+1F3FF */
static BOOL InsertMatch(FS3EEmojiSearch *es, int index, ULONG tone,
                        struct Window *window, Object *target)
{
    const FS3EEmojiSearchMatch *match;
    char buf[sizeof(match->text) + 8];

    if (index >= es->matchCount || !target) return FALSE;
    match = &es->matches[index];

    if (match->urlHash) {
        /* Always " :name: ", as the emoji box does: Mastodon ignores a
         * shortcode glued to a letter, a digit or another ':'. */
        const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
        LONG ei = cat ? FS3EEmojiCat_FindExact(cat, match->text,
                                               strlen(match->text)) : -1;
        char url[512];

        /* image too, if not there yet (and again if it failed before) */
        if (ei >= 0 && FS3EEmojiCat_GetUrl(cat, (ULONG)ei, url, sizeof(url)))
            FS3ECustomEmoji_Request(match->text, url, TRUE);
        sprintf(buf, " :%s: ", match->text);
    } else if (!tone || !FS3EEmojiResults_AddTone(buf, sizeof(buf),
                                                  match->text, tone)) {
        strcpy(buf, match->text);
    }
    SetGadget(target, window, UTED_InsertText, (ULONG)buf);
    return TRUE;
}

BOOL FS3EEmojiSearch_Create(FS3EEmojiSearch *es, struct URPDrawContext *dc,
                            ULONG editorId, ULONG resultsId)
{
    memset(es, 0, sizeof(*es));
    es->dc = dc;

    es->editor = (Object *)NewObject(UNITEXTEDITOR_GetClass(), NULL,
        GA_ID,                  editorId,
        ICA_TARGET,             (ULONG)TargetInstance,
        UTED_KeyMessageMode,    UKM_Internal,
        UTED_InternalRawKey_SendBack, TRUE,
        UTED_BevelStyle,        BVS_FIELD,
        UTED_URPDrawContext,    (ULONG)dc,
        UTED_TextPen,           1UL,
        UTED_BgPen,             0UL,
        /* No UTED_MaxDisplayLines: it caps the gadget's maximum height to
         * one line, and the field must get the height of the writing row
         * (the smiley button's). UTED_NoLineFeed keeps it single-line. */
        UTED_NoLineFeed,        TRUE,
        UTED_WordWrap,          FALSE,
        UTED_LeftMargin,        SIDE_MARGIN,
        UTED_TopMargin,         3,
        UTED_BottomMargin,      1,
        UTED_LineSpacing,       0,
        GA_TabCycle,            TRUE,
        TAG_END);
    if (!es->editor) return FALSE;

    if (FS3EEmojiResults_GetClass())
        es->results = (Object *)NewObject(FS3EEmojiResults_GetClass(), NULL,
            GA_ID,                 resultsId,
            ICA_TARGET,            (ULONG)TargetInstance,
            FS3EER_URPDrawContext, (ULONG)dc,
            TAG_END);
    if (!es->results) {
        DisposeObject(es->editor);
        es->editor = NULL;
        return FALSE;
    }
    return TRUE;
}

void FS3EEmojiSearch_Close(FS3EEmojiSearch *es)
{
    EmojiNames_Free(es->names);
    es->names = NULL;
    EmojiNames_Free(es->englishNames);
    es->englishNames = NULL;
    es->matchCount = 0;
}

void FS3EEmojiSearch_UpdateWidth(FS3EEmojiSearch *es, Object *layout)
{
    struct URPTextMetric m;
    LONG lineH = 0, width;

    if (!es->editor || !layout) return;

    if (es->dc) {
        URPDC_GetFontLineMetrics(es->dc, &m);
        lineH = m.height;
    }
    if (lineH <= 0)
        lineH = (CurrentMainScreen && CurrentMainScreen->RastPort.Font)
              ? CurrentMainScreen->RastPort.Font->tf_YSize + 2 : 14;

    /* a letter is about half a line high, even in a monospace font */
    width = (VISIBLE_LETTERS * lineH) / 2 + 2 * SIDE_MARGIN + 8;

    SetAttrs(layout,
        LAYOUT_ModifyChild, (ULONG)es->editor,
            CHILD_WeightedWidth, 0,
            CHILD_MinWidth, width,
            CHILD_MaxWidth, width,
        TAG_END);
}

void FS3EEmojiSearch_Clear(FS3EEmojiSearch *es, struct Window *window)
{
    if (!es->editor) return;
    SetGadget(es->editor, window, UTED_Text, (ULONG)"");
    es->text[0] = 0;
    es->matchCount = 0;
    ShowMatches(es, window);
}

BOOL FS3EEmojiSearch_HandleEditorMessages(FS3EEmojiSearch *es, struct TagItem *msg,
                                          struct Window *window, Object *target)
{
    if (!es->editor) return FALSE;

    /* Typed keys and clicks are applied by the editor when it is drawn */
    if (window)
        RefreshGList((struct Gadget *)es->editor, window, NULL, 1);

    UpdateMatches(es, window);
    /* nothing found: keep the text, to let the user correct it */
    if (FindTagItem(UTEDN_EnterPressed, msg) && es->matchCount > 0 &&
        InsertMatch(es, 0, 0, window, target)) {
        FS3EEmojiSearch_Clear(es, window);
        return TRUE;
    }
    return FALSE;
}

BOOL FS3EEmojiSearch_HandleResultsMessages(FS3EEmojiSearch *es, struct TagItem *msg,
                                           struct Window *window, Object *target)
{
    struct TagItem *ptag;
    int             i;

    ptag = FindTagItem(FS3EERN_Pressed, msg);
    if (ptag) SetGadget(es->results, window, FS3EER_Pressed, ptag->ti_Data);

    ptag = FindTagItem(FS3EERN_Clicked, msg);
    if (!ptag) return FALSE;
    /* an id and not an index: the results may have changed since the
     * click. If it's not there anymore, nothing is inserted. */
    for (i = 0; i < es->matchCount; i++) {
        if (MatchId(&es->matches[i]) == ptag->ti_Data)
            /* the search stays, to let the user click others */
            return InsertMatch(es, i, GetTagData(FS3EERN_Tone, 0, msg),
                               window, target);
    }
    return FALSE;
}

void FS3EEmojiSearch_ImageArrived(FS3EEmojiSearch *es, struct Window *window,
                                  ULONG urlHash)
{
    SetGadget(es->results, window, FS3EER_RedrawHash, urlHash);
}

void FS3EEmojiSearch_CatalogChanged(FS3EEmojiSearch *es, struct Window *window)
{
    /* the shortcodes found may not be there anymore, or new ones may be */
    if (es->editor && es->text[0]) Search(es, window);
}

void FS3EEmojiSearch_FlushPendingRender(FS3EEmojiSearch *es, struct Window *window)
{
    FS3EEmojiResults_FlushPendingRender(es->results, window);
}
