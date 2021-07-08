#ifndef _COMM_TASK_HPP
#define _COMM_TASK_HPP

#include "FifoQueue.hpp"
#include "Messages.hpp"
#include "Task.hpp"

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
    CommRequestMsg *m_p_comm_msgs;           // Array of comm request messages
    CommFifoQueue * m_p_comm_request_queue;  // request queue from audio task
    CommFifoQueue * m_p_comm_response_queue; // response queue to audio task
};

#endif // _COMM_TASK_HPP