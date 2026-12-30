/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * wav_one_pass: the USB WAV decoder in one pass (CDJ-350 MAIN 1.14).
 *
 * wav_one_pass_decode_block replaces wav_decode_block (0x0C0563EA, entered
 * through the EntryRedirect in ../patch.py) with the same ABI:
 *
 *     s32 wav_decode_block(u8 *dst, u32 *count)
 *
 * dst is the uncached decode buffer 0x2DFE0000; *count holds the frames to
 * decode on entry and the 16-bit samples decoded (frames * 2) on return.
 * For 16- and 24-bit, mono and stereo it does what the stock function does
 * (the same global reads and writes in the same order, the same calls of
 * the stock helpers 0x0C0566EC, 0x0C05668E and 0x0C0566FC, the same result,
 * count and file position), but instead of copying the block into dst and
 * then byte-swapping dst in place (each halfword loaded and stored again
 * through the uncached alias, over twice the block: wav_swap_half), it reads
 * the cached source once and writes each output frame with one 32-bit store
 * (wav1_loops.s). Every other format, a dst that is not 4-aligned, and so
 * the -105 path, go to the stock function unchanged (stock.S).
 *
 * The destination is written only through dst (uncached): the operand cache
 * is write-back, and the readers (pcm_rate_copy, hires_pcm_rate_copy) read
 * the same uncached alias. Bytes past frames * 4 are not written; nothing
 * reads them (count * 2 bytes are consumed).
 */
#include "c350.h"

#define WAV1_REC        C350_U32(0x0C9B4670)   /* track record: +0 data start, +16 data size, +73 bits, +826 channels << 1 */
#define WAV1_POS        C350_U32(0x0C9B473C)   /* file position of the next block */
#define WAV1_HANDLE     C350_U32(0x0C9B46EC)   /* reader handle (ignored by the reader) */
#define WAV1_EOF        (-107)

/* bytes = frames * 2 * channels * bits / 16 */
#define wav1_src_bytes  C350_FN(0x0C0566EC, u32, (u32 frames, u32 channels, u32 bits))
/* usb read wrapper: the bytes read; *src = the cached window holding them */
#define wav1_read       C350_FN(0x0C05668E, u32, (u32 handle, u32 pos, u32 bytes, const u8 **src))
/* frames = bytes * 16 / (2 * channels * bits) */
#define wav1_frames     C350_FN(0x0C0566FC, u32, (u32 bytes, u32 channels, u32 bits))

extern s32 wav_one_pass_stock(u8 *dst, u32 *count);
extern void wav1_s16_w(u8 *dst, const u8 *src, u32 frames);
extern void wav1_s16_h(u8 *dst, const u8 *src, u32 frames);
extern void wav1_m16_h(u8 *dst, const u8 *src, u32 frames);
extern void wav1_s16_b(u8 *dst, const u8 *src, u32 frames);
extern void wav1_m16_b(u8 *dst, const u8 *src, u32 frames);
extern void wav1_s24(u8 *dst, const u8 *src, u32 frames);
extern void wav1_m24(u8 *dst, const u8 *src, u32 frames);

/* [0] blocks converted here, [1] calls handed to the stock function */
volatile u32 wav_one_pass_diagnostics[2];

static inline u32 wav1_end(u32 rec)
{
    return C350_U32(rec) + C350_U32(rec + 16);
}

s32 wav_one_pass_decode_block(u8 *dst, u32 *count)
{
    u32 rec = WAV1_REC;
    u32 channels = (C350_U8(rec + 826) >> 1) & 63;
    u32 bits = C350_U8(rec + 73);
    if ((bits != 16 && bits != 24) || (channels != 1 && channels != 2) || ((u32)dst & 3)) {
        wav_one_pass_diagnostics[1]++;
        return wav_one_pass_stock(dst, count);
    }
    if (WAV1_POS > wav1_end(rec)) {
        *count = 0;
        return WAV1_EOF;
    }
    u32 bytes = wav1_src_bytes(*count, channels, bits);
    s32 status = 0;
    u32 pos = WAV1_POS;
    u32 end = wav1_end(WAV1_REC);
    if (pos + bytes > end) {                    /* the last block: what is left */
        bytes = end - pos;
        status = WAV1_EOF;
    }
    const u8 *src;
    u32 got = wav1_read(WAV1_HANDLE, pos, bytes, &src);
    WAV1_POS += got;
    u32 frames = wav1_frames(got, channels, bits);
    if (frames) {
        u32 a = (u32)src;
        if (bits == 16) {
            if (channels == 2)
                (a & 3) == 0 ? wav1_s16_w(dst, src, frames)
                    : (a & 1) == 0 ? wav1_s16_h(dst, src, frames) : wav1_s16_b(dst, src, frames);
            else
                (a & 1) == 0 ? wav1_m16_h(dst, src, frames) : wav1_m16_b(dst, src, frames);
        } else {
            channels == 2 ? wav1_s24(dst, src, frames) : wav1_m24(dst, src, frames);
        }
    }
    *count = frames << 1;
    if (status == WAV1_EOF)
        WAV1_POS += 1;                          /* stock: the next call is past the end */
    wav_one_pass_diagnostics[0]++;
    return status;
}
