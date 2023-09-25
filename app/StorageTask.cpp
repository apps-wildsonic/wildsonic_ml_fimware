#if __CORE__ == STORAGE_CORE

#include "StorageTask.hpp"
#include "WAVFile.hpp"
#include "assert.hpp"
#include "constants.hpp"
#include "device_config.hpp"
#include "shared.hpp"
#include "trace.hpp"

#include "w_hal_rtc.hpp"
#include "w_hal_sd_card.hpp"

#include "re.h"

#include <algorithm>
#include <chrono>
#include <stdint.h>
#include <string.h>
#include <time.h>

const char StorageTask::DEVICE_NAME[]              = "DEVXXXXXXX";

const char StorageTask::ROOT_DIR[]                 = "/";

const char StorageTask::TRACE_FILE_FORMAT_STRING[] = "%10s_log.bin";
const char StorageTask::FILE_FORMAT_STRING[] =
    "%10s%04d%02d%02d_%02d%02d%02d_%03d.wav";
const char StorageTask::FILE_FOLDER_SEARCH_PREFIX[]         = "DEV";
const char StorageTask::WAV_FILE_SEARCH_SUFFIX[]            = ".wav";

const char StorageTask::MINUTE_FOLDER_FORMAT_STRING[]       = "MINUTE_%02d";
const char StorageTask::HOUR_FOLDER_FORMAT_STRING[]         = "HOUR_%02d";
const char StorageTask::DAY_IN_MONTH_FOLDER_FORMAT_STRING[] = "DAYINMONTH_%02d";
const char StorageTask::MONTH_FOLDER_FORMAT_STRING[]        = "MONTH_%02d";
const char StorageTask::YEAR_FOLDER_FORMAT_STRING[]         = "YEAR_%04d";

const char StorageTask::MINUTE_FOLDER_REGEX_FORMAT_STRING[] = "MINUTE_\\d+";
const char StorageTask::HOUR_FOLDER_REGEX_FORMAT_STRING[]   = "HOUR_\\d+";
const char StorageTask::DAY_IN_MONTH_FOLDER_REGEX_FORMAT_STRING[] =
    "DAYINMONTH_\\d+";
const char StorageTask::MONTH_FOLDER_REGEX_FORMAT_STRING[] = "MONTH_\\d+";
const char StorageTask::YEAR_FOLDER_REGEX_FORMAT_STRING[]  = "YEAR_\\d+";

/**
 * @brief
 * Check if file on file system a valid wav file written by device
 *
 * @param p_file_info file information from HAL
 * @return true if file is an expected wav file
 * @return false otherwise
 */
bool       StorageTask::is_wav_file_valid(w_hal_file_info_t *p_file_info)
{
    const uint32_t prefix_length = sizeof(FILE_FOLDER_SEARCH_PREFIX) - 1;
    const uint32_t suffix_length = sizeof(WAV_FILE_SEARCH_SUFFIX) - 1;

    // Filename should contain both prefix and file extension
    if ((prefix_length + suffix_length) >= p_file_info->file_name_length)
    {
        return false;
    }

    // Check if filename prefix is correct
    if (strncmp(p_file_info->p_file_name,
                FILE_FOLDER_SEARCH_PREFIX,
                prefix_length))
    {
        return false;
    }

    // Check if filename extension is wav file
    if (strncmp(&p_file_info->p_file_name[p_file_info->file_name_length -
                                          suffix_length],
                WAV_FILE_SEARCH_SUFFIX,
                suffix_length))
    {
        return false;
    }

    return true;
}

/**
 * @brief
 * Check if year folder on file system a valid folder created by device
 *
 * @param p_folder_info folder information from HAL
 * @return true if folder is a valid folder created by device
 * @return false otherwise
 */
bool StorageTask::is_year_folder_valid(w_hal_file_info_t *p_folder_info)
{
    const char     folder_prefix[] = "YEAR_";
    const uint32_t prefix_length   = sizeof(folder_prefix) - 1;

    return (prefix_length < p_folder_info->file_name_length) &&
           !strncmp(p_folder_info->p_file_name, folder_prefix, prefix_length);
}

/**
 * @brief
 * Check if month folder on file system a valid folder created by device
 *
 * @param p_folder_info folder information from HAL
 * @return true if folder is a valid folder created by device
 * @return false otherwise
 */
bool StorageTask::is_month_folder_valid(w_hal_file_info_t *p_folder_info)
{
    const char     folder_prefix[] = "MONTH_";
    const uint32_t prefix_length   = sizeof(folder_prefix) - 1;

    return (prefix_length < p_folder_info->file_name_length) &&
           !strncmp(p_folder_info->p_file_name, folder_prefix, prefix_length);
}

/**
 * @brief
 * Check if day-in-month folder on file system a valid folder created by device
 *
 * @param p_folder_info folder information from HAL
 * @return true if folder is a valid folder created by device
 * @return false otherwise
 */
bool StorageTask::is_day_in_month_folder_valid(w_hal_file_info_t *p_folder_info)
{
    const char     folder_prefix[] = "DAYINMONTH_";
    const uint32_t prefix_length   = sizeof(folder_prefix) - 1;

    return (prefix_length < p_folder_info->file_name_length) &&
           !strncmp(p_folder_info->p_file_name, folder_prefix, prefix_length);
}

/**
 * @brief
 * Check if hour folder on file system a valid folder created by device
 *
 * @param p_folder_info folder information from HAL
 * @return true if folder is a valid folder created by device
 * @return false otherwise
 */
bool StorageTask::is_hour_folder_valid(w_hal_file_info_t *p_folder_info)
{
    const char     folder_prefix[] = "HOUR_";
    const uint32_t prefix_length   = sizeof(folder_prefix) - 1;

    return (prefix_length < p_folder_info->file_name_length) &&
           !strncmp(p_folder_info->p_file_name, folder_prefix, prefix_length);
}

/**
 * @brief
 * Check if minute folder on file system a valid folder created by device
 *
 * @param p_folder_info folder information from HAL
 * @return true if folder is a valid folder created by device
 * @return false otherwise
 */
bool StorageTask::is_minute_folder_valid(w_hal_file_info_t *p_folder_info)
{
    const char     folder_prefix[] = "MINUTE_";
    const uint32_t prefix_length   = sizeof(folder_prefix) - 1;

    return (prefix_length < p_folder_info->file_name_length) &&
           !strncmp(p_folder_info->p_file_name, folder_prefix, prefix_length);
}

/**
 * @brief
 * Compare wav files to see which one is newer
 *
 * @param p_file_info_1 first file information from HAL
 * @param p_file_info_2 second file information from HAL
 * @return true if first file is newer than second one
 * @return false if second file is newer than first one
 */
bool StorageTask::compare_wav_files(w_hal_file_info_t *p_file_info_1,
                                    w_hal_file_info_t *p_file_info_2)
{
    return (strcmp(p_file_info_1->p_file_name, p_file_info_2->p_file_name) > 0);
}

