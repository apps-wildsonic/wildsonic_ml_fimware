#ifndef _SHARED_HPP
#define _SHARED_HPP

#include "Messages.hpp"

#include "w_hal_rtc.hpp"

#include <time.h>

/**
 * @brief
 * Structure containing all global variables
 */
struct shared_t
{
    queues_info_t     queues_info; // contains all the message arrays and queues
    w_hal_rtc_time_st time;        // current time
    uint32_t          external_memory_size; // external memory size
    int               core_init_done[NUM_CORES];
};

struct shared_buffers_t
{
    uint8_t audio_buffer[BUFFER_SIZE * NUM_BUFFERS];
};

extern shared_t         shared_glbl;
extern shared_buffers_t shared_buffers_glbl;

/**
 * @brief
 * Get the buffer address
 *
 * @param buffer_id buffer id value
 * @return uint8_t* pointer to beginning of buffer
 */
inline uint8_t *        get_buffer_address(buffer_id_t buffer_id)
{
    return shared_buffers_glbl.audio_buffer + (buffer_id << BUFFER_SIZE_LOG2);
}

/**
 * @brief
 * Get the buffer id
 *
 * @param p_buffer buffer address
 * @return buffer_id_t buffer id value
 */
inline buffer_id_t get_buffer_id(uint8_t *p_buffer)
{
    return (p_buffer - shared_buffers_glbl.audio_buffer) >> BUFFER_SIZE_LOG2;
}

#endif // _SHARED_HPP