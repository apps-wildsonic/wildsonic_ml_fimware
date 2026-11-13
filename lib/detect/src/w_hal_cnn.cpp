#include "w_hal_cnn.hpp"

#include <math.h>
#include <string.h>

#include "crc32.hpp"
#include "model_budget_check.h" // build-time memory budget gate (ss5.3 of the low-level doc)
#include "w_hal_sd_card.hpp"

// cnn.c, mel_frontend.c and pcm_store.c are compiled as C (see build wiring)
// and therefore have C linkage; wrap their headers so this C++ translation
// unit calls them correctly.
extern "C"
{
#include "cnn.h"
#include "led.h" // cnn.h's CNN_START/CNN_COMPLETE macros expand to LED_On()/LED_Off()
#include "mel_frontend.h"
#include "mxc.h" // MSDK master include - MXC_S_GCR_PCLKDIV_* register field macros
#include "pcm_store.h"
}

// cnn.h declares `extern volatile uint32_t cnn_time;` (the generated
// CNN_ISR/cnn_start() stopwatch, started/stopped via CNN_START/CNN_COMPLETE)
// but, unlike the ai8xize example projects this was ported from, never
// defines it - the example convention is for the project's own main.c to
// supply it. This integration has no main.c playing that role, so it is
// defined here instead. The braced `extern "C" { ... }` form (as opposed to
// `extern "C" <decl>;`, which - like a plain `extern` storage-class
// specifier - would just be another declaration, not a definition) gives
// this C language linkage, matching cnn.h's own extern "C" declaration
// (via model_manifest.h), while still being an actual definition that
// provides storage - confirmed necessary empirically: omitting the braces
// produced an unresolved `cnn_time` at link time.
extern "C"
{
    volatile uint32_t cnn_time;
}

// WS_ENABLE_BOOT_KAT: boot-time known-answer test, gated out by default.
//
// The KAT feeds the accelerator ai8xize's own sample input and checks
// the real hardware output bit-exact against ai8xize's simulation - it
// validates the CNN accelerator's COMPUTE pipeline (silicon + this exact
// weights blob actually produce the right answer), which is a different
// thing from load_weights_from_sd()'s CRC32 check (which validates the
// WEIGHTS DATA arrived intact). Disabling the KAT keeps the CRC32 data-
// integrity gate fully active - w_hal_cnn_init() still returns
// WEIGHTS_LOAD_FAILED on a missing/corrupt/short weights.bin either way.
// What's given up is the hardware/inference-pipeline self-test.
//
// Why disabled by default: the 3 sample vectors below cost ~49 KB of
// CORE_0's flash budget (s_kat_sample_input_0/4 at 24,576 B each, plus
// s_kat_sample_output), which this project can no longer spare - see
// doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md ss5.4 and the flash-
// partitioning work around it. Re-enable for a manufacturing/validation
// build (to confirm a specific unit's accelerator + flashed weights
// combination actually computes correctly) by building with
// -DWS_ENABLE_BOOT_KAT=1.
#ifdef WS_ENABLE_BOOT_KAT
// Pure-data headers (macros + static const arrays) - no linkage concerns.
#include "sampledata.h"
#include "sampleoutput.h"
#include "test_vector.h"
#endif // WS_ENABLE_BOOT_KAT

namespace
{
    // CNN input memory pointers (generated code's expected globals - see
    // max78000_board/firmware/main.c, ported here rather than shared verbatim
    // since that file also contains unrelated serial/SD-batch application code
    // this integration doesn't use).
    uint32_t *s_cnn_input[MODEL_IN_GROUPS] = {CNN_IN_ADDR_GROUP0,
                                              CNN_IN_ADDR_GROUP1};

// Relocates this scratch to SRAM1 instead of SRAM0 (see .detect_scratch
// in build/max78000_arm.ld, and lib/detect/src/mel_frontend.c's
// DETECT_SCRATCH, which this mirrors) - SRAM0 (.data+.bss) didn't have
// room left for it; SRAM1 had ~28 KB sitting unused next to a 4 KB
// stack. Purely a placement change - these buffers' sizes and lifetimes
// are unchanged.
#define DETECT_SCRATCH __attribute__((section(".detect_scratch")))

