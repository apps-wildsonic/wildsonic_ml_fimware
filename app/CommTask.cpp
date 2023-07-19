#if __CORE__ == COMM_CORE

#include "CommTask.hpp"
#include "assert.hpp"
#include "bson_encode.hpp"
#include "constants.hpp"
#include "shared.hpp"

#include "w_hal_gsm.hpp"
#include "w_hal_rtc.hpp"

#include <string.h>

const char CommTask::DEVICE_NAME_FORMAT_STRING[] = "DEVXXXXXXX";
const char CommTask::FILE_FORMAT_STRING[] =
    "%10s%04d%02d%02d_%02d%02d%02d_%03d.bson";

const char *CommTask::SECTION_NAMES[CommTask::NUM_DATA_SECTIONS] = {
    "device_name",
    "record_time",
    "created_at",
    "device_id",
    "device_unique_id",
    "gsm_modem_name",
    "gsm_firmware_version",
    "gsm_imei",
    "gsm_imsi",
    "gsm_iccid",
    "gsm_operator_name",
    "gsm_gprs_attachment",
    "gsm_power_status",
    "gsm_sim_lock_status",
    "gsm_rssi",
    "gsm_rxqual",
    "gsm_rscp",
    "gsm_ecno",
    "gsm_rsrp",
    "gsm_rsrq",
    "gsm_boot_time",
    "gsm_carrier_polled_time",
    "gsm_pdp_address",
    "gsm_location_area_code",
    "gsm_cell_id",
    "phone_number",
    "storage_total_bytes_written",
    "storage_total_capacity",
    "battery_voltage",
    "battery_current",
    "battery_remaining_capacity",
    "battery_full_charge_capacity",
    "battery_average_current",
    "battery_time_to_empty",
    "battery_average_power",
    "battery_temperature",
    "dummy",
    "audio",
};

/**
 * @brief
 * Set up and initialization for Comm Task
 *
 * @param queues_info queue information
 */
void CommTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    m_state                    = State::WAIT_FOR_COMM_REQUEST;
    m_handle                   = INVALID_GSM_HANDLE;
    m_request_id               = INVALID_COMM_MSG_ID;

    // Save pointer to message array
    m_p_comm_msgs              = queues_info.comm_msgs;
    m_p_comm_hp_msgs           = queues_info.comm_hp_msgs;

    // Save queue pointers
    m_p_comm_request_queue     = &queues_info.comm_request_queue;
    m_p_comm_response_queue    = &queues_info.comm_response_queue;
    m_p_comm_hp_request_queue  = &queues_info.comm_hp_request_queue;
    m_p_comm_hp_response_queue = &queues_info.comm_hp_response_queue;

    wav_file_init_header(m_wav_header,
                         NUM_AUDIO_CHANNELS,
                         AUDIO_SAMPLE_RATE,
                         BITS_PER_AUDIO_SAMPLE);
    m_remaining_audio_buffers_to_write = 0;

    m_file_name[0]                     = '\0';

    // Set up device name and create file
    // TODO: Proper formatting of device name
    int retval                         = snprintf(m_device_name,
                          DEVICE_NAME_STRING_MAX_LENGTH + 1,
                          DEVICE_NAME_FORMAT_STRING);

    SYSTEM_ASSERT_GT(retval, 0);
    SYSTEM_ASSERT_LTEQ(static_cast<uint32_t>(retval),
                       DEVICE_NAME_STRING_MAX_LENGTH);

    m_section_pointers[static_cast<uint32_t>(data_section_t::DEVICE_NAME)] =
        reinterpret_cast<uint8_t *>(m_device_name);
    m_section_sizes[static_cast<uint32_t>(data_section_t::DEVICE_NAME)] =
        strlen(m_device_name) + 1;
    m_section_types[static_cast<uint32_t>(data_section_t::DEVICE_NAME)] =
        bson_encode::type_t::STRING;

    const char **p_section_pointer; // section pointer to get gsm string
                                    // parameter information
    uint32_t *   p_size; // section pointer to get size of gsm information

    w_hal_system_get_device_info(m_device_id,
                                 sizeof(m_device_id) / sizeof(m_device_id[0]),
                                 m_device_unique_id,
                                 sizeof(m_device_unique_id) /
                                     sizeof(m_device_unique_id[0]));
    // Section pointers for device ID
    m_section_pointers[static_cast<uint32_t>(data_section_t::DEVICE_ID)] =
        reinterpret_cast<uint8_t *>(m_device_id);
    m_section_sizes[static_cast<uint32_t>(data_section_t::DEVICE_ID)] =
        strlen(m_device_id) + 1;
    m_section_types[static_cast<uint32_t>(data_section_t::DEVICE_ID)] =
        bson_encode::type_t::STRING;

    // Section pointers for device unique id
    m_section_pointers[static_cast<uint32_t>(
        data_section_t::DEVICE_UNIQUE_ID)] =
        reinterpret_cast<uint8_t *>(m_device_unique_id);
    m_section_sizes[static_cast<uint32_t>(data_section_t::DEVICE_UNIQUE_ID)] =
        strlen(m_device_unique_id) + 1;
    m_section_types[static_cast<uint32_t>(data_section_t::DEVICE_UNIQUE_ID)] =
        bson_encode::type_t::STRING;

    // Section pointers for modem name
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_MODEM_NAME)]);
    p_size =
        &m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_MODEM_NAME)];
    w_hal_gsm_get_modem_name(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_MODEM_NAME)] =
        bson_encode::type_t::STRING;

    // Section pointers for modem firmware version
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_FIRMWARE_VERSION)]);
    p_size = &m_section_sizes[static_cast<uint32_t>(
        data_section_t::GSM_FIRMWARE_VERSION)];
    w_hal_gsm_get_fw_version(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(
        data_section_t::GSM_FIRMWARE_VERSION)] = bson_encode::type_t::STRING;

    // Section pointers for imei number of gsm
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_IMEI_NUMBER)]);
    p_size = &m_section_sizes[static_cast<uint32_t>(
        data_section_t::GSM_IMEI_NUMBER)];
    w_hal_gsm_get_imei(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_IMEI_NUMBER)] =
        bson_encode::type_t::STRING;

    // Section pointers for IMSI number of gsm
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_IMSI)]);
    p_size = &m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_IMSI)];
    w_hal_gsm_get_imsi(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_IMSI)] =
        bson_encode::type_t::STRING;

    // Section pointers for ICCID number of gsm
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_ICCID)]);
    p_size = &m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_ICCID)];
    w_hal_gsm_get_iccid(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_ICCID)] =
        bson_encode::type_t::STRING;

    // Section pointers for operator name for gsm
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_OPERATOR_NAME)]);
    p_size = &m_section_sizes[static_cast<uint32_t>(
        data_section_t::GSM_OPERATOR_NAME)];
    w_hal_gsm_get_operator_name(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_OPERATOR_NAME)] =
        bson_encode::type_t::STRING;

    // Section for gprs status
    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_GPRS_ATTACH)] =
        &m_gsm_info.gprs_status;
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_GPRS_ATTACH)] =
        sizeof(m_gsm_info.gprs_status);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_GPRS_ATTACH)] =
        bson_encode::type_t::BOOLEAN;

    // Section for GSM power status
    m_section_pointers[static_cast<uint32_t>(
        data_section_t::GSM_POWER_STATUS)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.power_status);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_POWER_STATUS)] =
        sizeof(m_gsm_info.power_status);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_POWER_STATUS)] =
        bson_encode::type_t::INT32;

    // Section for GSM SIM status
    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_SIM_STATUS)] =
        &m_gsm_info.sim_status;
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_SIM_STATUS)] =
        sizeof(m_gsm_info.sim_status);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_SIM_STATUS)] =
        bson_encode::type_t::BOOLEAN;

    // Section for GSM signal quality
    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_RSSI)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.rssi);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_RSSI)] =
        sizeof(m_gsm_info.rssi);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_RSSI)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_RXQUAL)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.rxqual);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_RXQUAL)] =
        sizeof(m_gsm_info.rxqual);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_RXQUAL)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_RSCP)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.rscp);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_RSCP)] =
        sizeof(m_gsm_info.rscp);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_RSCP)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_ECNO)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.ecno);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_ECNO)] =
        sizeof(m_gsm_info.ecno);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_ECNO)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_RSRP)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.rsrp);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_RSRP)] =
        sizeof(m_gsm_info.rsrp);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_RSRP)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_RSRQ)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.rsrq);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_RSRQ)] =
        sizeof(m_gsm_info.rsrq);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_RSRQ)] =
        bson_encode::type_t::INT32;

    // Setup for boot date and time
    m_gsm_info.boot_time_ms = w_hal_gsm_get_init_time() * 1000;
    m_section_pointers[static_cast<uint32_t>(data_section_t::GSM_BOOT_TIME)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.boot_time_ms);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_BOOT_TIME)] =
        sizeof(m_gsm_info.boot_time_ms);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_BOOT_TIME)] =
        bson_encode::type_t::UTC_DATETIME;

    // Setup for carrier date and time
    m_section_pointers[static_cast<uint32_t>(
        data_section_t::GSM_CARRIER_TIME)] =
        reinterpret_cast<uint8_t *>(&m_gsm_info.carrier_time_ms);
    m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_CARRIER_TIME)] =
        sizeof(m_gsm_info.carrier_time_ms);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_CARRIER_TIME)] =
        bson_encode::type_t::UTC_DATETIME;

    // Section pointers for PDP address
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_PDP_ADDRESS)]);
    p_size = &m_section_sizes[static_cast<uint32_t>(
        data_section_t::GSM_PDP_ADDRESS)];
    w_hal_gsm_get_pdp_address(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_PDP_ADDRESS)] =
        bson_encode::type_t::STRING;

    // Section pointers for location area code
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_LOCATION_AREA_CODE)]);
    p_size = &m_section_sizes[static_cast<uint32_t>(
        data_section_t::GSM_LOCATION_AREA_CODE)];
    w_hal_gsm_get_location_area_code(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(
        data_section_t::GSM_LOCATION_AREA_CODE)] = bson_encode::type_t::STRING;

    // Section pointers for gsm cell id
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_CELL_ID)]);
    p_size =
        &m_section_sizes[static_cast<uint32_t>(data_section_t::GSM_CELL_ID)];
    w_hal_gsm_get_cell_id(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::GSM_CELL_ID)] =
        bson_encode::type_t::STRING;

    // Section for phone number
    p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::PHONE_NUMBER)]);
    p_size =
        &m_section_sizes[static_cast<uint32_t>(data_section_t::PHONE_NUMBER)];
    w_hal_gsm_get_phone_number(*p_section_pointer, *p_size);
    m_section_types[static_cast<uint32_t>(data_section_t::PHONE_NUMBER)] =
        bson_encode::type_t::STRING;

    // Section pointer for storage task to get total_bytes_written and
    // total_capacity
    m_section_pointers[static_cast<uint32_t>(
        data_section_t::STORAGE_TOTAL_BYTES_WRITTEN)] =
        reinterpret_cast<uint8_t *>(
            &shared_glbl.storage_info.total_bytes_written);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::STORAGE_TOTAL_BYTES_WRITTEN)] =
        sizeof(shared_glbl.storage_info.total_bytes_written);
    m_section_types[static_cast<uint32_t>(
        data_section_t::STORAGE_TOTAL_BYTES_WRITTEN)] =
        bson_encode::type_t::INT64;

    m_section_pointers[static_cast<uint32_t>(
        data_section_t::STORAGE_TOTAL_CAPACITY)] =
        reinterpret_cast<uint8_t *>(
            &shared_glbl.storage_info.total_sd_card_capacity);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::STORAGE_TOTAL_CAPACITY)] =
        sizeof(shared_glbl.storage_info.total_sd_card_capacity);
    m_section_types[static_cast<uint32_t>(
        data_section_t::STORAGE_TOTAL_CAPACITY)] = bson_encode::type_t::INT64;

    // Section pointer for admin task to get all the parameters related to power
    m_section_pointers[static_cast<uint32_t>(data_section_t::BATTERY_VOLTAGE)] =
        reinterpret_cast<uint8_t *>(&shared_glbl.power_mgmt_info.voltage);
    m_section_sizes[static_cast<uint32_t>(data_section_t::BATTERY_VOLTAGE)] =
        sizeof(shared_glbl.power_mgmt_info.voltage);
    m_section_types[static_cast<uint32_t>(data_section_t::BATTERY_VOLTAGE)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(data_section_t::BATTERY_CURRENT)] =
        reinterpret_cast<uint8_t *>(&shared_glbl.power_mgmt_info.current);
    m_section_sizes[static_cast<uint32_t>(data_section_t::BATTERY_CURRENT)] =
        sizeof(shared_glbl.power_mgmt_info.current);
    m_section_types[static_cast<uint32_t>(data_section_t::BATTERY_CURRENT)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(
        data_section_t::BATTERY_REMAINING_CAPACITY)] =
        reinterpret_cast<uint8_t *>(
            &shared_glbl.power_mgmt_info.remaining_capacity);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::BATTERY_REMAINING_CAPACITY)] =
        sizeof(shared_glbl.power_mgmt_info.remaining_capacity);
    m_section_types[static_cast<uint32_t>(
        data_section_t::BATTERY_REMAINING_CAPACITY)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(
        data_section_t::BATTERY_FULL_CHARGE_CAPACITY)] =
        reinterpret_cast<uint8_t *>(
            &shared_glbl.power_mgmt_info.full_charge_capacity);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::BATTERY_FULL_CHARGE_CAPACITY)] =
        sizeof(shared_glbl.power_mgmt_info.full_charge_capacity);
    m_section_types[static_cast<uint32_t>(
        data_section_t::BATTERY_FULL_CHARGE_CAPACITY)] =
        bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(
        data_section_t::BATTERY_AVERAGE_CURRENT)] =
        reinterpret_cast<uint8_t *>(
            &shared_glbl.power_mgmt_info.average_current);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::BATTERY_AVERAGE_CURRENT)] =
        sizeof(shared_glbl.power_mgmt_info.average_current);
    m_section_types[static_cast<uint32_t>(
        data_section_t::BATTERY_AVERAGE_CURRENT)] = bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(
        data_section_t::BATTERY_AVERAGE_POWER)] =
        reinterpret_cast<uint8_t *>(&shared_glbl.power_mgmt_info.average_power);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::BATTERY_AVERAGE_POWER)] =
        sizeof(shared_glbl.power_mgmt_info.average_power);
    m_section_types[static_cast<uint32_t>(
        data_section_t::BATTERY_AVERAGE_POWER)] = bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(
        data_section_t::BATTERY_TIME_TO_EMPTY)] =
        reinterpret_cast<uint8_t *>(&shared_glbl.power_mgmt_info.time_to_empty);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::BATTERY_TIME_TO_EMPTY)] =
        sizeof(shared_glbl.power_mgmt_info.time_to_empty);
    m_section_types[static_cast<uint32_t>(
        data_section_t::BATTERY_TIME_TO_EMPTY)] = bson_encode::type_t::INT32;

    m_section_pointers[static_cast<uint32_t>(
        data_section_t::BATTERY_TEMPERATURE)] =
        reinterpret_cast<uint8_t *>(&shared_glbl.power_mgmt_info.temperature);
    m_section_sizes[static_cast<uint32_t>(
        data_section_t::BATTERY_TEMPERATURE)] =
        sizeof(shared_glbl.power_mgmt_info.temperature);
    m_section_types[static_cast<uint32_t>(
        data_section_t::BATTERY_TEMPERATURE)] = bson_encode::type_t::INT32;

    // Section size is predetermined by bson format, so no need to set it up
    m_section_pointers[static_cast<uint32_t>(data_section_t::RECORD_TIME)] =
        reinterpret_cast<uint8_t *>(&m_comm_request_time_ms);
    m_section_sizes[static_cast<uint32_t>(data_section_t::RECORD_TIME)] =
        sizeof(m_comm_request_time_ms);
    m_section_types[static_cast<uint32_t>(data_section_t::RECORD_TIME)] =
        bson_encode::type_t::UTC_DATETIME;

    m_section_pointers[static_cast<uint32_t>(data_section_t::TRANSFER_TIME)] =
        reinterpret_cast<uint8_t *>(&m_comm_request_transfer_time_ms);
    m_section_sizes[static_cast<uint32_t>(data_section_t::TRANSFER_TIME)] =
        sizeof(m_comm_request_transfer_time_ms);
    m_section_types[static_cast<uint32_t>(data_section_t::TRANSFER_TIME)] =
        bson_encode::type_t::UTC_DATETIME;

    // Special field for making sure the whole bson is aligned to 4 bytes
    m_section_pointers[static_cast<uint32_t>(data_section_t::DUMMY_ALIGN)] =
        m_dummy_align;
    m_section_sizes[static_cast<uint32_t>(data_section_t::DUMMY_ALIGN)] = 0;
    m_section_types[static_cast<uint32_t>(data_section_t::DUMMY_ALIGN)] =
        bson_encode::type_t::BINARY;

    // Section pointers for wavfile is never set up
    // Section size for wavfile binary will be set up later
    m_section_pointers[static_cast<uint32_t>(data_section_t::WAV)] = nullptr;
    m_section_sizes[static_cast<uint32_t>(data_section_t::WAV)]    = 0;
    m_section_types[static_cast<uint32_t>(data_section_t::WAV)] =
        bson_encode::type_t::BINARY;

    m_section_index               = 0;

    m_bson_header_populated       = false;
    m_bson_buffer_bytes_populated = 0;
    m_bson_document_size          = 0;

    m_abort_requests              = false;
}