/**
 * @brief
 * Compare folders to see which one is newer
 *
 * @param p_folder_info_1 first folder information from HAL
 * @param p_folder_info_2 second folder information from HAL
 * @return true if first folder is newer than second one
 * @return false if second folder is newer than first one
 */
bool StorageTask::compare_folders(w_hal_file_info_t *p_folder_info_1,
                                  w_hal_file_info_t *p_folder_info_2)
{
    return (strcmp(p_folder_info_1->p_file_name, p_folder_info_2->p_file_name) >
            0);
}

/**
 * @brief Extract first N digits from string buffer and return value
 *
 * @param p_buffer string buffer
 * @param num_digits number of digits to look up to
 * @return int value from first N digits
 */
static int extract_first_digits(char *p_buffer, uint32_t num_digits)
{
    char prev_char;

    prev_char            = p_buffer[num_digits];
    p_buffer[num_digits] = 0;

    int num              = atoi(p_buffer);

    // Restore previous character
    p_buffer[num_digits] = prev_char;

    return num;
}

/**
 * @brief
 * Setup current trace log file
 */
void StorageTask::setup_trace_log_file()
{
    // Set up file name and create file
    int retval = snprintf(m_file_name,
                          FILE_NAME_MAX_LENGTH,
                          TRACE_FILE_FORMAT_STRING,
                          DEVICE_NAME);

    SYSTEM_ASSERT_GT(retval, 0);
    SYSTEM_ASSERT_LT(static_cast<uint32_t>(retval), FILE_NAME_MAX_LENGTH);

    wHalErrorCode error_code =
        w_hal_sd_card_open_file(m_file_name,
                                FILE_NAME_MAX_LENGTH,
                                m_trace_file_tracker.file_handle);

    wHalErrorCode error_set[] = {wHalErrorCode::NO_ERROR,
                                 wHalErrorCode::SD_CARD_FILE_DOES_NOT_EXIST};
    SYSTEM_ASSERT_IN_SET(error_code,
                         error_set,
                         sizeof(error_set) / sizeof(error_set[0]));

    if (error_code == wHalErrorCode::SD_CARD_FILE_DOES_NOT_EXIST)
    {
        error_code =
            w_hal_sd_card_create_file(m_file_name,
                                      FILE_NAME_MAX_LENGTH,
                                      m_trace_file_tracker.file_handle);
        SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
    }
}

/**
 * @brief
 * Setup current timestamp
 */
