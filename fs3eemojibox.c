/*
 * fs3eemojibox.c - Emoji-table popup window for FriendSh3ep.
 * See fs3eemojibox.h for what changed vs. EmojiGear/emojibox.c, the
 * source this was forked from (own copy, not shared).
 *
 * The popup shows one emoji set at a time as a 4x10 grid, picked via a
 * chooser gadget in the top bar. Clicking a cell reports its index
 * through the private grid gadget's FSEB_ClickedIdx attribute;
 * FS3EEmojiBoxWindow_GetClickedUTF8() resolves that back to the actual
 * UTF-8 emoji string for the caller (friendsh3ep.c) to insert wherever
 * it likes.
 */

#include <string.h>
#include <stdio.h>

#include <exec/memory.h>
#include <exec/lists.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/alib.h>
#include <proto/utility.h>

#include <proto/layout.h>
#include <gadgets/layout.h>
#include <proto/button.h>
#include <gadgets/button.h>
#include <proto/chooser.h>
#include <gadgets/chooser.h>
#include <proto/window.h>
#include <classes/window.h>
#include <proto/label.h>
#include <images/label.h>
#include <proto/string.h>
#include <gadgets/string.h>
#include <proto/unibutton.h>
#include <gadgets/unibutton.h>
#include <proto/scroller.h>
#include <gadgets/scroller.h>
#include <images/bevel.h>

#include <devices/inputevent.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <intuition/screens.h>

#include <libraries/utf8rastport.h>
#include <proto/utf8rastport.h>

#include <gadgets/unitexteditor.h>

#include "compilers.h"
#include "bdbprintf.h"
#include "fs3eemojibox.h"
#include "fs3eboopsimainwindow.h"
#include "fs3eboopsimessage.h"
#include "fs3egadgetid.h"

#include "friendsh3ep.h"
#include "fs3ecustomemoji.h"
#include "network_fs3e/fs3enet_emojicat.h"
#include "fs3elocale.h"

/* Raw key codes for F1-F10 */
#define EMOJIBOX_RAWKEY_F1   0x50
#define EMOJIBOX_RAWKEY_F8   0x57
#define EMOJIBOX_RAWKEY_F9   0x58
#define EMOJIBOX_RAWKEY_F10  0x59

extern struct Library *ChooserBase;
extern struct Library *ScrollerBase;

/* Main task pointer (friendsh3ep.c) -- used by the process guard in
 * FSEBGrid_OnRender, same reasoning as TootTimeline's render code: Intuition
 * can call GM_RENDER from a task other than the one that owns the
 * URPDrawContext, and utf8rastport is not safe to call from there. */
extern struct Task *myTask;

/* =========================================================================
 * Emoji set tables  (40 entries each, row-major: idx = row*10 + col)
 * Ported verbatim from EmojiGear/emojibox.c.
 * =========================================================================
 */

static const char *popularEmojiTable[40] = {
    "\xF0\x9F\x98\x80", "\xF0\x9F\x98\x8A", "\xF0\x9F\x98\x8D", "\xF0\x9F\xA4\x94",
    "\xF0\x9F\x98\x8E", "\xF0\x9F\xA5\xB3", "\xF0\x9F\x98\x8B", "\xF0\x9F\x98\x8F",
    "\xF0\x9F\x98\x82", "\xF0\x9F\x98\xAA",
    "\xF0\x9F\xA4\xA9", "\xF0\x9F\x98\x85", "\xF0\x9F\x98\xB1", "\xE2\x9D\xA4",
    "\xF0\x9F\x91\x8D", "\xF0\x9F\x99\x8F", "\xF0\x9F\x91\x80", "\xF0\x9F\x9A\x80",
    "\xF0\x9F\x8E\x89", "\xF0\x9F\x92\x83",
    "\xF0\x9F\x8D\x95", "\xF0\x9F\xA5\x82", "\xF0\x9F\x92\xAA", "\xE2\x98\x95",
    "\xF0\x9F\x93\xB1", "\xF0\x9F\x92\xBB", "\xF0\x9F\x92\xBE", "\xF0\x9F\xA4\x96",
    "\xF0\x9F\xA6\x84", "\xF0\x9F\x8C\x88",
    "\xF0\x9F\x8C\xB8", "\xF0\x9F\x92\xA9", "\xF0\x9F\x8E\xB8", "\xF0\x9F\x92\x8E",
    "\xF0\x9F\x8C\x99", "\xE2\xAD\x90", "\xF0\x9F\x8E\xB5", "\xF0\x9F\x8C\x8D",
    "\xF0\x9F\x95\x99", "\xF0\x9F\x92\xA1",
};

static const char *urbanEmojiTable[40] = {
    "\xF0\x9F\x9A\x97", "\xF0\x9F\x9A\x95", "\xF0\x9F\x9A\x8C", "\xF0\x9F\x9A\x8E",
    "\xF0\x9F\x8F\x8E", "\xF0\x9F\x9A\x93", "\xF0\x9F\x9A\x91", "\xF0\x9F\x9A\x92",
    "\xF0\x9F\x9A\x90", "\xF0\x9F\x9A\x9A",
    "\xF0\x9F\x9A\x82", "\xE2\x9C\x88", "\xF0\x9F\x9A\x81", "\xF0\x9F\x9B\xB8",
    "\xF0\x9F\x9A\xB2", "\xF0\x9F\x9B\xB4", "\xF0\x9F\x9B\xB5", "\xF0\x9F\x8F\x8D",
    "\xF0\x9F\x9A\x80", "\xF0\x9F\x9B\xBB",
    "\xF0\x9F\x8F\x99", "\xF0\x9F\x8F\xA2", "\xF0\x9F\x8F\xAC", "\xF0\x9F\x8F\xA6",
    "\xF0\x9F\x8F\xA8", "\xF0\x9F\x8F\xA9", "\xF0\x9F\x8F\xAA", "\xF0\x9F\x8F\xAB",
    "\xF0\x9F\x8F\x9B", "\xF0\x9F\x95\x8C",
    "\xF0\x9F\x91\xB7", "\xF0\x9F\x91\xAE", "\xF0\x9F\x92\xBC", "\xF0\x9F\x94\xA7",
    "\xF0\x9F\x94\xA8", "\xF0\x9F\x8F\x97", "\xF0\x9F\x9A\xA7", "\xF0\x9F\x97\xBA",
    "\xF0\x9F\x93\xAB", "\xF0\x9F\x9A\x89",
};

static const char *natureEmojiTable[40] = {
    "\xF0\x9F\x8C\xB8", "\xF0\x9F\x8C\xBA", "\xF0\x9F\x8C\xBB", "\xF0\x9F\x8C\xB9",
    "\xF0\x9F\x8C\xB7", "\xF0\x9F\x8C\xBC", "\xF0\x9F\x8C\xBF", "\xF0\x9F\x8D\x80",
    "\xF0\x9F\x8C\xB1", "\xF0\x9F\x8C\xBE",
    "\xF0\x9F\x8D\x84", "\xF0\x9F\x8C\xB5", "\xF0\x9F\x8C\xB4", "\xF0\x9F\x8C\xB2",
    "\xF0\x9F\x8C\xB3", "\xF0\x9F\x8E\x8D", "\xF0\x9F\x8D\x81", "\xF0\x9F\x8D\x8C",
    "\xF0\x9F\xA5\x95", "\xF0\x9F\xA5\xA6",
    "\xF0\x9F\x8C\xBD", "\xF0\x9F\x8D\x85", "\xF0\x9F\xA5\x91", "\xF0\x9F\x8D\x86",
    "\xF0\x9F\xA5\x94", "\xF0\x9F\xA7\x85", "\xF0\x9F\xA7\x84", "\xF0\x9F\x8C\xB6",
    "\xE2\x9B\xB0", "\xF0\x9F\x8F\x94",
    "\xF0\x9F\x97\xBB", "\xF0\x9F\x8C\x8B", "\xF0\x9F\x8F\x9D", "\xF0\x9F\x8F\x9C",
    "\xF0\x9F\x8C\x8A", "\xE2\x98\x80", "\xF0\x9F\x8C\x9E", "\xF0\x9F\x8C\x85",
    "\xF0\x9F\x8C\x84", "\xF0\x9F\x8C\x8C",
};

static const char *symbolsEmojiTable[40] = {
    "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5",
    "\xE2\x82\xA3", "\xE2\x82\xA4", "\xE2\x82\xA6", "\xE2\x82\xA9",
    "\xE2\x82\xAA", "\xE2\x82\xAB",
    "\xE2\x86\x92", "\xE2\x86\x90", "\xE2\x86\x91", "\xE2\x86\x93",
    "\xE2\x86\x94", "\xE2\x86\x95", "\xE2\x87\x92", "\xE2\x87\x90",
    "\xE2\x87\x91", "\xE2\x87\x93",
    "\xE2\x9C\x93", "\xE2\x9C\x97", "\xE2\x98\x85", "\xE2\x98\x86",
    "\xE2\x99\xA5", "\xE2\x99\xA6", "\xE2\x99\xA0", "\xE2\x99\xA3",
    "\xC2\xA9", "\xC2\xAE",
    "\xE2\x84\xA2", "\xC2\xB0", "\xC2\xA7", "\xC2\xB6",
    "\xE2\x80\xA0", "\xE2\x80\xA1", "\xE2\x80\xA2", "\xE2\x80\xA6",
    "\xE2\x88\x9E", "\xE2\x89\xA0",
};

static const char *sportsEmojiTable[40] = {
    "\xE2\x9A\xBD", "\xF0\x9F\x8F\x80", "\xF0\x9F\x8F\x88", "\xE2\x9A\xBE",
    "\xF0\x9F\x8E\xBE", "\xF0\x9F\x8F\x90", "\xF0\x9F\x8F\x89", "\xF0\x9F\x8E\xB1",
    "\xF0\x9F\x8F\x93", "\xF0\x9F\x8F\xB8",
    "\xF0\x9F\xA5\x8A", "\xF0\x9F\xA5\x8B", "\xF0\x9F\xA4\xBC", "\xF0\x9F\xA4\xB8",
    "\xF0\x9F\x8F\x8A", "\xF0\x9F\x9A\xB4", "\xF0\x9F\x8F\x83", "\xF0\x9F\xA7\x97",
    "\xF0\x9F\xA4\xBA", "\xE2\x9B\xB7",
    "\xF0\x9F\x8F\x86", "\xF0\x9F\xA5\x87", "\xF0\x9F\xA5\x88", "\xF0\x9F\xA5\x89",
    "\xF0\x9F\x8F\x85", "\xF0\x9F\x8E\xAF", "\xF0\x9F\x8E\xB3", "\xF0\x9F\x8F\x8B",
    "\xF0\x9F\xA4\xBE", "\xF0\x9F\x8F\x84",
    "\xF0\x9F\xA7\x98", "\xF0\x9F\x8F\x82", "\xF0\x9F\xA4\xBF", "\xF0\x9F\x8E\xBF",
    "\xE2\x9B\xB8", "\xF0\x9F\x8F\x8C", "\xF0\x9F\x8F\xB9", "\xF0\x9F\xA5\x85",
    "\xF0\x9F\x8F\x91", "\xF0\x9F\x8F\x92",
};

static const char *katakanaTable[40] = {
    "\xE3\x82\xA2", "\xE3\x82\xA4", "\xE3\x82\xA6", "\xE3\x82\xA8",
    "\xE3\x82\xAA", "\xE3\x82\xAB", "\xE3\x82\xAD", "\xE3\x82\xAF",
    "\xE3\x82\xB1", "\xE3\x82\xB3",
    "\xE3\x82\xB5", "\xE3\x82\xB7", "\xE3\x82\xB9", "\xE3\x82\xBB",
    "\xE3\x82\xBD", "\xE3\x82\xBF", "\xE3\x83\x81", "\xE3\x83\x84",
    "\xE3\x83\x86", "\xE3\x83\x88",
    "\xE3\x83\x8A", "\xE3\x83\x8B", "\xE3\x83\x8C", "\xE3\x83\x8D",
    "\xE3\x83\x8E", "\xE3\x83\x8F", "\xE3\x83\x92", "\xE3\x83\x95",
    "\xE3\x83\x98", "\xE3\x83\x9B",
    "\xE3\x83\x9E", "\xE3\x83\x9F", "\xE3\x83\xA0", "\xE3\x83\xA1",
    "\xE3\x83\xA2", "\xE3\x83\xA4", "\xE3\x83\xA6", "\xE3\x83\xA8",
    "\xE3\x83\xA9", "\xE3\x83\xAA",
};