/**
 * @brief Compute the bson document size based on the data sections populated
 *
 * @return uint32_t bson document size
 */
uint32_t CommTask::compute_bson_document_size()
{
    // Clear the dummy align section but will be populated later
    // once the bson document size is computed
    m_section_sizes[static_cast<uint32_t>(data_section_t::DUMMY_ALIGN)] = 0;

    m_bson_document_size = bson_encode::get_header_size();
    for (uint32_t field_index = 0; field_index < NUM_DATA_SECTIONS;
         field_index++)
    {
        const uint32_t key_length = strlen(SECTION_NAMES[field_index]);
        uint32_t       field_size = 0;
        bool           skip_field_size_check = false;

        switch (m_section_types[field_index])
        {
            case bson_encode::type_t::INT32:
            {
                field_size = bson_encode::get_int32_field_size(key_length);
                break;
            }
            case bson_encode::type_t::INT64:
            {
                field_size = bson_encode::get_int64_field_size(key_length);
                break;
            }
            case bson_encode::type_t::DOUBLE:
            {
                field_size = bson_encode::get_double_field_size(key_length);
                break;
            }
            case bson_encode::type_t::STRING:
            {
                field_size = bson_encode::get_string_field_size(
                    key_length,
                    m_section_sizes[field_index] - 1);
                break;
            }
            case bson_encode::type_t::BINARY:
            {
                if (field_index == static_cast<uint32_t>(data_section_t::WAV))
                {
                    skip_field_size_check = true;
                }

                field_size = bson_encode::get_binary_field_size(
                    key_length,
                    m_section_sizes[field_index]);
                break;
            }
            case bson_encode::type_t::BOOLEAN:
            {
                field_size = bson_encode::get_boolean_field_size(key_length);
                break;
            }
            case bson_encode::type_t::UTC_DATETIME:
            {
                field_size = bson_encode::get_datetime_field_size(key_length);
                break;
            }
            default:
            {
                SYSTEM_ASSERT_TRUE(false);
            }
        }

        if (!skip_field_size_check)
        {
            SYSTEM_ASSERT_LTEQ(field_size, BSON_BUFFER_SIZE);
        }

        m_bson_field_sizes[field_index] = field_size;
        m_bson_document_size += field_size;
    }

    // Add end of document field
    m_bson_document_size += bson_encode::get_end_of_document_field_size();

    // Ensure the bson document is aligned to 4-byte boundary
    if (m_bson_document_size & DUMMY_ALIGN_MASK)
    {
        uint32_t pad_align =
            DUMMY_ALIGN_SIZE - (m_bson_document_size & DUMMY_ALIGN_MASK);
        m_section_sizes[static_cast<uint32_t>(data_section_t::DUMMY_ALIGN)] =
            pad_align;
        m_bson_field_sizes[static_cast<uint32_t>(
            data_section_t::DUMMY_ALIGN)] += pad_align;
        m_bson_document_size += pad_align;
    }

    return m_bson_document_size;
}

