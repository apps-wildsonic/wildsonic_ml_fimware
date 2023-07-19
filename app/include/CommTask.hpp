#ifndef _COMM_TASK_HPP
#define _COMM_TASK_HPP

#include "FifoQueue.hpp"
#include "Messages.hpp"
#include "Task.hpp"
#include "WAVFile.hpp"
#include "bson_encode.hpp"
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
    // Max length of data section names
    static const uint32_t DEVICE_NAME_STRING_MAX_LENGTH = 19;
    static const uint32_t FILE_NAME_MAX_LENGTH          = 39;

    /**
     * @brief Data sections that will be part of binary to send
     */
    enum class data_section_t : uint8_t
    {
        DEVICE_NAME,
        RECORD_TIME,
        TRANSFER_TIME,
        DEVICE_ID,
        DEVICE_UNIQUE_ID,
        GSM_MODEM_NAME,
        GSM_FIRMWARE_VERSION,
        GSM_IMEI_NUMBER,
        GSM_IMSI,
        GSM_ICCID,
        GSM_OPERATOR_NAME,
        GSM_GPRS_ATTACH,
        GSM_POWER_STATUS,
        GSM_SIM_STATUS,
        GSM_RSSI,
        GSM_RXQUAL,
        GSM_RSCP,
        GSM_ECNO,
        GSM_RSRP,
        GSM_RSRQ,
        GSM_BOOT_TIME,
        GSM_CARRIER_TIME,
        GSM_PDP_ADDRESS,
        GSM_LOCATION_AREA_CODE,
        GSM_CELL_ID,
        PHONE_NUMBER,
        STORAGE_TOTAL_BYTES_WRITTEN,
        STORAGE_TOTAL_CAPACITY,
        BATTERY_VOLTAGE,
        BATTERY_CURRENT,
        BATTERY_REMAINING_CAPACITY,
        BATTERY_FULL_CHARGE_CAPACITY,
        BATTERY_AVERAGE_CURRENT,
        BATTERY_TIME_TO_EMPTY,
        BATTERY_AVERAGE_POWER,
        BATTERY_TEMPERATURE,
        DUMMY_ALIGN,
        WAV,
        NUM_DATA_SECTIONS
    };

    static const uint32_t NUM_DATA_SECTIONS =
        static_cast<uint32_t>(data_section_t::NUM_DATA_SECTIONS);

    static const uint32_t SECTION_NAMES_SIZE = 64; // Size of all
                                                   // section name strings

    static const uint32_t BSON_BUFFER_SIZE   = 128;

    static const uint32_t DUMMY_ALIGN_SIZE   = 4; // Size of dummy alignment
    static const uint32_t DUMMY_ALIGN_MASK =
        DUMMY_ALIGN_SIZE - 1; // Mask to align
                              // to 4 byte boundary

    static const char  DEVICE_NAME_FORMAT_STRING[]; // Device name string
    static const char  FILE_FORMAT_STRING[];        // File name format string

    static const char *SECTION_NAMES[NUM_DATA_SECTIONS]; // Name of each section

    static const uint8_t DEVICE_ID_SIZE        = 16; // Size of the device id
    static const uint8_t DEVICE_UNIQUE_ID_SIZE = 30; // size of the
                                                     // device unique id

    /**
     * @brief State of execution in Comm Task
     */
    enum class State : uint8_t
    {
        WAIT_FOR_COMM_REQUEST,                  // Initial State -
                                                // waiting for request
        OPEN_POST_REQUEST,                      // Open Post request
                                                // if not already open
        PREPARE_DATA_BUFFER,                    // Populate local data buffer
                                                // with items to transfer
                                                // (except WAV file data)
        TRANSFER_DATA_BUFFER,                   // Make upload to HAL
        WAIT_FOR_TRANSFER_DATA_BUFFER_RESPONSE, // Wait for data buffer
                                                // transfer response
        TRANSFER_WAV_DATA,                      // Make upload to HAL
        WAITING_FOR_TRANSFER_WAV_DATA_RESPONSE, // Wait for upload response
        PREPARE_END_OF_DATA,                    // Populate local data buffer
                                                // with end of data
                                                // information
        CLOSE_POST_REQUEST,                     // Close post request if
                                                // last buffer in
                                                // request series
    };

    /**
     * @brief Structure for all GSM information
     *
     */
    struct gsm_info_st
    {
        uint8_t  gprs_status;  // Variable to get GPRS status
        uint8_t  sim_status;   // Variable to get SIM status
        uint32_t power_status; // Variable to get GSM power status

        // Variables to get GSM signal quality
        int32_t  rssi;
        int32_t  rxqual;
        int32_t  rscp;
        int32_t  ecno;
        int32_t  rsrp;
        int32_t  rsrq;
        // Variables to get date and time
        time_t   boot_time_ms;
        time_t   carrier_time_ms;
    };

    // Handle high priority queue requests
    bool               handle_hp_comm_requests();

    // Compute the bson document size based on the data sections
    uint32_t           compute_bson_document_size();

    // Populate the data footer for transfer
    void               populate_end_of_document_field();

    // Prepare data header for transfer
    uint32_t           prepare_data_header();

    // Prepare a data buffer for transfer
    void               prepare_data_buffer();

    State              m_state;      // State of execution
                                     // in Comm Task
    wGsmTransferHandle m_handle;     // Transfer handle
    comm_request_id_t  m_request_id; // Request tracker

    uint64_t           m_comm_request_time_ms;          // Time of comm request
    uint64_t           m_comm_request_transfer_time_ms; // Time of comm request
                                                        // transfer
    wav_header_t       m_wav_header;                    // Header for WAV file
    uint16_t    m_remaining_audio_buffers_to_write; // Remaining audio buffers
                                                    // to transfer
    gsm_info_st m_gsm_info;                         // Contains all GSM
                                                    // status info
    uint32_t    m_section_index;                    // Indicates current
                                                    // section that is
                                                    // being transferred

    const uint8_t *     m_section_pointers[NUM_DATA_SECTIONS]; // Section data
                                                               // pointers
    uint32_t            m_section_sizes[NUM_DATA_SECTIONS];    // Sizes of each
                                                               // data section
    uint32_t            m_bson_field_sizes[NUM_DATA_SECTIONS]; // Sizes of each
                                                               // bson field
    bson_encode::type_t m_section_types[NUM_DATA_SECTIONS];    // Types of each
                                                               // data section

    uint8_t             m_bson_buffer[BSON_BUFFER_SIZE]; // BSON buffer
    bool                m_bson_header_populated;         // Indicates if BSON
                                                         // header has been
                                                         // populated yet
    uint32_t            m_bson_buffer_bytes_populated;   // Indicates how many
                                                         // bytes have been
                                                         // populated in BSON
                                                         // buffer
    uint32_t            m_bson_document_size;            // Size of BSON
                                                         // document to send

    bool                m_abort_requests; // Flag to abort
                                          // requests

    char                m_device_id[DEVICE_ID_SIZE]; // Device ID
    char m_device_unique_id[DEVICE_UNIQUE_ID_SIZE];  // Device unique serial
                                                     // number

    char m_device_name[DEVICE_NAME_STRING_MAX_LENGTH + 1]; // Device name string
    char m_file_name[FILE_NAME_MAX_LENGTH + 1];            // File name string

    uint8_t           m_dummy_align[DUMMY_ALIGN_SIZE]; // Dummy alignment
                                                       // to 4 byte boundary

    CommRequestMsg *  m_p_comm_msgs;    // Array of comm
                                        // request messages
    CommHpRequestMsg *m_p_comm_hp_msgs; // Array of comm hp
                                        // request messages

    CommFifoQueue *   m_p_comm_request_queue;     // request queue from
                                                  // audio task
    CommFifoQueue *   m_p_comm_response_queue;    // response queue to
                                                  // audio task
    CommHpFifoQueue * m_p_comm_hp_request_queue;  // request queue from
                                                  // audio task
    CommHpFifoQueue * m_p_comm_hp_response_queue; // response queue to
                                                  // audio task
};

#endif // _COMM_TASK_HPP