void StorageTask::setup_current_time()
{
    static tm      last_tm;

    folder_level_t folder_level = static_cast<folder_level_t>(
        static_cast<int>(folder_level_t::NUM_LEVELS) - 1);

    memset(&last_tm, 0, sizeof(last_tm));

    wHalErrorCode error_code =
        w_hal_sd_card_goto_folder(ROOT_DIR, FOLDER_NAME_MAX_LENGTH);
    SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

    // Navigate to latest folder
    int index;
    for (index = 0; index < static_cast<int>(folder_level_t::NUM_LEVELS);
         index++)
    {
        sd_is_file_valid_func is_folder_valid_func;

        switch (folder_level)
        {
            case folder_level_t::YEAR:
            {
                is_folder_valid_func = StorageTask::is_year_folder_valid;
                break;
            }
            case folder_level_t::MONTH:
            {
                is_folder_valid_func = StorageTask::is_month_folder_valid;
                break;
            }
            case folder_level_t::DAY_IN_MONTH:
            {
                is_folder_valid_func =
                    StorageTask::is_day_in_month_folder_valid;
                break;
            }
            case folder_level_t::HOUR:
            {
                is_folder_valid_func = StorageTask::is_hour_folder_valid;
                break;
            }
            case folder_level_t::MINUTE:
            {
                is_folder_valid_func = StorageTask::is_minute_folder_valid;
                break;
            }
            default:
            {
                // Unexpected condition here
                SYSTEM_ASSERT_TRUE(false);
                break;
            }
        }

        error_code =
            w_hal_sd_card_last_folder_created(m_folder_name,
                                              FOLDER_NAME_MAX_LENGTH,
                                              is_folder_valid_func,
                                              StorageTask::compare_folders);

        if (error_code == wHalErrorCode::SD_CARD_FOLDER_EMPTY)
        {
            break;
        }
        else
        {
            SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

            switch (folder_level)
            {
                int match_length;
                int match_index;
                case folder_level_t::YEAR:
                {
                    match_index = re_match(YEAR_FOLDER_REGEX_FORMAT_STRING,
                                           m_folder_name,
                                           sizeof(m_folder_name),
                                           &match_length);
                    SYSTEM_ASSERT_NOT_EQUAL(match_index, RE_NO_MATCH_INDEX);

                    last_tm.tm_year = atoi(&m_folder_name[match_index + 5]);

                    break;
                }
                case folder_level_t::MONTH:
                {
                    match_index = re_match(MONTH_FOLDER_REGEX_FORMAT_STRING,
                                           m_folder_name,
                                           sizeof(m_folder_name),
                                           &match_length);
                    SYSTEM_ASSERT_NOT_EQUAL(match_index, RE_NO_MATCH_INDEX);

                    last_tm.tm_mon = atoi(&m_folder_name[match_index + 6]);

                    break;
                }
                case folder_level_t::DAY_IN_MONTH:
                {
                    match_index =
                        re_match(DAY_IN_MONTH_FOLDER_REGEX_FORMAT_STRING,
                                 m_folder_name,
                                 sizeof(m_folder_name),
                                 &match_length);
                    SYSTEM_ASSERT_NOT_EQUAL(match_index, RE_NO_MATCH_INDEX);

                    last_tm.tm_mday = atoi(&m_folder_name[match_index + 11]);

                    break;
                }
                case folder_level_t::HOUR:
                {
                    match_index = re_match(HOUR_FOLDER_REGEX_FORMAT_STRING,
                                           m_folder_name,
                                           sizeof(m_folder_name),
                                           &match_length);
                    SYSTEM_ASSERT_NOT_EQUAL(match_index, RE_NO_MATCH_INDEX);

                    last_tm.tm_hour = atoi(&m_folder_name[match_index + 5]);

                    break;
                }
                case folder_level_t::MINUTE:
                {
                    match_index = re_match(MINUTE_FOLDER_REGEX_FORMAT_STRING,
                                           m_folder_name,
                                           sizeof(m_folder_name),
                                           &match_length);
                    SYSTEM_ASSERT_NOT_EQUAL(match_index, RE_NO_MATCH_INDEX);

                    last_tm.tm_min = atoi(&m_folder_name[match_index + 7]);

                    break;
                }
                default:
                {
                    // Unexpected condition here
                    SYSTEM_ASSERT_TRUE(false);
                    break;
                }
            }
        }

        error_code =
            w_hal_sd_card_goto_folder(m_folder_name, FOLDER_NAME_MAX_LENGTH);
        SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

        folder_level =
            static_cast<folder_level_t>(static_cast<int>(folder_level) - 1);
    }

    if (index < static_cast<int>(folder_level_t::NUM_LEVELS))
    {
        if (index >= static_cast<int>(folder_level_t::NUM_LEVELS) -
                         static_cast<int>(folder_level_t::YEAR))
        {
            last_tm.tm_year -= static_cast<int>(TIME_BASE_YEAR);
        }
        if (index >= static_cast<int>(folder_level_t::NUM_LEVELS) -
                         static_cast<int>(folder_level_t::MONTH))
        {
            last_tm.tm_mon -= static_cast<int>(TIME_BASE_MONTH);
        }

        // Get latest timestamp
        w_hal_rtc_get_time(m_current_time);

        // Compare with last timestamp from file system
        w_hal_rtc_time_st last_time;
        last_time.time_seconds      = w_hal_rtc_timegm(&last_tm);
        last_time.time_milliseconds = 0;

        if (last_time > m_current_time)
        {
            m_current_time = last_time;
        }

        gmtime_r(&m_current_time.time_seconds, &last_tm);

        // Create folder directory structure from latest timestamp
        error_code =
            w_hal_sd_card_goto_folder(ROOT_DIR, FOLDER_NAME_MAX_LENGTH);
        SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
        folder_level = static_cast<folder_level_t>(
            static_cast<int>(folder_level_t::NUM_LEVELS) - 1);
        for (index = 0; index < static_cast<int>(folder_level_t::NUM_LEVELS);
             index++)
        {
            const char *p_folder_name_format;
            int         value;

            switch (folder_level)
            {
                case folder_level_t::YEAR:
                {
                    p_folder_name_format = YEAR_FOLDER_FORMAT_STRING;
                    value = last_tm.tm_year + static_cast<int>(TIME_BASE_YEAR);
                    break;
                }
                case folder_level_t::MONTH:
                {
                    p_folder_name_format = MONTH_FOLDER_FORMAT_STRING;
                    value = last_tm.tm_mon + static_cast<int>(TIME_BASE_MONTH);
                    break;
                }
                case folder_level_t::DAY_IN_MONTH:
                {
                    p_folder_name_format = DAY_IN_MONTH_FOLDER_FORMAT_STRING;
                    value                = last_tm.tm_mday;
                    break;
                }
                case folder_level_t::HOUR:
                {
                    p_folder_name_format = HOUR_FOLDER_FORMAT_STRING;
                    value                = last_tm.tm_hour;
                    break;
                }
                case folder_level_t::MINUTE:
                {
                    p_folder_name_format = MINUTE_FOLDER_FORMAT_STRING;
                    value                = last_tm.tm_min;
                    break;
                }
                default:
                {
                    // Unexpected condition here
                    SYSTEM_ASSERT_TRUE(false);
                    break;
                }
            }

                // Create new folder and switch to that
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
            int retval = snprintf(m_folder_name,
                                  FOLDER_NAME_MAX_LENGTH,
                                  p_folder_name_format,
                                  value);
#pragma GCC diagnostic pop
            SYSTEM_ASSERT_GT(retval, 0);
            SYSTEM_ASSERT_LT(static_cast<uint32_t>(retval),
                             FOLDER_NAME_MAX_LENGTH);

            error_code = w_hal_sd_card_check_exists(m_folder_name,
                                                    FOLDER_NAME_MAX_LENGTH);

            wHalErrorCode error_set[] = {
                wHalErrorCode::NO_ERROR,
                wHalErrorCode::SD_CARD_FILE_OR_FOLDER_DOES_NOT_EXIST};
            SYSTEM_ASSERT_IN_SET(error_code,
                                 error_set,
                                 sizeof(error_set) / sizeof(error_set[0]));

            if (error_code ==
                wHalErrorCode::SD_CARD_FILE_OR_FOLDER_DOES_NOT_EXIST)
            {
                error_code =
                    w_hal_sd_card_create_folder(m_folder_name,
                                                FOLDER_NAME_MAX_LENGTH);
                SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
            }

            error_code = w_hal_sd_card_goto_folder(m_folder_name,
                                                   FOLDER_NAME_MAX_LENGTH);
            SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

            folder_level =
                static_cast<folder_level_t>(static_cast<int>(folder_level) - 1);
        }

        gmtime_r(&m_current_time.time_seconds, &last_tm);
        m_current_minute     = last_tm.tm_min;
        m_current_hour       = last_tm.tm_hour;
        m_current_dayInMonth = last_tm.tm_mday;
        m_current_month      = last_tm.tm_mon;
        m_current_year       = last_tm.tm_year;
    }
    else
    {
        LOG_MSG_WITH_ARGS(TraceFile::STORAGE_TASK_CPP,
                          "Last folder detected: %s\n",
                          m_folder_name);

        error_code =
            w_hal_sd_card_last_file_created(m_file_name,
                                            FILE_NAME_MAX_LENGTH,
                                            StorageTask::is_wav_file_valid,
                                            StorageTask::compare_wav_files);

        // Get time from last created file or folder name
        if (error_code != wHalErrorCode::SD_CARD_FOLDER_EMPTY)
        {
            SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);

            LOG_MSG_WITH_ARGS(TraceFile::STORAGE_TASK_CPP,
                              "Last file detected in folder: %s\n",
                              m_file_name);

            SYSTEM_ASSERT_EQUAL(strlen(m_file_name), AUDIO_FILE_NAME_LENGTH);

            int match_index = sizeof(DEVICE_NAME) - 1;

            last_tm.tm_year =
                extract_first_digits(&m_file_name[match_index], 4);
            // Skip over year
            match_index += 4;

            last_tm.tm_mon = extract_first_digits(&m_file_name[match_index], 2);
            // Skip over month
            match_index += 2;

            last_tm.tm_mday =
                extract_first_digits(&m_file_name[match_index], 2);
            // Skip over day in month and underscore
            match_index += 3;

            last_tm.tm_hour =
                extract_first_digits(&m_file_name[match_index], 2);
            // Skip over hour
            match_index += 2;

            last_tm.tm_min = extract_first_digits(&m_file_name[match_index], 2);
            // Skip over minute
            match_index += 2;

            last_tm.tm_sec = extract_first_digits(&m_file_name[match_index], 2);
            // Skip over second
            match_index += 2;
        }

        last_tm.tm_year -= static_cast<int>(TIME_BASE_YEAR);
        last_tm.tm_mon -= static_cast<int>(TIME_BASE_MONTH);

        m_current_time       = w_hal_rtc_timegm(&last_tm);
        m_current_minute     = last_tm.tm_min;
        m_current_hour       = last_tm.tm_hour;
        m_current_dayInMonth = last_tm.tm_mday;
        m_current_month      = last_tm.tm_mon;
        m_current_year       = last_tm.tm_year;

        // First file of folder should match the start time of the folder
        // Otherwise, time should be for the next file
        if (error_code != wHalErrorCode::SD_CARD_FOLDER_EMPTY)
        {
            m_current_time.time_seconds += m_recording_length;
        }
    }

    // Filename should be based on max time between gprs and last file
    // created
    w_hal_rtc_time_st rtc_time;
    w_hal_rtc_get_time(rtc_time);
    if (rtc_time > m_current_time)
    {
        m_current_time = rtc_time;
    }
    else
    {
        w_hal_rtc_time_st rtc_time_struct;
        rtc_time_struct.time_seconds      = m_current_time;
        rtc_time_struct.time_milliseconds = 0;
        error_code                        = w_hal_rtc_set_time(rtc_time_struct);
        SYSTEM_ASSERT_EQUAL(error_code, wHalErrorCode::NO_ERROR);
    }
}

