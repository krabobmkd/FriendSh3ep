/*
 * fs3etbdefaultbtn.c -- see fs3etbdefaultbtn.h for why these exist.
 *
 * Close/iconify/altpos/depth: indexed 18x20 pixel tables, a copy of the
 * themes' elquatroicons18.iff, given to penmap.image which remaps them to
 * the screen.
 *
 * Deck row: 10x10 glyphs as 2-byte width, 2-byte height (big-endian
 * UWORDs), followed by width*height pen indices, drawn into a bitmap.image
 * sheet (see FS3ETBDefaultBtn_CreateDeck). Pen 0 is transparent, pen 1
 * dark (the glyph, or its outline), 2 white, 3 red, 4 green.
 */

#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/classusr.h>
#include <intuition/imageclass.h>
#include <images/penmap.h>
#include <images/bitmap.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <string.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/bitmap.h>
#include <proto/intuition.h>
#include <proto/penmap.h>
#include <utility/tagitem.h>

#include "fs3etbdefaultbtn.h"

extern struct Library *PenMapBase;
extern struct Library *BitMapBase;

#define TB_CELL_W 18
#define TB_CELL_H 20

/* penmap.image data: UWORD width and height, then one palette index per
 * pixel. A struct, because penmap needs it WORD aligned. */
typedef struct {
    UWORD width, height;
    UBYTE pixels[TB_CELL_W * TB_CELL_H];
} TBGlyphData;

/* PENMAP_Palette: color count, then that many RGB32 triplets. The first
 * triplet is index 0, so it must be there even though it is transparent. */
#define C32(c)       ((ULONG)(c) * 0x01010101UL)
#define RGB32(r,g,b) C32(r), C32(g), C32(b)
static const ULONG tbGlyphPalette[] = {
    16,
    RGB32(0xFF,0x99,0x60), /*  0: transparent */
    RGB32(0x78,0xDA,0x4C), /*  1 */
    RGB32(0xF3,0x23,0x31), /*  2 */
    RGB32(0xFA,0x39,0x46), /*  3 */
    RGB32(0xE2,0x3E,0xE2), /*  4 */
    RGB32(0xEC,0x48,0xEC), /*  5 */
    RGB32(0x86,0xE8,0x5A), /*  6 */
    RGB32(0x00,0x00,0x00), /*  7 */
    RGB32(0xE2,0xE2,0x3E), /*  8 */
    RGB32(0xEB,0xEB,0x47), /*  9 */
    RGB32(0xB9,0xB9,0xB9), /* 10 */
    RGB32(0xB5,0xEC,0x94), /* 11 */
    RGB32(0xFF,0x8E,0xF4), /* 12 */
    RGB32(0xFF,0xF4,0x8E), /* 13 */
    RGB32(0xD5,0xD5,0xD5), /* 14 */
    RGB32(0xF8,0xF0,0xF0), /* 15 */
};

/* Deck row (LED/scroll-up/play-mode): same pens 1/2, plus 3 = red
 * (network LED on, play-mode off) and 4 = green (play-mode on). Selected glyphs are white (or red) filled
 * with a pen-1 dark outline so they read on light and dark bars alike. */
static const ULONG deckGlyphPalette[] = {
    4,
    0x00000000, 0x00000000, 0x00000000, /* 1: dark / outline */
    0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, /* 2: white fill     */
    0xFFFFFFFF, 0x22222222, 0x22222222, /* 3: red   -- LED on, play-mode off */
    0x22222222, 0xDDDDDDDD, 0x22222222, /* 4: green -- play-mode on          */
};

static const TBGlyphData closeNormalData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7,15,15,15,15,15,15, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7,15,14,14,14,14,15, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7,15,14,14,14,14,15, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7,15,14,14,14,14,15, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7,15,15,15,15,15,15, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7,15,15,15,15,15,15, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };
static const TBGlyphData closeSelectedData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 3, 3, 3, 3, 3, 3, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 3, 2, 2, 2, 2, 3, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 3, 2, 2, 2, 2, 3, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 3, 2, 2, 2, 2, 3, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 3, 3, 3, 3, 3, 3, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 3, 3, 3, 3, 3, 3, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };

