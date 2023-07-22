#ifndef _AUDIO_TASK_HPP
#define _AUDIO_TASK_HPP

#include "BitwisePool.hpp"
#include "Messages.hpp"
#include "Task.hpp"
#include "constants.hpp"

/**
 * @brief
 * Task for acquiring and processing audio samples from I2S.
 * Once samples are acquired, audio task will facilitate
 * moving of data to other modules.
 */
class AudioTask :
    public Task
{
  public:
    // Default constructor
    AudioTask() = default;

    // Set up and initialization for Audio Task
    void          initialize(queues_info_t &queues_info);

    // Main routine for audio task
    TaskErrorCode run() override;

  private:
    // Number of expected responses from other modules per buffer
    static const uint32_t NUM_EXPECTED_DETECT_OCM_RESPONSES =
        2; // One OCM Write and Detect transfer response
    static const uint32_t NUM_EXPECTED_COMM_STORAGE_RESPONSES =
        2; // One Comm and Storage Response
    static const uint32_t NUM_EXPECTED_OCM_COMM_STORAGE_RESPONSES =
        NUM_EXPECTED_COMM_STORAGE_RESPONSES +
        1; // One OCM Read, Comm, and Storage Response

    // OCM Pointer management. Highest bit in pointer indicates wrap condition
    // to distinguish between full and empty.
    using ocm_pointer_t = uint32_t;
    static const uint32_t OCM_POINTER_WRAP_BIT =
        sizeof(uint32_t) * CHAR_BIT - 1;
    static const ocm_pointer_t OCM_POINTER_WRAP_BIT_MASK =
        1ull << OCM_POINTER_WRAP_BIT;

    static const uint32_t MAX_BUFFERS_IN_HAL = 2;

    /**
     * @brief Audio processing routine state machine state
     */
    enum class audio_process_state_t : uint8_t
    {
        FIRST,
        ACQUIRE = FIRST,      // Acquire buffer
        FILL,                 // Fill buffer with audio samples
        SEND_DETECT_REQUEST,  // Send request for data transfer to detect module
        SEND_OCM_REQUEST,     // Send request to OCM for write
        SEND_COMM_REQUEST,    // Send request to CommTask for transfer
        SEND_STORAGE_REQUEST, // Send request to StorageTask for write
        FINISH                // Wrap-up buffer handling
    };

    /**
     * @brief
     * Tracker information for managing
     * filling of audio buffer
     */
    struct buffer_tracker_st
    {
        uint8_t  buffer_id; // buffer id number
        uint32_t num_buffers_in_hal;
    };

    // Increment ocm pointer
    uint32_t increment_ocm_pointer(uint32_t pointer);

    // Compare pointers to check empty condition
    bool     ocm_pointers_check_empty_condition(ocm_pointer_t pointer1,
                                                ocm_pointer_t pointer2);

    // Compare pointers to check full condition
    bool     ocm_pointers_check_full_condition(ocm_pointer_t pointer1,
                                               ocm_pointer_t pointer2);

    // Compute difference to see how much data is between two pointers
    uint32_t ocm_pointer_difference(ocm_pointer_t pointer1,
                                    ocm_pointer_t pointer2);

    // Decrement active count for buffer
    void     decrement_active_count(buffer_id_t buffer_id);

    // Send storage request to Storage Task
    void     send_storage_request(const w_hal_rtc_time_st &time,
                                  buffer_id_t              buffer_id);

    // Send comm request to Comm Task
    void     send_comm_request(const w_hal_rtc_time_st &time,
                               buffer_id_t              buffer_id,
                               uint32_t                 remaining_buffers);

    void     check_buffer_slowdown();

    // Send high priority comm request to Comm Task
    void     send_hp_comm_request(MsgStatus error);

    // Handle response from Comm Task
    bool     handle_comm_hp_response();

    // Handle response from Detect Task
    bool     handle_detect_response();

    // Handle response from Storage Task
    bool     handle_storage_response();

    // Handle response from Comm Task
    bool     handle_comm_response();

    // Handle response from OCM Task
    bool     handle_ocm_response();

    // Handle all incoming responses from other tasks
    void     handle_responses(bool &hadResponse, bool &waitingForResponse);

    // Allocate buffers for HAL
    void     allocate_buffers_to_hal();

    // Acquire audio samples from I2S
    bool     process_audio_samples();

    // Send reads to OCM task for buffers that triggered positive detect result
    bool     process_ocm_reads();

    // Process buffers that need to be sent to storage and comm tasks
    bool     process_store_buffers();

    using BufferPool = BitwisePool<buffer_id_t, NUM_BUFFERS>;
    using DetectRequestPool =
        FifoQueue<detect_request_id_t, NUM_DETECT_REQUEST_MSGS>;
    using StorageRequestPool =
        FifoQueue<storage_request_id_t, NUM_STORAGE_REQUEST_MSGS>;
    using CommRequestPool = FifoQueue<comm_request_id_t, NUM_COMM_REQUEST_MSGS>;
    using OCMRequestPool  = FifoQueue<ocm_request_id_t, NUM_OCM_REQUEST_MSGS>;
    using CommHpRequestPool =
        FifoQueue<comm_request_id_t, NUM_COMM_HP_REQUEST_MSGS>;

    BufferPool         m_buffer_pool;          // Pool of buffer id's
    DetectRequestPool  m_detect_request_pool;  // Pool of detect request id's
    StorageRequestPool m_storage_request_pool; // Pool of storage request id's
    CommRequestPool    m_comm_request_pool;    // Pool of comm request id's
    OCMRequestPool     m_ocm_request_pool;     // Pool of ocm request id's
    CommHpRequestPool  m_comm_hp_request_pool; // Pool of comm high priority
                                               // request id's

    audio_process_state_t   m_audio_process_state; // Audio processing routine
                                                   // state machine state

    w_hal_rtc_time_st       m_fill_start_time; // Buffer fill start time
    w_hal_rtc_time_st       m_store_time;      // Time to use when sending
                                               // next storage or comm request
    uint32_t                m_store_sample_counter; // Store sample counter for
                                                    // incrementing store time
    w_hal_rtc_time_st       m_led_toggle_time;   // Time to toggle activity led
    w_hal_rtc_time_delta_st m_buffer_time_delta; // Expected time elapsed since
                                                 // buffer fill start time

    uint32_t                m_sample_rate;        // Sample rate of
                                                  // audio samples
    uint32_t                m_samples_per_buffer; // Number of audio
                                                  // samples per buffer

    FifoQueue<buffer_id_t, NUM_BUFFERS> m_ocm_read_response_buffers_queue;

    uint32_t m_num_active_buffers; // Number of buffers that are being used by
                                   // other modules
    uint8_t  m_buffer_active_count[NUM_BUFFERS]; // Number of modules using each
                                                 // buffer

    bool     m_activity_led;        // State of activity led
    bool     m_first_buffer_filled; // Flag to indicate first buffer is filled

    buffer_tracker_st  m_buffer_tracker; // Tracker information
                                         // for managing a buffer

    DetectFifoQueue *  m_p_detect_request_queue;  // request queue to
                                                  // detect task
    StorageFifoQueue * m_p_storage_request_queue; // request queue to
                                                  // storage task
    CommFifoQueue *    m_p_comm_request_queue;    // request queue to
                                                  // comm task
    OCMFifoQueue *     m_p_ocm_request_queue;     // request queue to
                                                  // OCM task
    CommHpFifoQueue *  m_p_comm_hp_request_queue; // high priority
                                                  // request queue to
                                                  // comm task

    DetectFifoQueue *  m_p_detect_response_queue;  // response queue from
                                                   // detect task
    StorageFifoQueue * m_p_storage_response_queue; // response queue from
                                                   // storage task
    CommFifoQueue *    m_p_comm_response_queue;    // response queue from
                                                   // comm task
    OCMFifoQueue *     m_p_ocm_response_queue;     // response queue from
                                                   // OCM task
    CommHpFifoQueue *  m_p_comm_hp_response_queue; // high priority
                                                   // response queue from
                                                   // comm task

    DetectRequestMsg * m_p_detect_msgs;  // Array of detect request messages
    StorageRequestMsg *m_p_storage_msgs; // Array of storage request messages
    CommRequestMsg *   m_p_comm_msgs;    // Array of comm request messages
    OCMRequestMsg *    m_p_ocm_msgs;     // Array of OCM request messages
    CommHpRequestMsg * m_p_comm_hp_msgs; // Array of comm high priority
                                         // request messages

    ocm_pointer_t      m_ocm_start_pointer;               // Write pointer
                                                          // for OCM
    ocm_pointer_t      m_ocm_write_ocm_response_pointer;  // Write OCM
                                                          // completion pointer
    ocm_pointer_t m_ocm_detect_transfer_response_pointer; // Indicates how much
                                                          // data has been
                                                          // transferred to
                                                          // detect module
    ocm_pointer_t m_ocm_detect_done_pointer;              // Indicates what past
                                                          // data detection has
                                                          // been performed or
                                                          // skipped on
    ocm_pointer_t m_ocm_read_request_pointer;             // Read request
                                                          // pointer to OCM
    ocm_pointer_t m_ocm_read_ocm_response_pointer;        // Read response
                                                          // pointer from OCM
    ocm_pointer_t m_ocm_store_pointer;                    // Pointer to write
                                                          // to Comm and Storage
                                                          // Tasks

    uint32_t      m_ocm_size; // Size of Off-chip memory

    uint32_t m_max_connected_comm_requests; // Max comm requests to make that
                                            // are related to each other
    uint32_t m_num_buffers_to_send;         // Number of buffers to
                                            // send after positive
                                            // detection

    bool     m_stall_detect_requests; // Stall OCM and detect
                                      // requests while waiting
                                      // for detect result and
                                      // OCM transfers to Comm
                                      // and Storage
    bool     m_suspend_comm_requests; // Don't send Comm requests if
                                      // CommTask is stalled
    w_hal_rtc_time_st m_last_comm_status_query_time; // Last time
                                                     // CommTask
                                                     // status
                                                     // was
                                                     // queried
};

