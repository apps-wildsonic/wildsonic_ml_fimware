#include "BleComm.hpp"
#include "OnBootConfig.hpp"
#include "assert.hpp"
#include "console.hpp"
#include "device_config.hpp"
#include "globals.hpp"
#include "shared.hpp"
#include "trace.hpp"
#include "version.hpp"

#if __CORE__ == COMM_CORE
#include "w_hal_gsm.hpp"
#endif
#if __CORE__ == AUDIO_CORE
#include "w_hal_i2s.hpp"
#endif
#if __CORE__ == OFF_CHIP_MEMORY_CORE
#include "w_hal_ocm.hpp"
#endif
#if __CORE__ == PM_CORE
#include "w_hal_pm.hpp"
#endif
#include "w_hal_rtc.hpp"
#if __CORE__ == STORAGE_CORE
#include "w_hal_sd_card.hpp"
#endif
#include "w_hal_system.hpp"
#if __CORE__ == CORE_0
#include "mxc_delay.h"
#include "w_hal_i2c.hpp"
#endif

globals_t                      glbl;

SHARED shared_t                shared_glbl;
SHARED_BUFFER shared_buffers_t shared_buffers_glbl;

#if __CORE__ == COMM_CORE
/**
 * @brief Initialize GSM and set the time
 */
static void initialize_gsm_and_set_time()
{
    wHalErrorCode error_code = w_hal_gsm_init(*DeviceConfig::p_page);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

    time_t            current_time = w_hal_gsm_get_init_time();

    w_hal_rtc_time_st rtc_time;
    rtc_time.time_seconds     = current_time;
    rtc_time.time_nanoseconds = 0;
    error_code                = w_hal_rtc_set_time(rtc_time);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

    w_hal_gsm_print_info();
}
#endif // __CORE__ == COMM_CORE

#if __CORE__ == CORE_0
/**
 * @brief
 * Initialize hal components to boot and apply device configurations
 */
static void hal_boot_init()
{
    wHalErrorCode error_code;

    error_code = w_hal_system_init(*DeviceConfig::p_page,
                                   &shared_glbl.time,
                                   &shared_glbl.time_updated);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

#if __CORE__ == COMM_CORE
    initialize_gsm_and_set_time();
#endif // __CORE__ == COMM_CORE

#if __CORE__ == STORAGE_CORE
    error_code = w_hal_sd_card_init(*DeviceConfig::p_page, &shared_glbl.time);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

    // Device configuration by SD_card config.ini file
    bool new_configuration = read_config_from_sd_card();

    if (new_configuration)
    {
        // Teardown the SD card which was initialized
        error_code = w_hal_sd_card_tear_down();
        SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

#if __CORE__ == COMM_CORE
        // Teardown the GSM which was initialized
        error_code = w_hal_gsm_teardown();
        SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == COMM_CORE

        // Update the device config parameter
        DeviceConfig::write_config_page_to_flash();

        w_hal_system_teardown();

        // Reboot the complete system
        w_hal_system_reset();
    }
#endif // __CORE__ == STORAGE_CORE
}
#endif // __CORE__ == CORE_0

/**
 * @brief
 * Initialize hal components
 */
static void hal_init()
{
#if (__CORE__ != CORE_0) || (__CORE__ == OFF_CHIP_MEMORY_CORE) ||              \
    (__CORE__ == AUDIO_CORE)
    wHalErrorCode error_code;
#endif

    // This function is called for Core 0 in function hal_boot_init()
#if __CORE__ != CORE_0
    error_code = w_hal_system_init(*DeviceConfig::p_page,
                                   &shared_glbl.time,
                                   &shared_glbl.time_updated);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif

#if __CORE__ == COMM_CORE && (__CORE__ != CORE_0)
    initialize_gsm_and_set_time();
#endif // __CORE__ == COMM_CORE

#if __CORE__ == OFF_CHIP_MEMORY_CORE
    error_code = w_hal_ocm_init(*DeviceConfig::p_page);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
    shared_glbl.external_memory_size = w_hal_ocm_get_size();
    shared_glbl.ocm_free_bytes       = shared_glbl.external_memory_size;
#endif

#if (__CORE__ == STORAGE_CORE) && (__CORE__ != CORE_0)
    error_code = w_hal_sd_card_init(*DeviceConfig::p_page, &shared_glbl.time);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == STORAGE_CORE

#if __CORE__ == AUDIO_CORE
    error_code = w_hal_i2s_init(*DeviceConfig::p_page);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == AUDIO_CORE
}

