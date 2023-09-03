#include "assert.hpp"
#include "console.hpp"
#include "device_config.hpp"
#include "globals.hpp"
#include "shared.hpp"
#include "trace.hpp"

#if __CORE__ == COMM_CORE
#include "w_hal_gsm.hpp"
#endif
#if __CORE__ == AUDIO_CORE
#include "w_hal_i2s.hpp"
#endif
#if __CORE__ == OFF_CHIP_MEMORY_CORE
#include "w_hal_ocm.hpp"
#endif
#include "w_hal_rtc.hpp"
#if __CORE__ == STORAGE_CORE
#include "w_hal_sd_card.hpp"
#endif
#include "w_hal_system.hpp"

globals_t                      glbl;

SHARED shared_t                shared_glbl;
SHARED_BUFFER shared_buffers_t shared_buffers_glbl;

/**
 * @brief
 * Initialize hal components
 */
static void                    hal_init()
{
    wHalErrorCode error_code;

    error_code = w_hal_system_init(*DeviceConfig::p_page, &shared_glbl.time);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

#if __CORE__ == COMM_CORE
    error_code = w_hal_gsm_init(*DeviceConfig::p_page);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

    time_t            current_time = w_hal_gsm_get_init_time();

    w_hal_rtc_time_st rtc_time;
    rtc_time.time_seconds      = current_time;
    rtc_time.time_milliseconds = 0;
    error_code                 = w_hal_rtc_set_time(rtc_time);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

    w_hal_gsm_print_info();
#endif // __CORE__ == COMM_CORE

#if __CORE__ == OFF_CHIP_MEMORY_CORE
    error_code = w_hal_ocm_init(*DeviceConfig::p_page);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
    shared_glbl.external_memory_size = w_hal_ocm_get_size();
#endif

#if __CORE__ == STORAGE_CORE
    error_code = w_hal_sd_card_init(*DeviceConfig::p_page);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == STORAGE_CORE

#if __CORE__ == AUDIO_CORE
    error_code = w_hal_i2s_init(*DeviceConfig::p_page);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == AUDIO_CORE
}

/**
 * @brief
 * Finish remaining initialization of hal components
 */
static void hal_post_init()
{
    wHalErrorCode error_code;

    error_code = w_hal_system_post_init();
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
}

/**
 * @brief
 * Structure initialization and object binding
 */
static void initialize()
{
#if __CORE__ == CORE_0
    // This needs to be done before HAL initialization since RTC needs an
    // initial time value
    shared_glbl.time = 0;
    memset(shared_glbl.core_init_done, 0, sizeof(shared_glbl.core_init_done));

    // HAL initialization will add to the trace log.
    // Trace must be initialized before here.
    Trace::initialize();

    DeviceConfig::initialize(shared_glbl.device_config);
#else
    DeviceConfig::set_config_page(shared_glbl.device_config);
#endif

    hal_init();

#if __CORE__ == CORE_0
    console_init();

    shared_glbl.queues_info.detect_request_queue.initialize();
    shared_glbl.queues_info.storage_request_queue.initialize();
    shared_glbl.queues_info.comm_request_queue.initialize();
    shared_glbl.queues_info.ocm_read_request_queue.initialize();
    shared_glbl.queues_info.ocm_write_request_queue.initialize();

    shared_glbl.queues_info.detect_response_queue.initialize();
    shared_glbl.queues_info.storage_response_queue.initialize();
    shared_glbl.queues_info.comm_response_queue.initialize();
    shared_glbl.queues_info.ocm_response_queue.initialize();

    shared_glbl.queues_info.comm_hp_request_queue.initialize();
    shared_glbl.queues_info.comm_hp_response_queue.initialize();
#endif

    glbl.task_manager.initialize();

    glbl.admin_task.initialize();
#if __CORE__ == AUDIO_CORE
    glbl.audio_task.initialize(shared_glbl.queues_info);
#endif
#if __CORE__ == COMM_CORE
    glbl.comm_task.initialize(shared_glbl.queues_info);
#endif
#if __CORE__ == DETECT_CORE
    glbl.detect_task.initialize(shared_glbl.queues_info);
#endif
#if __CORE__ == OFF_CHIP_MEMORY_CORE
    glbl.ocm_task.initialize(shared_glbl.queues_info);
#endif
#if __CORE__ == STORAGE_CORE
    glbl.storage_task.initialize(shared_glbl.queues_info);
#endif

    // Add tasks to task manager
    glbl.task_manager.add_task(glbl.admin_task);
#if __CORE__ == AUDIO_CORE
    glbl.task_manager.add_task(glbl.audio_task);
#endif
#if __CORE__ == COMM_CORE
    glbl.task_manager.add_task(glbl.comm_task);
#endif
#if __CORE__ == DETECT_CORE
    glbl.task_manager.add_task(glbl.detect_task);
#endif
#if __CORE__ == OFF_CHIP_MEMORY_CORE
    glbl.task_manager.add_task(glbl.ocm_task);
#endif
#if __CORE__ == STORAGE_CORE
    glbl.task_manager.add_task(glbl.storage_task);
#endif

    hal_post_init();

    // Core initialization is done
    shared_glbl.core_init_done[__CORE__] = 1;
}

/**
 * @brief
 * Wait for the other cores to come up
 */
static void wait_for_other_cores_initialized()
{
    for (uint32_t core_index = 0; core_index < NUM_CORES; core_index++)
    {
        volatile int *p_core_init_done = static_cast<volatile int *>(
            &shared_glbl.core_init_done[core_index]);
        while (*p_core_init_done == 0)
        {
            // DO NOTHING
        }
    }
}

/**
 * @brief
 * main entry point function
 *
 * @return int error code 0
 */
int main()
{
    // Perform setup
    initialize();
    LOG_MSG(TraceFile::MAIN_CPP, "Initialization Complete\n");

    wait_for_other_cores_initialized();

    // Function will never return
    glbl.task_manager.run_loop();

    return 0;
}