static const TBGlyphData iconifyNormalData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 7,15,15,15,15,15,15,15,15,15,15,15,14, 7, 0, 0,
     0, 0, 7,15,10,10,10,10,14,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,10,10,10,10,14,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,10,10,10,10,14,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,10,10,10,10,14,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,10,10,10,10,14,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,10,10,10,10,14,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7,15,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7,15,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7,15,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7,15,14,14,14,14,14,10, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7,15,15,15,15,15,15,14, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };
static const TBGlyphData iconifySelectedData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 7,13,13,13,13,13,13,13,13,13,13,13,13, 7, 0, 0,
     0, 0, 7,13, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,13, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,13, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,13, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,13, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,13, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7,13, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7,13, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7,13, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7,13, 9, 9, 9, 9, 9, 8, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7,13,13,13,13,13,13,13, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };

static const TBGlyphData altposNormalData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7,15,15,15,15,15,15,15, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7,10,10,10,10,10,10,15, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7,10,10,10,10,10,10,15, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7,10,10,10,10,10,10,15, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7,10,10,10,10,10,10,15, 7, 0, 0,
     0, 0, 7,15,15,15,15,15,14,14,14,14,14,14,15, 7, 0, 0,
     0, 0, 7,15,14,14,14,14,14,14,14,14,14,14,15, 7, 0, 0,
     0, 0, 7,15,14,14,14,14,14,14,14,14,14,14,15, 7, 0, 0,
     0, 0, 7,15,14,14,14,14,14,14,14,14,14,14,15, 7, 0, 0,
     0, 0, 7,15,14,14,14,14,14,14,14,14,14,14,15, 7, 0, 0,
     0, 0, 7,15,14,14,14,14,14,14,14,14,14,14,15, 7, 0, 0,
     0, 0, 7,14,10,10,10,10,10,10,10,10,10,10,14, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };
static const TBGlyphData altposSelectedData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7,12,12,12,12,12,12,12, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7, 4, 4, 4, 4, 4, 4,12, 7, 0, 0,
     0, 0, 7,15,14,14,15, 7, 4, 4, 4, 4, 4, 4,12, 7, 0, 0,
     0, 0, 7,15,15,15,15, 7, 4, 4, 4, 4, 4, 4,12, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 4, 4, 4, 4, 4, 4,12, 7, 0, 0,
     0, 0, 7,12,12,12,12,12, 5, 5, 5, 5, 5, 5,12, 7, 0, 0,
     0, 0, 7,12, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,12, 7, 0, 0,
     0, 0, 7,12, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,12, 7, 0, 0,
     0, 0, 7,12, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,12, 7, 0, 0,
     0, 0, 7,12, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,12, 7, 0, 0,
     0, 0, 7,12, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,12, 7, 0, 0,
     0, 0, 7,12,12,12,12,12,12,12,12,12,12,12,12, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };

static const TBGlyphData depthNormalData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,15,15,15,15,15,15,15, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,15,10,10,10,10,10,14, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,15,10,10,10,10,10,14, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,15,10,10,10,10,10,14, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,15,14,14,14, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 7,14,14,14,14, 7,15,15,15,15,15,15,15, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7,15,14,14,14,10,10,15, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,14,10,10,10,10,14,15, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,15,14,14,14,14,14,15, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,15,15,15,15,15,15,15, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,15,15,15,15,15,15,15, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };
static const TBGlyphData depthSelectedData = { TB_CELL_W, TB_CELL_H, {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,11,11,11,11,11,11,11, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,11, 1, 1, 1, 1, 1,11, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,11, 1, 1, 1, 1, 1,11, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,11, 1, 1, 1, 1, 1,11, 7, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 7,11,11,11,11, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 7,11,11,11,11, 7,11,11,11,11,11,11,11, 7, 0, 0,
     0, 0, 7, 7, 7, 7, 7, 7,11, 6, 6, 6, 1, 1,11, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,11, 1, 1, 1, 1, 6,11, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,11, 6, 6, 6, 6, 6,11, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,11, 6, 6, 6, 6, 6,11, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7,11,11,11,11,11,11,11, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
} };

typedef struct {
    const UBYTE *normal;
    const UBYTE *selected;
} FS3ETBGlyph;