/**
 * @brief
 * Terminate hal components
 */
static void hal_terminate()
{
#if (__CORE__ == PM_CORE) || (__CORE__ == AUDIO_CORE) ||                       \
    (__CORE__ == STORAGE_CORE) || (__CORE__ == OFF_CHIP_MEMORY_CORE) ||        \
    (__CORE__ == COMM_CORE)
    wHalErrorCode error_code;
#endif

#if __CORE__ == PM_CORE
    error_code = w_hal_pm_teardown();
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == PM_CORE

#if __CORE__ == AUDIO_CORE
    error_code = w_hal_i2s_teardown();
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == AUDIO_CORE

#if __CORE__ == STORAGE_CORE
    error_code = w_hal_sd_card_tear_down();
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == STORAGE_CORE

#if __CORE__ == OFF_CHIP_MEMORY_CORE
    error_code = w_hal_ocm_teardown();
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == OFF_CHIP_MEMORY_CORE

#if __CORE__ == COMM_CORE
    error_code = w_hal_gsm_teardown();
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
#endif // __CORE__ == COMM_CORE

#if __CORE__ == CORE_0
    // Check for apply flag before system teardown which will be set after ARBT
    // command is sent and write the parameters to flash
    if (shared_glbl.save_config_flag)
    {
        DeviceConfig::write_config_page_to_flash();
    }
#endif

    w_hal_system_teardown();

    printf("Core %d HAL termination is done\n", __CORE__);
}

/**
 * @brief
 * Perform second stage initialization of hal components
 */
static void hal_second_init()
{
    wHalErrorCode error_code;

    error_code = w_hal_system_second_init();
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
}

/**
 * @brief
 * Finish remaining initialization of hal components
 */