    int32_t s_ml_data[MODEL_NUM_CLASSES] DETECT_SCRATCH;
    float   s_logits[MODEL_NUM_CLASSES] DETECT_SCRATCH;

#ifdef WS_ENABLE_BOOT_KAT
    // Known-answer-test vectors (ai8xize sample input/output for this exact
    // weights blob) - only ever used by w_hal_cnn_init()'s boot-time KAT.
    const uint32_t s_kat_sample_input_0[] = SAMPLE_INPUT_0;
    const uint32_t s_kat_sample_input_4[] = SAMPLE_INPUT_4;
    const uint32_t s_kat_sample_output[]  = SAMPLE_OUTPUT;
#endif // WS_ENABLE_BOOT_KAT

    inline float sigmoidf(float x)
    {
        return 1.0f / (1.0f + expf(-x));
    }

    void logits_from_output()
    {
        const float scale =
            1.0f / static_cast<float>(1u << MODEL_OUTPUT_SCALE_LOG2);
        for (int i = 0; i < MODEL_NUM_CLASSES; i++)
        {
            s_logits[i] = static_cast<float>(s_ml_data[i]) * scale;
        }
    }

#ifdef WS_ENABLE_BOOT_KAT
    // Bit-exact check of the accelerator output against ai8xize's own
    // simulation of this exact weights blob - ported from
    // max78000_board/firmware/main.c's check_sample_output().
    bool check_sample_output()
    {
        const uint32_t *   ptr = s_kat_sample_output;
        volatile uint32_t *addr;
        while ((addr = reinterpret_cast<volatile uint32_t *>(*ptr++)) !=
               nullptr)
        {
            uint32_t mask = *ptr++;
            uint32_t len  = *ptr++;
            for (uint32_t i = 0; i < len; i++)
            {
                if ((*addr++ & mask) != *ptr++)
                {
                    return false;
                }
            }
        }
        return true;
    }
#endif // WS_ENABLE_BOOT_KAT

    // weights.bin: the SD-card file packed by lib/detect/tools/pack_weights.py
    // from the same KERNELS/BIAS_0..3 macros (weights.h) that used to be
    // compiled directly into cnn.c as static arrays - see cnn.h's doc comment
    // on cnn_weight_reader_fn for why. Header layout (all fields
    // little-endian, matching MAX78000's native endianness) must stay in
    // sync with that script's WeightsFileHeader-equivalent struct below.
    constexpr const char *kWeightsFilePath = "weights.bin";
    constexpr uint32_t    kWeightsFileMagic =
        0x574D4431u; // 'WMD1', arbitrary sentinel
    constexpr uint32_t kWeightsFileVersion = 1u;

    struct WeightsFileHeader
    {
        uint32_t magic;
        uint32_t version;
        uint32_t crc32; // compute_crc32()'s convention (lib/crc/crc32.cpp):
                        // init 0xFFFFFFFF, no final complement - NOT the
                        // value zlib/binascii's crc32() would return for the
                        // same bytes. Computed over everything that follows
                        // this header (the kernels stream, then bias_0..3
                        // concatenated in that order).
    };

    // Threaded through cnn_load_weights()/cnn_load_bias() as the
    // cnn_weight_reader_fn context: the open file to stream from, plus a
    // running CRC accumulated over every byte actually read, checked against
    // WeightsFileHeader::crc32 once both calls finish. Checking the CRC AFTER
    // feeding the accelerator (rather than in a separate pass first) avoids
    // reading this ~291 KB file from the SD card twice at boot - if the CRC
    // doesn't match, the weights just-written are simply never trusted
    // (w_hal_cnn_init() returns WEIGHTS_LOAD_FAILED without running the KAT),
    // matching the existing "detection must fail safe, recording is
    // unaffected" pattern used for an outright KAT_MISMATCH.
    struct SdWeightReaderCtx
    {
        wFileHandle file_handle;
        uint32_t    running_crc;
    };

