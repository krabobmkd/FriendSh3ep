/*
 * bmimage.c - bitmap image loader via picture.datatype for FriendSh3ep.
 *
 * $VER: bmimage.c 1.2 (06.07.2026)
 * Copyright (C) 2026 FriendSh3ep contributors. All rights reserved.
 *
 * See bmimage.h for the public interface and lifecycle documentation.
 *
 * datatypes.library v44 is opened and closed via libraryTable in friendsh3ep.c.
 *
 * PDTA_DestBitMap (screen-remapped) is preferred over PDTA_BitMap (raw).
 * When screen==NULL, no remapping is requested and PDTA_BitMap is returned.
 * PDTA_FreeSourceBitMap is set so picture.datatype discards the intermediate
 * decoded bitmap after remapping, saving memory.
 *
 * img->bitmap is owned by the datatype object (dtObject) and must NOT be
 * passed to FreeBitMap().  It becomes invalid after BmImage_Unload().
 *
 * img->mask (PDTA_MaskPlane) is picture.datatype's own transparency mask,
 * generated from the source's transparent colour (e.g. a PNG palette entry
 * flagged transparent) or alpha channel.  Also owned by dtObject; NULL when
 * the source has no transparency.  BmImage_LoadScaled's BMP round-trip
 * (see below) does not carry this through -- BMP has no such channel, and
 * no current caller needs it.
 *
 * BmImage_LoadScaled pipeline -- bypasses PDTM_SCALE (known OS bugs) *and*
 * a source-less in-memory picture.datatype object (doesn't work on OS3):
 *
 *   1. bmimage_scale_read_source_rgb() opens the source file forced to
 *      truecolor (PDTA_DestMode=PMODE_V43, PDTA_Remap=FALSE) and reads its
 *      native-size pixels into an AllocVec'd PBPAFMT_RGB (3 bytes/pixel)
 *      buffer via PDTM_READPIXELARRAY -- the technique in
 *      amigatests/testcase_scalepixelarray/datatypebmRGB.c.
 *   2. bmimage_halve_rgb() repeatedly box-average-halves that buffer
 *      ((A+B+C+D)>>2 per channel, no multiply) until neither axis is more
 *      than 2x the aspect-fit target size -- same pyramid pre-downscale as
 *      blit_bgra_to_rgba_HQ() in libutf8rastport/utf8rastport.c.
 *   3. bmimage_scale_rgb_nearest() resamples the (by then close-to-target)
 *      buffer in plain C (fixed-point nearest-neighbor) to the exact
 *      aspect-fit target size.
 *   4. bmimage_write_bmp() hand-writes that buffer to disk as a minimal
 *      24bpp BI_RGB Windows BMP -- a format close enough to raw RGB that no
 *      BMP library is needed, and one every picture.datatype install can
 *      read back from a real file (unlike a source-less object).
 *   5. bmimage_open_file_to_screen() opens that BMP exactly like any other
 *      image file (same code BmImage_Load uses) to get the screen-remapped
 *      bitmap.
 *
 * The BMP thumbnail is named "<filePath>.<targetWidth>x<targetHeight>.bmp"
 * and left on disk: it is itself a cache keyed by the *requested* box size
 * (known before decoding the source), so a repeat BmImage_LoadScaled() call
 * with the same path/target size skips straight to step 4. It lives next to
 * the source file, so a source path inside network_fs3e's managed cache
 * directory (fs3enet_cache.h) gets the thumbnail swept up for free whenever
 * that directory is flushed -- no separate cache bookkeeping needed here.
 *
 * NOTE on PDTM_READPIXELARRAY: datatypebmRGB.c found that DoDTMethod()/
 * DoDTMethodA() freeze the machine for this method; the generic alib
 * DoMethod() works. bmimage_scale_read_source_rgb() uses DoMethod() for
 * this reason -- do not "simplify" that back to DoDTMethod().
 */

#include "bmimage.h"
#include "rgbscale.h"

#include <string.h>
#include <stdio.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/alib.h>

#include <dos/dos.h>
#include <proto/dos.h>

#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>

#include "compilers.h"
#include "bdbprintf.h"
#include <proto/datatypes.h>

#include "friendsh3ep.h"
/* DataTypesBase is defined and opened via libraryTable in friendsh3ep.c. */
extern struct Library *DataTypesBase;

/* -------------------------------------------------------------------------- */

BOOL BmImage_Init(BmImage *img, const char *path)
{
    ULONG len;
    char *copy;

    if (!img) return FALSE;
    memset(img, 0, sizeof(*img));

    if (!path || path[0] == '\0') {
        img->error = BMIMAGE_ERR_NO_PATH;
        return FALSE;
    }

    len  = (ULONG)strlen(path) + 1;
    copy = (char *)AllocVec(len, MEMF_ANY);
    if (!copy) {
        img->error = BMIMAGE_ERR_NO_MEMORY;
        return FALSE;
    }
    strcpy(copy, path);
    img->filePath = copy;
    return TRUE;
}

void BmImage_Unload(BmImage *img)
{
    if (!img) return;
    if (img->dtObject) {
        DisposeDTObject(img->dtObject);
        img->dtObject = NULL;
    }
    if (img->ownedBitmap) {
        FreeBitMap(img->ownedBitmap);
        img->ownedBitmap = NULL;
    }
    if (img->ownedMask) {
        FreeVec(img->ownedMask);
        img->ownedMask = NULL;
    }
    img->bitmap = NULL;
    img->mask   = NULL;
    img->width  = 0;
    img->height = 0;
}