/**
 * @brief
 * Set up and initialization for Storage Task
 *
 * @param queues_info queue information
 */
void StorageTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    const uint32_t wav_file_data_size =
        DeviceConfig::get_wav_file_sample_data_size();

    m_recording_length          = DeviceConfig::p_page->recording_length;

    // WAV file size in bytes to be written
    m_total_wav_file_size       = sizeof(wav_header_t) + wav_file_data_size;
    // Slack space of 10 WAV file size
    m_sd_card_slack_space       = 10 * m_total_wav_file_size;
    // Slack space for trace log data before the sd card gets full
    m_slack_space_for_trace_log = 1024 * 1024; // 1MB
    m_file_tracker.file_handle  = nullptr;
    m_file_tracker.bytes_written_in_write_chunk       = 0;
    m_file_tracker.bytes_written_in_file              = 0;

    m_trace_file_tracker.file_handle                  = nullptr;
    m_trace_file_tracker.bytes_written_in_write_chunk = 0;
    m_trace_file_tracker.bytes_written_in_file        = 0;
    m_p_current_trace_buffer                          = nullptr;

    for (uint32_t index = 0; index < MAX_DEQUEUED_REQUESTS; index++)
    {
        m_request_tracker.request_id[index] = INVALID_STORAGE_MSG_ID;
    }
    m_request_tracker.num_requests             = 0;
    m_request_tracker.current_offset_in_buffer = 0;
    m_request_tracker.state                    = State::FIRST;
    m_trace_state                              = TraceState::FIRST;

    // Save pointer to message array
    m_p_storage_msgs                           = queues_info.storage_msgs;

    // Save queue pointers
    m_p_storage_request_queue  = &queues_info.storage_request_queue;
    m_p_storage_response_queue = &queues_info.storage_response_queue;

    wav_file_init_header(m_wav_header,
                         DeviceConfig::p_page->num_audio_channels,
                         DeviceConfig::p_page->sampling_rate,
                         DeviceConfig::p_page->audio_sampling_width);

    wav_file_set_data_size(m_wav_header, wav_file_data_size);

    // File and folder name initialized to empty string
    m_folder_name[0] = '\0';
    m_file_name[0]   = '\0';

    // Default current time and hour values
    m_current_time.invalidate();
    m_current_minute       = static_cast<uint8_t>(-1);
    m_current_hour         = static_cast<uint8_t>(-1);
    m_current_dayInMonth   = static_cast<uint8_t>(-1);
    m_current_month        = static_cast<uint8_t>(-1);
    m_current_year         = static_cast<uint16_t>(-1);

    m_current_folder_level = folder_level_t::FIRST;
    m_folder_check_state   = folder_check_state_t::FIRST;

    // setup trace file first since current working directory is root now
    setup_trace_log_file();

    setup_current_time();

    uint64_t total_size                             = w_hal_sd_card_get_size();
    shared_glbl.storage_info.total_sd_card_capacity = total_size;
    shared_glbl.storage_info.total_bytes_written =
        (total_size - w_hal_sd_card_get_free_space());

    w_hal_rtc_time_st rtc_time;
    w_hal_rtc_get_time(rtc_time);
    m_last_capacity_check_time  = rtc_time;
    m_last_flush_time           = rtc_time;
    m_last_logged_capacity_time = rtc_time;

    m_abort_requests            = false;

    m_write_bytes_in_progress   = 0;
    m_unflushed_write_bytes     = 0;
    m_unflushed_trace_bytes     = 0;
}

/**
 * @brief Check if new folder is needed and create one.
 *
 * @return true if done
 * @return false otherwise
 */