/* Same order as GID_TITLEBAR_CLOSE/ICONIFY/ALTPOS/DEPTH -- see
 * FS3ESTYLE_TBBUTTON_COUNT and FS3EStyle_SyncTitleBarButtons. */
static const struct {
    const TBGlyphData *normal, *selected;
} tbGlyphs[FS3ESTYLE_TBBUTTON_COUNT] = {
    { &closeNormalData, &closeSelectedData },
    { &iconifyNormalData, &iconifySelectedData },
    { &altposNormalData, &altposSelectedData },
    { &depthNormalData, &depthSelectedData },
};

void FS3ETBDefaultBtn_Create(FS3EStyle *st, struct Screen *scr)
{
    struct Image **out;
    int i;

    if (!st || !scr || !PenMapBase) return;
    out = st->tbDefaultImages;

    for (i = 0; i < FS3ESTYLE_TBBUTTON_COUNT; i++) {
        if (out[i]) continue; /* already built -- persistent, keep it */

        /* PENMAP_MaskBlit's mask is every pixel whose *screen* pen isn't 0,
         * so index 0 must map to pen 0 whatever the screen's BACKGROUNDPEN
         * is: hence both BGPen tags, which must come before PENMAP_Screen. */
        out[i] = (struct Image *)NewObject(PENMAP_GetClass(), NULL,
            PENMAP_RenderBGPen, 0,
            PENMAP_SelectBGPen, 0,
            PENMAP_RenderData,  (ULONG)tbGlyphs[i].normal,
            PENMAP_SelectData,  (ULONG)tbGlyphs[i].selected,
            PENMAP_Palette,     (ULONG)tbGlyphPalette,
            PENMAP_Screen,      (ULONG)scr,
            PENMAP_ColorMap,    (ULONG)scr->ViewPort.ColorMap,
            PENMAP_Transparent, TRUE,
            PENMAP_MaskBlit,    TRUE,
            TAG_END);
        if (out[i]) {
            st->tbDefaultButtonWidth  = TB_CELL_W;
            st->tbDefaultButtonHeight = TB_CELL_H;
        }
    }
}

void FS3ETBDefaultBtn_Dispose(FS3EStyle *st)
{
    int i;
    if (!st) return;
    for (i = 0; i < FS3ESTYLE_TBBUTTON_COUNT; i++) {
        if (st->tbDefaultImages[i]) {
            DisposeObject((Object *)st->tbDefaultImages[i]);
            st->tbDefaultImages[i] = NULL;
        }
    }
    st->tbDefaultButtonWidth  = 0;
    st->tbDefaultButtonHeight = 0;
}

/* Deck glyphs are 10x10.
 * Square pixels assumed (no hires 2:1 compensation). Selected renders are
 * the same shape with a pen-1 outline (generated from the normal masks). */
#define DECKGLYPH_HDR 0,10, 0,10

/* playMode: play/pause toggle -- green right-pointing "play" triangle in
 * the normal render, red square when GA_Selected (fs3eaction.c's playing
 * state shows the selected render as "stop"). Arrays below are listed
 * selected-first. */
static const UBYTE playModeSelectedData[] = {
    DECKGLYPH_HDR,
    0,0,0,0,0,0,0,0,0,0,
    0,1,1,1,1,1,1,1,1,0,
    0,1,3,3,3,3,3,3,1,0,
    0,1,3,3,3,3,3,3,1,0,
    0,1,3,3,3,3,3,3,1,0,
    0,1,3,3,3,3,3,3,1,0,
    0,1,3,3,3,3,3,3,1,0,
    0,1,3,3,3,3,3,3,1,0,
    0,1,1,1,1,1,1,1,1,0,
    0,0,0,0,0,0,0,0,0,0,
};
static const UBYTE playModeNormalData[] = {
    DECKGLYPH_HDR,
    0,1,0,0,0,0,0,0,0,0,
    0,1,1,1,0,0,0,0,0,0,
    0,1,4,4,1,1,0,0,0,0,
    0,1,4,4,4,4,1,1,0,0,
    0,1,4,4,4,4,4,4,1,0,
    0,1,4,4,4,4,4,4,1,0,
    0,1,4,4,4,4,1,1,0,0,
    0,1,4,4,1,1,0,0,0,0,
    0,1,1,1,0,0,0,0,0,0,
    0,1,0,0,0,0,0,0,0,0,
};