    extern "C" int
    w_hal_cnn_sd_weight_reader(void *ctx_ptr, void *dst, uint32_t n_bytes)
    {
        SdWeightReaderCtx * ctx = static_cast<SdWeightReaderCtx *>(ctx_ptr);
        uint32_t            bytes_read = 0;
        const wHalErrorCode error_code =
            w_hal_sd_card_read_from_file(dst,
                                         n_bytes,
                                         bytes_read,
                                         ctx->file_handle);
        if (error_code != wHalErrorCode::NO_ERROR || bytes_read != n_bytes)
        {
            return -1;
        }
        ctx->running_crc = compute_crc32(dst, n_bytes, ctx->running_crc);
        return 0;
    }

    // Opens weights.bin, validates its header, streams its payload into the
    // CNN accelerator via cnn_load_weights()/cnn_load_bias(), and checks the
    // running CRC accumulated while doing so against the header's stored
    // value. Returns false (leaving the accelerator's weight/bias state
    // unspecified, same as an early KAT failure already tolerates) on any
    // failure: file missing, short read, bad magic/version, or CRC mismatch -
    // SD card access failures are expected here (removable media, not every
    // unit necessarily provisioned) and must not escalate past "detection
    // disabled for this boot".
    bool load_weights_from_sd()
    {
        wFileHandle   file_handle;
        wHalErrorCode open_err = w_hal_sd_card_open_file(
            kWeightsFilePath,
            static_cast<uint32_t>(strlen(kWeightsFilePath)),
            file_handle);
        if (open_err != wHalErrorCode::NO_ERROR)
        {
            const char *alt_path = "/weights.bin";
            open_err =
                w_hal_sd_card_open_file(alt_path,
                                        static_cast<uint32_t>(strlen(alt_path)),
                                        file_handle);
        }
        if (open_err != wHalErrorCode::NO_ERROR)
        {
            return false;
        }

        WeightsFileHeader header;
        uint32_t          bytes_read = 0;
        bool              ok         = (w_hal_sd_card_read_from_file(&header,
                                                sizeof(header),
                                                bytes_read,
                                                file_handle) ==
                   wHalErrorCode::NO_ERROR) &&
                  bytes_read == sizeof(header) &&
                  header.magic == kWeightsFileMagic &&
                  header.version == kWeightsFileVersion;

        if (ok)
        {
            SdWeightReaderCtx ctx{
                file_handle,
                0xFFFFFFFFu}; // seed matches compute_crc32()'s default
            ok = (cnn_load_weights(w_hal_cnn_sd_weight_reader, &ctx) ==
                  CNN_OK) &&
                 (cnn_load_bias(w_hal_cnn_sd_weight_reader, &ctx) == CNN_OK) &&
                 (ctx.running_crc == header.crc32);
        }

        w_hal_sd_card_close_file(file_handle);
        return ok;
    }

    // Power-cycle the CNN accelerator and reload everything from a clean
    // state. Ported from max78000_board/firmware/main.c's cnn_prepare();
    // returns bool (the original returned nothing) because loading weights
    // can now fail (missing/corrupt SD file) in a way the original flash-array
    // version structurally could not - see load_weights_from_sd().
    bool cnn_prepare()
    {
        cnn_disable();
        cnn_enable(MXC_S_GCR_PCLKDIV_CNNCLKSEL_PCLK,
                   MXC_S_GCR_PCLKDIV_CNNCLKDIV_DIV1);
        cnn_init();

        if (!load_weights_from_sd())
        {
            return false;
        }

        cnn_configure();
        for (int g = 0; g < MODEL_IN_GROUPS; g++)
        {
            memset(s_cnn_input[g], 0, MODEL_IN_PIXELS * sizeof(uint32_t));
        }
        return true;
    }
} // namespace