bool StorageTask::check_new_folder()
{
    bool          folder_change;
    const char *  p_folder_name_format;
    wHalErrorCode error;
    int           value;
    bool          done = false;

    switch (m_current_folder_level)
    {
        case folder_level_t::MINUTE:
        {
            p_folder_name_format = MINUTE_FOLDER_FORMAT_STRING;
            value                = m_time_struct.tm_min;
            break;
        }
        case folder_level_t::HOUR:
        {
            p_folder_name_format = HOUR_FOLDER_FORMAT_STRING;
            value                = m_time_struct.tm_hour;
            break;
        }
        case folder_level_t::DAY_IN_MONTH:
        {
            p_folder_name_format = DAY_IN_MONTH_FOLDER_FORMAT_STRING;
            value                = m_time_struct.tm_mday;
            break;
        }
        case folder_level_t::MONTH:
        {
            p_folder_name_format = MONTH_FOLDER_FORMAT_STRING;
            value = m_time_struct.tm_mon + static_cast<int>(TIME_BASE_MONTH);
            break;
        }
        case folder_level_t::YEAR:
        {
            p_folder_name_format = YEAR_FOLDER_FORMAT_STRING;
            value = m_time_struct.tm_year + static_cast<int>(TIME_BASE_YEAR);
            break;
        }
        default:
        {
            p_folder_name_format = "";
            value                = 0;
            break;
        }
    }

    folder_change = false;
    switch (m_current_folder_level)
    {
        case folder_level_t::MINUTE:
        {
            folder_change =
                folder_change || (m_time_struct.tm_min != m_current_minute);
        }
        // FALL-THROUGH
        case folder_level_t::HOUR:
        {
            folder_change =
                folder_change || (m_time_struct.tm_hour != m_current_hour);
        }
        // FALL-THROUGH
        case folder_level_t::DAY_IN_MONTH:
        {
            folder_change = folder_change ||
                            (m_time_struct.tm_mday != m_current_dayInMonth);
        }
        // FALL-THROUGH
        case folder_level_t::MONTH:
        {
            folder_change =
                folder_change || (m_time_struct.tm_mon != m_current_month);
        }
        // FALL-THROUGH
        case folder_level_t::YEAR:
        {
            folder_change =
                folder_change || (m_time_struct.tm_year != m_current_year);
            break;
        }
        default:
        {
            folder_change = false;
            break;
        }
    }

    switch (m_folder_check_state)
    {
        case folder_check_state_t::CHECK_GO_UP_ONE_FOLDER:
        {
            if (!folder_change)
            {
                if (m_current_folder_level == folder_level_t::MINUTE)
                {
                    done = true;
                }
                else
                {
                    // Go to creating the next subfolder
                    m_current_folder_level = static_cast<folder_level_t>(
                        static_cast<int>(m_current_folder_level) - 1);
                    m_folder_check_state = folder_check_state_t::CREATE_FOLDER;
                }
                break;
            }
        }
        // FALL-THROUGH
        case folder_check_state_t::GO_UP_ONE_FOLDER:
        {
            // Go up one folder level
            error = w_hal_sd_card_goto_folder("..", FOLDER_NAME_MAX_LENGTH);
            if (error != wHalErrorCode::BUSY)
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

                // Check if going up another folder level is needed
                folder_level_t next_folder_level = static_cast<folder_level_t>(
                    static_cast<int>(m_current_folder_level) + 1);
                if (next_folder_level == folder_level_t::NUM_LEVELS)
                {
                    m_folder_check_state = folder_check_state_t::CREATE_FOLDER;
                }
                else
                {
                    m_current_folder_level = next_folder_level;
                    m_folder_check_state =
                        folder_check_state_t::CHECK_GO_UP_ONE_FOLDER;
                }
            }

            break;
        }
        case folder_check_state_t::CREATE_FOLDER:
        {
            // Create new folder
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
            int retval = snprintf(m_folder_name,
                                  FOLDER_NAME_MAX_LENGTH,
                                  p_folder_name_format,
                                  value);
#pragma GCC diagnostic pop
            SYSTEM_ASSERT_GT(retval, 0);
            SYSTEM_ASSERT_LT(static_cast<uint32_t>(retval),
                             FOLDER_NAME_MAX_LENGTH);

            error = w_hal_sd_card_create_folder(m_folder_name,
                                                FOLDER_NAME_MAX_LENGTH);
            if (error != wHalErrorCode::BUSY)
            {
                wHalErrorCode error_set[] = {
                    wHalErrorCode::NO_ERROR,
                    wHalErrorCode::SD_CARD_FOLDER_EXIST};
                SYSTEM_ASSERT_IN_SET(error,
                                     error_set,
                                     sizeof(error_set) / sizeof(error_set[0]));

                m_folder_check_state = folder_check_state_t::GO_TO_NEW_FOLDER;
            }

            break;
        }
        case folder_check_state_t::GO_TO_NEW_FOLDER:
        {
            error = w_hal_sd_card_goto_folder(m_folder_name,
                                              FOLDER_NAME_MAX_LENGTH);
            if (error != wHalErrorCode::BUSY)
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

                // If in the minute folder, then done
                // Otherwise, go back to creating the next subfolder
                if (m_current_folder_level == folder_level_t::FIRST)
                {
                    // Reset the state after done
                    m_folder_check_state = folder_check_state_t::FIRST;
                    done                 = true;
                }
                else
                {
                    // Since folder was just created, there is no subfolder, so
                    // jump straight to creation.
                    m_current_folder_level = static_cast<folder_level_t>(
                        static_cast<int>(m_current_folder_level) - 1);
                    m_folder_check_state = folder_check_state_t::CREATE_FOLDER;
                }
            }

            break;
        }
        default:
        {
            SYSTEM_ASSERT_TRUE(false);
            break;
        }
    }

    return done;
}

/**
 * @brief
 * Check if a buffer has been fully processed.
 * If so, send response for request.
 */
void StorageTask::check_send_request_response()
{
    if (m_request_tracker.current_offset_in_buffer >= BUFFER_SIZE)
    {
        m_request_tracker.current_offset_in_buffer -= BUFFER_SIZE;

        SYSTEM_ASSERT_NOT_EQUAL(m_request_tracker.request_id[0],
                                INVALID_STORAGE_MSG_ID);

        StorageRequestMsg *p_storage_request =
            &m_p_storage_msgs[m_request_tracker.request_id[0]];

        p_storage_request->set_status(MsgStatus::GOOD);

        m_p_storage_response_queue->push(m_request_tracker.request_id[0]);

        // Move to the next request id if it is valid
        for (uint32_t index = 0; index < MAX_DEQUEUED_REQUESTS - 1; index++)
        {
            m_request_tracker.request_id[index] =
                m_request_tracker.request_id[index + 1];
        }
        m_request_tracker.request_id[MAX_DEQUEUED_REQUESTS - 1] =
            INVALID_STORAGE_MSG_ID;

        m_request_tracker.num_requests--;
    }
}

/**
 * @brief Handle saving of trace log
 *
 * @return true if trace log saving is busy
 * @return false otherwise
 */
bool StorageTask::handle_save_trace_log()
{
    bool          busy = true;
    wHalErrorCode error;

    switch (m_trace_state)
    {
        case TraceState::CHECK_FOR_SPACE:
        {
            SYSTEM_ASSERT_EQUAL(m_p_current_trace_buffer,
                                static_cast<uint8_t *>(nullptr));
            if ((shared_glbl.storage_info.total_sd_card_capacity -
                 shared_glbl.storage_info.total_bytes_written) <
                m_slack_space_for_trace_log)
            {
                busy = true;
                break;
            }
            m_trace_state = TraceState::CHECK_NEW_TRACE_DATA;
        }
        // FALL-THROUGH
        case TraceState::CHECK_NEW_TRACE_DATA:
        {
            SYSTEM_ASSERT_EQUAL(m_p_current_trace_buffer,
                                static_cast<uint8_t *>(nullptr));

            m_p_current_trace_buffer =
                Trace::get_write_trace_buffer(m_trace_buffer_size);
            if (m_p_current_trace_buffer == nullptr)
            {
                busy = false;
                break;
            }

            m_trace_state = TraceState::WRITE_FILE;
        }
        // FALL-THROUGH
        case TraceState::WRITE_FILE:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_trace_file_tracker.file_handle,
                                    static_cast<wFileHandle>(nullptr));

            // Write to sd card
            error =
                w_hal_sd_card_write_to_file(m_p_current_trace_buffer,
                                            m_trace_buffer_size,
                                            m_trace_file_tracker.file_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            m_trace_state = TraceState::WAIT_FOR_WRITE_FILE;
        }
        // FALL-THROUGH
        case TraceState::WAIT_FOR_WRITE_FILE:
        {
            // Check if busy
            error = w_hal_sd_card_handler();
            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_NOT_EQUAL(m_trace_buffer_size, 0);

            m_unflushed_trace_bytes += m_trace_buffer_size;

            // Move on to next buffer
            Trace::move_write_trace_buffer_pointer(m_trace_buffer_size);
            m_p_current_trace_buffer = nullptr;
            m_trace_buffer_size      = 0;

            m_p_current_trace_buffer =
                Trace::get_write_trace_buffer(m_trace_buffer_size);
            if (m_p_current_trace_buffer != nullptr)
            {
                m_trace_state = TraceState::WRITE_FILE;
                break;
            }

            m_trace_state = TraceState::SYNC_FILE;
        }
        // FALL-THROUGH
        case TraceState::SYNC_FILE:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_trace_file_tracker.file_handle,
                                    static_cast<wFileHandle>(nullptr));

            // Sync file to filesystem
            error = w_hal_sd_card_sync_file(m_trace_file_tracker.file_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            m_trace_state = TraceState::WAIT_FOR_SYNC_FILE;
        }
        // FALL-THROUGH
        case TraceState::WAIT_FOR_SYNC_FILE:
        {
            // Check if busy
            error = w_hal_sd_card_handler();
            if (error != wHalErrorCode::BUSY)
            {
                update_usage_stats_after_flush(m_unflushed_trace_bytes);
                m_unflushed_trace_bytes = 0;

                m_trace_state           = TraceState::FIRST;
                busy                    = false;
            }
            break;
        }
        default:
        {
            SYSTEM_ASSERT_TRUE(false);
        }
    }

    return busy;
}