/* scrollUp: an upward arrow ("scroll to top") */
static const UBYTE scrollUpNormalData[] = {
    DECKGLYPH_HDR,
    0,0,0,0,1,1,0,0,0,0,
    0,0,0,1,1,1,1,0,0,0,
    0,0,1,1,1,1,1,1,0,0,
    0,1,1,1,1,1,1,1,1,0,
    1,1,1,1,1,1,1,1,1,1,
    0,0,0,1,1,1,1,0,0,0,
    0,0,0,1,1,1,1,0,0,0,
    0,0,0,1,1,1,1,0,0,0,
    0,0,0,1,1,1,1,0,0,0,
    0,0,0,1,1,1,1,0,0,0,
};
static const UBYTE scrollUpSelectedData[] = {
    DECKGLYPH_HDR,
    0,0,0,0,1,1,0,0,0,0,
    0,0,0,1,2,2,1,0,0,0,
    0,0,1,2,2,2,2,1,0,0,
    0,1,2,2,2,2,2,2,1,0,
    1,1,1,2,2,2,2,1,1,1,
    0,0,0,1,2,2,1,0,0,0,
    0,0,0,1,2,2,1,0,0,0,
    0,0,0,1,2,2,1,0,0,0,
    0,0,0,1,2,2,1,0,0,0,
    0,0,0,1,1,1,1,0,0,0,
};

/* back: a left-pointing arrow ("previous page", see FS3EApp_HistoryBack)
 * -- the scrollUp arrow above transposed, same outlined/dark state pair. */
static const UBYTE backNormalData[] = {
    DECKGLYPH_HDR,
    0,0,0,0,1,0,0,0,0,0,
    0,0,0,1,1,0,0,0,0,0,
    0,0,1,1,1,0,0,0,0,0,
    0,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,
    0,1,1,1,1,1,1,1,1,1,
    0,0,1,1,1,0,0,0,0,0,
    0,0,0,1,1,0,0,0,0,0,
    0,0,0,0,1,0,0,0,0,0,
};
static const UBYTE backSelectedData[] = {
    DECKGLYPH_HDR,
    0,0,0,0,1,0,0,0,0,0,
    0,0,0,1,1,0,0,0,0,0,
    0,0,1,2,1,0,0,0,0,0,
    0,1,2,2,2,1,1,1,1,1,
    1,2,2,2,2,2,2,2,2,1,
    1,2,2,2,2,2,2,2,2,1,
    0,1,2,2,2,1,1,1,1,1,
    0,0,1,2,1,0,0,0,0,0,
    0,0,0,1,1,0,0,0,0,0,
    0,0,0,0,1,0,0,0,0,0,
};

/* refresh: a clockwise circular arrow (same as F5). */
static const UBYTE refreshNormalData[] = {
    DECKGLYPH_HDR,
    0,0,0,1,1,1,1,0,0,1,
    0,0,1,1,1,1,1,1,1,1,
    0,1,1,1,0,0,0,1,1,1,
    1,1,1,0,0,0,1,1,1,1,
    1,1,0,0,0,0,0,0,0,0,
    1,1,0,0,0,0,0,0,0,0,
    1,1,1,0,0,0,0,1,1,1,
    0,1,1,1,0,0,1,1,1,0,
    0,0,1,1,1,1,1,1,0,0,
    0,0,0,1,1,1,1,0,0,0,
};
static const UBYTE refreshSelectedData[] = {
    DECKGLYPH_HDR,
    0,0,1,1,1,1,1,0,1,1,
    0,1,2,2,2,2,2,1,2,1,
    1,2,2,1,1,1,2,2,2,1,
    1,2,1,0,1,2,2,2,2,1,
    1,2,1,0,1,1,1,1,1,1,
    1,2,1,0,0,0,0,0,0,0,
    1,2,1,0,0,0,1,1,1,0,
    1,2,2,1,1,1,2,2,1,0,
    0,1,2,2,2,2,2,1,0,0,
    0,0,1,1,1,1,1,0,0,0,
};

/* networkLed: a round LED -- dark when off, red with a dark rim when on
 * (GA_Selected, see FS3EApp's network LED update in friendsh3ep.c) */