static void hal_last_init()
{
    wHalErrorCode error_code;

    error_code = w_hal_system_last_init();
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
    shared_glbl.time                = DeviceConfig::get_minimum_start_time();
    shared_glbl.time_updated        = 0;
    shared_glbl.shutdown_stage      = shutdown_stage_t::NONE;
    shared_glbl.reboot_flag         = false;
    shared_glbl.firmware_upgrade_state = firmware_upgrade_state_t::IDLE;
    shared_glbl.save_config_flag    = false;
    shared_glbl.format_sd_card_flag = false;
    shared_glbl.power_down_flag     = false;
    shared_glbl.next_wakeup_time_utc.invalidate();
    memset(&shared_glbl.power_mgmt_info,
           0,
           sizeof(shared_glbl.power_mgmt_info));
    shared_glbl.power_mgmt_info.low_battery_flag = false;
    shared_glbl.power_mgmt_info.temperature      = INT32_MIN;
    shared_glbl.power_mgmt_info.time_to_empty    = INT32_MIN;
    shared_glbl.shared_assert_info.asserted      = false;
    shared_glbl.offline_bench_active             = false;
    shared_glbl.stress_seconds_remaining         = 0;
    shared_glbl.stress_total_seconds             = 0;
    shared_glbl.cpu_load_pct                     = 0;
    memset(shared_glbl.offline_bench_manifest,
           0,
           sizeof(shared_glbl.offline_bench_manifest));
    shared_glbl.storage_info.seconds_recorded_since_boot = 0;
    shared_glbl.update_config_status_flag                = false;
    DeviceConfig::p_page->latitude_e7  = INVALID_LOCATION_COORDINATE;
    DeviceConfig::p_page->longitude_e7 = INVALID_LOCATION_COORDINATE;
    shared_glbl.ble_pairing_window_request_pending = 0;
    shared_glbl.ble_pairing_window_request_seconds = 0;
    memset(shared_glbl.core_init_done, 0, sizeof(shared_glbl.core_init_done));
    memset(shared_glbl.core_tasks_done, 0, sizeof(shared_glbl.core_tasks_done));
    memset(shared_glbl.core_shut_done, 0, sizeof(shared_glbl.core_shut_done));

    // HAL initialization will add to the trace log.
    // Trace must be initialized before here.
    Trace::initialize();

    DeviceConfig::initialize(shared_glbl.device_config, false);
#else
    DeviceConfig::set_config_page(shared_glbl.device_config);
#endif

#if __CORE__ == CORE_0
    hal_boot_init();
#endif

    hal_init();

#if (__CORE__ == CORE_0) && defined(WS_Rev1) &&                                \
    (DETECT_CORE == OFF_CHIP_MEMORY_CORE)
    shared_glbl.detect_stage_transfer.request_ready    = false;
    shared_glbl.detect_stage_transfer.completion_ready = false;
    shared_glbl.detect_stage_transfer.operation = DetectStageOperation::NONE;
    shared_glbl.detect_stage_transfer.buffer_id = INVALID_BUFFER_ID;
    shared_glbl.detect_stage_transfer.length    = 0;
    shared_glbl.detect_stage_transfer.address   = 0;
    shared_glbl.detect_stage_transfer.p_buffer  = nullptr;
#endif

#if __CORE__ == CONSOLE_CORE
    console_init();
#endif

#if __CORE__ == BLE_CORE
    ble_init();
#endif

#if __CORE__ == CORE_0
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

#if __CORE__ == CORE_0
    bool bench_model_ready = false;
#if DETECT_CORE == CORE_0
    bench_model_ready = glbl.detect_task.is_detect_enabled();
#endif
    glbl.offline_bench_task.initialize(bench_model_ready);
    glbl.task_manager.set_exclusive_task(glbl.offline_bench_task);
#endif

    // Add tasks to task manager
    glbl.task_manager.add_task(glbl.admin_task, 1, "admin");
#if __CORE__ == AUDIO_CORE
    glbl.task_manager.add_task(glbl.audio_task, 1, "audio");
#endif
#if __CORE__ == COMM_CORE
    glbl.task_manager.add_task(glbl.comm_task, 1, "comm");
#endif
#if __CORE__ == DETECT_CORE
    glbl.task_manager.add_task(glbl.detect_task, 1, "detect");
#endif
#if __CORE__ == OFF_CHIP_MEMORY_CORE
    glbl.task_manager.add_task(glbl.ocm_task, 1, "ocm");
#endif
#if __CORE__ == STORAGE_CORE
    glbl.task_manager.add_task(glbl.storage_task, 2, "storage");
#endif

    hal_second_init();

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

    hal_last_init();
}

/**
 * @brief Wait for all the tasks on other cores to go to sleep
 *
 */
static void wait_for_other_cores_tasks_sleep()
{
    for (uint32_t core_index = 0; core_index < NUM_CORES; core_index++)
    {
        volatile int *p_core_tasks_done = static_cast<volatile int *>(
            &shared_glbl.core_tasks_done[core_index]);
        while (*p_core_tasks_done == 0)
        {
            // DO NOTHING
        }
    }
}

#if __CORE__ == CORE_0

/**
 * @brief Wait for other core tasks to terminate
 *
 */
static void wait_for_other_cores_terminate()
{
    for (uint32_t core_index = 0; core_index < NUM_CORES; core_index++)
    {
        if (core_index == __CORE__)
        {
            continue;
        }

        volatile int *p_core_shut_done = static_cast<volatile int *>(
            &shared_glbl.core_shut_done[core_index]);
        while (*p_core_shut_done == 0)
        {
            // DO NOTHING
        }
    }
}
#endif