/**
 * @brief Prepare a data header for transfer
 *
 * @return the total size of the binary data
 */
uint32_t CommTask::prepare_data_header()
{
    SYSTEM_ASSERT_NOT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);
    CommRequestMsg *p_comm_request = &m_p_comm_msgs[m_request_id];

    tm              tm_struct;

    // Setup gprs status
    m_gsm_info.gprs_status  = w_hal_gsm_get_gprs_status();

    // Setup power status
    m_gsm_info.power_status = w_hal_gsm_get_power_status();

    // Setup SIM status
    m_gsm_info.sim_status   = w_hal_gsm_get_sim_status();

    // Setup signal quality
    w_hal_gsm_get_signal_quality(m_gsm_info.rssi,
                                 m_gsm_info.rxqual,
                                 m_gsm_info.rscp,
                                 m_gsm_info.ecno,
                                 m_gsm_info.rsrp,
                                 m_gsm_info.rsrq);

    // Setup for carrier date and time
    m_gsm_info.carrier_time_ms     = 1000 * w_hal_gsm_get_carrier_time();

    // Setup for PDP address
    const char **p_section_pointer = reinterpret_cast<const char **>(
        &m_section_pointers[static_cast<uint32_t>(
            data_section_t::GSM_PDP_ADDRESS)]);
    w_hal_gsm_get_pdp_address(*p_section_pointer,
                              m_section_sizes[static_cast<uint32_t>(
                                  data_section_t::GSM_PDP_ADDRESS)]);

    // Setup record time
    w_hal_rtc_time_st record_time;
    p_comm_request->get_time(record_time);
    m_comm_request_time_ms =
        static_cast<uint64_t>(record_time.time_seconds) * 1000 +
        record_time.time_milliseconds;

    // Setup transfer time
    w_hal_rtc_time_st transfer_time;
    w_hal_rtc_get_time(transfer_time);
    m_comm_request_transfer_time_ms =
        static_cast<uint64_t>(transfer_time.time_seconds) * 1000 +
        transfer_time.time_milliseconds;

    gmtime_r(&transfer_time.time_seconds, &tm_struct);

    // Set up file name
    int retval =
        snprintf(m_file_name,
                 FILE_NAME_MAX_LENGTH + 1,
                 FILE_FORMAT_STRING,
                 m_device_name,
                 TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
                 TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
                 tm_struct.tm_mday,
                 tm_struct.tm_hour,
                 tm_struct.tm_min,
                 tm_struct.tm_sec,
                 transfer_time.time_milliseconds);

    SYSTEM_ASSERT_GT(retval, 0);
    SYSTEM_ASSERT_LTEQ(static_cast<uint32_t>(retval), FILE_NAME_MAX_LENGTH);

    // Prepare wav header
    m_remaining_audio_buffers_to_write =
        p_comm_request->get_remaining_buffers() + 1;

    uint32_t wav_data_size = m_remaining_audio_buffers_to_write;
    wav_data_size <<= BUFFER_SIZE_LOG2;

    wav_file_set_data_size(m_wav_header, wav_data_size);

    static_assert(
        static_cast<uint32_t>(data_section_t::WAV) == NUM_DATA_SECTIONS - 1,
        "WAV DATA should be last section. We have special handling for it.");

    m_section_sizes[static_cast<uint32_t>(data_section_t::WAV)] =
        sizeof(m_wav_header) + wav_data_size;

    // Compute bson document size for bson header
    return compute_bson_document_size();
}

