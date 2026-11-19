#ifndef _DETECT_TASK_HPP
#define _DETECT_TASK_HPP

#include "FifoQueue.hpp"
#include "Messages.hpp"
#include "Task.hpp"
#include "w_hal_cnn.hpp"
#include "w_hal_rtc.hpp"

class DetectTask :
    public Task
{
  public:
    // Default constructor
    DetectTask() = default;

    // Set up and initialization for Detect Task
    void          initialize(queues_info_t &queues_info);

    // Main routine for Detect Task
    TaskErrorCode run() override;

    // Query whether detection is active
    bool          is_detect_enabled() const
    {
        return m_detect_enabled;
    }

  private:
    // One bounded unit of work per call: pop and ack at most one pending
    // detect-queue message. Returns true if a message was processed.
    // See doc/AI_DETECTION_INTEGRATION_DESIGN.md section 5.2.
    bool              handle_one_queue_message();

    // One bounded unit of work per call: advance the in-flight detection
    // window by exactly one step (one FFT frame, or one CNN start/poll
    // check). No-op if no window is in flight.
    void              advance_detection_window();

    // Feed up to `length` bytes from a filled audio buffer into the
    // in-flight window's PCM accumulation. Production staging routes buffers
    // around this helper while a window is being processed.
    void              accumulate_buffer(buffer_id_t              buffer_id,
                                        uint16_t                 length,
                                        const w_hal_rtc_time_st &buffer_time);
    void              accumulate_pcm(const uint8_t *p_raw,
                                     uint16_t        length,
                                     const w_hal_rtc_time_st &buffer_time);

    // External SRAM staging helpers. Compiled into the production board
    // build only; FTHR_RevA keeps its existing memory layout and behavior.
    void              service_stage_transfer();
    void              start_stage_read_if_needed();
    bool              request_stage_write(buffer_id_t              buffer_id,
                                          uint16_t                 length,
                                          const w_hal_rtc_time_st &time,
                                          detect_request_id_t      response_id,
                                          MsgStatus                response_status);

    // Reset current window accumulation state after completion or abort.
    void              reset_window_accumulation();

    DetectRequestMsg *m_p_detect_msgs; // Array of detect request messages
    DetectFifoQueue * m_p_detect_request_queue; // request queue from audio task
    DetectFifoQueue * m_p_detect_response_queue; // response queue to audio task

    // false if the boot-time KAT self-test failed - DetectTask then just
    // acks every message as today's stub does (always "detected", never
    // gates storage) and never touches the CNN again this boot. Recording
    // must never depend on this being true.
    bool              m_detect_enabled     = false;

    // Cadence counter for the GOOD/DETECT_BUFFER_FULLY_LOADED protocol with
    // AudioTask - see handle_one_queue_message()'s doc comment. Unrelated
    // to, and independent from, the AI window state below.
    uint32_t          m_transfer_count     = 0;

    // In-flight window state.
    uint32_t          m_window_samples_fed = 0; // samples accumulated so far
    bool              m_frontend_active =
        false;                  // true from window-full until CNN result read
    int  m_frontend_step_t = 0; // next mel_frontend_step() frame index
    bool m_cnn_started     = false;
    w_hal_rtc_time_st m_current_window_start_utc{}; // Window start time in UTC
    w_hal_rtc_time_st
             m_current_window_end_utc{}; // Window end time in UTC [start, end)
    uint32_t m_current_window_id = 0;

    // Most recent completed window's result (annotate-only in this version -
    // see doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md section 5 for the
    // SD-logging and gating tiers this is a foundation for, not yet wired
    // to StorageTask here).
    DetectResult m_last_result{};
    uint32_t     m_windows_completed = 0;

#if defined(WS_Rev1) && (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    struct stage_block_st
    {
        w_hal_rtc_time_st time;
        uint16_t          length;
        bool              gap_before;
    };

    bool              m_stage_enabled = false;
    uint32_t          m_stage_base_address = 0;
    uint8_t           m_stage_read_slot = 0;
    uint8_t           m_stage_write_slot = 0;
    uint8_t           m_stage_block_count = 0;
    stage_block_st    m_stage_blocks[DETECT_STAGE_BLOCKS]{};
    bool              m_stage_transfer_pending = false;
    bool              m_stage_transfer_is_write = false;
    bool              m_stage_gap_pending = false;
    bool              m_stage_pending_gap_before = false;
    uint16_t          m_stage_pending_length = 0;
    w_hal_rtc_time_st m_stage_pending_time{};
    detect_request_id_t m_stage_pending_response_id = INVALID_DETECT_MSG_ID;
    MsgStatus           m_stage_pending_response_status = MsgStatus::GOOD;
    uint32_t            m_stage_overflow_blocks = 0;
    uint32_t            m_stage_overflow_samples = 0;
    uint32_t            m_stage_samples_captured = 0;
    uint32_t            m_stage_samples_queued = 0;
    uint32_t            m_stage_samples_consumed = 0;
    uint8_t             m_stage_high_water_blocks = 0;
#endif
};

#endif // _DETECT_TASK_HPP