/**
 * @brief Update the bookkeeping for the SD card usage.
 *
 * @param bytes Number of unflushed bytes written to the SD card.
 */
void StorageTask::update_usage_stats_after_flush(uint32_t bytes)
{
    // Update the bytes written for precision here.
    // To make this code performance friendly, don't query the total
    // bytes written for every file. Check it every hour.
    w_hal_rtc_time_st current_time;
    w_hal_rtc_get_time(current_time);

    w_hal_rtc_time_delta_st delta_time;
    current_time.subtract(m_last_capacity_check_time, delta_time);
    if (delta_time.seconds > CAPACITY_CHECK_PERIOD)
    {
        shared_glbl.storage_info.total_bytes_written =
            w_hal_sd_card_get_size() - w_hal_sd_card_get_free_space();
        m_last_capacity_check_time = current_time;

        m_unflushed_write_bytes    = 0;
        m_unflushed_trace_bytes    = 0;
    }
    else
    {
        shared_glbl.storage_info.total_bytes_written += bytes;
    }

    current_time.subtract(m_last_logged_capacity_time, delta_time);
    if (delta_time.seconds > CAPACITY_LOG_PERIOD)
    {
        LOG_MSG_WITH_ARGS_NO_PRINT(
            TraceFile::STORAGE_TASK_CPP,
            "SD Card Bytes Written: %lld, Capacity: %lld\n",
            shared_glbl.storage_info.total_bytes_written,
            shared_glbl.storage_info.total_sd_card_capacity);
        m_last_logged_capacity_time = current_time;
    }
}

/**
 * @brief
 * Main routine for Storage Task
 *
 * @return TaskErrorCode NoError
 */