/**
 * @brief Populate the data footer for transfer
 */
void CommTask::populate_end_of_document_field()
{
    // Setup end of document
    bson_encode::error_t error =
        bson_encode::setup_end_of_document_field(m_bson_buffer,
                                                 BSON_BUFFER_SIZE);

    // If buffer is too small, then this is a problem that
    // cannot be recovered from
    SYSTEM_ASSERT_EQUAL(error, bson_encode::error_t::NO_ERROR);

    m_bson_buffer_bytes_populated =
        bson_encode::get_end_of_document_field_size();
}

/**
 * @brief Prepare a data buffer for transfer
 */
void CommTask::prepare_data_buffer()
{
    uint32_t             offset = 0;

    bson_encode::error_t error  = bson_encode::error_t::NO_ERROR;

    if (m_bson_header_populated == false)
    {
        // If buffer is too small, we will try again next time
        if (error == bson_encode::error_t::BUFFER_TOO_SMALL)
        {
            return;
        }
        else
        {
            SYSTEM_ASSERT_EQUAL(error, bson_encode::error_t::NO_ERROR);

            // Setup header
            bson_encode::setup_header(m_bson_buffer,
                                      BSON_BUFFER_SIZE,
                                      m_bson_document_size);

            m_bson_header_populated       = true;
            m_section_index               = 0;
            m_bson_buffer_bytes_populated = offset =
                bson_encode::get_header_size();
        }
    }

    uint32_t field_index;
    for (field_index = m_section_index; field_index < NUM_DATA_SECTIONS;
         field_index++)
    {
        uint32_t key_length = strlen(SECTION_NAMES[field_index]);

// The data was initially cast to a uint8_t pointer, so we need to
// ignore the warning about casting to a pointer with a different alignment
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
        switch (m_section_types[field_index])
        {
            case bson_encode::type_t::INT32:
            {
                error = bson_encode::setup_int32_field(
                    &m_bson_buffer[offset],
                    BSON_BUFFER_SIZE - offset,
                    SECTION_NAMES[field_index],
                    key_length,
                    *reinterpret_cast<const int32_t *>(
                        m_section_pointers[field_index]));
                break;
            }
            case bson_encode::type_t::INT64:
            {
                error = bson_encode::setup_int64_field(
                    &m_bson_buffer[offset],
                    BSON_BUFFER_SIZE - offset,
                    SECTION_NAMES[field_index],
                    key_length,
                    *reinterpret_cast<const int64_t *>(
                        m_section_pointers[field_index]));
                break;
            }
            case bson_encode::type_t::DOUBLE:
            {
                error = bson_encode::setup_double_field(
                    &m_bson_buffer[offset],
                    BSON_BUFFER_SIZE - offset,
                    SECTION_NAMES[field_index],
                    key_length,
                    *reinterpret_cast<const double *>(
                        m_section_pointers[field_index]));
                break;
            }
            case bson_encode::type_t::STRING:
            {
                error = bson_encode::setup_string_field(
                    &m_bson_buffer[offset],
                    BSON_BUFFER_SIZE - offset,
                    SECTION_NAMES[field_index],
                    key_length,
                    reinterpret_cast<const char *>(
                        m_section_pointers[field_index]),
                    m_section_sizes[field_index] - 1);
                break;
            }
            case bson_encode::type_t::BINARY:
            {
                if (field_index == static_cast<uint32_t>(data_section_t::WAV))
                {
                    // Set up the field header and the wav header together

                    uint32_t field_header_size =
                        bson_encode::get_binary_field_header_size(key_length);

                    if ((field_header_size + sizeof(m_wav_header)) <=
                        (BSON_BUFFER_SIZE - offset))
                    {
                        // set up only the header
                        error = bson_encode::setup_binary_field_header(
                            &m_bson_buffer[offset],
                            BSON_BUFFER_SIZE - offset,
                            SECTION_NAMES[field_index],
                            key_length,
                            m_section_sizes[field_index],
                            bson_encode::binary_subtype_t::GENERIC);

                        SYSTEM_ASSERT_EQUAL(error,
                                            bson_encode::error_t::NO_ERROR);

                        offset += field_header_size;

                        // Special handling for wav data
                        memcpy(&m_bson_buffer[offset],
                               &m_wav_header,
                               sizeof(m_wav_header));

                        offset += sizeof(m_wav_header);

                        // We will upload the audio sample data directly
                        // from the audio buffer.
                        // Since the section size includes the size of the
                        // audio data, we need to subtract it from the offset
                        offset -= m_bson_field_sizes[field_index];
                    }
                    else
                    {
                        // It would be a problem if we can't fit both the bson
                        // header and wav header in the bson buffer
                        SYSTEM_ASSERT_NOT_EQUAL(offset, 0);

                        error = bson_encode::error_t::BUFFER_TOO_SMALL;
                    }
                }
                else
                {
                    // Set up the entire field in the bson buffer
                    error = bson_encode::setup_binary_field(
                        &m_bson_buffer[offset],
                        BSON_BUFFER_SIZE - offset,
                        SECTION_NAMES[field_index],
                        key_length,
                        m_section_pointers[field_index],
                        m_section_sizes[field_index],
                        bson_encode::binary_subtype_t::GENERIC);
                }

                break;
            }
            case bson_encode::type_t::BOOLEAN:
            {
                error = bson_encode::setup_boolean_field(
                    &m_bson_buffer[offset],
                    BSON_BUFFER_SIZE - offset,
                    SECTION_NAMES[field_index],
                    key_length,
                    *reinterpret_cast<const bool *>(
                        m_section_pointers[field_index]));
                break;
            }
            case bson_encode::type_t::UTC_DATETIME:
            {
                error = bson_encode::setup_datetime_field(
                    &m_bson_buffer[offset],
                    BSON_BUFFER_SIZE - offset,
                    SECTION_NAMES[field_index],
                    key_length,
                    *reinterpret_cast<const uint64_t *>(
                        m_section_pointers[field_index]));
                break;
            }
            default:
            {
                SYSTEM_ASSERT_TRUE(false);
            }
        }
// Restore the warning about casting to a pointer with a different
// alignment
#pragma GCC diagnostic pop

        if (error == bson_encode::error_t::BUFFER_TOO_SMALL)
        {
            break;
        }
        SYSTEM_ASSERT_EQUAL(error, bson_encode::error_t::NO_ERROR);

        offset += m_bson_field_sizes[field_index];
    }

    m_section_index               = field_index;

    m_bson_buffer_bytes_populated = offset;
}

