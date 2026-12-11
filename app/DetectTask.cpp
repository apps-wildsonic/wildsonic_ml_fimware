#if __CORE__ == DETECT_CORE

#include <stdio.h>
#include <string.h>

#include "DetectTask.hpp"
#include "device_config.hpp"
#include "model_manifest.h" // MODEL_CLIP_SAMPLES / MODEL_N_FRAMES_PADDED - deliberately
// not in DetectTask.hpp, see w_hal_cnn.hpp's doc comment
extern "C"
{
#include "pcm_store.h"
}
#include "PredictionLog.hpp"
#include "SpeciesStore.hpp"
#include "shared.hpp"
#include "trace.hpp"
#include "w_hal_i2s.hpp"
#include "w_hal_rtc.hpp"

#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
struct stage_block_st
{
    w_hal_rtc_time_st time;
    uint16_t          length;
    bool              gap_before;
};

static uint8_t s_detect_stage_read_buffer[BUFFER_SIZE]
    __attribute__((section(".detect_scratch")));
static stage_block_st s_stage_blocks[DETECT_STAGE_BLOCKS]
    __attribute__((section(".detect_scratch")));
#endif

/**
 * @brief
 * Set up and initialization for Detect Task
 *
 * Validates the active device configuration once at initialization against
 * the model's required input parameters (48 kHz, 16-bit, mono, AI mode).
 * If valid and AI mode is selected, runs the boot-time known-answer test (KAT).
 * If configuration is invalid or KAT fails, m_detect_enabled stays false and
 * audio recording continues completely normally without CNN inference.
 *
 * @param queues_info queue information
 */
void DetectTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    // Save pointer to message array
    m_p_detect_msgs           = queues_info.detect_msgs;

    // Save queue pointers
    m_p_detect_request_queue  = &queues_info.detect_request_queue;
    m_p_detect_response_queue = &queues_info.detect_response_queue;

#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    shared_glbl.detect_stage_transfer.request_ready    = false;
    shared_glbl.detect_stage_transfer.completion_ready = false;
    shared_glbl.detect_stage_transfer.operation = DetectStageOperation::NONE;
    shared_glbl.detect_stage_transfer.buffer_id = INVALID_BUFFER_ID;
    shared_glbl.detect_stage_transfer.length    = 0;
    shared_glbl.detect_stage_transfer.address   = 0;
    shared_glbl.detect_stage_transfer.p_buffer  = nullptr;