/**
 * @brief Increment ocm pointer
 *
 * @param pointer previous pointer value
 * @return uint32_t next pointer value
 */
inline AudioTask::ocm_pointer_t
AudioTask::increment_ocm_pointer(ocm_pointer_t pointer)
{
    SYSTEM_ASSERT_NOT_EQUAL(m_ocm_size, 0);

    pointer += BUFFER_SIZE;
    if ((pointer & ~OCM_POINTER_WRAP_BIT_MASK) + BUFFER_SIZE >= m_ocm_size)
    {
        if (pointer & OCM_POINTER_WRAP_BIT_MASK)
        {
            pointer = 0;
        }
        else
        {
            pointer = OCM_POINTER_WRAP_BIT_MASK;
        }
    }

    return pointer;
}

/**
 * @brief Compare pointers to check empty condition
 *
 * @param pointer1 trailing pointer
 * @param pointer2 head pointer
 * @return true if empty
 * @return false otherwise
 */
inline bool
AudioTask::ocm_pointers_check_empty_condition(ocm_pointer_t pointer1,
                                              ocm_pointer_t pointer2)
{
    return (pointer1 == pointer2);
}

/**
 * @brief Compare pointers to check if full condition has been reached
 *
 * @param pointer1 trailing pointer
 * @param pointer2 head pointer
 * @return true if full
 * @return false otherwise
 */
