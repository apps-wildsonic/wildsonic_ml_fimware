#ifndef _STORAGE_TASK_HPP
#define _STORAGE_TASK_HPP

#include "FifoQueue.hpp"
#include "Messages.hpp"
#include "Task.hpp"

class StorageTask :
    public Task
{
  public:
    // Default constructor
    StorageTask() = default;

    // Set up and initialization for Storage Task
    void          initialize(queues_info_t &queues_info);

    // Main routine for Storage Task
    TaskErrorCode run() override;

  private:
    // Array of storage request messages
    StorageRequestMsg *m_p_storage_msgs;
    // request queue from audio task
    StorageFifoQueue * m_p_storage_request_queue;
    // response queue to audio task
    StorageFifoQueue * m_p_storage_response_queue;
};

#endif // _STORAGE_TASK_HPP