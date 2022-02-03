#ifndef _COMM_TASK_HPP
#define _COMM_TASK_HPP

#include "FifoQueue.hpp"
#include "Messages.hpp"
#include "Task.hpp"
#include "w_hal_gsm.hpp"

class CommTask :
    public Task
{
  public:
    // Default constructor
    CommTask() = default;

    // Set up and initialization for Comm Task
    void          initialize(queues_info_t &queues_info);

    // Main routine for Comm Task
    TaskErrorCode run() override;

  private:
    /**
     * @brief State of execution in Comm Task
     */
    enum class State : uint8_t
    {
        WAIT_FOR_COMM_REQUEST,         // Initial State - waiting for request
        OPEN_POST_REQUEST,             // Open Post request if not already open
        TRANSFER_REQUEST,              // Make upload to HAL
        WAITING_FOR_TRANSFER_RESPONSE, // Wait for upload response
        CLOSE_POST_REQUEST,            // Close post request if
                                       // last buffer in request series
    };

    State              m_state;      // State of execution in Comm Task
    wGsmTransferHandle m_handle;     // Transfer handle
    comm_request_id_t  m_request_id; // Request tracker

    CommRequestMsg *   m_p_comm_msgs;          // Array of comm request messages
    CommFifoQueue *    m_p_comm_request_queue; // request queue from audio task
    CommFifoQueue *    m_p_comm_response_queue; // response queue to audio task
};

#endif // _COMM_TASK_HPP