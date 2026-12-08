/*
 * Mel-spectrogram front-end for the MAX78000 (BirdNET MelSpecLayerSimple port).
 *
 * Reference implementation: ../../../max78002/spectrogram.py (must stay
 * bit-compatible; checked by ../../test_frontend_host.py).
 *
 *   int16 PCM (144000 @ 48 kHz)
 *     -> min/max normalisation to [-1, 1]
 *     -> 511 frames x 1024-point real FFT (periodic Hann, hop 280)
 *     -> real part -> 96 mel bins -> square -> pow(MAG_EXP)
 *     -> flip mel axis, pad to 512 frames, fold 8 frames into channels
 *     -> int8 = clip(round(spec * 64) - 128)
 *     -> packed HWC words written straight into the CNN input memories.
 *
 * MAX78000 memory model: the MCU has 128 KB SRAM, so the 288 KB clip can not
 * live in a plain array. The front-end therefore never touches the PCM buffer
 * directly; it pulls one 1024-sample frame at a time through a pcm_source_t
 * (firmware: pcm_store.c keeps the clip in unused CNN data memory; host test:
 * flat array). The min/max needed for the normalisation is supplied by the
 * caller (tracked while the samples are received). Working set: ~16 KB.
 */
#ifndef MEL_FRONTEND_H
#define MEL_FRONTEND_H

#include "mel_tables.h"
#include <stdint.h>

#define CNN_IN_PIXELS (CNN_IN_H * CNN_IN_W) /* 6144 pixels per channel */
#define CNN_IN_GROUPS (CNN_IN_CH / 4)       /* 2 groups: ch 0-3 and ch 4-7    */

/* MAX78000 accelerator input memories used by the generated cnn.c load_input():
 * data memory instance i = 0x50400000 + (i / 4) * 0x400000 + (i % 4) * 0x8000.
 */
#define CNN_DATA_INSTANCE(i)                                                   \
    ((uint32_t *)(0x50400000u + ((uint32_t)(i) / 4u) * 0x400000u +             \
                  ((uint32_t)(i) % 4u) * 0x8000u))
#define CNN_IN_ADDR_GROUP0                                                     \
    CNN_DATA_INSTANCE(0) /* channels 0..3 (HWC packed)     */
#define CNN_IN_ADDR_GROUP1                                                     \
    CNN_DATA_INSTANCE(1) /* channels 4..7 (HWC packed)     */

/* Random-access sample provider: copy n samples starting at `start` into dst.
 */
typedef struct
{
    void (*read)(void *ctx, uint32_t start, int16_t *dst, uint32_t n);
    void *ctx;
} pcm_source_t;

void mel_frontend_init(void);

/*
 * Compute the CNN input from a 3 s clip and write it to
 * dst[g][h*CNN_IN_W + w] = ch(4g) | ch(4g+1)<<8 | ch(4g+2)<<16 | ch(4g+3)<<24
 * where ch(c) is the int8 value of folded channel c, i.e. spectrogram frame
 * t = 8*w + c, mel row h (row 0 = highest mel).
 *
 * pcm_min / pcm_max: min and max sample of the whole clip (BirdNET
 * normalisation). dst may point to SRAM or directly to CNN_IN_ADDR_GROUP0/1.
 */
void mel_frontend_compute(const pcm_source_t *src,
                          int16_t             pcm_min,
                          int16_t             pcm_max,
                          uint32_t *          dst[CNN_IN_GROUPS]);

/*
 * Single-frame helper (exposed for unit tests): computes the 96 mel values of
 * one 1024-sample frame into mel_out[] (index 0 = highest mel).
 */
void mel_frontend_frame(const int16_t frame[FFT_N],
                        float         norm_scale,
                        float         norm_offset,
                        float         mel_out[N_MELS]);

/* Normalisation constants for (x - min) / (max - min + 1e-6) -> (x - 0.5) * 2.
 */
void mel_frontend_norm(int16_t pcm_min,
                       int16_t pcm_max,
                       float * norm_scale,
                       float * norm_offset);

/*
 * Chunked equivalent of mel_frontend_compute(), added for the
 * WildSonic_Firmware integration (see doc/AI_DETECTION_INTEGRATION_DESIGN.md
 * section 5.2 and doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md).
 * mel_frontend_compute() costs ~704ms measured on real MAX78000 hardware for a
 * 3s clip - too long for one call on a cooperative scheduler shared with
 * real-time audio capture.
 *
 * Usage: call mel_frontend_step_begin(dst) once, then mel_frontend_step()
 * once per t in [0, N_FRAMES_PADDED), in order, one call per scheduler pass.
 * Produces bit-identical output to mel_frontend_compute() when run to
 * completion.
 */
void mel_frontend_step_begin(uint32_t *dst[CNN_IN_GROUPS]);
void mel_frontend_step(const pcm_source_t *src,
                       int16_t             pcm_min,
                       int16_t             pcm_max,
                       int                 t,
                       uint32_t *          dst[CNN_IN_GROUPS]);

#endif /* MEL_FRONTEND_H */
