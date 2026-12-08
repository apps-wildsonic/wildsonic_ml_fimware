/*
 * 3 s int16 PCM clip storage for the MAX78000.
 *
 * The MAX78000 has only 128 KB of SRAM, but 512 KB of CNN data memory that is
 * memory-mapped and freely accessible by the Arm core while the accelerator is
 * idle (this is how the generated load_input() writes the network input).
 * The network input occupies data memory instances 0-1; the clip (288 KB) is
 * kept in instances 2..15 (14 x 32 KB = 448 KB) as packed 16-bit pairs while
 * the front-end runs. Everything in this store is dead before cnn_start():
 * the accelerator overwrites those instances with layer outputs.
 *
 * Usage (firmware):
 *   cnn_prepare();                     // init/bias/configure BEFORE touching
 * CNN memory pcm_store_reset(); while (...) pcm_store_append(chunk, n);   // n
 * even mel_frontend_compute(&pcm_store_source, pcm_store_min(),
 * pcm_store_max(), dst);
 *
 * Host build: define PCM_STORE_HOST to back the store with a static array.
 */
#ifndef PCM_STORE_H
#define PCM_STORE_H

#include "mel_frontend.h"
#include <stdint.h>

#define PCM_STORE_FIRST_INSTANCE 2
#define PCM_STORE_NUM_INSTANCES  14
#define PCM_STORE_WORDS_PER_INST 8192u /* 32 KB / 4 */
#define PCM_STORE_CAPACITY                                                     \
    (PCM_STORE_NUM_INSTANCES * PCM_STORE_WORDS_PER_INST * 2u)

void                      pcm_store_reset(void);
/* Append n samples (n must be even). Returns 0, or -1 if the clip would
 * overflow. */
int                       pcm_store_append(const int16_t *samples, uint32_t n);
uint32_t                  pcm_store_count(void);
int16_t                   pcm_store_min(void);
int16_t                   pcm_store_max(void);

/* pcm_source_t adapter over the store (reads past the end return 0). */
extern const pcm_source_t pcm_store_source;

#endif /* PCM_STORE_H */