/* -------------------------------------------------------------------------- */
/* Mask row-stride fix.
 *
 * BltMaskBitMapRastPort() (graphics.doc) reads its mask "with the same size
 * and dimensions as the planes of the source bitmap", i.e. with the
 * bitmap's own per-plane row modulo. picture.datatype builds PDTA_MaskPlane
 * from bmh_Width/bmh_Height alone, without regard to how the bitmap it
 * hands back was actually allocated -- and on OS3.9's picture.datatype the
 * two strides disagree as soon as the width is not a multiple of 16 pixels:
 * every mask row after the first then drifts, and masked blits come out
 * sheared (seen with themes/delirium8/titlebig.iff, 168 px wide, on native
 * AGA). Since the datatype's mask stride can't be known for sure, the mask
 * is regenerated here from the source pixels, laid out with the stride the
 * blit will actually use. */

/* Fill mask (stride bytes per row, pre-cleared) from a planar, palette-
 * indexed source bitmap: opaque wherever the pixel index != transparent. */
static BOOL bmimage_mask_from_planar(Object *srcDto, UBYTE *mask, ULONG stride,
                                      ULONG w, ULONG h)
{
    struct BitMapHeader *bmhd = NULL;
    struct BitMap       *bm   = NULL;
    ULONG depth, bpr, x, y, p, tc;

    GetDTAttrs(srcDto, PDTA_BitMapHeader, (ULONG)&bmhd, TAG_DONE);
    GetDTAttrs(srcDto, PDTA_BitMap, (ULONG)&bm, TAG_DONE);
    if (!bmhd || !bm) return FALSE;
    if (bmhd->bmh_Width != w || bmhd->bmh_Height != h) return FALSE;
    if (bmhd->bmh_Masking != mskHasTransparentColor) return FALSE;
    if (!(GetBitMapAttr(bm, BMA_FLAGS) & BMF_STANDARD)) return FALSE;
    depth = bm->Depth;
    if (depth < 1 || depth > 8) return FALSE;
    for (p = 0; p < depth; p++) if (!bm->Planes[p]) return FALSE;

    tc  = bmhd->bmh_Transparent;
    bpr = bm->BytesPerRow; /* full modulo: also correct for interleaved */

    for (y = 0; y < h; y++) {
        UBYTE *mrow = mask + y * stride;
        ULONG  xb, nbytes = (w + 7) >> 3;
        for (xb = 0; xb < nbytes; xb++) {
            /* bit set = pixel differs from tc in at least one plane */
            UBYTE diff = 0;
            for (p = 0; p < depth; p++) {
                UBYTE v = ((UBYTE *)bm->Planes[p])[y * bpr + xb];
                diff |= (tc & (1UL << p)) ? (UBYTE)~v : v;
            }
            mrow[xb] = diff;
        }
        /* clear padding bits past w in the last byte */
        x = w & 7;
        if (x) mrow[nbytes - 1] &= (UBYTE)(0xFF00 >> x);
    }
    return TRUE;
}

/* Fill mask from a truecolor source's alpha channel (alpha >= 128 opaque). */
static BOOL bmimage_mask_from_alpha(const char *path, UBYTE *mask, ULONG stride,
                                     ULONG w, ULONG h)
{
    Object              *dto;
    struct BitMapHeader *bmhd = NULL;
    UBYTE               *row;
    ULONG                x, y;
    BOOL                 ok = TRUE;

    dto = NewDTObject((APTR)path,
        DTA_GroupID,             GID_PICTURE,
        PDTA_Remap,              FALSE,
        PDTA_DestMode,           PMODE_V43,
        PDTA_SubClassRendersAll, TRUE,
        TAG_DONE);
    if (!dto) return FALSE;

    GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&bmhd, TAG_DONE);
    if (!bmhd || bmhd->bmh_Width != w || bmhd->bmh_Height != h) {
        DisposeDTObject(dto);
        return FALSE;
    }

    row = (UBYTE *)AllocVec(w * 4, MEMF_ANY);
    if (!row) { DisposeDTObject(dto); return FALSE; }

    for (y = 0; y < h && ok; y++) {
        UBYTE *mrow = mask + y * stride;
        /* alib's DoMethod() -- DoDTMethod()/DoDTMethodA() freeze for this
         * method (see the file header). One row at a time keeps the
         * temporary buffer small. */
        if (DoMethod(dto, PDTM_READPIXELARRAY,
                     (ULONG)row, PBPAFMT_ARGB, w * 4,
                     0, y, w, 1, TAG_DONE) == 0) {
            ok = FALSE;
            break;
        }
        for (x = 0; x < w; x++) {
            if (row[x * 4] >= 0x80)
                mrow[x >> 3] |= (UBYTE)(0x80 >> (x & 7));
        }
    }

    FreeVec(row);
    DisposeDTObject(dto);
    return ok;
}

/* If img has a datatype mask whose layout may not match img->bitmap's
 * plane stride, replace it with one rebuilt from the source file. On any
 * failure the datatype's own mask (and bitmap) is left in place.
 *
 * Native (BMF_STANDARD) bitmaps: the datatype's bitmap is a friend of the
 * screen bitmap, so it may be interleaved, and how BltMaskBitMapRastPort
 * strides the mask for an interleaved source can't be relied on (it differs
 * by OS version). The image is therefore also copied into a private plain,
 * non-interleaved bitmap (no friend), and the mask is laid out with
 * exactly that bitmap's BytesPerRow -- the one layout every
 * BltMaskBitMapRastPort agrees on ("same size and dimensions as the planes
 * of the source bitmap"). */