#if __CORE__ == CORE_0
static constexpr uint8_t  RTC_I2C_CHANNEL    = 1;
static constexpr uint16_t RTC_I2C_ADDRESS    = 0x6F;
static constexpr uint32_t RTC_I2C_SPEED_HZ   = 100000;
static constexpr uint32_t RTC_WRITE_DELAY_MS = 5;
static constexpr uint32_t SHUTDOWN_DELAY_MS  = 100;

static inline uint8_t     dec_to_bcd(uint8_t val)
{
    return static_cast<uint8_t>(((val / 10) << 4) | (val % 10));
}

static bool write_rtc_register(uint8_t reg, uint8_t val)
{
    uint8_t       data[2] = {reg, val}; // buffer to holder address and data
    wHalErrorCode error   = w_hal_i2c_write_data(RTC_I2C_CHANNEL,
                                               data,
                                               sizeof(data),
                                               false,
                                               RTC_I2C_ADDRESS,
                                               true);
    if (error != wHalErrorCode::I2C_WRITE_COMPLETE)
    {
        return false;
    }
    w_hal_i2c_clear_completion_status(RTC_I2C_CHANNEL);
    MXC_Delay(MXC_DELAY_MSEC(RTC_WRITE_DELAY_MS));
    return true;
}
#endif

#if __CORE__ == CORE_0
extern "C" void hard_fault_handler_c(uint32_t *sp)
{
    printf("\nFATAL HARDFAULT: PC=0x%08lx LR=0x%08lx CFSR=0x%08lx "
           "HFSR=0x%08lx BFAR=0x%08lx\n",
           static_cast<unsigned long>(sp[6]),
           static_cast<unsigned long>(sp[5]),
           static_cast<unsigned long>(SCB->CFSR),
           static_cast<unsigned long>(SCB->HFSR),
           static_cast<unsigned long>(SCB->BFAR));
    MXC_Delay(MXC_DELAY_MSEC(100));
    NVIC_SystemReset();
    while (true)
    {
    }
}

extern "C" __attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile("tst lr, #4       \n"
                   "ite eq           \n"
                   "mrseq r0, msp    \n"
                   "mrsne r0, psp    \n"
                   "b hard_fault_handler_c \n");
}
#endif

/**
 * @brief
 * main entry point function
 *
 * @return int error code 0
 */