/**
 * @brief
 * Handle high priority queue requests
 *
 * @return bool true if request was observed, false otherwise
 */
bool CommTask::handle_hp_comm_requests()
{
    // Check high priority queue for new requests
    comm_hp_request_id_t hp_request_id;
    if (m_p_comm_hp_request_queue->pop(hp_request_id))
    {
        SYSTEM_ASSERT_NOT_EQUAL(hp_request_id, INVALID_COMM_HP_MSG_ID);
        CommHpRequestMsg *p_comm_hp_request = &m_p_comm_hp_msgs[hp_request_id];

        switch (p_comm_hp_request->get_status())
        {
            case MsgStatus::BUFFER_SLOWDOWN:
            case MsgStatus::COMM_STATUS_QUERY:
            {
                // An open post request can take more buffers in
                if ((m_handle != INVALID_GSM_HANDLE) ||
                    (w_hal_gsm_check_can_open_post_request() ==
                     wHalErrorCode::NO_ERROR))
                {
                    p_comm_hp_request->set_status(MsgStatus::COMM_OK);

                    if (m_abort_requests)
                    {
                        m_abort_requests = false;
                    }
                }
                else
                {
                    // Don't repeat aborting requests if already in abort mode
                    if (!m_abort_requests)
                    {
                        // Return the buffer back to Audio Task
                        if (m_request_id != INVALID_COMM_MSG_ID)
                        {
                            CommRequestMsg *p_comm_request =
                                &m_p_comm_msgs[m_request_id];

                            p_comm_request->set_status(MsgStatus::ABORT);
                            m_p_comm_response_queue->push(m_request_id);
                            m_request_id = INVALID_COMM_MSG_ID;
                        }

                        // Do the same with the buffers in the queue
                        while (true)
                        {
                            comm_request_id_t request_id;
                            if (m_p_comm_request_queue->pop(request_id) ==
                                false)
                            {
                                // No more requests to process
                                break;
                            }

                            CommRequestMsg *p_comm_request =
                                &m_p_comm_msgs[request_id];

                            // Abort the request and send it back
                            p_comm_request->set_status(MsgStatus::ABORT);
                            m_p_comm_response_queue->push(request_id);
                        }

                        // Set state back to waiting for request
                        m_state          = State::WAIT_FOR_COMM_REQUEST;

                        m_abort_requests = true;
                    }

                    // After clearing the queue, respond to the request that
                    // CommTask has been stalled.
                    p_comm_hp_request->set_status(MsgStatus::COMM_SUSPENDED);
                }

                break;
            }
            default:
            {
                break;
            }
        }

        // Send the request back to Audio Task
        m_p_comm_hp_response_queue->push(hp_request_id);

        return true;
    }

    return false;
}

