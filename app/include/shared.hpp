#ifndef _SHARED_HPP
#define _SHARED_HPP

#include "Messages.hpp"
#include "device_config.hpp"

#include "w_hal_rtc.hpp"

#include <time.h>

/**
 * @brief Structure containing global variables related to Storage task
 *
 */
struct shared_storage_info_st
{
    uint64_t total_sd_card_capacity; // Bytes
    uint64_t total_bytes_written;    // Bytes
};

/**
 * @brief Structure containing global variables related to admin task
 *
 */
struct shared_power_mgmt_info_st
{
    int32_t voltage;              // mV
    int32_t current;              // mA
    int32_t remaining_capacity;   // mAH
    int32_t full_charge_capacity; // mAH
    int32_t average_current;      // mA
    int32_t time_to_empty;        // minutes
    int32_t average_power;        // mW
    int32_t temperature;          // Centigrade
};

/**
 * @brief
 * Structure containing all global variables
 */
struct shared_t
{
    queues_info_t                queues_info;          // contains all the
                                                       // message arrays
                                                       // and queues
    w_hal_rtc_time_st            time;                 // current time
    uint32_t                     external_memory_size; // external memory size
    int                          core_init_done[NUM_CORES];
    DeviceConfig::config_page_st device_config;   // device configuration
    shared_storage_info_st       storage_info;    // structure containing
                                                  // Storage info
    shared_power_mgmt_info_st    power_mgmt_info; // structure containing
                                                  // power mgmt info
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