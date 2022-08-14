#ifndef _MESSAGES_HPP
#define _MESSAGES_HPP

#include "Buffer.hpp"
#include "FifoQueue.hpp"
#include <stdint.h>

using detect_request_id_t                              = uint8_t;
using storage_request_id_t                             = uint8_t;
using comm_request_id_t                                = uint8_t;

constexpr uint32_t             NUM_DETECT_REQUEST_MSGS = NUM_BUFFERS;
constexpr detect_request_id_t  INVALID_DETECT_MSG_ID = NUM_DETECT_REQUEST_MSGS;

constexpr uint32_t             NUM_STORAGE_REQUEST_MSGS = NUM_BUFFERS;
constexpr storage_request_id_t INVALID_STORAGE_MSG_ID = NUM_DETECT_REQUEST_MSGS;

constexpr uint32_t             NUM_COMM_REQUEST_MSGS  = NUM_BUFFERS;
constexpr comm_request_id_t    INVALID_COMM_MSG_ID    = NUM_DETECT_REQUEST_MSGS;

using DetectFifoQueue = FifoQueue<detect_request_id_t, NUM_DETECT_REQUEST_MSGS>;
using StorageFifoQueue =
    FifoQueue<storage_request_id_t, NUM_STORAGE_REQUEST_MSGS>;
using CommFifoQueue = FifoQueue<comm_request_id_t, NUM_COMM_REQUEST_MSGS>;

/**
 * @brief
 * Response status for request
 */
enum class MsgResponseStatus : uint8_t
{
    GOOD,
    FAIL,

    SOUND_EVENT_DETECTED     = GOOD,
    SOUND_EVENT_NOT_DETECTED = FAIL,
};

/**
 * @brief
 * Request message for communication between Tasks
 */
class RequestMsg
{
  public:
    // Default constructor
    RequestMsg() = default;

    // Initialize the request message
    void              initialize(buffer_id_t buffer_id);

    // Get buffer id
    buffer_id_t       get_buffer_id() const;

    // Get status of the processed request
    MsgResponseStatus get_response_status() const;

    // Set response status for processed request
    void              set_response_status(MsgResponseStatus status);

  private:
    buffer_id_t       m_buffer_id;   // Buffer id
    MsgResponseStatus m_resp_status; // status on response
};

/**
 * @brief
 * Initialize the request message
 *
 * @param buffer_id id of the data buffer
 */
inline void RequestMsg::initialize(buffer_id_t buffer_id)
{
    m_buffer_id   = buffer_id;
    m_resp_status = MsgResponseStatus::GOOD;
}

/**
 * @brief
 * Get buffer id
 *
 * @return buffer_id_t id of the data buffer
 */
inline buffer_id_t RequestMsg::get_buffer_id() const
{
    return m_buffer_id;
}

/**
 * @brief
 * Get status of the processed request
 *
 * @return MsgResponseStatus status of response
 */
inline MsgResponseStatus RequestMsg::get_response_status() const
{
    return m_resp_status;
}

/**
 * @brief
 * Set response status for processed request
 *
 * @param status status of response
 */
inline void RequestMsg::set_response_status(MsgResponseStatus status)
{
    m_resp_status = status;
}

/**
 * @brief Request message for communication between Audio Task and Comm Task
 */
class CommRequestMsg :
    public RequestMsg
{
  public:
    // Default constructor
    CommRequestMsg() = default;

    // Initialize the request message
    void     initialize(buffer_id_t buffer_id, uint32_t remaining_buffers);

    // Is this message indicates the last in series of comm request
    bool     is_last() const;

    // Get remaining buffers after this one in comm request series
    uint32_t get_remaining_buffers() const;

  private:
    uint32_t m_remaining_buffers; // remaining buffers after this one in comm
                                  // request series
};

/**
 * @brief
 * Initialize the request message
 *
 * @param buffer_id id of the data buffer
 * @param remaining_buffers remaining buffers after this one in comm request
 * series
 */
inline void CommRequestMsg::initialize(buffer_id_t buffer_id,
                                       uint32_t    remaining_buffers)
{
    RequestMsg::initialize(buffer_id);
    m_remaining_buffers = remaining_buffers;
}

/**
 * @brief Is this message indicates the last in series of comm request
 *
 * @return true if message is last
 * @return false otherwise
 */
inline bool CommRequestMsg::is_last() const
{
    return (m_remaining_buffers == 0);
}

/**
 * @brief Get remaining buffers after this one in comm request series
 *
 * @return uint32_t remaining buffers after this one in comm request series
 */
inline uint32_t CommRequestMsg::get_remaining_buffers() const
{
    return m_remaining_buffers;
}

// Expand these to be derived classes if specific implementations are needed
using DetectRequestMsg  = RequestMsg;
using StorageRequestMsg = RequestMsg;

/**
 * @brief
 * Structure containing all queues and messages
 */
struct queues_info_t
{
    DetectFifoQueue   detect_request_queue;  // From audio to detect task
    StorageFifoQueue  storage_request_queue; // From audio to storage task
    CommFifoQueue     comm_request_queue;    // From audio to comm task

    DetectFifoQueue   detect_response_queue;  // From detect to audio task
    StorageFifoQueue  storage_response_queue; // From storage to audio task
    CommFifoQueue     comm_response_queue;    // From comm to audio task

    // Array of Detect messages
    DetectRequestMsg  detect_msgs[NUM_DETECT_REQUEST_MSGS];
    // Array of Storage messages
    StorageRequestMsg storage_msgs[NUM_STORAGE_REQUEST_MSGS];
    // Array of Comm messages
    CommRequestMsg    comm_msgs[NUM_COMM_REQUEST_MSGS];
};

#endif // _MESSAGES_HPP