static void bmimage_fix_mask_stride(BmImage *img, const char *path)
{
    ULONG          w = img->width, h = img->height, stride, rasStride;
    ULONG          flags, depth;
    BOOL           isStd;
    struct BitMap *copyBm = NULL;
    UBYTE         *mask;
    Object        *srcDto;
    BOOL           ok = FALSE;

    if (!img->mask || !img->bitmap || w == 0 || h == 0) return;

    flags     = GetBitMapAttr(img->bitmap, BMA_FLAGS);
    depth     = GetBitMapAttr(img->bitmap, BMA_DEPTH);
    isStd     = (flags & BMF_STANDARD) ? TRUE : FALSE;
    rasStride = ((w + 15) >> 4) << 1;

    if (isStd) {
        if ((w & 15) == 0 && !(flags & BMF_INTERLEAVED)
            && (ULONG)img->bitmap->BytesPerRow == rasStride)
            return; /* plain word-aligned layout already: datatype mask fits */

        copyBm = AllocBitMap(w, h, depth, BMF_CLEAR, NULL);
        if (!copyBm) return;
        if (GetBitMapAttr(copyBm, BMA_FLAGS) & BMF_INTERLEAVED) {
            FreeBitMap(copyBm);
            return;
        }
        BltBitMap(img->bitmap, 0, 0, copyBm, 0, 0, (WORD)w, (WORD)h, 0xC0, 0xFF, NULL);
        WaitBlit();
        stride = (ULONG)copyBm->BytesPerRow;
    } else {
        /* RTG: P96/CGX BltMaskBitMapRastPort take a plain word-aligned mask. */
        if ((w & 15) == 0) return;
        stride = rasStride;
    }
    if (stride < ((w + 7) >> 3)) { if (copyBm) FreeBitMap(copyBm); return; }

    /* CHIP only when the blitter will read it: a native (BMF_STANDARD)
     * bitmap. RTG BltMaskBitMapRastPort reads the mask with the CPU. */
    mask = (UBYTE *)AllocVec(stride * h, (isStd ? MEMF_CHIP : MEMF_ANY) | MEMF_CLEAR);
    if (!mask) { if (copyBm) FreeBitMap(copyBm); return; }

    /* Palette source with a transparent colour: reopen raw (no screen, no
     * remap) so the original pixel indices are still there to compare. */
    srcDto = NewDTObject((APTR)path,
        DTA_GroupID, GID_PICTURE,
        PDTA_Remap,  FALSE,
        TAG_DONE);
    if (srcDto) {
        DoMethod(srcDto, DTM_PROCLAYOUT, (ULONG)NULL, (ULONG)TRUE);
        ok = bmimage_mask_from_planar(srcDto, mask, stride, w, h);
        DisposeDTObject(srcDto);
    }
    /* Otherwise truecolor/alpha source. */
    if (!ok) {
        memset(mask, 0, stride * h);
        ok = bmimage_mask_from_alpha(path, mask, stride, w, h);
    }

    if (!ok) {
        bdbprintf("bmimage: mask rebuild FAILED path=%s w=%lu stride=%lu, keeping datatype mask\n",
                  path, (unsigned long)w, (unsigned long)stride);
        FreeVec(mask);
        if (copyBm) FreeBitMap(copyBm);
        return;
    }

    img->ownedMask = (PLANEPTR)mask;
    img->mask      = (PLANEPTR)mask;
    if (copyBm) {
        img->ownedBitmap = copyBm;
        img->bitmap      = copyBm;
    }
}

/* Shared by BmImage_Load and BmImage_LoadScaled's cache-hit/finish step:
 * opens an on-disk image file and remaps it to the screen's bitmap format
 * (or loads it raw when screen==NULL). Fills img->{dtObject,bitmap,mask,
 * width,height}.
 *
 * maxW/maxH: 0,0 means "no limit" (BmImage_Load's plain behaviour, exactly
 * as before this parameter existed). A non-zero pair asks for an in-
 * datatype PDTM_SCALE halving -- see BmImage_LoadFitScreen()'s own doc
 * comment in bmimage.h for why this exists as a THIRD scaling path
 * alongside the unscaled default and BmImage_LoadScaled's BMP-roundtrip
 * pipeline, rather than reusing either. */
