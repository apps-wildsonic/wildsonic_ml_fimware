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
    static const uint32_t NUM_EXPECTED_RESPONSES = 2;

    // Max comm requests to make that are related to each other
    // This is equal to 10 seconds * Sample Rate * Sample Size / BUFFER_SIZE
    static const uint32_t MAX_CONNECTED_COMM_REQUESTS =
        TOTAL_WAV_FILE_SAMPLE_DATA_SIZE / BUFFER_SIZE +
        ((TOTAL_WAV_FILE_SAMPLE_DATA_SIZE % BUFFER_SIZE) != 0);

    static const uint32_t MAX_BUFFERS_IN_HAL = 2;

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

    // Decrement active count for buffer
    void decrement_active_count(buffer_id_t buffer_id);

    // Handle response from Detect Task
    bool handle_detect_response();

    // Handle response from Storage Task
    bool handle_storage_response();

    // Handle response from Comm Task
    bool handle_comm_response();

    // Handle all incoming responses from other tasks
    void handle_responses(bool &hadResponse, bool &waitingForResponse);

    // Allocate buffers for HAL
    void allocate_buffers_to_hal();

    // Acquire audio samples from I2S
    bool process_audio_samples();

    using BufferPool = BitwisePool<buffer_id_t, NUM_BUFFERS>;
    using DetectRequestPool =
        FifoQueue<detect_request_id_t, NUM_DETECT_REQUEST_MSGS>;
    using StorageRequestPool =
        FifoQueue<storage_request_id_t, NUM_STORAGE_REQUEST_MSGS>;
    using CommRequestPool = FifoQueue<comm_request_id_t, NUM_COMM_REQUEST_MSGS>;

    BufferPool         m_buffer_pool;          // Pool of buffer id's
    DetectRequestPool  m_detect_request_pool;  // Pool of detect request id's
    StorageRequestPool m_storage_request_pool; // Pool of storage request id's
    CommRequestPool    m_comm_request_pool;    // Pool of comm request id's

    uint32_t m_num_active_buffers; // Number of buffers that are being used by
                                   // other modules
    uint8_t  m_buffer_active_count[NUM_BUFFERS]; // Number of modules using each
                                                 // buffer

    uint32_t m_activity_counter; // Activity counter
    bool     m_activity_led;     // State of activity led

    buffer_tracker_st
        m_buffer_tracker; // Tracker information for managing a buffer

    DetectFifoQueue *   m_p_detect_request_queue;  // request queue to
                                                   // detect task
    StorageFifoQueue *  m_p_storage_request_queue; // request queue to
                                                   // storage task
    CommFifoQueue *     m_p_comm_request_queue;    // request queue to
                                                   // comm task

    DetectFifoQueue *   m_p_detect_response_queue;  // response queue from
                                                    // detect task
    StorageFifoQueue *  m_p_storage_response_queue; // response queue from
                                                    // storage task
    CommFifoQueue *     m_p_comm_response_queue;    // response queue from
                                                    // comm task

    DetectRequestMsg *  m_p_detect_msgs;  // Array of detect request messages
    StorageRequestMsg * m_p_storage_msgs; // Array of storage request messages
    CommRequestMsg *    m_p_comm_msgs;    // Array of comm request messages

    detect_request_id_t m_current_detect_resp_id; // id of detect response that
                                                  // needs to be processed

    uint8_t m_num_requests_after_detect; // Number of requests since most recent
                                         // detection
    uint8_t m_num_requests_since_last; // Number of requests since last flag was
                                       // set in comm request
};

#endif // _AUDIO_TASK_HPP