TaskErrorCode StorageTask::run()
{
    TaskErrorCode task_error = TaskErrorCode::NoError;
    wHalErrorCode error;

    // Handle saving of trace log
    if (handle_save_trace_log())
    {
        // Trace log is busy. Don't do anything else until it is clear.
        return task_error;
    }

    error = w_hal_sd_card_handler();
    if (error == wHalErrorCode::BUSY)
    {
        return task_error;
    }

    switch (m_request_tracker.state)
    {
        case State::CHECK_FOR_SPACE:
        {
            // If a file is open, no need to check for space
            // and can move on to next switch-case
            if (m_file_tracker.file_handle == static_cast<wFileHandle>(nullptr))
            {
                // Get free space. If it is less than slack space,
                // we need to start aborting requests.
                if ((shared_glbl.storage_info.total_sd_card_capacity -
                     shared_glbl.storage_info.total_bytes_written) <
                    m_sd_card_slack_space)
                {
                    if (!m_abort_requests)
                    {
                        LOG_MSG(TraceFile::STORAGE_TASK_CPP,
                                "The SD card is Full\n");
                    }
                    m_abort_requests = true;
                }

                if (m_abort_requests)
                {
                    // Abort storage request id and next storage request id
                    for (uint32_t index = 0; index < MAX_DEQUEUED_REQUESTS;
                         index++)
                    {
                        if (m_request_tracker.request_id[index] !=
                            INVALID_STORAGE_MSG_ID)
                        {
                            StorageRequestMsg *p_storage_request =
                                &m_p_storage_msgs[m_request_tracker
                                                      .request_id[index]];

                            p_storage_request->set_status(MsgStatus::ABORT);
                            m_p_storage_response_queue->push(
                                m_request_tracker.request_id[index]);
                            m_request_tracker.request_id[index] =
                                INVALID_STORAGE_MSG_ID;
                            m_request_tracker.num_requests--;
                        }
                    }

                    // Do the same with the buffers in the queue
                    while (true)
                    {
                        storage_request_id_t request_id;
                        if (m_p_storage_request_queue->pop(request_id) == false)
                        {
                            break;
                        }

                        StorageRequestMsg *p_storage_request =
                            &m_p_storage_msgs[request_id];
                        // Abort the request and send it back
                        p_storage_request->set_status(MsgStatus::ABORT);
                        m_p_storage_response_queue->push(request_id);
                    }
                    break;
                }
            }
            m_request_tracker.state = State::WAIT_FOR_REQUEST;
            break;
        }
        // FALL-THROUGH
        case State::WAIT_FOR_REQUEST:
        {
            for (uint32_t index = 0; index < MAX_DEQUEUED_REQUESTS; index++)
            {
                SYSTEM_ASSERT_EQUAL(m_request_tracker.request_id[index],
                                    INVALID_STORAGE_MSG_ID);
            }
            SYSTEM_ASSERT_EQUAL(m_request_tracker.num_requests, 0);

            m_p_storage_request_queue->pop(m_request_tracker.request_id[0]);

            if (m_request_tracker.request_id[0] == INVALID_STORAGE_MSG_ID)
            {
                // Nothing new to process
                task_error = TaskErrorCode::Yield;
                break;
            }

            m_request_tracker.num_requests             = 1;

            m_request_tracker.current_offset_in_buffer = 0;
            if (m_file_tracker.file_handle == nullptr)
            {
                m_request_tracker.state = State::SETUP_TIMESTAMP;
            }
            else
            {
                m_request_tracker.state = State::WRITE_FILE;
                break;
            }
        }
        // FALL-THROUGH
        case State::SETUP_TIMESTAMP:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_request_tracker.request_id[0],
                                    INVALID_STORAGE_MSG_ID);
            StorageRequestMsg *p_storage_request =
                &m_p_storage_msgs[m_request_tracker.request_id[0]];

            p_storage_request->get_time(m_current_time);
            gmtime_r(&m_current_time.time_seconds, &m_time_struct);

            // Set up file name and create file
            int retval = snprintf(
                m_file_name,
                FILE_NAME_MAX_LENGTH,
                FILE_FORMAT_STRING,
                DEVICE_NAME,
                TIME_BASE_YEAR + static_cast<uint32_t>(m_time_struct.tm_year),
                TIME_BASE_MONTH + static_cast<uint32_t>(m_time_struct.tm_mon),
                m_time_struct.tm_mday,
                m_time_struct.tm_hour,
                m_time_struct.tm_min,
                m_time_struct.tm_sec,
                m_current_time.time_milliseconds);

            SYSTEM_ASSERT_GT(retval, 0);
            SYSTEM_ASSERT_LT(static_cast<uint32_t>(retval),
                             FILE_NAME_MAX_LENGTH);

            // Setup start states for checking and possibly doing folder
            // creation
            m_current_folder_level  = folder_level_t::FIRST;
            m_folder_check_state    = folder_check_state_t::FIRST;

            m_request_tracker.state = State::CHECK_FOLDER_CREATION;
        }
        // FALL-THROUGH
        case State::CHECK_FOLDER_CREATION:
        {
            if (!check_new_folder())
            {
                break;
            }

            // Move time ahead
            m_current_time.time_seconds += m_recording_length;
            m_current_minute        = m_time_struct.tm_min;
            m_current_hour          = m_time_struct.tm_hour;
            m_current_dayInMonth    = m_time_struct.tm_mday;
            m_current_month         = m_time_struct.tm_mon;
            m_current_year          = m_time_struct.tm_year;

            m_request_tracker.state = State::CREATE_FILE;
        }
        // FALL-THROUGH
        case State::CREATE_FILE:
        {
            error = w_hal_sd_card_create_file(m_file_name,
                                              FILE_NAME_MAX_LENGTH,
                                              m_file_tracker.file_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            SYSTEM_ASSERT_NOT_EQUAL(m_file_tracker.file_handle,
                                    static_cast<wFileHandle>(nullptr));

            m_request_tracker.state = State::WAIT_FOR_CREATE_FILE;
        }
        // FALL-THROUGH
        case State::WAIT_FOR_CREATE_FILE:
        {
            error = w_hal_sd_card_handler();

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            m_wav_header_written                        = false;
            m_file_tracker.bytes_written_in_write_chunk = 0;
            m_file_tracker.bytes_written_in_file        = 0;

            m_request_tracker.state                     = State::WRITE_FILE;
        }
        // FALL-THROUGH
        case State::WRITE_FILE:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_request_tracker.request_id[0],
                                    INVALID_STORAGE_MSG_ID);
            StorageRequestMsg *p_storage_request =
                &m_p_storage_msgs[m_request_tracker.request_id[0]];

            buffer_id_t current_buffer_id = p_storage_request->get_buffer_id();
            uint8_t *   p_current_buffer =
                get_buffer_address(current_buffer_id) +
                m_request_tracker.current_offset_in_buffer;

            const uint32_t remaining_bytes_in_current_buffer =
                BUFFER_SIZE - m_request_tracker.current_offset_in_buffer;
            const uint32_t remaining_bytes_in_file =
                m_total_wav_file_size - m_file_tracker.bytes_written_in_file;

            // Compute number of bytes in all requests
            uint32_t total_bytes_in_all_requests =
                remaining_bytes_in_current_buffer;
            for (uint32_t index = 1; index < m_request_tracker.num_requests;
                 index++)
            {
                SYSTEM_ASSERT_NOT_EQUAL(m_request_tracker.request_id[index],
                                        INVALID_STORAGE_MSG_ID);

                total_bytes_in_all_requests += BUFFER_SIZE;
            }

            if ((m_request_tracker.num_requests < MAX_DEQUEUED_REQUESTS) &&
                (total_bytes_in_all_requests < remaining_bytes_in_file))
            {
                // Wait for the next buffer and try to do sequential
                // detection
                m_request_tracker.state = State::WAIT_FOR_NEXT_REQUEST;
            }
            else
            {
                uint32_t bytes_to_write = total_bytes_in_all_requests;

                if (!m_wav_header_written)
                {
                    bytes_to_write += sizeof(m_wav_header);
                }

                uint32_t remaining_bytes_in_write_chunk =
                    WRITE_CHUNK_SIZE -
                    m_file_tracker.bytes_written_in_write_chunk;

                if (bytes_to_write < remaining_bytes_in_file)
                {
                    if (bytes_to_write >= remaining_bytes_in_write_chunk)
                    {
                        // After writing remaining bytes in write chunk,
                        // align the rest to the write chunk size
                        bytes_to_write = remaining_bytes_in_write_chunk +
                                         (((bytes_to_write -
                                            remaining_bytes_in_write_chunk) /
                                           WRITE_CHUNK_SIZE) *
                                          WRITE_CHUNK_SIZE);
                    }
                }
                else
                {
                    // Write up till end of file
                    bytes_to_write = remaining_bytes_in_file;
                }

                const void * p_buffers[MAX_DEQUEUED_REQUESTS + 1];
                unsigned int buffer_sizes[MAX_DEQUEUED_REQUESTS + 1];
                unsigned int number_of_buffers    = 0;
                unsigned int byte_counter         = 0;
                unsigned int buffer_bytes_counter = 0;

                if (!m_wav_header_written)
                {
                    SYSTEM_ASSERT_EQUAL(remaining_bytes_in_file,
                                        m_total_wav_file_size);
                    p_buffers[number_of_buffers]    = &m_wav_header;
                    buffer_sizes[number_of_buffers] = sizeof(m_wav_header);
                    byte_counter += sizeof(m_wav_header);
                    number_of_buffers++;
                }

                // At least one buffer data should be written
                SYSTEM_ASSERT_GT(bytes_to_write, byte_counter);

                p_buffers[number_of_buffers] = p_current_buffer;
                buffer_sizes[number_of_buffers] =
                    std::min(bytes_to_write - byte_counter,
                             remaining_bytes_in_current_buffer);
                byte_counter += buffer_sizes[number_of_buffers];
                buffer_bytes_counter += buffer_sizes[number_of_buffers];
                number_of_buffers++;

                for (uint32_t index = 1; index < m_request_tracker.num_requests;
                     index++)
                {
                    // Can't write more than the total bytes to write
                    if (byte_counter >= bytes_to_write)
                    {
                        break;
                    }

                    SYSTEM_ASSERT_NOT_EQUAL(m_request_tracker.request_id[index],
                                            INVALID_STORAGE_MSG_ID);

                    const StorageRequestMsg *p_next_storage_request =
                        &m_p_storage_msgs[m_request_tracker.request_id[index]];
                    buffer_id_t next_buffer_id =
                        p_next_storage_request->get_buffer_id();

                    uint8_t *p_next_buffer = get_buffer_address(next_buffer_id);

                    p_buffers[number_of_buffers] = p_next_buffer;
                    buffer_sizes[number_of_buffers] =
                        std::min(bytes_to_write - byte_counter, BUFFER_SIZE);
                    byte_counter += buffer_sizes[number_of_buffers];
                    buffer_bytes_counter += buffer_sizes[number_of_buffers];
                    number_of_buffers++;
                }

                // Fill in the rest of the buffers with nullptr
                for (uint32_t index = number_of_buffers;
                     index < MAX_DEQUEUED_REQUESTS + 1;
                     index++)
                {
                    p_buffers[index]    = nullptr;
                    buffer_sizes[index] = 0;
                }

                // Write to sd card
                error = w_hal_sd_card_write_to_file(p_buffers,
                                                    buffer_sizes,
                                                    number_of_buffers,
                                                    m_file_tracker.file_handle);

                if (error == wHalErrorCode::BUSY)
                {
                    break;
                }

                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

                // No need to write wav header again for this file
                if (!m_wav_header_written)
                {
                    SYSTEM_ASSERT_EQUAL(
                        m_file_tracker.bytes_written_in_write_chunk,
                        0);
                    SYSTEM_ASSERT_EQUAL(m_file_tracker.bytes_written_in_file,
                                        0);

                    m_wav_header_written = true;
                }

                // Update ALL pointers for file, buffer, and write chunk
                // tracking
                m_file_tracker.bytes_written_in_write_chunk += bytes_to_write;
                m_file_tracker.bytes_written_in_write_chunk %= WRITE_CHUNK_SIZE;

                m_file_tracker.bytes_written_in_file += bytes_to_write;
                SYSTEM_ASSERT_LTEQ(m_file_tracker.bytes_written_in_file,
                                   m_total_wav_file_size);

                m_request_tracker.current_offset_in_buffer +=
                    buffer_bytes_counter;

                SYSTEM_ASSERT_EQUAL(m_write_bytes_in_progress, 0);
                m_write_bytes_in_progress = buffer_bytes_counter;

                m_request_tracker.state   = State::WAIT_FOR_WRITE_FILE;
                break;
            }
        }
        // FALL-THROUGH
        case State::WAIT_FOR_NEXT_REQUEST:
        {
            SYSTEM_ASSERT_LT(m_request_tracker.num_requests,
                             MAX_DEQUEUED_REQUESTS);
            for (uint32_t index = 0; index < m_request_tracker.num_requests;
                 index++)
            {
                SYSTEM_ASSERT_NOT_EQUAL(m_request_tracker.request_id[index],
                                        INVALID_STORAGE_MSG_ID);
            }
            SYSTEM_ASSERT_EQUAL(
                m_request_tracker.request_id[m_request_tracker.num_requests],
                INVALID_STORAGE_MSG_ID);

            m_p_storage_request_queue->pop(
                m_request_tracker.request_id[m_request_tracker.num_requests]);

            if (m_request_tracker.request_id[m_request_tracker.num_requests] ==
                INVALID_STORAGE_MSG_ID)
            {
                // Still need to wait for next request
                break;
            }

            m_request_tracker.num_requests++;

            m_request_tracker.state = State::WRITE_FILE;
            break;
        }
        case State::WAIT_FOR_WRITE_FILE:
        {
            error = w_hal_sd_card_handler();

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            // Update the bytes written for precision here.
            m_unflushed_write_bytes += m_write_bytes_in_progress;
            m_write_bytes_in_progress = 0;

            m_request_tracker.state   = State::SEND_RESPONSE;
        }
        // FALL-THROUGH
        case State::SEND_RESPONSE:
        {
            // Send response up to many times, once for current and
            // next request
            for (uint32_t index = 0; index < MAX_DEQUEUED_REQUESTS; index++)
            {
                check_send_request_response();
            }

            SYSTEM_ASSERT_LT(m_request_tracker.current_offset_in_buffer,
                             BUFFER_SIZE);

            w_hal_rtc_time_st current_flush_time;
            w_hal_rtc_get_time(current_flush_time);

            w_hal_rtc_time_delta_st time_since_last_flush;
            current_flush_time.subtract(m_last_flush_time,
                                        time_since_last_flush);

            if (m_file_tracker.bytes_written_in_file == m_total_wav_file_size)
            {
                m_request_tracker.state = State::CLOSE_FILE;
                m_last_flush_time       = current_flush_time;
                break;
            }
            else if (((m_file_tracker.bytes_written_in_file %
                       WRITE_CHUNK_SIZE) == 0) &&
                     (time_since_last_flush.seconds >= FILE_FLUSH_WAIT_PERIOD))
            {
                m_request_tracker.state = State::SYNC_FILE;
                m_last_flush_time       = current_flush_time;
            }
            else
            {
                if (m_request_tracker.request_id[0] == INVALID_STORAGE_MSG_ID)
                {
                    m_request_tracker.state = State::FIRST;
                }
                else
                {
                    m_request_tracker.state = State::WRITE_FILE;
                }

                break;
            }
        }
        // FALL-THROUGH
        case State::SYNC_FILE:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_file_tracker.file_handle,
                                    static_cast<wFileHandle>(nullptr));

            // Sync file to filesystem
            error = w_hal_sd_card_sync_file(m_file_tracker.file_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            m_request_tracker.state = State::WAIT_FOR_SYNC_FILE;
        }
        // FALL-THROUGH
        case State::WAIT_FOR_SYNC_FILE:
        {
            // Check if busy
            error = w_hal_sd_card_handler();
            if (error != wHalErrorCode::BUSY)
            {
                update_usage_stats_after_flush(m_unflushed_write_bytes);
                m_unflushed_write_bytes = 0;

                if (m_request_tracker.request_id[0] == INVALID_STORAGE_MSG_ID)
                {
                    m_request_tracker.state = State::FIRST;
                }
                else
                {
                    m_request_tracker.state = State::WRITE_FILE;
                }
            }
            break;
        }
        case State::CLOSE_FILE:
        {
            error = w_hal_sd_card_close_file(m_file_tracker.file_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            m_file_tracker.file_handle = nullptr;

            m_request_tracker.state    = State::WAIT_FOR_CLOSE_FILE;
        }
        // FALL-THROUGH
        case State::WAIT_FOR_CLOSE_FILE:
        {
            error = w_hal_sd_card_handler();

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            update_usage_stats_after_flush(m_unflushed_write_bytes);
            m_unflushed_write_bytes = 0;

            if (m_request_tracker.request_id[0] == INVALID_STORAGE_MSG_ID)
            {
                m_request_tracker.state = State::FIRST;
            }
            else
            {
                m_request_tracker.state = State::SETUP_TIMESTAMP;
            }

            break;
        }
        default:
        {
            break;
        }
    }

    return task_error;
}
#endif // __CORE__ == STORAGE_CORE