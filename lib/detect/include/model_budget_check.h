/**
 * @file model_budget_check.h
 *
 * Build-time memory budget gate (doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md
 * section 5.3). Fails the BUILD, not a field unit, if a vendored model's
 * input tensor + PCM scratch requirement would not fit in the CNN
 * accelerator's data memory alongside pcm_store's layout.
 *
 * NOTE: ai8xize's synthesis log reports weight/bias memory usage as text in
 * synthesis/<model>/log.txt, not as a compile-time constant in cnn.h. Until
 * that's emitted as a #define upstream (see the low-level doc section 5.3),
 * this file can only check the part that IS computable from vendored
 * headers: that the CNN input tensor plus the PCM ring fit in the 14 data
 * memory instances pcm_store.h reserves for them. Weight/bias memory
 * overflow is instead caught by ai8xize.py itself at synthesis time (it
 * refuses to generate cnn.c for a network that doesn't fit) - if cnn.c
 * exists at all, weight/bias memory already fit.
 */
#ifndef MODEL_BUDGET_CHECK_H
#define MODEL_BUDGET_CHECK_H

#include "model_manifest.h"

/* pcm_store.c (and, transitively via its own include, mel_frontend.c) are
 * compiled as C and have C linkage. pcm_store.h has no multiple-inclusion
 * guard exemption, so whichever translation unit includes it FIRST fixes
 * the linkage every later include observes (the include guard makes later
 * includes of the same header a no-op) - w_hal_cnn.cpp already wraps its
 * own #include "pcm_store.h" in extern "C" for exactly this reason, but
 * that protection is silently defeated if this header (included earlier,
 * by w_hal_cnn.cpp's own include list) pulls pcm_store.h in first without
 * the same wrapper. Confirmed empirically: omitting this wrapper produced
 * mangled-vs-unmangled undefined references (_Z16pcm_store_appendPKsm
 * etc.) at link time even though pcm_store.c's object file genuinely
 * defined the unmangled C symbols. */
#ifdef __cplusplus
extern "C"
{
#endif
#include "pcm_store.h"
#ifdef __cplusplus
}
#endif

/* PCM_STORE_CAPACITY (pcm_store.h) is denominated in SAMPLES, matching
 * pcm_store_append()'s `n` parameter - not bytes. Comparing MODEL_CLIP_SAMPLES
 * directly against it, not a byte count, is the correct comparison.
 * static_assert is the C++11 keyword equivalent of C11's _Static_assert. */
#ifdef __cplusplus
#define MODEL_BUDGET_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define MODEL_BUDGET_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

MODEL_BUDGET_STATIC_ASSERT(
    (uint32_t)MODEL_CLIP_SAMPLES <= PCM_STORE_CAPACITY,
    "model's clip (MODEL_CLIP_SAMPLES) exceeds pcm_store's "
    "reserved CNN data-memory capacity - either the model's clip "
    "length grew, or pcm_store's instance count needs revisiting");

MODEL_BUDGET_STATIC_ASSERT(
    (uint32_t)MODEL_IN_PIXELS * MODEL_IN_CH <= 2u * 8192u * 4u,
    "model's CNN input tensor no longer fits the 2 data-memory "
    "instances mel_frontend.h's CNN_IN_ADDR_GROUP0/1 assume - "
    "check CNN_DATA_INSTANCE usage before changing input shape");

#endif /* MODEL_BUDGET_CHECK_H */