static const char *cookingEmojiTable[40] = {
    "\xF0\x9F\x8D\xB3", "\xF0\x9F\xA5\x98", "\xF0\x9F\xAB\x95", "\xF0\x9F\x8D\xB2",
    "\xF0\x9F\xA5\x97", "\xF0\x9F\xAB\x99", "\xF0\x9F\xA7\x82", "\xF0\x9F\xA7\x88",
    "\xF0\x9F\xAB\x92", "\xF0\x9F\x8D\xB1",
    "\xF0\x9F\xA5\xA9", "\xF0\x9F\x8D\x97", "\xF0\x9F\x8D\x96", "\xF0\x9F\xA5\x9A",
    "\xF0\x9F\xA7\x80", "\xF0\x9F\x8D\xA3", "\xF0\x9F\x8D\xA4", "\xF0\x9F\xA6\x90",
    "\xF0\x9F\xA6\x91", "\xF0\x9F\xA5\x93",
    "\xF0\x9F\x8D\x9E", "\xF0\x9F\xA5\x90", "\xF0\x9F\xA5\x96", "\xF0\x9F\xA7\x81",
    "\xF0\x9F\x8E\x82", "\xF0\x9F\x8D\xB0", "\xF0\x9F\x8D\xA9", "\xF0\x9F\x8D\xAA",
    "\xF0\x9F\x8D\xAB", "\xF0\x9F\x8D\xAD",
    "\xF0\x9F\x8D\x87", "\xF0\x9F\x8D\x93", "\xF0\x9F\x8D\x8E", "\xF0\x9F\x8D\x8A",
    "\xF0\x9F\x8D\x8B", "\xE2\x98\x95", "\xF0\x9F\x8D\xB5", "\xF0\x9F\xA7\x83",
    "\xF0\x9F\x8D\xBA", "\xF0\x9F\x8D\xB7",
};

static const char *cultureEmojiTable[40] = {
    "\xF0\x9F\x8E\xAD", "\xF0\x9F\x8E\xAC", "\xF0\x9F\x8E\xA4", "\xF0\x9F\x8E\xA7",
    "\xF0\x9F\x8E\xB9", "\xF0\x9F\x8E\xB8", "\xF0\x9F\x8E\xBA", "\xF0\x9F\xA5\x81",
    "\xF0\x9F\x8E\xBB", "\xF0\x9F\xAA\x95",
    "\xF0\x9F\x8E\xA8", "\xF0\x9F\x96\x8C", "\xF0\x9F\x93\x9A", "\xF0\x9F\x93\x96",
    "\xF0\x9F\x97\xBF", "\xF0\x9F\x8F\xBA", "\xF0\x9F\x96\xBC", "\xF0\x9F\x8E\xAA",
    "\xF0\x9F\x8E\xA1", "\xF0\x9F\x8E\xA2",
    "\xF0\x9F\x8F\xB0", "\xF0\x9F\x97\xBC", "\xF0\x9F\x97\xBD", "\xE2\x9B\xA9",
    "\xF0\x9F\x95\x8D", "\xF0\x9F\x8F\xAF", "\xF0\x9F\x8C\x89", "\xF0\x9F\x8E\x87",
    "\xF0\x9F\x8E\x86", "\xF0\x9F\x8E\x91",
    "\xE2\x99\x9F", "\xF0\x9F\x8E\xB2", "\xF0\x9F\x83\x8F", "\xF0\x9F\xA7\xA9",
    "\xF0\x9F\x8E\xB0", "\xF0\x9F\x8E\x8A", "\xF0\x9F\x8E\x89", "\xF0\x9F\x8E\x83",
    "\xF0\x9F\x8E\x84", "\xF0\x9F\xA7\xA7",
};

static const char *yearEventsTable[40] = {
    "\xF0\x9F\x8E\x84", "\xF0\x9F\x8E\x85", "\xF0\x9F\xA4\xB6", "\xF0\x9F\x8E\x81",
    "\xE2\x9B\x84", "\xE2\x9D\x84", "\xF0\x9F\x8C\x9F", "\xF0\x9F\x95\xAF",
    "\xF0\x9F\xA7\xA6", "\xF0\x9F\x94\x94",
    "\xF0\x9F\x8E\x86", "\xF0\x9F\x8E\x8A", "\xF0\x9F\x8E\x89", "\xF0\x9F\xA5\x82",
    "\xF0\x9F\x8D\xBE", "\xE2\x9D\xA4", "\xF0\x9F\x92\x9D", "\xF0\x9F\x92\x8C",
    "\xF0\x9F\x8C\xB9", "\xF0\x9F\x92\x98",
    "\xF0\x9F\x90\xA3", "\xF0\x9F\x90\xB0", "\xF0\x9F\xA5\x9A", "\xF0\x9F\x8C\xB7",
    "\xF0\x9F\x8C\xB8", "\xE2\x98\x98", "\xF0\x9F\x94\xA5", "\xF0\x9F\xA6\x8B",
    "\xF0\x9F\x90\x9D", "\xF0\x9F\x8C\xBA",
    "\xF0\x9F\x8E\x83", "\xF0\x9F\x91\xBB", "\xF0\x9F\xA6\x87", "\xF0\x9F\x95\xB7",
    "\xF0\x9F\x8D\x82", "\xF0\x9F\x8D\x81", "\xF0\x9F\xA6\x83", "\xF0\x9F\xAA\x94",
    "\xF0\x9F\x95\x8E", "\xF0\x9F\x8E\x91",
};

static const char *businessEmojiTable[40] = {
    "\xF0\x9F\x92\xBB", "\xF0\x9F\x96\xA5", "\xF0\x9F\x96\xA8", "\xE2\x8C\xA8",
    "\xF0\x9F\x96\xB1", "\xF0\x9F\x92\xBE", "\xF0\x9F\x92\xBF", "\xF0\x9F\x93\xB1",
    "\xF0\x9F\x96\xB2", "\xF0\x9F\x93\xA1",
    "\xF0\x9F\x8C\x90", "\xF0\x9F\x93\xB6", "\xF0\x9F\x94\x92", "\xF0\x9F\x94\x93",
    "\xF0\x9F\x94\x91", "\xE2\x9A\x99", "\xF0\x9F\x9B\xA0", "\xF0\x9F\xA4\x96",
    "\xF0\x9F\xA7\xA0", "\xF0\x9F\x92\xA1",
    "\xF0\x9F\x93\x8A", "\xF0\x9F\x93\x88", "\xF0\x9F\x93\x89", "\xF0\x9F\x92\xB0",
    "\xF0\x9F\x92\xB3", "\xF0\x9F\x92\xB5", "\xF0\x9F\x93\x8B", "\xF0\x9F\x93\x81",
    "\xF0\x9F\x97\x82", "\xF0\x9F\x8F\xA6",
    "\xF0\x9F\x91\x94", "\xF0\x9F\x92\xBC", "\xF0\x9F\x93\xA7", "\xF0\x9F\x93\xA8",
    "\xF0\x9F\x93\x85", "\xE2\x9C\x8F", "\xF0\x9F\x93\x9D", "\xF0\x9F\x96\x8A",
    "\xF0\x9F\x97\x92", "\xF0\x9F\x93\x8C",
};

static const char *animalsEmojiTable[40] = {
    "\xF0\x9F\x90\xB6", "\xF0\x9F\x90\xB1", "\xF0\x9F\x90\xAD", "\xF0\x9F\x90\xB0",
    "\xF0\x9F\x90\x91", "\xF0\x9F\xA6\x8A", "\xF0\x9F\x90\xBB", "\xF0\x9F\x90\xBC",
    "\xF0\x9F\x90\xA8", "\xF0\x9F\x90\xAF", "\xF0\x9F\xA6\x81",
    "\xF0\x9F\x90\xAE", "\xF0\x9F\x90\xB7", "\xF0\x9F\x90\xB8", "\xF0\x9F\x90\xB5",
    "\xF0\x9F\x99\x88", "\xF0\x9F\x90\x94", "\xF0\x9F\x90\xA7", "\xF0\x9F\x90\xA6",
    "\xF0\x9F\xA6\x86", "\xF0\x9F\xA6\x85",
    "\xF0\x9F\x90\xAC", "\xF0\x9F\x90\xB3", "\xF0\x9F\xA6\x88", "\xF0\x9F\x90\xA0",
    "\xF0\x9F\x90\x99", "\xF0\x9F\xA6\x80", "\xF0\x9F\xA6\x8B", "\xF0\x9F\x90\x9D",
    "\xF0\x9F\x90\x9B",
    "\xF0\x9F\x90\x8A", "\xF0\x9F\x90\xA2", "\xF0\x9F\xA6\x8E", "\xF0\x9F\x90\x8D",
    "\xF0\x9F\xA6\x93", "\xF0\x9F\xA6\x92", "\xF0\x9F\x90\x98", "\xF0\x9F\xA6\x8F",
    "\xF0\x9F\xA6\x94", "\xF0\x9F\xA6\x98",
};

static const char *diacriticsTable[40] = {
    "\xC2\xB7",
    "\xE2\x80\xA2", /*bullet */
    "\xE2\x97\x8F", /* bigger dot */

    "\xC3\xA6", "\xC5\x93", "\xC3\x86",
    "\xC5\x92", "\xC3\xBF",
     //"\xC5\xB8",
     "\xC2\xAB",
    "\xC2\xBB",
    //"\xE2\x80\x99",
    "\xC3\x89", "\xC3\x88", "\xC3\x8A", "\xC3\x8B",
    "\xC3\x80", "\xC3\x82", "\xC3\x8E", "\xC3\x8F",
    "\xC3\x94", "\xC3\x9B",
    "\xC3\x99", "\xC3\x87", "\xC3\xA4", "\xC3\xB6",
    "\xC3\xBC", "\xC3\x9F", "\xC3\x84", "\xC3\x96",
    "\xC3\x9C", "\xC3\xA5",
    "\xC3\x85", "\xC3\xB8", "\xC3\x98", "\xC3\xB1",
    "\xC3\x91", "\xC5\xA1", "\xC5\xBE", "\xC4\x8D",
    "\xEF\xAC\x81", "\xEF\xAC\x82",
};

typedef struct {
    ULONG        nameId; /* MSG_EMOJISET_* */
    const char **emojis; /* points to a [40] array */
} FSEBSetDesc;

static const FSEBSetDesc emojiSets[FS3EEMOJIBOX_NUM_SETS] = {
    { MSG_EMOJISET_POPULAR,      popularEmojiTable  },
    { MSG_EMOJISET_URBAN,        urbanEmojiTable    },
    { MSG_EMOJISET_NATURE,       natureEmojiTable   },
    { MSG_EMOJISET_SYMBOLS,      symbolsEmojiTable  },
    { MSG_EMOJISET_SPORTS,       sportsEmojiTable   },
    { MSG_EMOJISET_KATAKANA,     katakanaTable      },
    { MSG_EMOJISET_COOKING,      cookingEmojiTable  },
    { MSG_EMOJISET_CULTURE,      cultureEmojiTable  },
    { MSG_EMOJISET_YEAREVENTS,   yearEventsTable    },
    { MSG_EMOJISET_BUSINESS,     businessEmojiTable },
    { MSG_EMOJISET_ANIMALS,      animalsEmojiTable  },
    { MSG_EMOJISET_DIACRITICS,   diacriticsTable    },
};

/* =========================================================================
 * Private emoji-grid BOOPSI gadget
 *
 * Renders the 10x4 table (headers + 40 emoji cells) and reports which
 * cell was clicked via FSEB_ClickedIdx so the window handler can resolve
 * and hand off the emoji -- see FS3EEmojiBoxWindow_GetClickedUTF8.
 * =========================================================================
 */

#define FSEB_HDR_COL_MIN   72
#define FSEB_HDR_ROW_MIN   14
#define FSEB_CELL_MIN_W    22
#define FSEB_CELL_MIN_H    24
#define FSEB_MIN_GAD_W  (FSEB_HDR_COL_MIN + 10 * FSEB_CELL_MIN_W)
#define FSEB_MIN_GAD_H  (FSEB_HDR_ROW_MIN +  4 * FSEB_CELL_MIN_H)
#define FSEBW_EXTRA_H    60      /* top bar + chrome + spacing */
#define FSEBW_SRV_MIN_H  100     /* server emoji bar + 2-row table + group frame */
#define FSEBW_OPEN_W     480
#define FSEBW_OPEN_H     420
#define FSEBW_MIN_W  (FSEB_MIN_GAD_W + 8)
#define FSEBW_MIN_H  (FSEB_MIN_GAD_H + FSEBW_EXTRA_H + FSEBW_SRV_MIN_H)

/* Private tag base */
#define FSEB_Dummy      (TAG_USER | 0x7480)
#define FSEB_EmojiSet   (FSEB_Dummy + 1)  /* [IS] const char *[40] */
#define FSEB_ClickedIdx (FSEB_Dummy + 2)  /* [G]  last clicked idx (0-39), -1 = none */

typedef struct {
    const char           **emojis;     /* pointer to 40-entry set */
    struct URPDrawContext *dc;         /* emoji rendering context (borrowed) */
    int                    clickedIdx; /* -1 = none */
    /* Layout metrics filled in GM_RENDER */
    WORD  headerColW;
    WORD  headerRowH;
    WORD  cellW;
    WORD  cellH;
    WORD  fontHeight;
    WORD  fontAscent;
    struct Screen *screen;
    UWORD pens[12]; /* cached copy of dri_Pens, indexed by standard pen constants */
} FSEBGridInst;