static BOOL bmimage_open_file_to_screen(BmImage *img, const char *path, struct Screen *screen,
                                         UWORD maxW, UWORD maxH)
{
    Object              *dto  = NULL;
    struct BitMapHeader *bmhd = NULL;
    struct BitMap       *bm   = NULL;
    BOOL                 scaled = FALSE;

    // bdbprintf("bmimage: bmimage_open_file_to_screen entering NewDTObject path=%s screen=%08lx\n",
    //               path ? path : "?", (unsigned long)screen);

    if (screen) {
        ULONG depth = GetBitMapAttr(screen->RastPort.BitMap, BMA_DEPTH);
        if (depth <= 8) {
            /* indexed palette, need remap */
            dto = NewDTObject((APTR)path,
                DTA_GroupID,           GID_PICTURE,
                PDTA_Screen,           (ULONG)screen,
                PDTA_Remap,            TRUE,
                PDTA_FreeSourceBitMap, TRUE,
                TAG_DONE);
        } else {
            /* let's try to keep truecolor */
            dto = NewDTObject((APTR)path,
                DTA_GroupID,             GID_PICTURE,
                PDTA_Screen,             (ULONG)screen,
                PDTA_Remap,              FALSE,
                PDTA_DestMode,           PMODE_V43, // me want 24b, else remaped to 8.
                PDTA_SubClassRendersAll, TRUE, //  avoid one clean
                TAG_DONE);
        }
    } else {
        dto = NewDTObject((APTR)path,
            DTA_GroupID, GID_PICTURE,
            PDTA_Remap,  FALSE,
            TAG_DONE);
    }

    // bdbprintf("bmimage: bmimage_open_file_to_screen NewDTObject done path=%s dto=%08lx\n",
    //               path ? path : "?", (unsigned long)dto);
    if (!dto) {
        img->error = BMIMAGE_ERR_OPEN_FAILED;
        return FALSE;
    }

    /* PDTM_SCALE halving, if requested -- MUST happen before the first
     * layout (picture_dtc.doc, PDTM_SCALE: "Scaling is only possible
     * before the first GM_LAYOUT has been performed"), so this reads
     * PDTA_BitMapHeader here, ahead of DTM_PROCLAYOUT below, purely to
     * decide whether to scale -- img->width/height itself is still filled
     * from the read AFTER layout further down, since that's the one that
     * reflects the actual (possibly now-scaled) result. A single halving,
     * not a fit-to-bounds loop: exactly the rule fs3emediaview.c's
     * BmImage_LoadFitScreen() caller wants (see its own doc comment). */
    if (maxW > 0 && maxH > 0) {
        struct BitMapHeader *nativeBmhd = NULL;
        GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&nativeBmhd, TAG_DONE);
        if (nativeBmhd && (nativeBmhd->bmh_Width > maxW || nativeBmhd->bmh_Height > maxH)) {
            DoMethod(dto, PDTM_SCALE,
                     (ULONG)(nativeBmhd->bmh_Width  / 2),
                     (ULONG)(nativeBmhd->bmh_Height / 2),
                     (ULONG)0);
            scaled = TRUE;
        }
    }

    /* Decode image and perform colour remapping on the calling process.
     * alib's DoMethod(), not DoDTMethod() -- see the file header comment:
     * DoDTMethod()/DoDTMethodA() are already known to freeze for
     * PDTM_READPIXELARRAY on this codebase's picture.datatype, and
     * DTM_PROCLAYOUT ("same as GM_LAYOUT") goes through the exact same
     * BOOPSI dispatch mechanism, just on a different method -- no reason
     * to trust the tag-call path here when the plain one is already
     * proven safe elsewhere in this file. gpLayout's fields after
     * MethodID are gpl_GInfo (NULL, no window/gadget context here) and
     * gpl_Initial (TRUE, matching the original DoDTMethod call). */
    // bdbprintf("bmimage: entering DTM_PROCLAYOUT path=%s dto=%08lx\n",
    //               path ? path : "?", (unsigned long)dto);
    DoMethod(dto, DTM_PROCLAYOUT, (ULONG)NULL, (ULONG)TRUE);
    // bdbprintf("bmimage: DTM_PROCLAYOUT done path=%s dto=%08lx\n",
    //               path ? path : "?", (unsigned long)dto);

    GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&bmhd, TAG_DONE);
    if (bmhd) {
        img->width  = bmhd->bmh_Width;
        img->height = bmhd->bmh_Height;
    }

    /* Prefer the screen-remapped bitmap; fall back to raw source bitmap. */
    GetDTAttrs(dto, PDTA_DestBitMap, (ULONG)&bm, TAG_DONE);
    if (!bm) {
        GetDTAttrs(dto, PDTA_BitMap, (ULONG)&bm, TAG_DONE);
    }
    if (!bm) {
        DisposeDTObject(dto);
        img->error = BMIMAGE_ERR_NO_BITMAP;
        return FALSE;
    }

    img->dtObject = dto;
    img->bitmap   = bm;

    /* Transparency mask, if the source declares a transparent colour or
     * alpha channel (e.g. PNG palette index 0). One bit plane, same
     * bmh_Width/bmh_Height as the picture; NULL if there is none. */
    img->mask = NULL;
    GetDTAttrs(dto, PDTA_MaskPlane, (ULONG)&img->mask, TAG_DONE);

    /* The datatype's mask stride may not match the bitmap's (see
     * bmimage_fix_mask_stride). A PDTM_SCALE'd image can't be rebuilt from
     * the unscaled source file, so it keeps the datatype mask. */
    if (img->mask && !scaled)
        bmimage_fix_mask_stride(img, path);

    img->error = BMIMAGE_OK;
    return TRUE;
}

BOOL BmImage_Load(BmImage *img, struct Screen *screen)
{
    if (!img) return FALSE;



    if (!img->filePath || img->filePath[0] == '\0') {
        img->error = BMIMAGE_ERR_NO_PATH;
        return FALSE;
    }

    if (!DataTypesBase) {
        img->error = BMIMAGE_ERR_NO_DATATYPES;
        return FALSE;
    }

    BmImage_Unload(img);

    return bmimage_open_file_to_screen(img, img->filePath, screen, 0, 0);
}

BOOL BmImage_LoadFitScreen(BmImage *img, struct Screen *screen,
                            UWORD maxWidth, UWORD maxHeight)
{
    if (!img) return FALSE;

    if (!img->filePath || img->filePath[0] == '\0') {
        img->error = BMIMAGE_ERR_NO_PATH;
        return FALSE;
    }

    if (!DataTypesBase) {
        img->error = BMIMAGE_ERR_NO_DATATYPES;
        return FALSE;
    }

    BmImage_Unload(img);

    return bmimage_open_file_to_screen(img, img->filePath, screen, maxWidth, maxHeight);
}