static const UBYTE networkLedNormalData[] = {
    DECKGLYPH_HDR,
    0,0,0,1,1,1,1,0,0,0,
    0,0,1,1,1,1,1,1,0,0,
    0,1,1,1,1,1,1,1,1,0,
    1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,
    0,1,1,1,1,1,1,1,1,0,
    0,0,1,1,1,1,1,1,0,0,
    0,0,0,1,1,1,1,0,0,0,
};
static const UBYTE networkLedSelectedData[] = {
    DECKGLYPH_HDR,
    0,0,0,1,1,1,1,0,0,0,
    0,0,1,3,3,3,3,1,0,0,
    0,1,3,3,3,3,3,3,1,0,
    1,3,3,3,3,3,3,3,3,1,
    1,3,3,3,3,3,3,3,3,1,
    1,3,3,3,3,3,3,3,3,1,
    1,3,3,3,3,3,3,3,3,1,
    0,1,3,3,3,3,3,3,1,0,
    0,0,1,3,3,3,3,1,0,0,
    0,0,0,1,1,1,1,0,0,0,
};

/* Same order as FS3ESTYLE_BTDECK_PLAYMODE/SCROLLUP/NETWORKLED/BACK/REFRESH -- see
 * FS3ESTYLE_BTDECK_COUNT and FS3EStyle_SyncTitleBarDeckButtons. */
static const FS3ETBGlyph tbDeckGlyphs[FS3ESTYLE_BTDECK_COUNT] = {
    { playModeNormalData,   playModeSelectedData },
    { scrollUpSelectedData, scrollUpNormalData },   /* inverted: outlined white arrow at rest, dark when pressed */
    { networkLedNormalData, networkLedSelectedData },
    { backSelectedData,     backNormalData },       /* inverted, same as scrollUp */
    { refreshSelectedData,  refreshNormalData },    /* inverted, same as scrollUp */
};

/* Sheet layout, same as a theme's btdeck.iff: 2 columns (normal |
 * selected) x FS3ESTYLE_BTDECK_COUNT rows of DECK_CELL x DECK_CELL cells.
 * 64 pixels wide so a mask row is 8 bytes -- a modulo both planar (64-bit
 * fetch aligned) and RTG friend bitmaps agree on for the mask blit. */
#define DECK_CELL     10
#define DECK_SHEET_W  64
#define DECK_SHEET_H  (DECK_CELL * FS3ESTYLE_BTDECK_COUNT)

static void deck_free_sheet(FS3EStyle *st)
{
    int i;

    if (st->btDeckDefaultCM) {
        for (i = 0; i < 5; i++)
            if (st->btDeckDefaultPens[i] >= 0)
                ReleasePen(st->btDeckDefaultCM, (ULONG)st->btDeckDefaultPens[i]);
        st->btDeckDefaultCM = NULL;
    }
    if (st->btDeckDefaultMask) {
        FreeRaster(st->btDeckDefaultMask, DECK_SHEET_W, DECK_SHEET_H);
        st->btDeckDefaultMask = NULL;
    }
    if (st->btDeckDefaultBitMap) {
        FreeBitMap(st->btDeckDefaultBitMap);
        st->btDeckDefaultBitMap = NULL;
    }
}