#define FSEBPEN_BG     BACKGROUNDPEN
#define FSEBPEN_FILL   FILLPEN
#define FSEBPEN_SHINE  SHINEPEN
#define FSEBPEN_SHADOW SHADOWPEN
#define FSEBPEN_TEXT   TEXTPEN

#define FSEB_INST(cl,o) ((FSEBGridInst *)INST_DATA((cl),(o)))
#define FSEB_G(o)       ((struct Gadget *)(o))

/* Set when GM_RENDER is called from the wrong process context.
 * Cleared by FS3EEmojiBoxWindow_FlushPendingRender() from the main task. */
static volatile BOOL s_pendingGridRender = FALSE;

/* Purely visual grid coordinates -- unlike EmojiGear's original, there is
 * no F-key shortcut feature behind these labels (see fs3eemojibox.h), so
 * they're plain column/row numbers rather than "F1".."F10"/"Shift"/"Ctrl"
 * captions that would wrongly imply a keyboard shortcut exists. */
static const char *colLabels[10] = {
    "1","2","3","4","5","6","7","8","9","10"
};
static const char *rowLabels[4] = {
    "-", "Shift", "Ctrl", "Sh+Ctrl"
};

/* -------------------------------------------------------------------------
 * GM_RENDER
 * -------------------------------------------------------------------------*/
static ULONG FSEBGrid_OnRender(Class *cl, Object *o, struct gpRender *msg)
{
    FSEBGridInst *inst = FSEB_INST(cl, o);
    struct RastPort *rp  = msg->gpr_RPort;
    struct Gadget   *g   = FSEB_G(o);
    struct Screen   *scr = msg->gpr_GInfo ? msg->gpr_GInfo->gi_Screen : NULL;
    struct DrawInfo *dri = msg->gpr_GInfo ? msg->gpr_GInfo->gi_DrInfo : NULL;
    WORD gx = g->LeftEdge, gy = g->TopEdge;
    WORD gw = g->Width,    gh = g->Height;
    WORD col, row;
    WORD fontH, baseLine;

    /* utf8rastport must run in the correct process context. If Intuition
     * calls us from a different task, defer and wake the main task. */
    if (FindTask(NULL) != myTask) {
        s_pendingGridRender = TRUE;
        if (myTask) Signal(myTask, SIGBREAKF_CTRL_F);
        return 0;
    }

    if (!rp || gw <= 0 || gh <= 0) return 0;

    if (dri) {
        inst->pens[FSEBPEN_BG]     = dri->dri_Pens[BACKGROUNDPEN];
        inst->pens[FSEBPEN_FILL]   = dri->dri_Pens[FILLPEN];
        inst->pens[FSEBPEN_SHINE]  = dri->dri_Pens[SHINEPEN];
        inst->pens[FSEBPEN_SHADOW] = dri->dri_Pens[SHADOWPEN];
        inst->pens[FSEBPEN_TEXT]   = dri->dri_Pens[TEXTPEN];
    }

    if (scr && inst->dc && scr != inst->screen) {
        struct URPTextMetric m;
        inst->screen = scr;

        URPDC_SetDrawScreen(inst->dc, scr);

        URPDC_GetFontLineMetrics(inst->dc, &m);
        if (m.height <= 0)
            URPDC_TextSizeUTF8(inst->dc, "Agpqj", -1, &m);

        inst->fontHeight = m.height > 0 ? m.height : 14;
        inst->fontAscent = m.baseY  > 0 ? m.baseY  : inst->fontHeight;
    }

    fontH    = rp->Font ? (WORD)rp->Font->tf_YSize    : 8;
    baseLine = rp->Font ? (WORD)rp->Font->tf_Baseline : 6;

    inst->headerRowH = fontH + 6;
    {
        WORD maxLblW = 0, ri;
        for (ri = 0; ri < 4; ri++) {
            WORD tw = (WORD)TextLength(rp, rowLabels[ri],
                                       (ULONG)strlen(rowLabels[ri]));
            if (tw > maxLblW) maxLblW = tw;
        }
        inst->headerColW = maxLblW + 14;
        if (inst->headerColW < FSEB_HDR_COL_MIN)
            inst->headerColW = FSEB_HDR_COL_MIN;
    }
    {
        WORD cw = gw - inst->headerColW;
        WORD ch = gh - inst->headerRowH;
        inst->cellW = (cw > 0) ? cw / 10 : 0;
        inst->cellH = (ch > 0) ? ch / 4  : 0;
    }

    SetAPen(rp, inst->pens[FSEBPEN_BG]);
    SetDrMd(rp, JAM1);
    RectFill(rp, (LONG)gx, (LONG)gy,
             (LONG)(gx + gw - 1), (LONG)(gy + gh - 1));

    if (inst->cellW <= 0 || inst->cellH <= 0) return 0;

    /* ---- Header row: F1..F10 column labels ---- */
    for (col = 0; col < 10; col++) {
        WORD cx   = gx + inst->headerColW + col * inst->cellW;
        WORD cw   = inst->cellW;
        WORD ch   = inst->headerRowH;
        const char *lbl = colLabels[col];
        WORD tw, tx, ty;

        SetAPen(rp, inst->pens[FSEBPEN_SHINE]);
        SetDrMd(rp, JAM1);
        RectFill(rp, (LONG)cx, (LONG)gy,
                 (LONG)(cx + cw - 1), (LONG)(gy + ch - 1));

        tw = (WORD)TextLength(rp, lbl, (ULONG)strlen(lbl));
        tx = cx + (cw - tw) / 2;
        ty = gy + (ch - fontH) / 2 + baseLine;
        SetAPen(rp, inst->pens[FSEBPEN_SHADOW]);
        SetBPen(rp, inst->pens[FSEBPEN_SHINE]);
        SetDrMd(rp, JAM2);
        Move(rp, (LONG)tx, (LONG)ty);
        Text(rp, lbl, (ULONG)strlen(lbl));
    }

    /* ---- Header column: row modifier labels ---- */
    for (row = 0; row < 4; row++) {
        WORD rx   = gx;
        WORD ry   = gy + inst->headerRowH + row * inst->cellH;
        WORD rw   = inst->headerColW;
        WORD rh   = inst->cellH;
        const char *lbl = rowLabels[row];
        WORD tw, tx, ty;

        SetAPen(rp, inst->pens[FSEBPEN_SHINE]);
        SetDrMd(rp, JAM1);
        RectFill(rp, (LONG)rx, (LONG)ry,
                 (LONG)(rx + rw - 1), (LONG)(ry + rh - 1));

        tw = (WORD)TextLength(rp, lbl, (ULONG)strlen(lbl));
        tx = rx + (rw - tw) / 2;
        ty = ry + (rh - fontH) / 2 + baseLine;
        SetAPen(rp, inst->pens[FSEBPEN_SHADOW]);
        SetBPen(rp, inst->pens[FSEBPEN_SHINE]);
        SetDrMd(rp, JAM2);
        Move(rp, (LONG)tx, (LONG)ty);
        Text(rp, lbl, (ULONG)strlen(lbl));
    }

    /* ---- Corner cell (top-left) ---- */
    SetAPen(rp, inst->pens[FSEBPEN_SHINE]);
    SetDrMd(rp, JAM1);
    RectFill(rp, (LONG)gx, (LONG)gy,
             (LONG)(gx + inst->headerColW - 1),
             (LONG)(gy + inst->headerRowH - 1));

    /* ---- Emoji cells ---- */
    if (inst->emojis && inst->dc && inst->screen) {
        URPDC_UpdateColorMap(inst->dc, inst->screen);
        URPDC_SetDrawColorFromPen(inst->dc, inst->screen,
                                  (LONG)inst->pens[FSEBPEN_TEXT], (LONG)inst->pens[FSEBPEN_BG]);
        SetAPen(rp, inst->pens[FSEBPEN_TEXT]);
        SetBPen(rp, inst->pens[FSEBPEN_BG]);
        SetDrMd(rp, JAM2);

        for (row = 0; row < 4; row++) {
            for (col = 0; col < 10; col++) {
                int idx = row * 10 + col;
                const char *emoji = inst->emojis[idx];
                WORD cx, cy;
                struct URPTextMetric m;
                struct URPTextPos pos;

                if (!emoji || !emoji[0]) continue;

                cx = gx + inst->headerColW + col * inst->cellW;
                cy = gy + inst->headerRowH + row * inst->cellH;

                URPDC_TextSizeUTF8(inst->dc, emoji, -1, &m);
                pos.x = (WORD)(cx + (inst->cellW  - m.width)      / 2);
                pos.y = (WORD)(cy + (inst->cellH  - inst->fontHeight) / 2
                               + inst->fontAscent);
                if (pos.x < cx)                     pos.x = cx;
                if (pos.y < cy + inst->fontAscent)  pos.y = cy + inst->fontAscent;
                URPDC_SetDrawColorFromPen(inst->dc, inst->screen,
                                  (LONG)inst->pens[FSEBPEN_TEXT], (LONG)inst->pens[FSEBPEN_BG]);

                URPDrawTextUTF8(rp, inst->dc, &pos, emoji, (ULONG)(-1));
            }
        }
    }

    /* ---- Grid lines (shadow pen) ---- */
    {
        WORD gridRight  = gx + inst->headerColW + 10 * inst->cellW;
        WORD gridBottom = gy + inst->headerRowH + 4  * inst->cellH;

        SetAPen(rp, inst->pens[FSEBPEN_SHADOW]);
        SetDrMd(rp, JAM1);

        Move(rp, (LONG)gx,        (LONG)gy);
        Draw(rp, (LONG)gridRight,  (LONG)gy);
        Draw(rp, (LONG)gridRight,  (LONG)gridBottom);
        Draw(rp, (LONG)gx,         (LONG)gridBottom);
        Draw(rp, (LONG)gx,         (LONG)gy);

        Move(rp, (LONG)(gx + inst->headerColW), (LONG)gy);
        Draw(rp, (LONG)(gx + inst->headerColW), (LONG)gridBottom);

        Move(rp, (LONG)gx,        (LONG)(gy + inst->headerRowH));
        Draw(rp, (LONG)gridRight,  (LONG)(gy + inst->headerRowH));

        for (col = 1; col < 10; col++) {
            WORD lx = gx + inst->headerColW + col * inst->cellW;
            Move(rp, (LONG)lx, (LONG)(gy + inst->headerRowH));
            Draw(rp, (LONG)lx, (LONG)gridBottom);
        }
        for (row = 1; row < 4; row++) {
            WORD ly = gy + inst->headerRowH + row * inst->cellH;
            Move(rp, (LONG)gx,       (LONG)ly);
            Draw(rp, (LONG)gridRight, (LONG)ly);
        }
    }

    return 0;
}

/* -------------------------------------------------------------------------
 * GM_GOACTIVE - store clicked cell, go active for GADGETUP
 * -------------------------------------------------------------------------*/
static ULONG FSEBGrid_OnGoActive(Class *cl, Object *o, struct gpInput *msg)
{
    FSEBGridInst *inst = FSEB_INST(cl, o);
    WORD mx, my, col, row;

    if (!msg->gpi_IEvent) return GMR_NOREUSE;

    mx = msg->gpi_Mouse.X;
    my = msg->gpi_Mouse.Y;

    if (inst->cellW <= 0 || inst->cellH <= 0)  return GMR_NOREUSE;
    if (mx < inst->headerColW)                 return GMR_NOREUSE;
    if (my < inst->headerRowH)                 return GMR_NOREUSE;

    col = (WORD)((mx - inst->headerColW) / inst->cellW);
    row = (WORD)((my - inst->headerRowH) / inst->cellH);
    if (col > 9) col = 9;
    if (row > 3) row = 3;

    inst->clickedIdx = (int)(row * 10 + col);
    *msg->gpi_Termination = 0;
    return GMR_MEACTIVE;
}

/* -------------------------------------------------------------------------
 * GM_HANDLEINPUT - release triggers GADGETUP
 * -------------------------------------------------------------------------*/