#endif

    // 1. Validate device configuration once at initialization
    // Dedicated AI build: Detector Selection setting is IGNORED. AI detection
    // runs unless the user switched it off (flags.disable_detection).
    const DeviceConfig::config_page_st *p_config     = DeviceConfig::p_page;
    bool                                config_valid = false;
    char                                config_status_str[64];
    char                                cnn_init_str[64];
    ModelLoad                           model_load = ModelLoad::FAILED;
    const bool                          switched_off =
        (p_config != nullptr) && (p_config->flags.flags.disable_detection != 0);

    if (p_config == nullptr)
    {
        snprintf(config_status_str,
                 sizeof(config_status_str),
                 "INVALID (Config page is null)");
        snprintf(cnn_init_str, sizeof(cnn_init_str), "SKIPPED");
    }
    else
    {
        // Check required input parameters: 48 kHz, 16-bit, mono
        if (p_config->sampling_rate != MODEL_SAMPLE_RATE_HZ)
        {
            snprintf(config_status_str,
                     sizeof(config_status_str),
                     "INVALID (Sampling rate %lu != %u Hz)",
                     static_cast<unsigned long>(p_config->sampling_rate),
                     static_cast<unsigned>(MODEL_SAMPLE_RATE_HZ));
            snprintf(cnn_init_str, sizeof(cnn_init_str), "SKIPPED");
        }
        else if (p_config->audio_sampling_width != 16)
        {
            snprintf(config_status_str,
                     sizeof(config_status_str),
                     "INVALID (Bit depth %u != 16-bit)",
                     static_cast<unsigned>(p_config->audio_sampling_width));
            snprintf(cnn_init_str, sizeof(cnn_init_str), "SKIPPED");
        }
        else if (p_config->num_audio_channels != 1)
        {
            snprintf(config_status_str,
                     sizeof(config_status_str),
                     "INVALID (Channels %u != 1 / mono)",
                     static_cast<unsigned>(p_config->num_audio_channels));
            snprintf(cnn_init_str, sizeof(cnn_init_str), "SKIPPED");
        }
        else
        {
            config_valid = true;
            snprintf(config_status_str, sizeof(config_status_str), "VALID");
        }
    }

    // 2. Initialize CNN model whenever configuration is valid and detection is
    // on. Switched off means weights.bin is not even read.
    if (switched_off)
    {
        m_detect_enabled = false;
        snprintf(cnn_init_str, sizeof(cnn_init_str), "SKIPPED (switched off)");
    }
    else if (config_valid)
    {
        const DetectInitResult init_res = w_hal_cnn_init();
        if (init_res == DetectInitResult::OK)
        {
            m_detect_enabled = true;
            model_load       = ModelLoad::OK;
            snprintf(cnn_init_str, sizeof(cnn_init_str), "SUCCESS");
        }
        else if (init_res == DetectInitResult::WEIGHTS_LOAD_FAILED)
        {
            m_detect_enabled = false;
            model_load       = ModelLoad::NO_WEIGHTS;
            snprintf(cnn_init_str,
                     sizeof(cnn_init_str),
                     "FAILED (weights.bin not found on SD card)");
        }
        else
        {
            m_detect_enabled = false;
            snprintf(cnn_init_str,
                     sizeof(cnn_init_str),
                     "FAILED (KAT self-test mismatch)");
        }
    }
    else
    {
        m_detect_enabled = false;
    }

    shared_glbl.detect_state = detect_state_at_boot(
        p_config != nullptr, switched_off, config_valid, model_load);

    // 3. Print required startup logs (Section 7)
    printf("\nAI DETECTION INITIALIZATION\n"
           "Model: %s\n"
           "Model Version: %u\n"
           "Sampling Rate: %lu Hz\n"
           "Format: Signed 16-bit PCM\n"
           "Channels: %u\n"
           "Window: 3 seconds\n"
           "Samples: %u\n"
           "Configuration: %s\n"
           "Detector Selection: IGNORED (DEDICATED AI BUILD)\n"
           "CNN Initialization: %s\n"
           "AI Detection: %s\n"
           "Mode: %s\n\n",
           MODEL_NAME,
           static_cast<unsigned>(MODEL_VERSION),
           p_config ? static_cast<unsigned long>(p_config->sampling_rate) : 0UL,
           p_config ? static_cast<unsigned>(p_config->num_audio_channels) : 0U,
           static_cast<unsigned>(MODEL_CLIP_SAMPLES),
           config_status_str,
           cnn_init_str,
           m_detect_enabled ? "ENABLED" : "DISABLED",
           switched_off ? "OFF (user setting)" : "ON");

    LOG_MSG_WITH_ARGS(TraceFile::DETECT_TASK_CPP,
                      "AI Detection: %s (CNN: %s)\n",
                      m_detect_enabled ? "ENABLED" : "DISABLED",
                      cnn_init_str);

    if (m_detect_enabled)
    {
        reset_window_accumulation();
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
        const uint32_t external_size = shared_glbl.external_memory_size;
        if (external_size >= DETECT_STAGE_BYTES + (NUM_BUFFERS * BUFFER_SIZE))
        {
            m_stage_enabled      = true;
            m_stage_base_address = external_size - DETECT_STAGE_BYTES;
            shared_glbl.detect_stage_transfer.request_ready    = false;
            shared_glbl.detect_stage_transfer.completion_ready = false;
            shared_glbl.detect_stage_transfer.operation =
                DetectStageOperation::NONE;
            shared_glbl.detect_stage_transfer.buffer_id = INVALID_BUFFER_ID;
            shared_glbl.detect_stage_transfer.length    = 0;
            shared_glbl.detect_stage_transfer.address   = 0;
            shared_glbl.detect_stage_transfer.p_buffer  = nullptr;
            printf(
                "Detection audio staging: %u bytes (%u ms) at OCM offset %lu\n",
                static_cast<unsigned>(DETECT_STAGE_BYTES),
                static_cast<unsigned>(DETECT_STAGE_BYTES * 1000u /
                                      (MODEL_SAMPLE_RATE_HZ * 2u)),
                static_cast<unsigned long>(m_stage_base_address));
        }
        else
        {
            printf("Detection audio staging: disabled (external SRAM too "
                   "small)\n");
        }
#endif
    }
}

/**
 * @brief Reset in-flight window accumulation state and underlying PCM store.
 */
