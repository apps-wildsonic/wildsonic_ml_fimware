#ifndef LIB_DETECT_W_HAL_CNN_HPP
#define LIB_DETECT_W_HAL_CNN_HPP

#include <stdint.h>

/**
 * @brief
 * Thin C++ wrapper over the generated cnn_* C API (lib/detect/src/cnn.c)
 * plus the mel front-end and PCM scratch store, following the same
 * w_hal_* naming/layering convention as the rest of lib/hal/. Keeps
 * DetectTask free of any direct dependency on the generated model files -
 * it talks to this wrapper and to model_manifest.h (from the .cpp only)
 * instead.
 *
 * Not a class: there is exactly one CNN accelerator and one in-flight
 * detection window at a time, matching how AudioTask/StorageTask's HAL
 * wrappers are also free functions over global HW state.
 *
 * IMPORTANT: this header is included unconditionally by DetectTask.hpp,
 * which app/include/globals.hpp includes and instantiates on every core
 * and every target (including SIM/host g++), not just the one core that
 * actually runs DetectTask. It must therefore stay free of any MAX78000
 * hardware/model header (cnn.h, mxc.h, model_manifest.h) - those belong
 * only in w_hal_cnn.cpp, which is excluded from the SIM build (see
 * build/Makefile's note next to DETECT_FOLDER / build/max78000.core.mk).
 */

enum class DetectInitResult : uint8_t
{
    OK,                  // CNN weights loaded, KAT self-test passed
    KAT_MISMATCH,        // CNN ran but output didn't match the known answer
    WEIGHTS_LOAD_FAILED, // weights.bin missing on the SD card, unreadable,
                         // or failed its CRC32 check - distinct from
                         // KAT_MISMATCH, which means weights DID load but
                         // the accelerator's output didn't match
};

struct DetectResult
{
    uint8_t  top1_class_id;
    uint16_t top1_confidence_q8; // sigmoid(logit) * 256
    uint8_t  top2_class_id;
    uint16_t top2_confidence_q8;
    uint32_t
        cnn_time_cycles; // from the generated cnn_time timer, for telemetry
};

/**
 * @brief Power up the CNN accelerator, load weights, and run the boot-time
 * known-answer test (bit-exact check against ai8xize's own simulation of
 * this exact weights blob). Must be called once at boot, before any other
 * w_hal_cnn_* function.
 *
 * On any result other than DetectInitResult::OK, the caller (DetectTask)
 * must disable itself for this boot and must NOT call any other function
 * here - recording must never depend on this having succeeded. DetectTask
 * already implements this as `m_detect_enabled = (w_hal_cnn_init() ==
 * DetectInitResult::OK)`, so adding a new failure value here (e.g.
 * WEIGHTS_LOAD_FAILED) needs no change there.
 */
DetectInitResult w_hal_cnn_init();

/**
 * @brief Begin a new 3s detection window: resets the PCM scratch store and
 * zeroes the CNN input tensor. Call once per window, before any
 * w_hal_cnn_feed_pcm()/w_hal_cnn_frontend_step() call for that window.
 */
void             w_hal_cnn_begin_window();

/**
 * @brief Append up to one audio buffer's worth of 16-bit mono PCM samples
 * into the current window's PCM scratch store (CNN data-memory instances
 * 2-15, see pcm_store.h). `n` must be even per pcm_store_append()'s
 * contract.
 *
 * @return false if the window is already full (caller bug - a window
 * should never receive more than MODEL_CLIP_SAMPLES samples).
 */
bool             w_hal_cnn_feed_pcm(const int16_t *samples, uint32_t n);

/**
 * @brief Run exactly one front-end step (one FFT frame) of the current
 * window, `t` in [0, MODEL_N_FRAMES_PADDED). Call once per
 * DetectTask::run() pass until all MODEL_N_FRAMES_PADDED steps are done -
 * see mel_frontend.h's chunking contract. Costs ~1.4ms per call (measured
 * on real hardware, see the design doc section 2.3/5.2) - bounded and
 * short enough for a cooperative scheduler pass.
 */
void             w_hal_cnn_frontend_step(int t);

/**
 * @brief Kick off the CNN accelerator on the now-complete input tensor.
 * Non-blocking - returns immediately; poll w_hal_cnn_poll_complete().
 */
void             w_hal_cnn_start();

/**
 * @brief Non-blocking poll for CNN completion. The CNN run itself costs
 * ~6.3ms (measured) - short enough to not need chunking the way the
 * front-end does, but still polled rather than blocked on, so a single
 * DetectTask::run() call never blocks for the whole 6.3ms.
 */
bool             w_hal_cnn_poll_complete();

/**
 * @brief Read out the CNN result once w_hal_cnn_poll_complete() is true:
 * unloads accelerator output, converts to logits, applies sigmoid, and
 * picks the top-2 classes. Stops the CNN accelerator (cnn_stop()).
 */
void             w_hal_cnn_finish(DetectResult &out);

#endif // LIB_DETECT_W_HAL_CNN_HPP