static ULONG FSEBGrid_OnHandleInput(Class *cl, Object *o, struct gpInput *msg)
{
    struct InputEvent *ie = msg->gpi_IEvent;
    (void)cl; (void)o;
    if (!ie) return GMR_MEACTIVE;
    if (ie->ie_Class == IECLASS_RAWMOUSE) {
        if (ie->ie_Code == (IECODE_LBUTTON | IECODE_UP_PREFIX)) {
            *msg->gpi_Termination = 0;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        if (ie->ie_Code == IECODE_RBUTTON)
            return GMR_REUSE;
    }
    return GMR_MEACTIVE;
}

static ULONG FSEBGrid_OnGoInactive(Class *cl, Object *o,
                                    struct gpGoInactive *msg)
{
    (void)cl; (void)o; (void)msg;
    return 0;
}

static ULONG FSEBGrid_OnNew(Class *cl, Object *o, struct opSet *msg)
{
    FSEBGridInst *inst;
    Object *newObj;
    struct TagItem *ptag;

    newObj = (Object *)DoSuperMethodA(cl, o, (APTR)msg);
    if (!newObj) return 0;

    inst = FSEB_INST(cl, newObj);
    memset(inst, 0, sizeof(FSEBGridInst));
    inst->clickedIdx = -1;

    ptag = FindTagItem(FSEB_EmojiSet, msg->ops_AttrList);
    if (ptag) inst->emojis = (const char **)ptag->ti_Data;

    return (ULONG)newObj;
}

static ULONG FSEBGrid_OnDispose(Class *cl, Object *o, Msg msg)
{
    return DoSuperMethodA(cl, o, (APTR)msg);
}

static ULONG FSEBGrid_OnSet(Class *cl, Object *o, struct opSet *msg)
{
    FSEBGridInst *inst = FSEB_INST(cl, o);
    struct TagItem *state = msg->ops_AttrList;
    struct TagItem *tag;
    BOOL redraw = FALSE;

    while ((tag = NextTagItem(&state)) != NULL) {
        switch (tag->ti_Tag) {
        case FSEB_EmojiSet:
            inst->emojis = (const char **)tag->ti_Data;
            redraw = TRUE;
            break;
        default:
            break;
        }
    }

    if (redraw && msg->ops_GInfo) {
        struct RastPort *rp = ObtainGIRPort(msg->ops_GInfo);
        if (rp) {
            DoMethod(o, GM_RENDER, msg->ops_GInfo, rp, GREDRAW_REDRAW);
            ReleaseGIRPort(rp);
        }
    }
    return DoSuperMethodA(cl, o, (APTR)msg);
}

static ULONG FSEBGrid_OnGet(Class *cl, Object *o, struct opGet *msg)
{
    FSEBGridInst *inst = FSEB_INST(cl, o);
    if (msg->opg_AttrID == FSEB_ClickedIdx) {
        *msg->opg_Storage = (ULONG)inst->clickedIdx;
        return TRUE;
    }
    return DoSuperMethodA(cl, o, (APTR)msg);
}

static ULONG FSEBGrid_OnDomain(Class *cl, Object *o, struct gpDomain *msg)
{
    FSEBGridInst *inst    = FSEB_INST(cl, o);
    struct IBox   *domain  = &msg->gpd_Domain;

    WORD hColW   = (inst->headerColW > 0) ? inst->headerColW : FSEB_HDR_COL_MIN;
    WORD hRowH   = (inst->headerRowH > 0) ? inst->headerRowH : FSEB_HDR_ROW_MIN;
    WORD emojiH  = (inst->fontHeight  > 0) ? inst->fontHeight : FSEB_CELL_MIN_H;
    WORD cellHMin = (emojiH + 4 > FSEB_CELL_MIN_H) ? emojiH + 4 : FSEB_CELL_MIN_H;

    domain->Left = 0;
    domain->Top  = 0;

    switch (msg->gpd_Which) {
    case GDOMAIN_MINIMUM:
        domain->Width  = hColW + 10 * FSEB_CELL_MIN_W;
        domain->Height = hRowH +  4 * cellHMin;
        break;
    case GDOMAIN_MAXIMUM:
        domain->Width  = 32767;
        domain->Height = 32767;
        break;
    case GDOMAIN_NOMINAL:
    default:
        domain->Width  = hColW + 10 * (FSEB_CELL_MIN_W * 3);
        domain->Height = hRowH +  4 * (cellHMin * 2);
        break;
    }
    return 1;
}

static ULONG ASM SAVEDS FSEBGrid_Dispatch(
    REG(a0, Class *cl), REG(a2, Object *o), REG(a1, Msg msg))
{
    switch (msg->MethodID) {
    case OM_NEW:         return FSEBGrid_OnNew(cl, o, (struct opSet *)msg);
    case OM_DISPOSE:     return FSEBGrid_OnDispose(cl, o, msg);
    case OM_SET:
    case OM_UPDATE:      return FSEBGrid_OnSet(cl, o, (struct opSet *)msg);
    case OM_GET:         return FSEBGrid_OnGet(cl, o, (struct opGet *)msg);
    case GM_HITTEST:     return GMR_GADGETHIT;
    case GM_DOMAIN:      return FSEBGrid_OnDomain(cl, o, (struct gpDomain *)msg);
    case GM_RENDER:      return FSEBGrid_OnRender(cl, o, (struct gpRender *)msg);
    case GM_GOACTIVE:    return FSEBGrid_OnGoActive(cl, o, (struct gpInput *)msg);
    case GM_HANDLEINPUT: return FSEBGrid_OnHandleInput(cl, o, (struct gpInput *)msg);
    case GM_GOINACTIVE:  return FSEBGrid_OnGoInactive(cl, o, (struct gpGoInactive *)msg);
    default:             return DoSuperMethodA(cl, o, (APTR)msg);
    }
}

/* =========================================================================
 * Private server-emoji table gadget
 *
 * Shows one category of app->customEmojis (the active account's server
 * catalog) as rows of cells, each cell = image square + ":shortcode:".
 * The column count follows the gadget width (cells never narrower than
 * image + FSEC_NAME_MIN_W), the visible row count its height; FSEC_Top is
 * the first row shown, driven by the scroller next to it.
 *
 * Holds no pointer into the catalog (see fs3eemojibox.h): every render
 * reads app->customEmojis and bounds-checks the category. Images are the
 * fs3ecustomemoji.c glyphs, looked up by the catalog's urlHash: drawing
 * never registers or fetches anything, so GM_RENDER stays a plain draw.
 * GM_GOACTIVE runs on Intuition's task: it only records the clicked
 * position, which the main task resolves (FS3EEmojiBoxWindow_SrvInsertClicked).
 * =========================================================================
 */

#define FSEC_Dummy        (TAG_USER | 0x7490)
#define FSEC_Category     (FSEC_Dummy + 1)  /* [IS] ULONG catalog category index */
#define FSEC_Top          (FSEC_Dummy + 2)  /* [IS] LONG first shown row */
#define FSEC_RedrawHash   (FSEC_Dummy + 3)  /* [S]  ULONG urlHash: redraw that cell if shown */

#define FSEC_PAD          2    /* inner margin of a cell */
#define FSEC_CELL_MIN_H   18
#define FSEC_NAME_MIN_W   72   /* room for ~9 characters of name */
#define FSEC_DEF_CELL_H   24   /* before metrics are known (GM_DOMAIN) */

typedef struct {
    struct URPDrawContext *dc;  /* borrowed, same as FSEBGridInst's */
    ULONG category;
    LONG  topRow;
    LONG  clickedPos;           /* position in the category, -1 = none */
    ULONG clickedCat;
    /* layout, from fsec_layout() */
    WORD  cols, visRows, cellW, cellH;
    /* metrics */
    WORD  fontHeight, fontAscent;  /* URP line (image glyph) metrics */
    WORD  textH;                   /* rastport font (names) */
    struct Screen *screen;
    UWORD pens[12];
} FSECGridInst;

#define FSEC_INST(cl,o) ((FSECGridInst *)INST_DATA((cl),(o)))

static volatile BOOL s_pendingSrvRender = FALSE;

/* Range [*first, *end) of the shown category in catPerm; FALSE if empty
 * (no catalog, category out of range, or no visible emoji in it). */
static BOOL fsec_range(const FSECGridInst *inst, ULONG *first, ULONG *end)
{
    const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
    *first = *end = 0;
    if (!cat || inst->category >= FS3EEmojiCat_CategoryCount(cat)) return FALSE;
    FS3EEmojiCat_CategoryRange(cat, inst->category, first, end);
    return *end > *first;
}

static LONG fsec_total_rows(const FSECGridInst *inst)
{
    ULONG first, end;
    if (inst->cols <= 0 || !fsec_range(inst, &first, &end)) return 0;
    return (LONG)((end - first + (ULONG)inst->cols - 1) / (ULONG)inst->cols);
}

/* URP metrics, refreshed when the screen changes (main task only). */
static void fsec_update_metrics(FSECGridInst *inst, struct Screen *scr)
{
    struct URPTextMetric m;
    if (!scr || !inst->dc || scr == inst->screen) return;
    inst->screen = scr;
    URPDC_SetDrawScreen(inst->dc, scr);
    URPDC_GetFontLineMetrics(inst->dc, &m);
    if (m.height <= 0)
        URPDC_TextSizeUTF8(inst->dc, "Agpqj", -1, &m);
    inst->fontHeight = m.height > 0 ? m.height : 14;
    inst->fontAscent = m.baseY  > 0 ? m.baseY  : inst->fontHeight;
}

/* Cell grid for a gw x gh gadget, and topRow clamped to it. Arithmetic
 * only: called from render, OM_SET and the window code alike. */
static void fsec_layout(FSECGridInst *inst, WORD gw, WORD gh, WORD textH)
{
    WORD h = (inst->fontHeight > textH) ? inst->fontHeight : textH;
    WORD minW;
    LONG maxTop;

    inst->textH = textH;
    inst->cellH = h + 2 * FSEC_PAD + 1;          /* +1: separator line */
    if (inst->cellH < FSEC_CELL_MIN_H) inst->cellH = FSEC_CELL_MIN_H;
    minW = inst->cellH + FSEC_NAME_MIN_W;
    inst->cols    = (gw > 0) ? gw / minW : 0;
    if (inst->cols < 1) inst->cols = 1;
    inst->cellW   = (gw > 0) ? gw / inst->cols : 0;
    inst->visRows = (gh > 0) ? gh / inst->cellH : 0;
    if (inst->visRows < 1) inst->visRows = 1;

    maxTop = fsec_total_rows(inst) - inst->visRows;
    if (maxTop < 0) maxTop = 0;
    if (inst->topRow > maxTop) inst->topRow = maxTop;
    if (inst->topRow < 0)      inst->topRow = 0;
}

static void fsec_prepare_urp(FSECGridInst *inst)
{
    URPDC_UpdateColorMap(inst->dc, inst->screen);
    URPDC_SetDrawColorFromPen(inst->dc, inst->screen,
                              (LONG)inst->pens[FSEBPEN_TEXT], (LONG)inst->pens[FSEBPEN_BG]);
}

/* Draws catPerm position p into cell (col, row) of the visible grid. */
static void fsec_draw_cell(FSECGridInst *inst, struct RastPort *rp, struct Gadget *g,
                           const FS3EEmojiCat *cat, ULONG p, WORD col, WORD row)
{
    WORD  cx  = g->LeftEdge + col * inst->cellW;
    WORD  cy  = g->TopEdge  + row * inst->cellH;
    WORD  cw  = inst->cellW, ch = inst->cellH;
    WORD  img = ch - 2 * FSEC_PAD - 1;           /* image square side */
    WORD  ix  = cx + FSEC_PAD, iy = cy + FSEC_PAD;
    WORD  tx, avail;
    ULONG ei  = FS3EEmojiCat_PermEntry(cat, p);
    const FS3EEmojiCatEntry *en = FS3EEmojiCat_Entry(cat, ei);
    const char *name = FS3EEmojiCat_Name(cat, ei);
    ULONG state, cp;
    char  buf[FS3EEMOJICAT_MAX_NAMELEN + 3];
    ULONG len;

    if (cw < 4 || ch < 4) return;

    SetDrMd(rp, JAM1);
    SetAPen(rp, inst->pens[FSEBPEN_BG]);
    RectFill(rp, (LONG)cx, (LONG)cy, (LONG)(cx + cw - 2), (LONG)(cy + ch - 2));
    SetAPen(rp, inst->pens[FSEBPEN_SHADOW]);
    Move(rp, (LONG)(cx + cw - 1), (LONG)cy);
    Draw(rp, (LONG)(cx + cw - 1), (LONG)(cy + ch - 1));
    Draw(rp, (LONG)cx,            (LONG)(cy + ch - 1));

    /* ---- image ---- */
    cp = FS3ECustomEmoji_Find(en->urlHash, &state);
    if (cp && state == FS3ECUSTOMEMOJI_LOADED && inst->dc && inst->screen) {
        char u[5];
        struct URPTextMetric m;
        struct URPTextPos pos;
        u[0] = (char)(0xF0 | (cp >> 18));
        u[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        u[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[3] = (char)(0x80 | (cp & 0x3F));
        u[4] = '\0';
        URPDC_TextSizeUTF8(inst->dc, u, -1, &m);
        pos.x = (WORD)(ix + (img - m.width) / 2);
        pos.y = (WORD)(iy + (img - inst->fontHeight) / 2 + inst->fontAscent);
        if (pos.x < ix) pos.x = ix;
        URPDrawTextUTF8(rp, inst->dc, &pos, u, (ULONG)(-1));
    } else if (state == FS3ECUSTOMEMOJI_FAILED) {
        WORD qw = (WORD)TextLength(rp, "?", 1);
        SetAPen(rp, inst->pens[FSEBPEN_SHADOW]);
        Move(rp, (LONG)(ix + (img - qw) / 2),
                 (LONG)(iy + (img - rp->TxHeight) / 2 + rp->TxBaseline));
        Text(rp, "?", 1);
    } else if (img > 6) {
        /* not loaded (yet): hollow square */
        SetAPen(rp, inst->pens[FSEBPEN_SHADOW]);
        Move(rp, (LONG)(ix + 2),       (LONG)(iy + 2));
        Draw(rp, (LONG)(ix + img - 3), (LONG)(iy + 2));
        Draw(rp, (LONG)(ix + img - 3), (LONG)(iy + img - 3));
        Draw(rp, (LONG)(ix + 2),       (LONG)(iy + img - 3));
        Draw(rp, (LONG)(ix + 2),       (LONG)(iy + 2));
    }

    /* ---- ":name:" (rastport font: plain ASCII, no need for URP) ---- */
    tx    = ix + img + FSEC_PAD + 1;
    avail = cx + cw - 1 - FSEC_PAD - tx;
    if (avail <= 0) return;
    len = (ULONG)strlen(name);
    if (len > FS3EEMOJICAT_MAX_NAMELEN) len = FS3EEMOJICAT_MAX_NAMELEN;
    buf[0] = ':';
    memcpy(buf + 1, name, len);
    buf[len + 1] = ':';
    len += 2;
    {
        struct TextExtent te;
        ULONG fit = TextFit(rp, buf, len, &te, NULL, 1, (ULONG)avail, 32767);
        if (fit < len) {
            /* truncated: end with ".." */
            WORD dots = (WORD)TextLength(rp, "..", 2);
            fit = (avail > dots)
                ? TextFit(rp, buf, len, &te, NULL, 1, (ULONG)(avail - dots), 32767) : 0;
            buf[fit] = '.'; buf[fit + 1] = '.';
            len = fit + 2;
        }
    }
    SetAPen(rp, inst->pens[FSEBPEN_TEXT]);
    Move(rp, (LONG)tx, (LONG)(cy + (ch - 1 - rp->TxHeight) / 2 + rp->TxBaseline));
    Text(rp, buf, len);
}

static ULONG FSECGrid_OnRender(Class *cl, Object *o, struct gpRender *msg)
{
    FSECGridInst *inst = FSEC_INST(cl, o);
    struct RastPort *rp  = msg->gpr_RPort;
    struct Gadget   *g   = FSEB_G(o);
    struct Screen   *scr = msg->gpr_GInfo ? msg->gpr_GInfo->gi_Screen : NULL;
    struct DrawInfo *dri = msg->gpr_GInfo ? msg->gpr_GInfo->gi_DrInfo : NULL;
    const FS3EEmojiCat *cat;
    ULONG first, end;
    WORD  row, col;

    /* Same process guard as FSEBGrid_OnRender (utf8rastport). */
    if (FindTask(NULL) != myTask) {
        s_pendingSrvRender = TRUE;
        if (myTask) Signal(myTask, SIGBREAKF_CTRL_F);
        return 0;
    }
    if (!rp || g->Width <= 0 || g->Height <= 0) return 0;

    if (dri) {
        inst->pens[FSEBPEN_BG]     = dri->dri_Pens[BACKGROUNDPEN];
        inst->pens[FSEBPEN_FILL]   = dri->dri_Pens[FILLPEN];
        inst->pens[FSEBPEN_SHINE]  = dri->dri_Pens[SHINEPEN];
        inst->pens[FSEBPEN_SHADOW] = dri->dri_Pens[SHADOWPEN];
        inst->pens[FSEBPEN_TEXT]   = dri->dri_Pens[TEXTPEN];
    }
    fsec_update_metrics(inst, scr);
    fsec_layout(inst, g->Width, g->Height, (WORD)rp->TxHeight);

    SetDrMd(rp, JAM1);
    SetAPen(rp, inst->pens[FSEBPEN_BG]);
    RectFill(rp, (LONG)g->LeftEdge, (LONG)g->TopEdge,
             (LONG)(g->LeftEdge + g->Width - 1), (LONG)(g->TopEdge + g->Height - 1));

    cat = app ? app->customEmojis : NULL;
    if (!fsec_range(inst, &first, &end)) {
        const char *s = LOC(cat ? MSG_EMOJIBOX_NOEMOJI : MSG_EMOJIBOX_NOLIST);
        ULONG n = (ULONG)strlen(s);
        WORD  w = (WORD)TextLength(rp, s, n);
        SetAPen(rp, inst->pens[FSEBPEN_SHADOW]);
        Move(rp, (LONG)(g->LeftEdge + (g->Width > w ? (g->Width - w) / 2 : 0)),
                 (LONG)(g->TopEdge + (g->Height - rp->TxHeight) / 2 + rp->TxBaseline));
        Text(rp, s, n);
        return 0;
    }

    if (inst->dc && inst->screen) fsec_prepare_urp(inst);
    for (row = 0; row < inst->visRows; row++) {
        for (col = 0; col < inst->cols; col++) {
            ULONG p = first + (ULONG)(inst->topRow + row) * (ULONG)inst->cols + (ULONG)col;
            if (p >= end) return 0;
            fsec_draw_cell(inst, rp, g, cat, p, col, row);
        }
    }
    return 0;
}

/* Redraws only the visible cell whose emoji has this URL hash (an image
 * arrived). Needs a full render to have run (metrics, pens, layout). */
static void fsec_redraw_hash(Class *cl, Object *o, struct GadgetInfo *gi, ULONG hash)
{
    FSECGridInst *inst = FSEC_INST(cl, o);
    const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
    ULONG first, end, p, last;

    if (!gi || !inst->screen || inst->cols <= 0 || FindTask(NULL) != myTask) return;
    if (!fsec_range(inst, &first, &end)) return;

    p    = first + (ULONG)inst->topRow * (ULONG)inst->cols;
    last = p + (ULONG)inst->visRows * (ULONG)inst->cols;
    if (last > end) last = end;
    for (; p < last; p++) {
        if (FS3EEmojiCat_Entry(cat, FS3EEmojiCat_PermEntry(cat, p))->urlHash == hash) {
            struct RastPort *rp = ObtainGIRPort(gi);
            ULONG pos = p - first - (ULONG)inst->topRow * (ULONG)inst->cols;
            if (!rp) return;
            if (inst->dc) fsec_prepare_urp(inst);
            fsec_draw_cell(inst, rp, FSEB_G(o), cat, p,
                           (WORD)(pos % (ULONG)inst->cols), (WORD)(pos / (ULONG)inst->cols));
            ReleaseGIRPort(rp);
            /* no break: two shortcodes can share one image */
        }
    }
}

static ULONG FSECGrid_OnGoActive(Class *cl, Object *o, struct gpInput *msg)
{
    FSECGridInst *inst = FSEC_INST(cl, o);
    WORD mx, my, col, row;

    if (!msg->gpi_IEvent) return GMR_NOREUSE;
    if (inst->cellW <= 0 || inst->cellH <= 0) return GMR_NOREUSE;

    mx  = msg->gpi_Mouse.X;
    my  = msg->gpi_Mouse.Y;
    col = mx / inst->cellW;
    row = my / inst->cellH;
    if (mx < 0 || my < 0 || col >= inst->cols || row >= inst->visRows)
        return GMR_NOREUSE;

    /* Intuition's task: no catalog access here, the main task checks the
     * position against it when the click is handled. */
    inst->clickedCat = inst->category;
    inst->clickedPos = (inst->topRow + row) * inst->cols + col;
    *msg->gpi_Termination = 0;
    return GMR_MEACTIVE;
}

static ULONG FSECGrid_OnNew(Class *cl, Object *o, struct opSet *msg)
{
    FSECGridInst *inst;
    Object *newObj = (Object *)DoSuperMethodA(cl, o, (APTR)msg);
    if (!newObj) return 0;
    inst = FSEC_INST(cl, newObj);
    memset(inst, 0, sizeof(*inst));
    inst->clickedPos = -1;
    inst->category   = GetTagData(FSEC_Category, 0, msg->ops_AttrList);
    inst->topRow     = (LONG)GetTagData(FSEC_Top, 0, msg->ops_AttrList);
    return (ULONG)newObj;
}

static ULONG FSECGrid_OnSet(Class *cl, Object *o, struct opSet *msg)
{
    FSECGridInst *inst = FSEC_INST(cl, o);
    struct TagItem *state = msg->ops_AttrList;
    struct TagItem *tag;
    ULONG oldCat = inst->category;
    LONG  oldTop = inst->topRow;
    ULONG redrawHash = 0;
    BOOL  haveHash = FALSE;

    while ((tag = NextTagItem(&state)) != NULL) {
        switch (tag->ti_Tag) {
        case FSEC_Category:   inst->category = tag->ti_Data;        break;
        case FSEC_Top:        inst->topRow   = (LONG)tag->ti_Data;  break;
        case FSEC_RedrawHash: redrawHash = tag->ti_Data; haveHash = TRUE; break;
        default: break;
        }
    }
    if (inst->cellH > 0)  /* clamp topRow to the current layout */
        fsec_layout(inst, FSEB_G(o)->Width, FSEB_G(o)->Height, inst->textH);

    if ((inst->category != oldCat || inst->topRow != oldTop) && msg->ops_GInfo) {
        struct RastPort *rp = ObtainGIRPort(msg->ops_GInfo);
        if (rp) {
            DoMethod(o, GM_RENDER, msg->ops_GInfo, rp, GREDRAW_REDRAW);
            ReleaseGIRPort(rp);
        }
    } else if (haveHash) {
        fsec_redraw_hash(cl, o, msg->ops_GInfo, redrawHash);
    }
    return DoSuperMethodA(cl, o, (APTR)msg);
}

static ULONG FSECGrid_OnDomain(Class *cl, Object *o, struct gpDomain *msg)
{
    FSECGridInst *inst = FSEC_INST(cl, o);
    WORD h = (inst->cellH > 0) ? inst->cellH : FSEC_DEF_CELL_H;
    WORD w = h + FSEC_NAME_MIN_W;

    msg->gpd_Domain.Left = 0;
    msg->gpd_Domain.Top  = 0;
    switch (msg->gpd_Which) {
    case GDOMAIN_MINIMUM:
        msg->gpd_Domain.Width  = w;
        msg->gpd_Domain.Height = 2 * h;
        break;
    case GDOMAIN_MAXIMUM:
        msg->gpd_Domain.Width  = 32767;
        msg->gpd_Domain.Height = 32767;
        break;
    default:
        msg->gpd_Domain.Width  = 3 * w;
        msg->gpd_Domain.Height = 5 * h;
        break;
    }
    return 1;
}

static ULONG ASM SAVEDS FSECGrid_Dispatch(
    REG(a0, Class *cl), REG(a2, Object *o), REG(a1, Msg msg))
{
    switch (msg->MethodID) {
    case OM_NEW:         return FSECGrid_OnNew(cl, o, (struct opSet *)msg);
    case OM_SET:
    case OM_UPDATE:      return FSECGrid_OnSet(cl, o, (struct opSet *)msg);
    case GM_HITTEST:     return GMR_GADGETHIT;
    case GM_DOMAIN:      return FSECGrid_OnDomain(cl, o, (struct gpDomain *)msg);
    case GM_RENDER:      return FSECGrid_OnRender(cl, o, (struct gpRender *)msg);
    case GM_GOACTIVE:    return FSECGrid_OnGoActive(cl, o, (struct gpInput *)msg);
    /* release = GADGETUP, same as the unicode grid */
    case GM_HANDLEINPUT: return FSEBGrid_OnHandleInput(cl, o, (struct gpInput *)msg);
    case GM_GOINACTIVE:  return FSEBGrid_OnGoInactive(cl, o, (struct gpGoInactive *)msg);
    default:             return DoSuperMethodA(cl, o, (APTR)msg);
    }
}

/* =========================================================================
 * Server emoji section - window side (main task)
 * =========================================================================
 */

static FSECGridInst *srv_inst(FS3EEmojiBoxWindow *ebw)
{
    return (ebw && ebw->srvGrid && ebw->srvGridClass)
        ? FSEC_INST(ebw->srvGridClass, ebw->srvGrid) : NULL;
}

/* SetGadgetAttrs when open, SetAttrs otherwise; refreshes ReAction
 * gadgets that need it. */
static void srv_set(FS3EEmojiBoxWindow *ebw, Object *gad, ULONG tag, ULONG data,
                    BOOL refresh)
{
    if (!gad) return;
    if (ebw->window) {
        SetGadgetAttrs((struct Gadget *)gad, ebw->window, NULL, tag, data, TAG_DONE);
        if (refresh) RefreshGList((struct Gadget *)gad, ebw->window, NULL, 1);
    } else {
        SetAttrs(gad, tag, data, TAG_DONE);
    }
}

static void srv_free_chooser_nodes(FS3EEmojiBoxWindow *ebw)
{
    ULONG i;
    if (ebw->srvChooserNodes) {
        if (ChooserBase)
            for (i = 0; i < ebw->srvNodeCount; i++)
                if (ebw->srvChooserNodes[i]) FreeChooserNode(ebw->srvChooserNodes[i]);
        FreeVec(ebw->srvChooserNodes);
        ebw->srvChooserNodes = NULL;
    }
    if (ebw->srvNames) { FreeVec(ebw->srvNames); ebw->srvNames = NULL; }
    ebw->srvNodeCount = 0;
    NewList(&ebw->srvChooserList);
}

/* Rebuilds the category chooser from app->customEmojis (own copies of
 * the names: the catalog block can be freed under them), selects the
 * first category and enables/disables the section. */
static void srv_build_chooser(FS3EEmojiBoxWindow *ebw)
{
    const char *otherName = LOC(MSG_EMOJIBOX_OTHER);
    const char *noneName  = LOC(MSG_EMOJIBOX_NONE);
    const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
    ULONG n = FS3EEmojiCat_CategoryCount(cat);
    ULONG i, size = 0;
    char *w;
    BOOL  empty;

    if (!ebw->srvChooser) return;

    /* detach before freeing the nodes */
    srv_set(ebw, ebw->srvChooser, CHOOSER_Labels, (ULONG)~0, FALSE);
    srv_free_chooser_nodes(ebw);

    for (i = 0; i < n; i++) {
        const char *s = FS3EEmojiCat_CategoryName(cat, i);
        size += (ULONG)strlen(s[0] ? s : otherName) + 1;
    }
    if (n > 0 && ChooserBase) {
        ebw->srvChooserNodes = (struct Node **)AllocVec(n * sizeof(struct Node *),
                                                        MEMF_ANY | MEMF_CLEAR);
        ebw->srvNames = (char *)AllocVec(size, MEMF_ANY);
        if (!ebw->srvChooserNodes || !ebw->srvNames) {
            srv_free_chooser_nodes(ebw);
            n = 0;
        }
    } else {
        n = 0;
    }
    w = ebw->srvNames;
    for (i = 0; i < n; i++) {
        const char *s = FS3EEmojiCat_CategoryName(cat, i);
        struct Node *node;
        ULONG l;
        if (!s[0]) s = otherName;
        l = (ULONG)strlen(s) + 1;
        memcpy(w, s, l);
        node = AllocChooserNode(CNA_Text, (ULONG)w, TAG_END);
        w += l;
        ebw->srvChooserNodes[i] = node;
        if (node) AddTail(&ebw->srvChooserList, node);
    }
    ebw->srvNodeCount = n;

    empty = (n == 0);
    if (empty && ChooserBase) {
        /* one disabled placeholder label; static text, so no copy */
        ebw->srvChooserNodes = (struct Node **)AllocVec(sizeof(struct Node *),
                                                        MEMF_ANY | MEMF_CLEAR);
        if (ebw->srvChooserNodes) {
            ebw->srvChooserNodes[0] = AllocChooserNode(CNA_Text, (ULONG)noneName, TAG_END);
            if (ebw->srvChooserNodes[0]) {
                AddTail(&ebw->srvChooserList, ebw->srvChooserNodes[0]);
                ebw->srvNodeCount = 1;
            }
        }
    }

    if (ebw->window) {
        SetGadgetAttrs((struct Gadget *)ebw->srvChooser, ebw->window, NULL,
                       CHOOSER_Labels,    (ULONG)&ebw->srvChooserList,
                       CHOOSER_Active,    0UL,
                       CHOOSER_MaxLabels, (ULONG)(n > 12 ? n : 12),
                       GA_Disabled,       (ULONG)empty,
                       TAG_DONE);
        RefreshGList((struct Gadget *)ebw->srvChooser, ebw->window, NULL, 1);
    } else {
        SetAttrs(ebw->srvChooser,
                 CHOOSER_Labels,    (ULONG)&ebw->srvChooserList,
                 CHOOSER_Active,    0UL,
                 CHOOSER_MaxLabels, (ULONG)(n > 12 ? n : 12),
                 GA_Disabled,       (ULONG)empty,
                 TAG_DONE);
    }
    srv_set(ebw, ebw->srvLoadButton, GA_Disabled,
            (ULONG)(empty || !FS3ECustomEmoji_GlyphSet()), TRUE);

    ebw->srvBuiltCat   = cat;
    ebw->srvBuiltTime  = cat ? cat->fetchTime : 0;
    ebw->srvBuiltCount = cat ? cat->count : 0;
}

static BOOL srv_catalog_changed_since_build(FS3EEmojiBoxWindow *ebw)
{
    const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
    return cat != ebw->srvBuiltCat ||
           (cat && (cat->fetchTime != ebw->srvBuiltTime || cat->count != ebw->srvBuiltCount));
}

/* Recomputes the table layout for the gadget's current size and pushes
 * rows/visible/top to the scroller. Window open only. */
static void srv_sync(FS3EEmojiBoxWindow *ebw)
{
    FSECGridInst *inst = srv_inst(ebw);
    struct Gadget *g;

    if (!inst || !ebw->window) return;
    g = (struct Gadget *)ebw->srvGrid;
    fsec_update_metrics(inst, ebw->window->WScreen);
    fsec_layout(inst, g->Width, g->Height, (WORD)ebw->window->RPort->TxHeight);
    if (ebw->srvScroller) {
        SetGadgetAttrs((struct Gadget *)ebw->srvScroller, ebw->window, NULL,
                       SCROLLER_Total,   (ULONG)fsec_total_rows(inst),
                       SCROLLER_Visible, (ULONG)inst->visRows,
                       SCROLLER_Top,     (ULONG)inst->topRow,
                       TAG_DONE);
        RefreshGList((struct Gadget *)ebw->srvScroller, ebw->window, NULL, 1);
    }
}

/* Moves the table to row top (clamped); keeps the scroller in step. */
static void srv_set_top(FS3EEmojiBoxWindow *ebw, LONG top)
{
    FSECGridInst *inst = srv_inst(ebw);
    ULONG cur = 0;

    if (!inst || !ebw->window) return;
    if (top < 0) top = 0;
    SetGadgetAttrs((struct Gadget *)ebw->srvGrid, ebw->window, NULL,
                   FSEC_Top, (ULONG)top, TAG_DONE);
    if (ebw->srvScroller) {
        GetAttr(SCROLLER_Top, ebw->srvScroller, &cur);
        if ((LONG)cur != inst->topRow)
            SetGadgetAttrs((struct Gadget *)ebw->srvScroller, ebw->window, NULL,
                           SCROLLER_Top, (ULONG)inst->topRow, TAG_DONE);
    }
}

static void srv_select_category(FS3EEmojiBoxWindow *ebw, ULONG c)
{
    if (!ebw->srvGrid) return;
    if (ebw->window)
        SetGadgetAttrs((struct Gadget *)ebw->srvGrid, ebw->window, NULL,
                       FSEC_Category, c, FSEC_Top, 0UL, TAG_DONE);
    else
        SetAttrs(ebw->srvGrid, FSEC_Category, c, FSEC_Top, 0UL, TAG_DONE);
    srv_sync(ebw);
}

/* "Load images": requests every visible emoji never asked for yet. */
static void srv_load_visible(FS3EEmojiBoxWindow *ebw)
{
    FSECGridInst *inst = srv_inst(ebw);
    const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
    ULONG first, end, p, last;
    char url[512];

    if (!inst || inst->cols <= 0 || !fsec_range(inst, &first, &end)) return;
    p    = first + (ULONG)inst->topRow * (ULONG)inst->cols;
    last = p + (ULONG)inst->visRows * (ULONG)inst->cols;
    if (last > end) last = end;
    for (; p < last; p++) {
        ULONG ei = FS3EEmojiCat_PermEntry(cat, p);
        ULONG state;
        FS3ECustomEmoji_Find(FS3EEmojiCat_Entry(cat, ei)->urlHash, &state);
        if (state == FS3ECUSTOMEMOJI_NONE &&
            FS3EEmojiCat_GetUrl(cat, ei, url, sizeof(url)))
            FS3ECustomEmoji_Request(FS3EEmojiCat_Name(cat, ei), url, FALSE);
    }
}

/* Sets the "<server> emojis:" text from the active account's server. */
static void srv_update_label(FS3EEmojiBoxWindow *ebw)
{
    const char *u = app ? app->accountApiBaseUrl : NULL;
    char host[64];
    ULONG n = 0;

    if (u) {
        if      (strncmp(u, "https://", 8) == 0) u += 8;
        else if (strncmp(u, "http://", 7) == 0)  u += 7;
        while (u[n] && u[n] != '/' && n < sizeof(host) - 1) { host[n] = u[n]; n++; }
    }
    host[n] = '\0';
    if (n) snprintf(ebw->srvLabelText, sizeof(ebw->srvLabelText), LOC(MSG_EMOJIBOX_SERVEREMOJIS_FORMAT), host);
    else   strcpy(ebw->srvLabelText, LOC(MSG_EMOJIBOX_SERVEREMOJIS));
    srv_set(ebw, ebw->srvLabel, GA_Text, (ULONG)ebw->srvLabelText, TRUE);
}

void FS3EEmojiBoxWindow_CatalogChanged(FS3EEmojiBoxWindow *ebw)
{
    if (!ebw || !ebw->window || !srv_catalog_changed_since_build(ebw)) return;
    srv_build_chooser(ebw);
    srv_select_category(ebw, 0);
    /* same category index and top row: OM_SET saw no change, redraw */
    RefreshGList((struct Gadget *)ebw->srvGrid, ebw->window, NULL, 1);
}

void FS3EEmojiBoxWindow_ImageArrived(FS3EEmojiBoxWindow *ebw, ULONG urlHash)
{
    if (!ebw || !ebw->window || !ebw->srvGrid) return;
    SetGadgetAttrs((struct Gadget *)ebw->srvGrid, ebw->window, NULL,
                   FSEC_RedrawHash, urlHash, TAG_DONE);
}

void FS3EEmojiBoxWindow_SrvScrolled(FS3EEmojiBoxWindow *ebw)
{
    ULONG top = 0;
    if (!ebw || !ebw->window || !ebw->srvScroller) return;
    GetAttr(SCROLLER_Top, ebw->srvScroller, &top);
    srv_set_top(ebw, (LONG)top);
}

BOOL FS3EEmojiBoxWindow_SrvInsertClicked(FS3EEmojiBoxWindow *ebw, Object *editor,
                                         struct Window *edWin)
{
    FSECGridInst *inst = srv_inst(ebw);
    const FS3EEmojiCat *cat = app ? app->customEmojis : NULL;
    ULONG first, end, ei, nlen;
    const char *name;
    char url[512];
    char buf[FS3EEMOJICAT_MAX_NAMELEN + 5];
    char *w;

    if (!inst || !cat || inst->clickedPos < 0) return FALSE;
    FS3EEmojiCat_CategoryRange(cat, inst->clickedCat, &first, &end);
    if (first + (ULONG)inst->clickedPos >= end) { inst->clickedPos = -1; return FALSE; }
    ei = FS3EEmojiCat_PermEntry(cat, first + (ULONG)inst->clickedPos);
    inst->clickedPos = -1;
    name = FS3EEmojiCat_Name(cat, ei);

    /* image too, if not there yet (and again if it failed before) */
    if (FS3EEmojiCat_GetUrl(cat, ei, url, sizeof(url)))
        FS3ECustomEmoji_Request(name, url, TRUE);

    if (!editor) return FALSE;

    /* Always " :name: ": Mastodon ignores a shortcode glued to a letter,
     * a digit or another ':' (":a::b:" gives no emoji at all), and a
     * space on both sides is the simple way to never glue. */
    nlen = (ULONG)strlen(name);
    if (nlen > FS3EEMOJICAT_MAX_NAMELEN) nlen = FS3EEMOJICAT_MAX_NAMELEN;
    w = buf;
    *w++ = ' ';
    *w++ = ':';
    memcpy(w, name, nlen); w += nlen;
    *w++ = ':';
    *w++ = ' ';
    *w = '\0';

    if (edWin)
        SetGadgetAttrs((struct Gadget *)editor, edWin, NULL,
                       UTED_InsertText, (ULONG)buf, TAG_DONE);
    else
        SetAttrs(editor, UTED_InsertText, (ULONG)buf, TAG_END);
    return TRUE;
}

/* =========================================================================
 * FS3EEmojiBoxWindow - window management
 * =========================================================================
 */

BOOL FS3EEmojiBoxWindow_Create(FS3EEmojiBoxWindow *ebw, struct URPDrawContext *dc)
{
    Object *topBar, *setLabel, *unicodeLabel;
    Object *srvBar, *srvRow, *srvGroup;
    int i;

    {
        LONG sl = ebw->left, st = ebw->top, sw = ebw->width, sh = ebw->height;
        memset(ebw, 0, sizeof(*ebw));
        ebw->left = sl; ebw->top = st; ebw->width = sw; ebw->height = sh;
    }
    NewList(&ebw->chooserList);
    NewList(&ebw->srvChooserList);
    ebw->dc = dc; /* borrowed -- see fs3eemojibox.h */

    ebw->gridClass = MakeClass(NULL, "gadgetclass", NULL,
                               sizeof(FSEBGridInst), 0);
    if (!ebw->gridClass) return FALSE;
    ebw->gridClass->cl_Dispatcher.h_Entry = (HOOKFUNC)FSEBGrid_Dispatch;
    bdbprintf_makeclass("FSEBGridClass", ebw->gridClass);

    for (i = 0; i < FS3EEMOJIBOX_NUM_SETS; i++) {
        struct Node *node = NULL;
        if (ChooserBase)
            node = AllocChooserNode(CNA_Text, (ULONG)LOC(emojiSets[i].nameId), TAG_END);
        ebw->chooserNodes[i] = node;
        if (node) AddTail(&ebw->chooserList, node);
    }

    ebw->chooser = (Object *)NewObject(CHOOSER_GetClass(), NULL,
        GA_ID,             (ULONG)GID_EMOJIBOX_CHOOSER,
        GA_RelVerify,      TRUE,
        ICA_TARGET,        (ULONG)TargetInstance,
        CHOOSER_PopUp,     TRUE,
        CHOOSER_Labels,    (ULONG)&ebw->chooserList,
        CHOOSER_Active,    0UL,
        TAG_END);
    if (!ebw->chooser) return FALSE;

    setLabel = (Object *)NewObject(LABEL_GetClass(), NULL,
        LABEL_Text, (ULONG)LOC(MSG_EMOJIBOX_SET),
        TAG_END);

    /* "Unicode Hex:" field -- type a hex codepoint, preview/insert via the
     * UniButton right next to it (shows the decoded UTF-8 character, or a
     * single space when the field can't be parsed as one). Unlike
     * EmojiGear's UniTextEditor-based version, this is a plain
     * string.gadget (the only editable one-line field available in this
     * app) with STRINGA_HookType/SHK_HEXIDECIMAL restricting input to hex
     * digits, and STRINGA_InterimUpdates (default TRUE) driving the live
     * preview refresh on every keystroke via ICA_TARGET -- see
     * FS3EEmojiBoxWindow_RefreshHexPreview / friendsh3ep.c's
     * GID_EMOJIBOX_HEXEDITOR case. */
    unicodeLabel = (Object *)NewObject(LABEL_GetClass(), NULL,
        LABEL_Text, (ULONG)LOC(MSG_EMOJIBOX_UNICODEHEX),
        TAG_END);

    /* Default to "parrot" -- U+1F99C, the same default EmojiGear's own
     * hex field opens with -- so the field and its preview button aren't
     * blank/space on first open. */
    ebw->hexEditor = (Object *)NewObject(STRING_GetClass(), NULL,
        GA_ID,             (ULONG)GID_EMOJIBOX_HEXEDITOR,
        GA_RelVerify,      TRUE,
        GA_TabCycle,       TRUE,
        ICA_TARGET,        (ULONG)TargetInstance,
        STRINGA_HookType,  SHK_HEXIDECIMAL,
        STRINGA_MaxChars,  7UL,
        STRINGA_TextVal,   (ULONG)"1F99C",
        TAG_END);
    if (!ebw->hexEditor) return FALSE;
//app->settings.colorEmojiFontPath
    ebw->hexButton = (Object *)NewObject(UNIBUTTON_GetClass(), NULL,
        GA_ID,              (ULONG)GID_EMOJIBOX_HEXBUTTON,
        GA_RelVerify,       TRUE,
        ICA_TARGET,         (ULONG)TargetInstance,
        UBT_BevelStyle,     BVS_BUTTON,
        UBT_URPDrawContext, (ULONG)dc,
//        UBT_URPDrawContext, (ULONG) app->buttonDC,
//test        GA_Text,            (ULONG)"\xF0\x9F\xA6\x9C", /* U+1F99C parrot */
        TAG_END);
    if (!ebw->hexButton) return FALSE;

    topBar = (Object *)NewObject(LAYOUT_GetClass(), NULL,
        LAYOUT_Orientation,  LAYOUT_ORIENT_HORIZ,
        LAYOUT_BottomSpacing, 4,
        LAYOUT_AddChild, (ULONG)ebw->hexEditor,
            CHILD_WeightedWidth, 1,
            CHILD_Label,         (ULONG)unicodeLabel,
        LAYOUT_AddChild, (ULONG)ebw->hexButton,
            CHILD_WeightedWidth, 0,
            CHILD_MinWidth,      32,
        LAYOUT_AddChild, (ULONG)setLabel,
            CHILD_WeightedWidth, 0,
        LAYOUT_AddChild, (ULONG)ebw->chooser,
            CHILD_WeightedWidth, 0,
            CHILD_MinWidth, 180,
        TAG_END);
    if (!topBar) return FALSE;

    ebw->gridGadget = (Object *)NewObject(ebw->gridClass, NULL,
        GA_ID,         (ULONG)GID_EMOJIBOX_GRID,
        GA_RelVerify,  TRUE,
        ICA_TARGET,    (ULONG)TargetInstance,
        FSEB_EmojiSet, (ULONG)emojiSets[0].emojis,
        TAG_END);
    if (!ebw->gridGadget) return FALSE;

    ((FSEBGridInst *)INST_DATA(ebw->gridClass, ebw->gridGadget))->dc = ebw->dc;

    /* ---- Server custom emoji section: "<server> emojis:" [category]
     * [Load images], then the scrollable table. Filled from
     * app->customEmojis at each Open (srv_build_chooser). ---- */
    ebw->srvGridClass = MakeClass(NULL, "gadgetclass", NULL,
                                  sizeof(FSECGridInst), 0);
    if (!ebw->srvGridClass) return FALSE;
    ebw->srvGridClass->cl_Dispatcher.h_Entry = (HOOKFUNC)FSECGrid_Dispatch;
    bdbprintf_makeclass("FSECGridClass", ebw->srvGridClass);

    strcpy(ebw->srvLabelText, LOC(MSG_EMOJIBOX_SERVEREMOJIS));
    ebw->srvLabel = (Object *)NewObject(BUTTON_GetClass(), NULL,
        GA_ID,                (ULONG)GID_EMOJIBOX_SRV_LABEL,
        GA_ReadOnly,          TRUE,
        GA_Text,              (ULONG)ebw->srvLabelText,
        BUTTON_BevelStyle,    BVS_NONE,
        BUTTON_Justification, BCJ_LEFT,
        TAG_END);
    if (!ebw->srvLabel) return FALSE;

    ebw->srvChooser = (Object *)NewObject(CHOOSER_GetClass(), NULL,
        GA_ID,             (ULONG)GID_EMOJIBOX_SRV_CHOOSER,
        GA_RelVerify,      TRUE,
        CHOOSER_PopUp,     TRUE,
        CHOOSER_Labels,    (ULONG)&ebw->srvChooserList,
        CHOOSER_Active,    0UL,
        TAG_END);
    if (!ebw->srvChooser) return FALSE;

    ebw->srvLoadButton = (Object *)NewObject(BUTTON_GetClass(), NULL,
        GA_ID,        (ULONG)GID_EMOJIBOX_SRV_LOAD,
        GA_RelVerify, TRUE,
        GA_Text,      (ULONG)LOC(MSG_EMOJIBOX_LOADIMAGES),
        TAG_END);
    if (!ebw->srvLoadButton) return FALSE;

    ebw->srvGrid = (Object *)NewObject(ebw->srvGridClass, NULL,
        GA_ID,        (ULONG)GID_EMOJIBOX_SRV_GRID,
        GA_RelVerify, TRUE,
        TAG_END);
    if (!ebw->srvGrid) return FALSE;
    FSEC_INST(ebw->srvGridClass, ebw->srvGrid)->dc = ebw->dc;

    /* ICA_TARGET: drag notifications reach the main task through the
     * BoopsiDelay queue -> friendsh3ep.c's GID_EMOJIBOX_SRV_SCROLLER. */
    ebw->srvScroller = (Object *)NewObject(SCROLLER_GetClass(), NULL,
        GA_ID,                (ULONG)GID_EMOJIBOX_SRV_SCROLLER,
        GA_RelVerify,         TRUE,
        ICA_TARGET,           (ULONG)TargetInstance,
        SCROLLER_Orientation, SORIENT_VERT,
        SCROLLER_Arrows,      TRUE,
        SCROLLER_Top,         0UL,
        SCROLLER_Visible,     1UL,
        SCROLLER_Total,       1UL,
        TAG_END);
    if (!ebw->srvScroller) return FALSE;

    srv_build_chooser(ebw);  /* "(none)" until a catalog is there */

    srvBar = (Object *)NewObject(LAYOUT_GetClass(), NULL,
        LAYOUT_Orientation,  LAYOUT_ORIENT_HORIZ,
        LAYOUT_AddChild, (ULONG)ebw->srvLabel,
            CHILD_WeightedWidth, 0,
        LAYOUT_AddChild, (ULONG)ebw->srvChooser,
            CHILD_WeightedWidth, 1,
            CHILD_MinWidth,      140,
        LAYOUT_AddChild, (ULONG)ebw->srvLoadButton,
            CHILD_WeightedWidth, 0,
        TAG_END);
    if (!srvBar) return FALSE;

    srvRow = (Object *)NewObject(LAYOUT_GetClass(), NULL,
        LAYOUT_Orientation,  LAYOUT_ORIENT_HORIZ,
        LAYOUT_InnerSpacing, 0,
        LAYOUT_AddChild, (ULONG)ebw->srvGrid,
            CHILD_WeightedWidth, 1,
        LAYOUT_AddChild, (ULONG)ebw->srvScroller,
            CHILD_WeightedWidth, 0,
        TAG_END);
    if (!srvRow) return FALSE;

    srvGroup = (Object *)NewObject(LAYOUT_GetClass(), NULL,
        LAYOUT_Orientation,  LAYOUT_ORIENT_VERT,
        LAYOUT_BevelStyle,   BVS_GROUP,
        LAYOUT_InnerSpacing, 2,
        LAYOUT_AddChild, (ULONG)srvBar,
            CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, (ULONG)srvRow,
            CHILD_WeightedHeight, 1,
        TAG_END);
    if (!srvGroup) return FALSE;

    ebw->mainLayout = (Object *)NewObject(LAYOUT_GetClass(), NULL,
        LAYOUT_Orientation,   LAYOUT_ORIENT_VERT,
        LAYOUT_SpaceOuter,    FALSE,
        LAYOUT_InnerSpacing,  2,
        LAYOUT_LeftSpacing,   2,
        LAYOUT_RightSpacing,  2,
        LAYOUT_TopSpacing,    2,
        LAYOUT_BottomSpacing, 2,
        LAYOUT_AddChild, (ULONG)topBar,
            CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, (ULONG)ebw->gridGadget,
            CHILD_WeightedHeight, 1,
        LAYOUT_AddChild, (ULONG)srvGroup,
            CHILD_WeightedHeight, 2,
        TAG_END);
    if (!ebw->mainLayout) return FALSE;

    ebw->windowObj = (Object *)NewObject(WINDOW_GetClass(), NULL,
        WA_Left,   120,
        WA_Top,    100,
        WA_Width,  FSEBW_OPEN_W,
        WA_Height, FSEBW_OPEN_H,
        WA_MinWidth,  FSEBW_MIN_W,
        WA_MinHeight, FSEBW_MIN_H,
        WA_IDCMP,  IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_NEWSIZE | IDCMP_RAWKEY,
        WA_Flags,  WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET |
                   WFLG_SIZEGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH,
        WA_Title,  (ULONG)"Emoji Box",
        WINDOW_ParentGroup, (ULONG)ebw->mainLayout,
        TAG_END);

    return (ebw->windowObj != NULL);
}

void FS3EEmojiBoxWindow_Dispose(FS3EEmojiBoxWindow *ebw)
{
    int i;
    if (!ebw) return;

    FS3EEmojiBoxWindow_Close(ebw);

    if (ebw->windowObj) {
        DisposeObject(ebw->windowObj);
        ebw->windowObj = NULL;
    }

    if (ebw->gridClass) {
        bdbprintf_freeclass("FSEBGridClass", ebw->gridClass);
        FreeClass(ebw->gridClass);
        ebw->gridClass = NULL;
    }
    if (ebw->srvGridClass) {
        bdbprintf_freeclass("FSECGridClass", ebw->srvGridClass);
        FreeClass(ebw->srvGridClass);
        ebw->srvGridClass = NULL;
    }
    /* the chooser is gone with windowObj: just free its labels */
    srv_free_chooser_nodes(ebw);
    ebw->srvGrid = ebw->srvChooser = ebw->srvScroller = NULL;
    ebw->srvLabel = ebw->srvLoadButton = NULL;

    /* ebw->dc is borrowed (see fs3eemojibox.h) -- not released here. */

    if (ChooserBase) {
        for (i = 0; i < FS3EEMOJIBOX_NUM_SETS; i++) {
            if (ebw->chooserNodes[i]) {
                FreeChooserNode(ebw->chooserNodes[i]);
                ebw->chooserNodes[i] = NULL;
            }
        }
    }
}

void FS3EEmojiBoxWindow_Open(FS3EEmojiBoxWindow *ebw)
{
    if (!ebw || !ebw->windowObj) return;

    if (ebw->window) {
        WindowToFront(ebw->window);
        ActivateWindow(ebw->window);
        return;
    }

    if (CurrentMainScreen)
        SetAttrs(ebw->windowObj, WA_CustomScreen, (ULONG)CurrentMainScreen, TAG_END);

    /* Server section from the current account/catalog. The window is
     * closed on account switch, so this is where a new server shows up. */
    srv_update_label(ebw);
    if (srv_catalog_changed_since_build(ebw)) {
        srv_build_chooser(ebw);
        srv_select_category(ebw, 0);
    }

    if (ebw->width > 0) {
        /* geometry saved before the server section existed */
        if (ebw->height < FSEBW_MIN_H) ebw->height = FSEBW_MIN_H;
        SetAttrs(ebw->windowObj,
                 WA_Left,   (ULONG)ebw->left,
                 WA_Top,    (ULONG)ebw->top,
                 WA_Width,  (ULONG)ebw->width,
                 WA_Height, (ULONG)ebw->height,
                 TAG_END);
    }
    /* update hexbox emoji at this level, else problem with init */
    FS3EEmojiBoxWindow_RefreshHexPreview(ebw);
    ebw->window = (struct Window *)DoMethod(ebw->windowObj, WM_OPEN, NULL);
    srv_sync(ebw);  /* laid out now: columns/rows -> scroller */
}

void FS3EEmojiBoxWindow_Close(FS3EEmojiBoxWindow *ebw)
{
    if (!ebw || !ebw->windowObj || !ebw->window) return;

    GetAttr(WA_Left,   ebw->windowObj, (ULONG *)&ebw->left);
    GetAttr(WA_Top,    ebw->windowObj, (ULONG *)&ebw->top);
    GetAttr(WA_Width,  ebw->windowObj, (ULONG *)&ebw->width);
    GetAttr(WA_Height, ebw->windowObj, (ULONG *)&ebw->height);

    DoMethod(ebw->windowObj, WM_CLOSE, NULL);
    ebw->window = NULL;
}

BOOL FS3EEmojiBoxWindow_HandleInput(FS3EEmojiBoxWindow *ebw)
{
    ULONG result;

    if (!ebw || !ebw->windowObj) return FALSE;
    if (!ebw->window) return TRUE;

    while ((result = DoMethod(ebw->windowObj, WM_HANDLEINPUT, NULL))
           != WMHI_LASTMSG)
    {
        switch (result & WMHI_CLASSMASK)
        {
            case WMHI_CLOSEWINDOW:
                FS3EEmojiBoxWindow_Close(ebw);
                return TRUE;

            case WMHI_NEWSIZE:
                if (ebw->gridGadget)
                    RefreshGList((struct Gadget *)ebw->gridGadget, ebw->window, NULL, 1);
                srv_sync(ebw);
                if (ebw->srvGrid)
                    RefreshGList((struct Gadget *)ebw->srvGrid, ebw->window, NULL, 1);
                break;

            // case WMHI_VANILLAKEY:
            // {
            //     ULONG key = result & 0x00FF;
            //     if (key == 0x1b) { /* Esc closes the popup */
            //         FS3EEmojiBoxWindow_Close(ebw);
            //         return TRUE;
            //     }
            //     break;
            // }

            case WMHI_RAWKEY:
            {
                ULONG key = result & 0x07f;
                ULONG isUp = (result & 0x080);
                ULONG qualifiers=0;

                GetAttr(WINDOW_Qualifier,ebw->windowObj,&qualifiers);
                if (key == 0x45 && isUp) { /* Esc */
                     FS3EEmojiBoxWindow_Close(ebw);
                    return TRUE;
                }

                /* mouse wheel: scroll the server emoji table */
                if (!isUp && (key == 0x7a || key == 0x7b)) {
                    FSECGridInst *si = srv_inst(ebw);
                    if (si) srv_set_top(ebw, si->topRow + (key == 0x7a ? -1 : 1));
                }

                if(!isUp && key>=0x50 && key<=0x59 && app->tootView.window)
                {
                    FS3EEmojiBox_HandleFKey(ebw,
                            app->tootView.bodyEditor,key, qualifiers, app->tootView.window);
                }

            }
                break;
            case WMHI_GADGETUP:
            {
                ULONG gadId = result & WMHI_GADGETMASK;

                if (gadId == GID_EMOJIBOX_CHOOSER) {
                    /* Switch emoji set -- purely local to this window,
                     * handled inline like FS3ETootView_UpdateCharCount is. */
                    ULONG newIdx = 0;
                    if (ebw->chooser)
                        GetAttr(CHOOSER_Active, ebw->chooser, &newIdx);
                    if ((int)newIdx < FS3EEMOJIBOX_NUM_SETS &&
                        (int)newIdx != ebw->currentSetIdx)
                    {
                        ebw->currentSetIdx = (int)newIdx;
                        if (ebw->gridGadget)
                            SetGadgetAttrs((struct Gadget *)ebw->gridGadget,
                                ebw->window, NULL,
                                FSEB_EmojiSet, (ULONG)emojiSets[newIdx].emojis,
                                TAG_DONE);
                    }
                }

                else if (gadId == GID_EMOJIBOX_SRV_CHOOSER) {
                    FSECGridInst *si = srv_inst(ebw);
                    ULONG c = 0;
                    GetAttr(CHOOSER_Active, ebw->srvChooser, &c);
                    if (si && app->customEmojis &&
                        c < FS3EEmojiCat_CategoryCount(app->customEmojis) &&
                        c != si->category)
                        srv_select_category(ebw, c);
                }
                else if (gadId == GID_EMOJIBOX_SRV_LOAD) {
                    srv_load_visible(ebw);
                }

                /* GID_EMOJIBOX_GRID (a cell was clicked) is a cross-cutting
                 * concern -- this window doesn't know or care where the
                 * emoji should end up, so leave it for the central
                 * dispatch (friendsh3ep.c) via the BoopsiDelay queue,
                 * same as every other gadget in this app. */
                BoopsiDelay_BeginMessage(DelayQueue, gadId);
                BoopsiDelay_AddTag(DelayQueue, GA_Selected, 0);
                BoopsiDelay_EndMessage(DelayQueue);
                break;
            }

            default:
                break;
        }
    }

    return TRUE;
}

ULONG FS3EEmojiBoxWindow_GetSignalMask(FS3EEmojiBoxWindow *ebw)
{
    if (!ebw || !ebw->window) return 0;
    return (1L << ebw->window->UserPort->mp_SigBit);
}

void FS3EEmojiBoxWindow_GetWindowPos(FS3EEmojiBoxWindow *ebw)
{
    if (!ebw || !ebw->windowObj || !ebw->window) return;

    GetAttr(WA_Left,   ebw->windowObj, (ULONG *)&ebw->left);
    GetAttr(WA_Top,    ebw->windowObj, (ULONG *)&ebw->top);
    GetAttr(WA_Width,  ebw->windowObj, (ULONG *)&ebw->width);
    GetAttr(WA_Height, ebw->windowObj, (ULONG *)&ebw->height);
}

void FS3EEmojiBoxWindow_FlushPendingRender(FS3EEmojiBoxWindow *ebw)
{
    if (s_pendingSrvRender) {
        s_pendingSrvRender = FALSE;
        if (ebw && ebw->window && ebw->srvGrid)
            RefreshGList((struct Gadget *)ebw->srvGrid, ebw->window, NULL, 1);
    }
    if (!s_pendingGridRender) return;
    s_pendingGridRender = FALSE;
    if (!ebw || !ebw->window || !ebw->gridGadget) return;
    RefreshGList((struct Gadget *)ebw->gridGadget, ebw->window, NULL, 1);
}

const char *FS3EEmojiBoxWindow_GetClickedUTF8(FS3EEmojiBoxWindow *ebw)
{
    ULONG cidx = (ULONG)(-1);
    int setIdx;

    if (!ebw || !ebw->gridGadget) return NULL;

    GetAttr(FSEB_ClickedIdx, ebw->gridGadget, &cidx);
    if (cidx >= 40) return NULL;

    setIdx = ebw->currentSetIdx;
    if (setIdx < 0 || setIdx >= FS3EEMOJIBOX_NUM_SETS) setIdx = 0;

    return emojiSets[setIdx].emojis[cidx];
}

/* =========================================================================
 * "Unicode Hex:" field -- parse + UTF-8 encode + live preview/insert.
 * Ported from EmojiGear's EmojiBoxWindow_DecodeHex, adapted from
 * UniTextEditor's UTED_Text to string.gadget's STRINGA_TextVal (a pointer
 * to the gadget's own buffer -- no FreeVec needed, unlike UTED_Text) and
 * simplified: STRINGA_HookType/SHK_HEXIDECIMAL already restricts what the
 * field can contain to hex digits, so there is no "U+"/"0x" prefix or
 * stray-character case left to parse around.
 * =========================================================================
 */
BOOL FS3EEmojiBoxWindow_GetHexUTF8(FS3EEmojiBoxWindow *ebw, char *outBuf)
{
    STRPTR text = NULL;
    const char *s;
    ULONG cp = 0;
    int i, n;

    outBuf[0] = ' ';
    outBuf[1] = '\0';

    if (!ebw || !ebw->hexEditor) return FALSE;
    GetAttr(STRINGA_TextVal, ebw->hexEditor, (ULONG *)&text);
    s = (const char *)text;
    if (!s || !s[0]) return FALSE;

    for (i = 0, n = 0; s[i] && n < 6; i++, n++) {
        char c = s[i];
        ULONG digit;
        if      (c >= '0' && c <= '9') digit = (ULONG)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (ULONG)(10 + c - 'a');
        else if (c >= 'A' && c <= 'F') digit = (ULONG)(10 + c - 'A');
        else return FALSE;
        cp = (cp << 4) | digit;
    }
    if (n == 0) return FALSE;

    /* Reject surrogate halves (not valid standalone codepoints) and
     * anything beyond Unicode's own range. */
    if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return FALSE;

    if (cp < 0x80) {
        outBuf[0] = (char)cp;
        outBuf[1] = '\0';
    } else if (cp < 0x800) {
        outBuf[0] = (char)(0xC0 | (cp >> 6));
        outBuf[1] = (char)(0x80 | (cp & 0x3F));
        outBuf[2] = '\0';
    } else if (cp < 0x10000) {
        outBuf[0] = (char)(0xE0 | (cp >> 12));
        outBuf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        outBuf[2] = (char)(0x80 | (cp & 0x3F));
        outBuf[3] = '\0';
    } else {
        outBuf[0] = (char)(0xF0 | (cp >> 18));
        outBuf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        outBuf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        outBuf[3] = (char)(0x80 | (cp & 0x3F));
        outBuf[4] = '\0';
    }
    return TRUE;
}

/* Re-decodes the hex field and refreshes the preview button's glyph.
 * Called from friendsh3ep.c's GID_EMOJIBOX_HEXEDITOR case, itself reached
 * on every keystroke via STRINGA_InterimUpdates. */
void FS3EEmojiBoxWindow_RefreshHexPreview(FS3EEmojiBoxWindow *ebw)
{
    char utf8buf[8];

    if (!ebw || !ebw->hexButton) return;

    FS3EEmojiBoxWindow_GetHexUTF8(ebw, utf8buf);

    SetGadgetAttrs((struct Gadget *)ebw->hexButton, ebw->window, NULL,
                   GA_Text, (ULONG)utf8buf, TAG_END);
    if (ebw->window)
        RefreshGadgets((struct Gadget *)ebw->hexButton, ebw->window, NULL);
}


BOOL FS3EEmojiBox_HandleFKey(FS3EEmojiBoxWindow *ebw, Object *editor, ULONG code, ULONG qualifiers,
                         struct Window *win)
{
    ULONG idx;
    int setIdx;
    const char *emoji;

    if (code < EMOJIBOX_RAWKEY_F1 || code > EMOJIBOX_RAWKEY_F10)
        return FALSE;
    if (!ebw || !editor)
        return FALSE;

    idx = code - EMOJIBOX_RAWKEY_F1;
    if (qualifiers & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) idx += 10;
    if (qualifiers & IEQUALIFIER_CONTROL)                        idx += 20;

    setIdx = ebw->currentSetIdx;
    if (setIdx < 0 || setIdx >= FS3EEMOJIBOX_NUM_SETS) setIdx = 0;
    emoji = emojiSets[setIdx].emojis[idx];
    if (!emoji) return FALSE;

    SetGadgetAttrs(editor, win, NULL,
                   UTED_InsertText, (ULONG)emoji,
                   TAG_END);
    return TRUE;
}