/* -------------------------------------------------------------------------- */
/* BmImage_LoadScaled helpers -- see the pipeline description in the file
 * header comment above. */

/* Opens filePath as a truecolor (non-remapped) picture.datatype object,
 * reads its (possibly halved -- see maxW/maxH below) pixels into a freshly
 * AllocVec'd RGB24 buffer, and disposes the object again -- the source
 * file itself is all that's kept around (its path), no datatype object
 * survives this call.
 *
 * maxW/maxH: 0,0 means "no limit" (the original behaviour, unchanged). A
 * non-zero pair asks for the same single in-datatype PDTM_SCALE halving
 * bmimage_open_file_to_screen() applies for BmImage_LoadFitScreen() -- see
 * that function's doc comment for why it's one halving, not a fit-to-
 * bounds loop. Applied here (before PDTM_READPIXELARRAY ever runs) rather
 * than after, so an oversized source is never decoded at native
 * resolution into memory just to be discarded moments later. */
static BOOL bmimage_scale_read_source_rgb(BmImage *img, UWORD maxW, UWORD maxH,
                                           UBYTE **outBuf, ULONG *outW, ULONG *outH)
{
    Object              *dto  = NULL;
    struct BitMapHeader *bmhd = NULL;
    UBYTE               *buf  = NULL;
    ULONG                w, h, rowBytes, nbpix;

    // bdbprintf("bmimage: entering NewDTObject path=%s\n",
    //               img->filePath ? img->filePath : "?");
    dto = NewDTObject((APTR)img->filePath,
        DTA_GroupID,             GID_PICTURE,
        PDTA_Remap,              FALSE,
        PDTA_DestMode,           PMODE_V43,
        PDTA_SubClassRendersAll, TRUE,
        TAG_DONE);
    // bdbprintf("bmimage: NewDTObject done path=%s dto=%08lx\n",
    //               img->filePath ? img->filePath : "?", (unsigned long)dto);
    if (!dto) {
        img->error = BMIMAGE_ERR_OPEN_FAILED;
        return FALSE;
    }

    GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&bmhd, TAG_DONE);
    if (!bmhd || bmhd->bmh_Width < 1 || bmhd->bmh_Height < 1) {
        DisposeDTObject(dto);
        img->error = BMIMAGE_ERR_NO_BITMAP;
        return FALSE;
    }

    /* PDTM_SCALE MUST run before the object's first layout/pixel read
     * (picture_dtc.doc) -- same rule and same single-halving choice as
     * bmimage_open_file_to_screen()'s own maxW/maxH handling. Re-read
     * PDTA_BitMapHeader afterward: the object reports the NEW (halved)
     * size from here on, and that's what sizes the output buffer and the
     * PDTM_READPIXELARRAY call below. */
    if (maxW > 0 && maxH > 0 && (bmhd->bmh_Width > maxW || bmhd->bmh_Height > maxH)) {
        DoMethod(dto, PDTM_SCALE,
                 (ULONG)(bmhd->bmh_Width  / 2),
                 (ULONG)(bmhd->bmh_Height / 2),
                 (ULONG)0);
        bmhd = NULL;
        GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&bmhd, TAG_DONE);
        if (!bmhd || bmhd->bmh_Width < 1 || bmhd->bmh_Height < 1) {
            DisposeDTObject(dto);
            img->error = BMIMAGE_ERR_NO_BITMAP;
            return FALSE;
        }
    }

    w = bmhd->bmh_Width;
    h = bmhd->bmh_Height;
    rowBytes = w * 3;

    buf = (UBYTE *)AllocVec(rowBytes * h, MEMF_ANY);
    if (!buf) {
        DisposeDTObject(dto);
        img->error = BMIMAGE_ERR_NO_MEMORY;
        return FALSE;
    }

    /* alib's DoMethod() -- DoDTMethod()/DoDTMethodA() freeze for this method. */
    // bdbprintf("bmimage: entering PDTM_READPIXELARRAY path=%s w=%lu h=%lu\n",
    //               img->filePath ? img->filePath : "?",
    //               (unsigned long)w, (unsigned long)h);
    nbpix = DoMethod(dto,
            PDTM_READPIXELARRAY,
            (ULONG)buf, PBPAFMT_RGB, rowBytes,
            0, 0, w, h,
            TAG_DONE);
    // bdbprintf("bmimage: PDTM_READPIXELARRAY done path=%s nbpix=%lu\n",
    //               img->filePath ? img->filePath : "?", (unsigned long)nbpix);
    DisposeDTObject(dto);
    if (nbpix == 0) {
        FreeVec(buf);
        img->error = BMIMAGE_ERR_NO_BITMAP;
        return FALSE;
    }

    *outBuf = buf;
    *outW   = w;
    *outH   = h;
    return TRUE;
}

BOOL BmImage_ReadSourceRgb(const char *srcPath, UBYTE **outBuf,
                            ULONG *outWidth, ULONG *outHeight,
                            BmImageError *outError)
{
    return BmImage_ReadSourceRgbCapped(srcPath, 0, 0, outBuf, outWidth, outHeight, outError);
}