void DetectTask::reset_window_accumulation()
{
    m_window_samples_fed = 0;
    m_frontend_active    = false;
    m_frontend_step_t    = 0;
    m_cnn_started        = false;
    m_current_window_id  = 0;
    w_hal_cnn_begin_window();
}

/**
 * @brief Feed up to `length` bytes of 16-bit mono PCM from the given
 * audio buffer into the in-flight window, clamped to MODEL_CLIP_SAMPLES.
 * Transitions to the frontend-stepping state once a window fills.
 */
void DetectTask::accumulate_buffer(buffer_id_t              buffer_id,
                                   uint16_t                 length,
                                   const w_hal_rtc_time_st &buffer_time)
{
    if (m_frontend_active)
    {
        // The production staging path handles buffers while the frontend or
        // CNN is active. If it is unavailable, retain the legacy behavior.
        return;
    }

    if (buffer_id == INVALID_BUFFER_ID || length == 0)
    {
        return;
    }

    const uint8_t *p_raw = get_buffer_address(buffer_id);
    if (p_raw == nullptr)
    {
        if (m_window_samples_fed > 0)
        {
            LOG_MSG_WITH_ARGS(
                TraceFile::DETECT_TASK_CPP,
                "Window %lu: null buffer address received - aborting window\n",
                static_cast<unsigned long>(m_current_window_id));
            reset_window_accumulation();
        }
        return;
    }

    if ((length % sizeof(int16_t)) != 0)
    {
        if (m_window_samples_fed > 0)
        {
            LOG_MSG_WITH_ARGS(
                TraceFile::DETECT_TASK_CPP,
                "Window %lu: unaligned byte length %u - aborting window\n",
                static_cast<unsigned long>(m_current_window_id),
                static_cast<unsigned>(length));
            reset_window_accumulation();
        }
        return;
    }

    accumulate_pcm(p_raw, length, buffer_time);
}

void DetectTask::accumulate_pcm(const uint8_t *          p_raw,
                                uint16_t                 length,
                                const w_hal_rtc_time_st &buffer_time)
{
    if (p_raw == nullptr || length == 0 || (length % sizeof(int16_t)) != 0 ||
        m_frontend_active)
    {
        return;
    }

    uint32_t num_samples = length / sizeof(int16_t);

    // Capture window start time on the very first buffer entering a new window
    if (m_window_samples_fed == 0)
    {
        m_current_window_start_utc = buffer_time;
        m_current_window_end_utc   = buffer_time;
        m_current_window_end_utc +=
            w_hal_rtc_time_delta_st(3, 0); // exactly 3.000s
        m_current_window_id = m_windows_completed + 1;
    }

    const uint32_t remaining = MODEL_CLIP_SAMPLES - m_window_samples_fed;
    if (num_samples > remaining)
    {
        num_samples = remaining;
    }

    // pcm_store_append() requires an even sample count.
    num_samples &= ~1u;

    constexpr uint32_t kScratchSamples = 64; // 128 B of stack, not SRAM
    int16_t            scratch[kScratchSamples];
    uint32_t           offset    = 0;
    bool               append_ok = true;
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
        if (!w_hal_cnn_feed_pcm(scratch, chunk))
        {
            append_ok = false;
            break;
        }
        offset += chunk;
    }

    if (!append_ok)
    {
        LOG_MSG_WITH_ARGS(TraceFile::DETECT_TASK_CPP,
                          "Window %lu: PCM append failed - aborting window\n",
                          static_cast<unsigned long>(m_current_window_id));
        reset_window_accumulation();
        return;
    }

    m_window_samples_fed += offset;
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    if (m_stage_enabled)
    {
        m_stage_samples_consumed += offset;
    }
#endif

    if (m_window_samples_fed >= MODEL_CLIP_SAMPLES)
    {
        if (pcm_store_count() != MODEL_CLIP_SAMPLES)
        {
            LOG_MSG_WITH_ARGS(TraceFile::DETECT_TASK_CPP,
                              "Window %lu: sample count mismatch (%lu != %u) - "
                              "aborting window\n",
                              static_cast<unsigned long>(m_current_window_id),
                              static_cast<unsigned long>(pcm_store_count()),
                              static_cast<unsigned>(MODEL_CLIP_SAMPLES));
            reset_window_accumulation();
            return;
        }

        LOG_MSG_WITH_ARGS_NO_PRINT(
            TraceFile::DETECT_TASK_CPP,
            "Window %lu filled (%lu samples) - running CNN inference...\n",
            static_cast<unsigned long>(m_current_window_id),
            static_cast<unsigned long>(m_window_samples_fed));
        m_frontend_active = true;
        m_frontend_step_t = 0;
        m_cnn_started     = false;
    }
}

