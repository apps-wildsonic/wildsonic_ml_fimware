#if __CORE__ == DETECT_CORE

#include <string.h>

#include "DetectTask.hpp"
#include "model_manifest.h" // MODEL_CLIP_SAMPLES / MODEL_N_FRAMES_PADDED - deliberately
// not in DetectTask.hpp, see w_hal_cnn.hpp's doc comment
// not in DetectTask.hpp, see w_hal_cnn.hpp's doc comment
#include "PredictionLog.hpp"
#include "shared.hpp"
#include "trace.hpp"
#include "w_hal_rtc.hpp"

/**
 * @brief
 * Set up and initialization for Detect Task
 *
 * Runs the boot-time known-answer test (bit-exact check of the CNN
 * accelerator + loaded weights against ai8xize's own simulation). If it
 * fails, m_detect_enabled stays false and run() falls back to the same
 * always-"detected" passthrough the original stub used - recording must
 * never depend on this test passing. See
 * doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md section 4.3.
 *
 * @param queues_info queue information
 */
void DetectTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    // Save pointer to message array
    m_p_detect_msgs                 = queues_info.detect_msgs;

    // Save queue pointers
    m_p_detect_request_queue        = &queues_info.detect_request_queue;
    m_p_detect_response_queue       = &queues_info.detect_response_queue;

    const DetectInitResult init_res = w_hal_cnn_init();
    m_detect_enabled                = (init_res == DetectInitResult::OK);

    if (m_detect_enabled)
    {
        w_hal_cnn_begin_window();
        LOG_MSG(TraceFile::DETECT_TASK_CPP,
                "AI Detection: initialized successfully (weights loaded)\n");
    }
    else if (init_res == DetectInitResult::WEIGHTS_LOAD_FAILED)
    {
        LOG_MSG(TraceFile::DETECT_TASK_CPP,
                "AI Detection: DISABLED (weights.bin not found on SD card)\n");
    }
    else
    {
        LOG_MSG(TraceFile::DETECT_TASK_CPP,
                "AI Detection: DISABLED (KAT self-test mismatch)\n");
    }
    if (m_detect_enabled)
    {
        w_hal_cnn_begin_window(); // reset PCM store + zero CNN input before
                                  // window 1
    }
}

/**
 * @brief Feed up to `length` bytes of 16-bit mono PCM from the given
 * audio buffer into the in-flight window, clamped to MODEL_CLIP_SAMPLES.
 * Transitions to the frontend-stepping state once a window fills.
 */
void DetectTask::accumulate_buffer(buffer_id_t buffer_id, uint16_t length)
{
    if (m_frontend_active)
    {
        // Mid-window-processing "classification-deaf" gap (~710ms,
        // measured) - this buffer's audio is still recorded normally by
        // AudioTask/StorageTask; it is simply not fed into a
        // classification window. See DetectTask.hpp's accumulate_buffer
        // doc comment.
        return;
    }

    // get_buffer_address() returns uint8_t* into shared.hpp's audio_buffer
    // array, which carries no stronger alignment guarantee than 1 byte at
    // the type level (nothing elsewhere in this codebase reinterprets it
    // as a wider type - AudioTask/StorageTask only ever move it as raw
    // bytes). Reinterpreting it directly as int16_t* would be undefined
    // behavior if a given buffer_id's address isn't actually 2-byte
    // aligned, and -Wcast-align correctly flags that risk. Copy through a
    // small, properly-aligned local scratch buffer instead - cheap bulk
    // memcpy, no unaligned access, no large permanent allocation (this is
    // stack-local, not a new class member) given the already-tight 4KB
    // per-core stack budget.
    const uint8_t *p_raw       = get_buffer_address(buffer_id);
    uint32_t       num_samples = length / sizeof(int16_t);

    const uint32_t remaining   = MODEL_CLIP_SAMPLES - m_window_samples_fed;
    if (num_samples > remaining)
    {
        num_samples = remaining;
    }

    // pcm_store_append() requires an even sample count.
    num_samples &= ~1u;

    constexpr uint32_t kScratchSamples = 64; // 128 B of stack, not SRAM
    int16_t            scratch[kScratchSamples];
    uint32_t           offset = 0;
    while (offset < num_samples)
    {
        uint32_t chunk = num_samples - offset;
        if (chunk > kScratchSamples)
        {
            chunk = kScratchSamples;
        }
        chunk &= ~1u; // stay even per sub-chunk too
        if (chunk == 0)
        {
            break;
        }

        memcpy(scratch,
               p_raw + offset * sizeof(int16_t),
               chunk * sizeof(int16_t));
        w_hal_cnn_feed_pcm(scratch, chunk);
        offset += chunk;
    }
    m_window_samples_fed += offset;

    if (m_window_samples_fed >= MODEL_CLIP_SAMPLES)
    {
        LOG_MSG_WITH_ARGS(
            TraceFile::DETECT_TASK_CPP,
            "Window %lu filled (%lu samples) - running CNN inference...\n",
            static_cast<unsigned long>(m_windows_completed + 1),
            static_cast<unsigned long>(m_window_samples_fed));
        m_frontend_active = true;
        m_frontend_step_t = 0;
        m_cnn_started     = false;
    }
}

