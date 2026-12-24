/**
 * @file sl_gpu_capture.h
 * @brief Opt-in OpenJPEG tier-1 capture for the GPU JPEG2000 decoder (KVJ2KGpu)
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef SL_GPU_CAPTURE_H
#define SL_GPU_CAPTURE_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* +--------------------------------------------------------------------------+
 * | sl_gpu_capture - the BlockTable shared by the OpenJPEG hook and KVJ2KGpu |
 * |                                                                          |
 * | Plain C so openjpeg/core (C) and newview (C++) use ONE definition.       |
 * | Usage:  sl_gpu_capture_init(&t);                                         |
 * |         opj_sl_set_gpu_capture(codec, &t);  // before opj_decode         |
 * |         opj_decode(...);                    // then test t.active        |
 * |         t.active  : blocks captured, image comps hold NO pixel data      |
 * |         !t.active : stream unsupported (t.reason), OpenJPEG decoded the  |
 * |                     image on the CPU exactly as if capture were off      |
 * |         sl_gpu_capture_free(&t) when finished (buffers are reusable).    |
 * +--------------------------------------------------------------------------+ */

#define SL_GPU_MAXCOMP 4
#define SL_GPU_MAXRES  33

/* Why a stream was left to the CPU (t.reason when !t.active) */
enum {
    SL_GPU_OK = 0,
    SL_GPU_NOT_REQUESTED,     /* no capture set, or capture did not run */
    SL_GPU_BAD_COMPONENTS,    /* 0 or more than 4 components, subsampling, used_component */
    SL_GPU_BAD_PRECISION,     /* precision != 8 or signed */
    SL_GPU_BAD_GEOMETRY,      /* tile origin != 0, window decode, mismatched component sizes */
    SL_GPU_BAD_CODING_STYLE,  /* cblksty != 0 (bypass, reset, termall, vsc, pterm, segsym, HT), ROI */
    SL_GPU_BAD_TRANSFORM,     /* mixed 5/3 and 9/7, or custom MCT */
    SL_GPU_BAD_BLOCK,         /* multi-segment block or block data inconsistent */
    SL_GPU_NO_MEMORY          /* the table could not grow */
};

/* One MQ code-block: its bytes live in pool[dataOff .. dataOff+dataLen) */
typedef struct sl_gpu_block {
    uint32_t dataOff;   /* offset into pool (bytes, 4-aligned) */
    uint32_t dataLen;   /* MQ segment length in bytes */
    uint32_t passes;    /* number of coding passes present (truncation aware) */
    uint32_t numbps;    /* magnitude bit-planes (Mb - missing MSBs) */
    uint32_t orient;    /* band: 0 LL, 1 HL, 2 LH, 3 HH (selects the ZC context table) */
    uint32_t w, h;      /* block size, <= 64 */
    uint32_t x, y;      /* top-left in the Mallat-layout plane of its component */
    uint32_t comp;      /* component index */
    uint32_t stepBits;  /* float bits of band->stepsize (9/7); unused for 5/3 */
    uint32_t reserved;
} sl_gpu_block_t;

typedef struct sl_gpu_capture {
    /* ---- result of the decode that ran with this capture set ---- */
    int32_t  active;                  /* 1 = captured (see header comment) */
    int32_t  reason;                  /* SL_GPU_* when !active */

    /* ---- image description (valid when active) ---- */
    uint32_t width, height;           /* top decoded resolution (after discard) */
    uint32_t numComps;                /* 1..4 */
    uint32_t numRes;                  /* resolution levels decoded: 0 .. numRes-1 */
    uint32_t discard;                 /* resolution levels dropped from the stream */
    uint32_t irreversible;            /* 1 = 9/7 float, 0 = 5/3 integer */
    uint32_t mct;                     /* 1 = ICT (9/7) or RCT (5/3) on comps 0..2 */
    int32_t  dcShift[SL_GPU_MAXCOMP]; /* level shift added after the inverse transforms */
    uint32_t precision;               /* bits per component (8 when supported) */
    uint32_t resW[SL_GPU_MAXRES];     /* width of resolution r */
    uint32_t resH[SL_GPU_MAXRES];     /* height of resolution r */

    /* ---- code-blocks ---- */
    sl_gpu_block_t* blocks;
    uint32_t numBlocks, capBlocks;
    uint8_t* pool;                    /* concatenated MQ bytes, each block 0xFF padded */
    size_t   poolSize, poolCap;

    /* ---- hook internals ---- */
    void*    lock;                    /* opj_mutex_t* guarding appends while tier-1 jobs run */
    int32_t  failed;                  /* first SL_GPU_* error met by a block job */
} sl_gpu_capture_t;

/* Clears everything and frees nothing; call once before first use */
static inline void sl_gpu_capture_init(sl_gpu_capture_t* t)
{
    memset(t, 0, sizeof(*t));
}

/* Forgets the last capture but keeps the buffers for the next decode */
static inline void sl_gpu_capture_reset(sl_gpu_capture_t* t)
{
    sl_gpu_block_t* b = t->blocks; uint32_t cb = t->capBlocks;
    uint8_t* p = t->pool; size_t cp = t->poolCap;
    memset(t, 0, sizeof(*t));
    t->blocks = b; t->capBlocks = cb; t->pool = p; t->poolCap = cp;
}

/* Releases the buffers */
static inline void sl_gpu_capture_free(sl_gpu_capture_t* t)
{
    free(t->blocks);
    free(t->pool);
    memset(t, 0, sizeof(*t));
}

#ifdef __cplusplus
}
#endif

#endif /* SL_GPU_CAPTURE_H */