bool DetectTask::request_stage_write(buffer_id_t              buffer_id,
                                     uint16_t                 length,
                                     const w_hal_rtc_time_st &time,
                                     detect_request_id_t      response_id,
                                     MsgStatus                response_status)
{
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    detect_stage_transfer_st &transfer = shared_glbl.detect_stage_transfer;
    if (!m_stage_enabled || m_stage_block_count >= DETECT_STAGE_BLOCKS ||
        m_stage_transfer_pending || transfer.request_ready ||
        transfer.completion_ready)
    {
        if (m_stage_enabled && m_stage_block_count >= DETECT_STAGE_BLOCKS)
        {
            ++m_stage_overflow_blocks;
            m_stage_overflow_samples += length / sizeof(int16_t);
            m_stage_gap_pending = true;
            if (m_stage_overflow_blocks == 1 ||
                (m_stage_overflow_blocks % 10) == 0)
            {
                LOG_MSG_WITH_ARGS(
                    TraceFile::DETECT_TASK_CPP,
                    "Detection staging overflow: blocks=%lu lost_samples=%lu\n",
                    static_cast<unsigned long>(m_stage_overflow_blocks),
                    static_cast<unsigned long>(m_stage_overflow_samples));
            }
        }
        return false;
    }

    const uint32_t address =
        m_stage_base_address + m_stage_write_slot * BUFFER_SIZE;
    transfer.operation              = DetectStageOperation::WRITE;
    transfer.buffer_id              = buffer_id;
    transfer.length                 = length;
    transfer.address                = address;
    transfer.p_buffer               = nullptr;
    transfer.completion_ready       = false;
    m_stage_pending_length          = length;
    m_stage_pending_time            = time;
    m_stage_pending_response_id     = response_id;
    m_stage_pending_response_status = response_status;
    m_stage_pending_gap_before      = m_stage_gap_pending;
    m_stage_transfer_is_write       = true;
    m_stage_transfer_pending        = true;
    transfer.request_ready          = true;
    return true;
#else
    (void)buffer_id;
    (void)length;
    (void)time;
    (void)response_id;
    (void)response_status;
    return false;
#endif
}

void DetectTask::start_stage_read_if_needed()
{
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    if (!m_stage_enabled || m_frontend_active || m_stage_block_count == 0 ||
        m_stage_transfer_pending)
    {
        return;
    }

    detect_stage_transfer_st &transfer = shared_glbl.detect_stage_transfer;
    if (transfer.request_ready || transfer.completion_ready)
    {
        return;
    }

    const stage_block_st &block = s_stage_blocks[m_stage_read_slot];
    transfer.operation          = DetectStageOperation::READ;
    transfer.buffer_id          = INVALID_BUFFER_ID;
    transfer.length             = block.length;
    transfer.address  = m_stage_base_address + m_stage_read_slot * BUFFER_SIZE;
    transfer.p_buffer = s_detect_stage_read_buffer;
    transfer.completion_ready = false;
    m_stage_transfer_is_write = false;
    m_stage_transfer_pending  = true;
    transfer.request_ready    = true;
#endif
}