/**
 * @brief
 * Main routine for Comm Task
 *
 * @return TaskErrorCode NoError
 */
TaskErrorCode CommTask::run()
{
    wHalErrorCode error = w_hal_gsm_handler();

    // Handle high priority requests first
    handle_hp_comm_requests();

    const wHalErrorCode valid_errors[] = {wHalErrorCode::NO_ERROR,
                                          wHalErrorCode::BUSY};
    SYSTEM_ASSERT_IN_SET(error,
                         valid_errors,
                         sizeof(valid_errors) / sizeof(wHalErrorCode));

    switch (m_state)
    {
        case State::WAIT_FOR_COMM_REQUEST:
        {
            if (!m_abort_requests && (m_handle == INVALID_GSM_HANDLE))
            {
                if (w_hal_gsm_check_can_open_post_request() ==
                    wHalErrorCode::GSM_TRANSFER_NO_HANDLE_AVAILABLE)
                {
                    // If there is no handle available, then CommTask is not
                    // ready to take requests
                    break;
                }
            }

            SYSTEM_ASSERT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);

            m_p_comm_request_queue->pop(m_request_id);

            if (m_request_id == INVALID_COMM_MSG_ID)
            {
                // Nothing new to process
                break;
            }

            if (m_abort_requests)
            {
                CommRequestMsg *p_comm_request = &m_p_comm_msgs[m_request_id];

                // Abort the request and send it back
                p_comm_request->set_status(MsgStatus::ABORT);
                m_p_comm_response_queue->push(m_request_id);
                m_request_id = INVALID_COMM_MSG_ID;
                break;
            }

            // Check if post request is open
            if (m_handle != INVALID_GSM_HANDLE)
            {
                // If more data is available, then continue with preparing data
                // buffer with next data
                if (m_section_index < NUM_DATA_SECTIONS)
                {
                    m_state = State::PREPARE_DATA_BUFFER;
                }
                else
                {
                    SYSTEM_ASSERT_GT(m_remaining_audio_buffers_to_write, 0);
                    m_state = State::TRANSFER_WAV_DATA;
                }

                break;
            }

            m_state = State::OPEN_POST_REQUEST;
        }
        // FALL-THROUGH
        case State::OPEN_POST_REQUEST:
        {
            // Check if post request is open (if not, then open)
            SYSTEM_ASSERT_EQUAL(m_handle, INVALID_GSM_HANDLE);

            uint32_t total_size = prepare_data_header();

            error               = w_hal_gsm_open_post_request(m_file_name,
                                                m_handle,
                                                static_cast<int>(total_size));

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);

            m_bson_header_populated = false;
            m_state                 = State::PREPARE_DATA_BUFFER;
        }
        // FALL-THROUGH
        case State::PREPARE_DATA_BUFFER:
        {
            // Prepare data buffer
            prepare_data_buffer();

            m_state = State::TRANSFER_DATA_BUFFER;
        }
        // FALL-THROUGH
        case State::TRANSFER_DATA_BUFFER:
        {
            // Write data binary header out
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error =
                w_hal_gsm_upload(reinterpret_cast<uint8_t *>(&m_bson_buffer),
                                 m_bson_buffer_bytes_populated,
                                 m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }
            else
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            }

            m_state = State::WAIT_FOR_TRANSFER_DATA_BUFFER_RESPONSE;
        }
        // FALL-THROUGH
        case State::WAIT_FOR_TRANSFER_DATA_BUFFER_RESPONSE:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            if (w_hal_gsm_check_active_upload(m_handle))
            {
                break;
            }

            // If more data is available, then continue with preparing data
            // buffer with next data
            if (m_section_index < NUM_DATA_SECTIONS)
            {
                m_state = State::PREPARE_DATA_BUFFER;
                break;
            }
            else if (m_remaining_audio_buffers_to_write == 0)
            {
                // This last transfer was for the end of the file, so close
                // the post request
                m_state = State::CLOSE_POST_REQUEST;
                break;
            }
            else
            {
                m_state = State::TRANSFER_WAV_DATA;
            }
        }
        // FALL-THROUGH
        case State::TRANSFER_WAV_DATA:
        {
            // Transfer data. If response status comes back as BUSY,
            // then save request and come back later. If response is
            // NO_ERROR, then break out and come back
            SYSTEM_ASSERT_EQUAL(m_section_index, NUM_DATA_SECTIONS);

            SYSTEM_ASSERT_NOT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);
            CommRequestMsg *p_comm_request    = &m_p_comm_msgs[m_request_id];

            buffer_id_t     current_buffer_id = p_comm_request->get_buffer_id();
            SYSTEM_ASSERT_NOT_EQUAL(current_buffer_id, INVALID_BUFFER_ID);

            uint8_t *p_buffer = get_buffer_address(current_buffer_id);

            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error = w_hal_gsm_upload(p_buffer, BUFFER_SIZE, m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }
            else
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            }

            m_state = State::WAITING_FOR_TRANSFER_WAV_DATA_RESPONSE;
        }
        // FALL-THROUGH
        case State::WAITING_FOR_TRANSFER_WAV_DATA_RESPONSE:
        {
            // Check if current upload is done. If it is,
            // then send the response.
            SYSTEM_ASSERT_EQUAL(m_section_index, NUM_DATA_SECTIONS);

            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            if (w_hal_gsm_check_active_upload(m_handle))
            {
                break;
            }

            SYSTEM_ASSERT_NOT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);
            CommRequestMsg *p_comm_request = &m_p_comm_msgs[m_request_id];

            p_comm_request->set_status(MsgStatus::GOOD);
            m_p_comm_response_queue->push(m_request_id);
            m_request_id = INVALID_COMM_MSG_ID;

            // If this is the last in series of transfers for one
            // request, then proceed to close post request
            if (--m_remaining_audio_buffers_to_write == 0)
            {
                m_state = State::PREPARE_END_OF_DATA;
            }
            else
            {
                m_state = State::WAIT_FOR_COMM_REQUEST;
                break;
            }
        }
        // FALL-THROUGH
        case State::PREPARE_END_OF_DATA:
        {
            populate_end_of_document_field();

            m_state = State::TRANSFER_DATA_BUFFER;
            break;
        }
        // FALL-THROUGH
        case State::CLOSE_POST_REQUEST:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error = w_hal_gsm_close_post_request(m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            // No longer need to worry about handle
            m_handle = INVALID_GSM_HANDLE;
            m_state  = State::WAIT_FOR_COMM_REQUEST;

            break;
        }
        default:
            break;
    }

    return TaskErrorCode::NoError;
}

#endif // __CORE__ == COMM_CORE