BOOL BmImage_ReadSourceRgbCapped(const char *srcPath,
                                   UWORD maxWidth, UWORD maxHeight,
                                   UBYTE **outBuf, ULONG *outWidth, ULONG *outHeight,
                                   BmImageError *outError)
{
    BmImage tmp;
    BOOL    ok;

    if (outError) *outError = BMIMAGE_OK;

    if (!srcPath || srcPath[0] == '\0' || !outBuf || !outWidth || !outHeight) {
        if (outError) *outError = BMIMAGE_ERR_NO_PATH;
        return FALSE;
    }

    if (!DataTypesBase) {
        if (outError) *outError = BMIMAGE_ERR_NO_DATATYPES;
        return FALSE;
    }

    memset(&tmp, 0, sizeof(tmp));
    tmp.filePath = (char *)srcPath; /* read-only use; not owned/freed here */

    ok = bmimage_scale_read_source_rgb(&tmp, maxWidth, maxHeight, outBuf, outWidth, outHeight);
    if (!ok && outError) *outError = tmp.error;
    return ok;
}

/* Sets the A byte of every pixel of an ARGB buffer from the transparent
 * colour index of a palette picture (see bmimage_mask_from_planar).
 * FALSE if path isn't such a picture: argb is left alone. */
static BOOL bmimage_alpha_from_index(const char *path, UBYTE *argb, ULONG w, ULONG h)
{
    Object *dto;
    UBYTE  *mask;
    ULONG   x, y, stride = (w + 7) >> 3;
    BOOL    ok = FALSE;

    mask = (UBYTE *)AllocVec(stride * h, MEMF_ANY | MEMF_CLEAR);
    if (!mask) return FALSE;

    /* Raw: no screen, no remap, so the original indices are still there. */
    dto = NewDTObject((APTR)path,
        DTA_GroupID, GID_PICTURE,
        PDTA_Remap,  FALSE,
        TAG_DONE);
    if (dto) {
        DoMethod(dto, DTM_PROCLAYOUT, (ULONG)NULL, (ULONG)TRUE);
        ok = bmimage_mask_from_planar(dto, mask, stride, w, h);
        DisposeDTObject(dto);
    }
    if (ok) {
        for (y = 0; y < h; y++) {
            const UBYTE *mrow = mask + y * stride;
            for (x = 0; x < w; x++, argb += 4)
                argb[0] = (mrow[x >> 3] & (0x80 >> (x & 7))) ? 255 : 0;
        }
    }
    FreeVec(mask);
    return ok;
}

BOOL BmImage_ReadSourceArgb(const char *srcPath, UWORD maxSide,
                             UBYTE **outBuf, ULONG *outWidth, ULONG *outHeight,
                             BmImageError *outError)
{
    Object              *dto;
    struct BitMapHeader *bmhd = NULL;
    UBYTE               *buf, *p, minA = 255, maxA = 0;
    ULONG                w, h, i, nbpix;
    UBYTE                masking;
    BmImageError         err = BMIMAGE_OK;

    if (!srcPath || !srcPath[0] || !outBuf || !outWidth || !outHeight)
        err = BMIMAGE_ERR_NO_PATH;
    else if (!DataTypesBase)
        err = BMIMAGE_ERR_NO_DATATYPES;
    if (outError) *outError = err;
    if (err != BMIMAGE_OK) return FALSE;

    dto = NewDTObject((APTR)srcPath,
        DTA_GroupID,             GID_PICTURE,
        PDTA_Remap,              FALSE,
        PDTA_DestMode,           PMODE_V43,
        PDTA_SubClassRendersAll, TRUE,
        TAG_DONE);
    if (!dto) {
        if (outError) *outError = BMIMAGE_ERR_OPEN_FAILED;
        return FALSE;
    }

    GetDTAttrs(dto, PDTA_BitMapHeader, (ULONG)&bmhd, TAG_DONE);
    if (!bmhd || bmhd->bmh_Width < 1 || bmhd->bmh_Height < 1 ||
        bmhd->bmh_Width > maxSide || bmhd->bmh_Height > maxSide) {
        DisposeDTObject(dto);
        if (outError) *outError = BMIMAGE_ERR_NO_BITMAP;
        return FALSE;
    }
    w       = bmhd->bmh_Width;
    h       = bmhd->bmh_Height;
    masking = bmhd->bmh_Masking;

    buf = (UBYTE *)AllocVec(w * h * 4, MEMF_ANY | MEMF_CLEAR);
    if (!buf) {
        DisposeDTObject(dto);
        if (outError) *outError = BMIMAGE_ERR_NO_MEMORY;
        return FALSE;
    }

    /* alib's DoMethod() -- DoDTMethod()/DoDTMethodA() freeze for this method. */
    nbpix = DoMethod(dto, PDTM_READPIXELARRAY,
                     (ULONG)buf, PBPAFMT_ARGB, w * 4,
                     0, 0, w, h, TAG_DONE);
    DisposeDTObject(dto);
    if (nbpix == 0) {
        FreeVec(buf);
        if (outError) *outError = BMIMAGE_ERR_NO_BITMAP;
        return FALSE;
    }

    /* What the A byte holds when the picture has no alpha channel depends
     * on the picture.datatype version (all 0 or all 255), and older ones
     * don't turn a transparent colour index into alpha. So it is trusted
     * when it varies; when it is the same everywhere, the transparent
     * colour decides, else the picture is opaque. An all-0 alpha would be
     * an invisible image: never meant, whatever the header says. */
    for (p = buf, i = w * h; i; i--, p += 4) {
        if (p[0] < minA) minA = p[0];
        if (p[0] > maxA) maxA = p[0];
    }
    if (minA == maxA &&
        !(masking == mskHasTransparentColor &&
          bmimage_alpha_from_index(srcPath, buf, w, h)) &&
        (maxA == 0 || masking != mskHasAlpha))
    {
        for (p = buf, i = w * h; i; i--, p += 4) p[0] = 255;
    }

    *outBuf    = buf;
    *outWidth  = w;
    *outHeight = h;
    return TRUE;
}