void DetectTask::service_stage_transfer()
{
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    if (!m_stage_enabled || !m_stage_transfer_pending ||
        !shared_glbl.detect_stage_transfer.completion_ready)
    {
        return;
    }

    shared_glbl.detect_stage_transfer.completion_ready = false;
    shared_glbl.detect_stage_transfer.p_buffer         = nullptr;

    if (m_stage_transfer_is_write)
    {
        stage_block_st &block = s_stage_blocks[m_stage_write_slot];
        block.time            = m_stage_pending_time;
        block.length          = m_stage_pending_length;
        block.gap_before      = m_stage_pending_gap_before;
        m_stage_write_slot    = static_cast<uint16_t>((m_stage_write_slot + 1) %
                                                   DETECT_STAGE_BLOCKS);
        ++m_stage_block_count;
        m_stage_samples_queued += m_stage_pending_length / sizeof(int16_t);
        if (m_stage_block_count > m_stage_high_water_blocks)
        {
            m_stage_high_water_blocks = m_stage_block_count;
        }
        if (m_stage_pending_gap_before)
        {
            m_stage_gap_pending = false;
        }

        if (m_stage_pending_response_id != INVALID_DETECT_MSG_ID)
        {
            DetectRequestMsg &request =
                m_p_detect_msgs[m_stage_pending_response_id];
            request.set_status(m_stage_pending_response_status);
            const bool pushed =
                m_p_detect_response_queue->push(m_stage_pending_response_id);
            SYSTEM_ASSERT_TRUE(pushed);
            m_stage_pending_response_id = INVALID_DETECT_MSG_ID;
        }
    }
    else if (m_stage_block_count > 0)
    {
        stage_block_st &block = s_stage_blocks[m_stage_read_slot];
        if (block.gap_before && m_window_samples_fed > 0)
        {
            LOG_MSG_WITH_ARGS(TraceFile::DETECT_TASK_CPP,
                              "Detection staging discontinuity: discarding "
                              "partial window (%lu samples)\n",
                              static_cast<unsigned long>(m_window_samples_fed));
            reset_window_accumulation();
        }
        else if (block.gap_before)
        {
            reset_window_accumulation();
        }

        accumulate_pcm(s_detect_stage_read_buffer, block.length, block.time);
        m_stage_read_slot = static_cast<uint16_t>((m_stage_read_slot + 1) %
                                                  DETECT_STAGE_BLOCKS);
        --m_stage_block_count;
    }

    m_stage_transfer_pending = false;
#endif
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
 * The real AI accumulation is layered on top of this unchanged cadence:
 * production-board buffers are copied to reserved OCM while the frontend is
 * busy, then fed into successive 3s windows. The status cadence sent back to
 * AudioTask stays unchanged. Gating storage on a
 * real verdict (Tiers 2/3, doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md
 * section 5.2) is a deliberate later change to make here, not an
 * oversight - see that doc before changing the DETECTED constant below.
 *
 * @return true if a message was processed
 */
bool DetectTask::handle_one_queue_message()
{
    static constexpr uint32_t MAX_TRANSFERS_FOR_DETECTION = 4;

#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    if (m_stage_transfer_pending ||
        shared_glbl.detect_stage_transfer.request_ready ||
        shared_glbl.detect_stage_transfer.completion_ready)
    {
        return false;
    }
#endif

    detect_request_id_t detect_request_id;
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
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
        if (m_stage_enabled)
        {
            m_stage_samples_captured += buffer_length / sizeof(int16_t);
        }
#endif
        MsgStatus response_status;
        if (++m_transfer_count == MAX_TRANSFERS_FOR_DETECTION)
        {
            response_status  = MsgStatus::DETECT_BUFFER_FULLY_LOADED;
            m_transfer_count = 0;
        }
        else
        {
            response_status = MsgStatus::GOOD;
        }

#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
        bool defer_response = false;
#endif

        if (m_detect_enabled)
        {
            if (p_detect_request->is_flush() && m_window_samples_fed > 0 &&
                !m_frontend_active)
            {
                LOG_MSG_WITH_ARGS(
                    TraceFile::DETECT_TASK_CPP,
                    "Window %lu: flush received with incomplete window (%lu / "
                    "%u samples) - discarded\n",
                    static_cast<unsigned long>(m_current_window_id),
                    static_cast<unsigned long>(m_window_samples_fed),
                    static_cast<unsigned>(MODEL_CLIP_SAMPLES));
                reset_window_accumulation();
            }
            else
            {
                w_hal_rtc_time_st buffer_time;
                p_detect_request->get_time(buffer_time);
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
                if (m_stage_enabled &&
                    (m_frontend_active || m_stage_block_count > 0 ||
                     m_stage_gap_pending))
                {
                    defer_response = request_stage_write(buffer_id,
                                                         buffer_length,
                                                         buffer_time,
                                                         detect_request_id,
                                                         response_status);
                }
                else
#endif
                {
                    accumulate_buffer(buffer_id, buffer_length, buffer_time);
                }
            }
        }
        // If detection is disabled (KAT failed at boot or config invalid),
        // this buffer is simply acked below with no detection side effect.

#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
        if (defer_response)
        {
            m_stage_pending_response_id     = detect_request_id;
            m_stage_pending_response_status = response_status;
        }
        else
#endif
        {
            p_detect_request->set_status(response_status);
        }

#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
        if (defer_response)
        {
            return true;
        }
#endif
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

    w_hal_rtc_time_st inference_completed_utc;
    w_hal_rtc_get_time(inference_completed_utc);

    const char *   top1_name = model_class_label(m_last_result.top1_class_id);
    const char *   top2_name = model_class_label(m_last_result.top2_class_id);

    const uint32_t cnn_load_tenths =
        (m_last_result.cnn_time_cycles * 1000u) / 3000000u;
    // SRAM/OCM free is board-adaptive: external_memory_size and ocm_free_bytes
    // come from w_hal_ocm_get_size() (IS66WVS on WS_Rev1, N01S830 on FTHR_RevA)
    // and are published by AudioTask. Report on any board.
    const uint32_t sram_free_bytes  = shared_glbl.ocm_free_bytes;
    const uint32_t sram_total_bytes = shared_glbl.external_memory_size;
#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    const unsigned stg_used = static_cast<unsigned>(m_stage_block_count);
    const unsigned stg_hw   = static_cast<unsigned>(m_stage_high_water_blocks);
#else
    const unsigned stg_used = 0u;
    const unsigned stg_hw   = 0u;
#endif

    printf("window %lu: top1=%s (id=%u, q8=%u) top2=%s (id=%u, q8=%u) "
           "cnn_us=%lu cpu=%lu%% (adm:%lu a:%lu d:%lu o:%lu s:%lu) "
           "cnn=%lu.%lu%% sram_free=%lu KB/%lu KB stg=%u/%lu(hw:%u)\n",
           static_cast<unsigned long>(m_windows_completed),
           top1_name,
           static_cast<unsigned>(m_last_result.top1_class_id),
           static_cast<unsigned>(m_last_result.top1_confidence_q8),
           top2_name,
           static_cast<unsigned>(m_last_result.top2_class_id),
           static_cast<unsigned>(m_last_result.top2_confidence_q8),
           static_cast<unsigned long>(m_last_result.cnn_time_cycles),
           static_cast<unsigned long>(shared_glbl.cpu_load_pct),
           static_cast<unsigned long>(shared_glbl.task_cpu_pct[0]),
           static_cast<unsigned long>(shared_glbl.task_cpu_pct[1]),
           static_cast<unsigned long>(shared_glbl.task_cpu_pct[2]),
           static_cast<unsigned long>(shared_glbl.task_cpu_pct[3]),
           static_cast<unsigned long>(shared_glbl.task_cpu_pct[4]),
           static_cast<unsigned long>(cnn_load_tenths / 10u),
           static_cast<unsigned long>(cnn_load_tenths % 10u),
           static_cast<unsigned long>(sram_free_bytes / 1024u),
           static_cast<unsigned long>(sram_total_bytes / 1024u),
           stg_used,
           static_cast<unsigned long>(DETECT_STAGE_BLOCKS),
           stg_hw);

#ifdef SPECIES_COUNTING
    species_table.add(
        static_cast<uint16_t>(m_last_result.top1_class_id),
        m_last_result.top1_confidence_q8,
        static_cast<uint32_t>(m_current_window_end_utc.time_seconds));
#endif

#ifdef WS_PREDICTIONS_CSV
    {
        PredictionRecord rec;
        rec.window           = static_cast<uint32_t>(m_windows_completed);
        rec.window_start_utc = m_current_window_start_utc;
        rec.window_end_utc   = m_current_window_end_utc;
        rec.window_samples   = MODEL_CLIP_SAMPLES;
        rec.inference_completed_utc = inference_completed_utc;
        rec.top1_id = static_cast<uint16_t>(m_last_result.top1_class_id);
        rec.top1_q8 = m_last_result.top1_confidence_q8; // full uint16_t
        rec.top2_id = static_cast<uint16_t>(m_last_result.top2_class_id);
        rec.top2_q8 = m_last_result.top2_confidence_q8; // full uint16_t
        rec.cnn_us  = static_cast<uint32_t>(m_last_result.cnn_time_cycles);
        PredictionLog::push(rec);
    }
#endif

    // Window complete - ready to accumulate the next one.
    reset_window_accumulation();
}

/**
 * @brief
 * Main routine for Detect Task
 *
 * @return TaskErrorCode NoError
 */
TaskErrorCode DetectTask::run()
{
    service_stage_transfer();
    start_stage_read_if_needed();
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