void FS3ETBDefaultBtn_CreateDeck(FS3EStyle *st, struct Screen *scr)
{
    struct Image  **out;
    struct RastPort rp;
    ULONG           depth, rowBytes, i;
    int             state;
    UBYTE           chunky[DECK_SHEET_W * DECK_SHEET_H]; /* screen pens */

    if (!st || !scr || !BitMapBase) return;
    if (st->btDeckDefaultBitMap) return; /* already built -- persistent, keep it */
    out = st->btDeckDefaultImages;

    for (i = 0; i < 5; i++) st->btDeckDefaultPens[i] = -1;

    depth = GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH);
    st->btDeckDefaultBitMap = AllocBitMap(DECK_SHEET_W, DECK_SHEET_H, depth,
                                          BMF_CLEAR, scr->RastPort.BitMap);
    st->btDeckDefaultMask   = AllocRaster(DECK_SHEET_W, DECK_SHEET_H);
    if (!st->btDeckDefaultBitMap || !st->btDeckDefaultMask) {
        deck_free_sheet(st);
        return;
    }
    memset(st->btDeckDefaultMask, 0, RASSIZE(DECK_SHEET_W, DECK_SHEET_H));
    rowBytes = RASSIZE(DECK_SHEET_W, 1);

    /* Closest screen pen per palette entry (pen 0 stays transparent). A
     * pen ObtainBestPen() can't provide just leaves those pixels out. */
    st->btDeckDefaultCM = scr->ViewPort.ColorMap;
    for (i = 1; i <= deckGlyphPalette[0] && i < 5; i++) {
        const ULONG *rgb = &deckGlyphPalette[1 + (i - 1) * 3];
        st->btDeckDefaultPens[i] = ObtainBestPen(st->btDeckDefaultCM,
                                       rgb[0], rgb[1], rgb[2],
                                       OBP_Precision, PRECISION_IMAGE,
                                       TAG_END);
    }

    memset(chunky, 0, sizeof(chunky));
    for (i = 0; i < FS3ESTYLE_BTDECK_COUNT; i++) {
        for (state = 0; state < 2; state++) {
            const UBYTE *data = state ? tbDeckGlyphs[i].selected : tbDeckGlyphs[i].normal;
            UWORD        w    = (UWORD)((data[0] << 8) | data[1]);
            UWORD        h    = (UWORD)((data[2] << 8) | data[3]);
            const UBYTE *px   = data + 4;
            WORD         ox   = (WORD)(state * DECK_CELL);
            WORD         oy   = (WORD)(i * DECK_CELL);
            UWORD        x, y;

            for (y = 0; y < h && y < DECK_CELL; y++) {
                for (x = 0; x < w && x < DECK_CELL; x++) {
                    UBYTE pen = px[y * w + x];
                    WORD  sx  = (WORD)(ox + x), sy = (WORD)(oy + y);

                    if (pen == 0 || pen >= 5 || st->btDeckDefaultPens[pen] < 0) continue;
                    chunky[sy * DECK_SHEET_W + sx] = (UBYTE)st->btDeckDefaultPens[pen];
                    st->btDeckDefaultMask[sy * rowBytes + (sx >> 3)] |= (UBYTE)(0x80 >> (sx & 7));
                }
            }
        }
    }

    InitRastPort(&rp);
    rp.BitMap = st->btDeckDefaultBitMap;
    WriteChunkyPixels(&rp, 0, 0, DECK_SHEET_W - 1, DECK_SHEET_H - 1,
                      chunky, DECK_SHEET_W);

    /* Same tags as the theme's btDeckImages[] (fs3estyle.c), one shared
     * mask plane addressed through the per-state offsets. */
    for (i = 0; i < FS3ESTYLE_BTDECK_COUNT; i++) {
        out[i] = (struct Image *)NewObject(BITMAP_GetClass(), NULL,
            BITMAP_BitMap,          (ULONG)st->btDeckDefaultBitMap,
            BITMAP_Width,           DECK_CELL,
            BITMAP_Height,          DECK_CELL,
            BITMAP_OffsetX,         0,
            BITMAP_OffsetY,         i * DECK_CELL,
            BITMAP_MaskPlane,       (ULONG)st->btDeckDefaultMask,
            BITMAP_SelectBitMap,    (ULONG)st->btDeckDefaultBitMap,
            BITMAP_SelectWidth,     DECK_CELL,
            BITMAP_SelectHeight,    DECK_CELL,
            BITMAP_SelectOffsetX,   DECK_CELL,
            BITMAP_SelectOffsetY,   i * DECK_CELL,
            BITMAP_SelectMaskPlane, (ULONG)st->btDeckDefaultMask,
            BITMAP_Masking,         TRUE,
            TAG_DONE);
    }
}

void FS3ETBDefaultBtn_DisposeDeck(FS3EStyle *st)
{
    int i;
    if (!st) return;
    for (i = 0; i < FS3ESTYLE_BTDECK_COUNT; i++) {
        if (st->btDeckDefaultImages[i]) {
            DisposeObject((Object *)st->btDeckDefaultImages[i]);
            st->btDeckDefaultImages[i] = NULL;
        }
    }
    deck_free_sheet(st);
}