#define BMIMAGE_BMP_HEADER_SIZE 54  /* BITMAPFILEHEADER(14) + BITMAPINFOHEADER(40) */

static void bmimage_put_u16le(UBYTE *p, UWORD v)
{
    p[0] = (UBYTE)(v & 0xFF);
    p[1] = (UBYTE)((v >> 8) & 0xFF);
}

static void bmimage_put_u32le(UBYTE *p, ULONG v)
{
    p[0] = (UBYTE)(v & 0xFF);
    p[1] = (UBYTE)((v >> 8) & 0xFF);
    p[2] = (UBYTE)((v >> 16) & 0xFF);
    p[3] = (UBYTE)((v >> 24) & 0xFF);
}

/* Writes rgbBuf (top-down RGB24, w*h pixels) to path as a minimal 24bpp
 * BI_RGB Windows BMP: BITMAPFILEHEADER+BITMAPINFOHEADER, pixel rows
 * bottom-up, BGR pixel order, each row padded to a 4-byte boundary -- the
 * most universally-supported BMP variant. Every multi-byte header field is
 * written little-endian by hand, since this target is big-endian 68k. */
static BOOL bmimage_write_bmp(const char *path, const UBYTE *rgbBuf, ULONG w, ULONG h)
{
    UBYTE  header[BMIMAGE_BMP_HEADER_SIZE];
    ULONG  rowBytes   = w * 3;
    ULONG  paddedRow  = (rowBytes + 3) & ~3UL;
    ULONG  padLen     = paddedRow - rowBytes;
    ULONG  pixelBytes = paddedRow * h;
    ULONG  fileSize   = BMIMAGE_BMP_HEADER_SIZE + pixelBytes;
    BPTR   fh;
    UBYTE *row;
    ULONG  y, x;
    BOOL   ok = TRUE;

    row = (UBYTE *)AllocVec(paddedRow, MEMF_ANY);
    if (!row) return FALSE;

    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
    bmimage_put_u32le(header + 2,  fileSize);
    bmimage_put_u32le(header + 6,  0);                       /* reserved */
    bmimage_put_u32le(header + 10, BMIMAGE_BMP_HEADER_SIZE);  /* bfOffBits */
    bmimage_put_u32le(header + 14, 40);                       /* biSize */
    bmimage_put_u32le(header + 18, w);                        /* biWidth */
    bmimage_put_u32le(header + 22, h);                        /* biHeight (positive = bottom-up) */
    bmimage_put_u16le(header + 26, 1);                        /* biPlanes */
    bmimage_put_u16le(header + 28, 24);                       /* biBitCount */
    bmimage_put_u32le(header + 30, 0);                        /* biCompression = BI_RGB */
    bmimage_put_u32le(header + 34, pixelBytes);                /* biSizeImage */
    /* biX/YPelsPerMeter, biClrUsed, biClrImportant left 0 */

    fh = Open((STRPTR)path, MODE_NEWFILE);
    if (!fh) {
        FreeVec(row);
        return FALSE;
    }

    if (Write(fh, header, BMIMAGE_BMP_HEADER_SIZE) != BMIMAGE_BMP_HEADER_SIZE)
        ok = FALSE;

    for (y = 0; ok && y < h; y++) {
        const UBYTE *srow = rgbBuf + (h - 1 - y) * rowBytes; /* bottom-up */
        UBYTE *dp = row;

        for (x = 0; x < w; x++) {
            dp[0] = srow[x * 3 + 2]; /* B */
            dp[1] = srow[x * 3 + 1]; /* G */
            dp[2] = srow[x * 3 + 0]; /* R */
            dp += 3;
        }
        if (padLen) memset(dp, 0, padLen);

        if (Write(fh, row, (LONG)paddedRow) != (LONG)paddedRow) ok = FALSE;
    }

    Close(fh);
    FreeVec(row);
    if (!ok) DeleteFile((STRPTR)path);
    return ok;
}