/**
 * @brief Pop and ack at most one pending detect-queue message.
 *
 * IMPORTANT: the GOOD / DETECT_BUFFER_FULLY_LOADED cadence below, and the
 * aggregate verdict always resolving to DETECT_SOUND_EVENT_DETECTED, are
 * NOT just carried over from the original stub for convenience - they are
 * load-bearing for the existing AudioTask/OCM protocol and must not change
 * in this version:
 *
 *   AudioTask::process_ocm_reads() only forwards OCM data to StorageTask up
 *   to m_ocm_detect_done_pointer, which only advances when AudioTask
 *   receives a DETECT_SOUND_EVENT_DETECTED/_NOT_DETECTED response to an
 *   aggregate "give me your verdict" request - and AudioTask only sends
 *   that aggregate request when a prior data-message response carried
 *   DETECT_BUFFER_FULLY_LOADED. If this task stopped sending that status
 *   on a short, regular cadence, OCM->storage forwarding would silently
 *   stall (and, on the FTHR_RevA dev board's 128KB OCM specifically,
 *   overflow well before one 3s AI window's ~70 buffers accumulate).
 *
 * The real AI accumulation (accumulate_buffer()) is therefore layere
 * ADDITIVELY on top of this unchanged cadence: it taps the same buffers
 * for its own independent, longer-timescale 3s window without altering
 * any status this function sends back to AudioTask. Gating storage on a
 * real verdict (Tiers 2/3, doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md
 * section 5.2) is a deliberate later change to make here, not an
 * oversight - see that doc before changing the DETECTED constant below.
 *
 * @return true if a message was processed
 */
bool DetectTask::handle_one_queue_message()
{
    static constexpr uint32_t MAX_TRANSFERS_FOR_DETECTION = 4;

    detect_request_id_t       detect_request_id;
    if (!m_p_detect_request_queue->pop(detect_request_id))
    {
        return false;
    }

    DetectRequestMsg *p_detect_request = &m_p_detect_msgs[detect_request_id];

    if (p_detect_request->is_detect_msg())
    {
        // Should only ever arrive right after a FULLY_LOADED response reset
        // the counter below (AudioTask serializes to one in-flight detect
        // request at a time) - preserved from the original stub as a
        // protocol invariant check, not new behavior.
        SYSTEM_ASSERT_EQUAL(m_transfer_count, 0);

        // Aggregate verdict request (buffer_id == INVALID_BUFFER_ID).
        // Annotate-only in this version: m_last_result/m_windows_completed
        // are available for future SD logging, but storage is never
        // gated on them yet - see the doc comment above.
        p_detect_request->set_status(MsgStatus::DETECT_SOUND_EVENT_DETECTED);
    }
    else
    {
        buffer_id_t buffer_id;
        uint16_t    buffer_length;
        p_detect_request->get_buffer(buffer_id, buffer_length);

        if (m_detect_enabled)
        {
            accumulate_buffer(buffer_id, buffer_length);
        }
        // If detection is disabled (KAT failed at boot), this buffer is
        // simply acked below with no detection side effect.

        if (++m_transfer_count == MAX_TRANSFERS_FOR_DETECTION)
        {
            p_detect_request->set_status(MsgStatus::DETECT_BUFFER_FULLY_LOADED);
            m_transfer_count = 0;
        }
        else
        {
            p_detect_request->set_status(MsgStatus::GOOD);
        }
    }

    return m_p_detect_response_queue->push(detect_request_id);
}

