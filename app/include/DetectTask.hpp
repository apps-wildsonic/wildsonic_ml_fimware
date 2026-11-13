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
    // in-flight window's PCM accumulation, respecting MODEL_CLIP_SAMPLES.
    // Silently does nothing if a window is mid-frontend/CNN (the ~710ms
    // "classification-deaf" gap between windows - see the design doc
    // section 3 for why this is an accepted v1 tradeoff, not a bug).
    void              accumulate_buffer(buffer_id_t              buffer_id,
                                        uint16_t                 length,
                                        const w_hal_rtc_time_st &buffer_time);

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
};

#endif // _DETECT_TASK_HPP