BOOL BmImage_GenerateScaledBmp(const char *srcPath, const char *cacheKeyPath,
                                UWORD targetWidth, UWORD targetHeight,
                                char *outThumbPath, ULONG outPathSize, BmImageError *outError)
{
    BmImage tmp;
    UBYTE  *srcBuf = NULL;
    UBYTE  *dstBuf = NULL;
    ULONG   origW, origH, dstW, dstH;
    BPTR    probe;
    const char *keyPath = (cacheKeyPath && cacheKeyPath[0]) ? cacheKeyPath : srcPath;

    if (outError) *outError = BMIMAGE_OK;

    if (!srcPath || srcPath[0] == '\0' || !outThumbPath || outPathSize < 1) {
        if (outError) *outError = BMIMAGE_ERR_NO_PATH;
        return FALSE;
    }

    if (!DataTypesBase) {
        if (outError) *outError = BMIMAGE_ERR_NO_DATATYPES;
        return FALSE;
    }

    if (targetWidth < 1 || targetHeight < 1) {
        if (outError) *outError = BMIMAGE_ERR_NO_BITMAP;
        return FALSE;
    }

    /* Thumbnail is a sibling BMP file keyed off keyPath (usually srcPath
     * itself; see the cacheKeyPath doc comment in bmimage.h for when it
     * isn't) and the *requested* box size -- deterministic without
     * decoding the source first. Cache hit: skip the whole decode/scale/
     * write dance, srcPath doesn't even need to still exist. */
    snprintf(outThumbPath, outPathSize, "%s.%ldx%ld.bmp",
             keyPath, (long)targetWidth, (long)targetHeight);

    probe = Open((STRPTR)outThumbPath, MODE_OLDFILE);
    if (probe) {
        Close(probe);
        return TRUE;
    }

    memset(&tmp, 0, sizeof(tmp));
    tmp.filePath = (char *)srcPath; /* read-only use; not owned/freed here */

    if (!bmimage_scale_read_source_rgb(&tmp, 0, 0, &srcBuf, &origW, &origH)) {
        if (outError) *outError = tmp.error;
        return FALSE;
    }

    /* Fit origW x origH inside targetWidth x targetHeight, preserving aspect
     * ratio: whichever axis would overshoot the box first is clamped to the
     * box, the other axis follows the same ratio (touches its border only
     * if the aspect matches exactly). */
    if (origW * (ULONG)targetHeight > origH * (ULONG)targetWidth) {
        dstW = targetWidth;
        dstH = (origH * targetWidth) / origW;
    } else {
        dstH = targetHeight;
        dstW = (origW * targetHeight) / origH;
    }
    if (dstW < 1) dstW = 1;
    if (dstH < 1) dstH = 1;

    dstBuf = (UBYTE *)AllocVec(dstW * 3 * dstH, MEMF_ANY);
    if (!dstBuf) {
        FreeVec(srcBuf);
        if (outError) *outError = BMIMAGE_ERR_NO_MEMORY;
        return FALSE;
    }

    /* Pyramid pre-downscale + final resample, quality per
     * app->settings.scalingQuality (fs3esettingsview.c's "Thumbnails &
     * icons" group) -- see rgbscale.h's RgbScale_ToSize() doc comment. */
    RgbScale_ToSize(srcBuf, origW, origH, dstBuf, dstW, dstH,
                     app ? app->settings.scalingQuality : FS3E_SCALEQ_BILINEAR);
    FreeVec(srcBuf);

    if (!bmimage_write_bmp(outThumbPath, dstBuf, dstW, dstH)) {
        FreeVec(dstBuf);
        if (outError) *outError = BMIMAGE_ERR_WRITE_FAILED;
        return FALSE;
    }
    FreeVec(dstBuf);

    return TRUE;
}

BmImageFormat BmImage_SniffFormat(const char *path)
{
    BPTR  fh;
    UBYTE buf[16];
    LONG  n;
    BmImageFormat fmt = BMFMT_UNKNOWN;

    if (!path || !path[0]) return BMFMT_UNKNOWN;

    fh = Open((STRPTR)path, MODE_OLDFILE);
    if (!fh) return BMFMT_UNKNOWN;
    n = Read(fh, buf, sizeof(buf));
    Close(fh);
    if (n < 4) return BMFMT_UNKNOWN;

    if (n >= 8 && memcmp(buf, "\x89PNG\r\n\x1a\n", 8) == 0)
        fmt = BMFMT_PNG;
    else if (buf[0] == 0xFF && buf[1] == 0xD8 && buf[2] == 0xFF)
        fmt = BMFMT_JPEG;
    else if (n >= 6 && (memcmp(buf, "GIF87a", 6) == 0 || memcmp(buf, "GIF89a", 6) == 0))
        fmt = BMFMT_GIF;
    else if (n >= 12 && memcmp(buf, "RIFF", 4) == 0 && memcmp(buf + 8, "WEBP", 4) == 0)
        fmt = BMFMT_WEBP;
    else if (n >= 2 && buf[0] == 'B' && buf[1] == 'M')
        fmt = BMFMT_BMP;

    return fmt;
}

BOOL BmImage_LoadScaled(BmImage *img, struct Screen *screen,
                         UWORD targetWidth, UWORD targetHeight)
{
    char        thumbPath[320];
    BmImageError genErr = BMIMAGE_OK;

    if (!img) return FALSE;

    if (!img->filePath || img->filePath[0] == '\0') {
        img->error = BMIMAGE_ERR_NO_PATH;
        return FALSE;
    }

    if (!DataTypesBase) {
        img->error = BMIMAGE_ERR_NO_DATATYPES;
        return FALSE;
    }

    if (targetWidth < 1 || targetHeight < 1) {
        img->error = BMIMAGE_ERR_NO_BITMAP;
        return FALSE;
    }

    BmImage_Unload(img);

    if (!BmImage_GenerateScaledBmp(img->filePath, NULL, targetWidth, targetHeight,
                                    thumbPath, sizeof(thumbPath), &genErr)) {
        img->error = genErr;
        return FALSE;
    }

    return bmimage_open_file_to_screen(img, thumbPath, screen, 0, 0);
}

void BmImage_Free(BmImage *img)
{
    if (!img) return;
    BmImage_Unload(img);
    if (img->filePath) {
        FreeVec(img->filePath);
        img->filePath = NULL;
    }
}

BOOL BmImage_IsLoaded(const BmImage *img)
{
    return (BOOL)(img && img->bitmap != NULL);
}