/**
 * @brief Advance the in-flight window by exactly one bounded step: one FFT
 * frame (~1.4ms, measured on real hardware), or one CNN start/completion
 * poll (CNN run itself is ~6.3ms but is polled rather than blocked on, so
 * no single call here ever blocks for that long). See the design doc
 * section 5.2 for why this chunking is load-bearing, not just tidy.
 */
void DetectTask::advance_detection_window()
{
    if (!m_frontend_active)
    {
        return;
    }

    if (m_frontend_step_t < MODEL_N_FRAMES_PADDED)
    {
        w_hal_cnn_frontend_step(m_frontend_step_t);
        m_frontend_step_t++;
        return;
    }

    if (!m_cnn_started)
    {
        w_hal_cnn_start();
        m_cnn_started = true;
        return;
    }

    if (!w_hal_cnn_poll_complete())
    {
        return; // still running; try again next pass
    }

    w_hal_cnn_finish(m_last_result);
    m_windows_completed++;

    // wildsonic hand-patch: the detection result was computed but never
    // logged anywhere - this is the only record of what the model
    // actually decided per window. cnn_time_cycles is misleadingly named:
    // despite the name, w_hal_cnn.cpp confirms it's microseconds from the
    // CNN accelerator's own hardware timer (TMR0), not a cycle count. One
    // call per ~710ms window, so this doesn't add meaningful log-buffer
    // pressure.
    const char *top1_name = model_class_label(m_last_result.top1_class_id);
    const char *top2_name = model_class_label(m_last_result.top2_class_id);

    LOG_MSG_WITH_ARGS(
        TraceFile::DETECT_TASK_CPP,
        "window %lu: top1=%s (id=%u, q8=%u) top2=%s (id=%u, q8=%u) "
        "cnn_us=%lu\n",
        static_cast<unsigned long>(m_windows_completed),
        top1_name,
        static_cast<unsigned>(m_last_result.top1_class_id),
        static_cast<unsigned>(m_last_result.top1_confidence_q8),
        top2_name,
        static_cast<unsigned>(m_last_result.top2_class_id),
        static_cast<unsigned>(m_last_result.top2_confidence_q8),
        static_cast<unsigned long>(m_last_result.cnn_time_cycles));

#ifdef WS_PREDICTIONS_CSV
    {
        PredictionRecord rec;
        rec.window      = static_cast<uint32_t>(m_windows_completed);
        rec.utc_seconds = static_cast<uint32_t>(w_hal_rtc_get_time());
        rec.cnn_us      = static_cast<uint32_t>(m_last_result.cnn_time_cycles);
        rec.top1_id     = static_cast<uint8_t>(m_last_result.top1_class_id);
        rec.top1_q8 = static_cast<uint8_t>(m_last_result.top1_confidence_q8);
        rec.top2_id = static_cast<uint8_t>(m_last_result.top2_class_id);
        rec.top2_q8 = static_cast<uint8_t>(m_last_result.top2_confidence_q8);
        PredictionLog::push(rec);
    }
#endif

    // Window complete - ready to accumulate the next one.
    m_frontend_active    = false;
    m_cnn_started        = false;
    m_window_samples_fed = 0;
    w_hal_cnn_begin_window(); // reset PCM store + zero CNN input for the next
                              // window
}

/**
 * @brief
 * Main routine for Detect Task
 *
 * @return TaskErrorCode NoError
 */
TaskErrorCode DetectTask::run()
{
    handle_one_queue_message();
    advance_detection_window();

    switch (shared_glbl.shutdown_stage)
    {
        case shutdown_stage_t::Stage_4:
        {
            // Check for Detect request queue to be empty and go to
            // sleep
            SYSTEM_ASSERT_TRUE(m_p_detect_request_queue->isEmpty())
            shared_glbl.shutdown_stage = static_cast<shutdown_stage_t>(
                static_cast<int>(shared_glbl.shutdown_stage) + 1);
            return TaskErrorCode::Sleep;
        }
        default:
        {
            break;
        }
    }

    return TaskErrorCode::NoError;
}

#endif // __CORE__ == DETECT_CORE