DetectInitResult w_hal_cnn_init()
{
    mel_frontend_init();
    if (!cnn_prepare())
    {
        return DetectInitResult::WEIGHTS_LOAD_FAILED;
    }

#ifndef WS_ENABLE_BOOT_KAT
    // KAT disabled for this build (see the WS_ENABLE_BOOT_KAT comment
    // above s_kat_sample_input_0's declaration) - cnn_prepare() above
    // already left the accelerator loaded and ready; load_weights_from_sd()
    // inside it already verified the weights data's CRC32, so the one
    // thing skipped here is validating the accelerator's own compute
    // output against ai8xize's simulation.
    return DetectInitResult::OK;
#else
    // Known-answer test: feed ai8xize's own sample input, run the real
    // accelerator, and check both the raw hardware output (bit-exact) and
    // the resulting top-1 class against the recorded PyTorch reference.
    // This is the trust gate for "is this model+weights combo safe to act
    // on" - see doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md section 4.3.
    memcpy32(s_cnn_input[0], s_kat_sample_input_0, MODEL_IN_PIXELS);
    memcpy32(s_cnn_input[1], s_kat_sample_input_4, MODEL_IN_PIXELS);

    cnn_start();
    while (cnn_time == 0)
    {
        // KAT runs once at boot before any audio capture is in flight -
        // a brief blocking wait here (not the per-window chunking used
        // for live detection) is acceptable.
    }
    cnn_unload(reinterpret_cast<uint32_t *>(s_ml_data));
    cnn_stop();

    const bool bit_exact = check_sample_output();
    logits_from_output();

    // Matches max78000_board/firmware/main.c's known_answer_test() pass
    // condition EXACTLY (confirmed against its source, not re-derived):
    // bit-exact hardware output AND top-1 class match AND max logit error
    // vs. the recorded PyTorch reference stays under 0.05. An earlier
    // version of this function only checked the first two and would have
    // silently reported OK on real hardware where max_err was 0.373 -
    // caught by flashing this exact KAT to a real board, see
    // doc/AI_DETECTION_TEST_CASES_AND_GAPS.md F1.
    int   top1    = 0;
    float max_err = 0.0f;
    for (int i = 0; i < MODEL_NUM_CLASSES; i++)
    {
        const float err = fabsf(s_logits[i] - test_expected_logits[i]);
        if (err > max_err)
        {
            max_err = err;
        }
        if (s_logits[i] > s_logits[top1])
        {
            top1 = i;
        }
    }

    if (!bit_exact || max_err >= 0.05f || top1 != TEST_TOP1)
    {
        return DetectInitResult::KAT_MISMATCH;
    }

    // Leave the accelerator in the same clean state cnn_prepare() produces,
    // ready for the first real window. This re-reads weights.bin from the
    // SD card a second time (the KAT run above already consumed the
    // accelerator's weight/bias state) - if that second read fails where
    // the first one just succeeded, treat it the same as any other
    // weights-load failure rather than returning OK with the accelerator
    // left in a KAT-passed-but-now-unprepared state.
    if (!cnn_prepare())
    {
        return DetectInitResult::WEIGHTS_LOAD_FAILED;
    }
    return DetectInitResult::OK;
#endif // WS_ENABLE_BOOT_KAT
}

void w_hal_cnn_begin_window()
{
    pcm_store_reset();
    mel_frontend_step_begin(s_cnn_input);
}

bool w_hal_cnn_feed_pcm(const int16_t *samples, uint32_t n)
{
    return pcm_store_append(samples, n) == 0;
}

void w_hal_cnn_frontend_step(int t)
{
    mel_frontend_step(&pcm_store_source,
                      pcm_store_min(),
                      pcm_store_max(),
                      t,
                      s_cnn_input);
}

void w_hal_cnn_start()
{
    cnn_start();
}

bool w_hal_cnn_poll_complete()
{
    return cnn_time != 0;
}

void w_hal_cnn_finish(DetectResult &out)
{
    cnn_unload(reinterpret_cast<uint32_t *>(s_ml_data));
    out.cnn_time_cycles = cnn_time;
    cnn_stop();

    logits_from_output();

    int top1 = 0;
    int top2 = 1;
    if (s_logits[1] > s_logits[0])
    {
        top1 = 1;
        top2 = 0;
    }

    for (int i = 2; i < MODEL_NUM_CLASSES; i++)
    {
        if (s_logits[i] > s_logits[top1])
        {
            top2 = top1;
            top1 = i;
        }
        else if (s_logits[i] > s_logits[top2])
        {
            top2 = i;
        }
    }

    out.top1_class_id = static_cast<uint8_t>(top1);
    out.top1_confidence_q8 =
        static_cast<uint16_t>(sigmoidf(s_logits[top1]) * 256.0f);
    out.top2_class_id = static_cast<uint8_t>(top2);
    out.top2_confidence_q8 =
        static_cast<uint16_t>(sigmoidf(s_logits[top2]) * 256.0f);
}