int main()
{
#if __CORE__ == CORE_0
    print_fw_version_information();
#endif

    // Perform setup
    initialize();
    LOG_MSG(TraceFile::MAIN_CPP, "Initialization Complete\n");

    wait_for_other_cores_initialized();

    // Function will never return
    glbl.task_manager.run_loop();

    shared_glbl.core_tasks_done[__CORE__] = 1;
    wait_for_other_cores_tasks_sleep();

// If core is CORE_0 wait for the other core tasks to terminate else directly
// perform shutdown of the core without waiting
#if __CORE__ == CORE_0
    wait_for_other_cores_terminate();
#endif

#if __CORE__ == CORE_0
    if (shared_glbl.power_down_flag)
    {
        // Configure Pin as output to Hold Quadbuck while setting RTC MFP pin
        // polarity
        mxc_gpio_cfg_t gpio_1_7;
        gpio_1_7.port  = MXC_GPIO1;
        gpio_1_7.mask  = MXC_GPIO_PIN_7;
        gpio_1_7.func  = MXC_GPIO_FUNC_OUT;
        gpio_1_7.pad   = MXC_GPIO_PAD_NONE;
        gpio_1_7.vssel = MXC_GPIO_VSSEL_VDDIOH;
        MXC_GPIO_Config(&gpio_1_7);

        MXC_GPIO_OutSet(MXC_GPIO1, MXC_GPIO_PIN_7);
        printf(
            "Latch GPIO set HIGH (securing SoC power during configuration)\n");
        // Initialize I2C channel
        wHalErrorCode i2c_error = w_hal_i2c_init(RTC_I2C_CHANNEL,
                                                 whal_i2c_mode::MASTER,
                                                 RTC_I2C_SPEED_HZ);
        if (i2c_error == wHalErrorCode::NO_ERROR)
        {
            struct tm alarm_tm;
            gmtime_r(&shared_glbl.next_wakeup_time_utc.time_seconds, &alarm_tm);

            // MCP7940 register addresses
            const uint8_t REG_CONTROL   = 0x07;
            const uint8_t REG_ALM0SEC   = 0x0A;
            const uint8_t REG_ALM0MIN   = 0x0B;
            const uint8_t REG_ALM0HOUR  = 0x0C;
            const uint8_t REG_ALM0WKDAY = 0x0D;
            const uint8_t REG_ALM0DATE  = 0x0E;
            const uint8_t REG_ALM0MTH   = 0x0F;

            // MCP7940 configuration bit masks
            const uint8_t ALMPOL_HIGH   = 0x80; // Alarm active-high polarity
            const uint8_t ALM0MSK_ALL   = 0x70; // Match all time elements (111)
            const uint8_t ALM0_ENABLE   = 0x10; // Enable Alarm 0 output pin

            // Prepare Alarm 0 register values in BCD format
            uint8_t       alarm_sec     = dec_to_bcd(alarm_tm.tm_sec);
            uint8_t       alarm_min     = dec_to_bcd(alarm_tm.tm_min);
            uint8_t       alarm_hour    = dec_to_bcd(alarm_tm.tm_hour);
            uint8_t       alarm_wkday =
                ALMPOL_HIGH | ALM0MSK_ALL |
                ((alarm_tm.tm_wday + 1) &
                 0x07); // plus one added as week is 0-indexed and 0x07 to mask
                        // last three week bits
            uint8_t alarm_date = dec_to_bcd(alarm_tm.tm_mday);
            uint8_t alarm_mth  = dec_to_bcd(
                alarm_tm.tm_mon + 1); // plus one added as month is 0-indexed
            // Write Alarm 0 registers (writing ALM0WKDAY clears ALM0IF flag and
            // sets polarity)
            write_rtc_register(REG_ALM0SEC, alarm_sec);
            write_rtc_register(REG_ALM0MIN, alarm_min);
            write_rtc_register(REG_ALM0HOUR, alarm_hour);
            write_rtc_register(REG_ALM0DATE, alarm_date);
            write_rtc_register(REG_ALM0MTH, alarm_mth);
            write_rtc_register(REG_ALM0WKDAY, alarm_wkday);

            // Enable Alarm 0 in CONTROL register
            write_rtc_register(REG_CONTROL, ALM0_ENABLE);
            // Teardown I2C channel
            w_hal_i2c_teardown(RTC_I2C_CHANNEL);
        }
        printf("RTC Alarm configured for deep sleep.\n");
    }
#endif

    // Perform Shutdown
    hal_terminate();

    // Core termination is done
    shared_glbl.core_shut_done[__CORE__] = 1;
#if __CORE__ == CORE_0
    if (shared_glbl.power_down_flag)
    {
        printf("Cutting power...\n");
        MXC_Delay(MXC_DELAY_MSEC(SHUTDOWN_DELAY_MS)); // Delay for stability
        MXC_GPIO_OutClr(MXC_GPIO1, MXC_GPIO_PIN_7);   // Drive latch Pin LOW
        while (true)
        {
            // Wait for physical power shutdown
        }
    }
#endif

// If core is CORE_0 reset the system otherwise stay in a busy loop
#if __CORE__ == CORE_0
    if (shared_glbl.reboot_flag)
    {
        w_hal_system_reset();
    }
#else
    while (true)
    {
        // Wait for system reset
    }
#endif

    return 0;
}