inline bool AudioTask::ocm_pointers_check_full_condition(ocm_pointer_t pointer1,
                                                         ocm_pointer_t pointer2)
{
    return ((pointer1 != pointer2) &&
            ((pointer1 & ~OCM_POINTER_WRAP_BIT_MASK) ==
             (pointer2 & ~OCM_POINTER_WRAP_BIT_MASK)));
}

/**
 * @brief Compute difference to see how much data is between two pointers
 *
 * @param pointer1 trailing pointer
 * @param pointer2 head pointer
 * @return uint32_t amount of data between two pointers
 */
inline uint32_t AudioTask::ocm_pointer_difference(ocm_pointer_t pointer1,
                                                  ocm_pointer_t pointer2)
{
    SYSTEM_ASSERT_NOT_EQUAL(m_ocm_size, 0);

    uint32_t result = (pointer2 & ~OCM_POINTER_WRAP_BIT_MASK) -
                      (pointer1 & ~OCM_POINTER_WRAP_BIT_MASK);

    if ((pointer1 & OCM_POINTER_WRAP_BIT_MASK) !=
        (pointer2 & OCM_POINTER_WRAP_BIT_MASK))
    {
        // pointer2 is lower than pointer1, so add size of buffer for
        // wrap-around
        result += ((m_ocm_size >> BUFFER_SIZE_LOG2) << BUFFER_SIZE_LOG2);
    }

    return result;
}

#endif // _AUDIO_TASK_HPP