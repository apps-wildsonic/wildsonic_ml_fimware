#ifndef _COMM_TASK_HPP
#define _COMM_TASK_HPP

#include "FifoQueue.hpp"
#include "Messages.hpp"
#include "Task.hpp"
#include "WAVFile.hpp"
#include "binpack.hpp"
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
    static const uint32_t TIME_STRING_MAX_LENGTH        = 19;

    /**
     * @brief Data sections that will be part of binary to send
     */
    enum class data_section_t : uint8_t
    {
        DEVICE_NAME,
        TIME,
        WAV,
        NUM_DATA_SECTIONS
    };

    static const uint32_t NUM_DATA_SECTIONS =
        static_cast<uint32_t>(data_section_t::NUM_DATA_SECTIONS);

    static const uint32_t SECTION_NAMES_SIZE = 64; // Size of all
                                                   // section name strings

    static const char     DEVICE_NAME_FORMAT_STRING[]; // Device name string
    static const char     FILE_FORMAT_STRING[]; // File name format string
    static const char     TIME_FORMAT_STRING[]; // Time format string

    static const char *SECTION_NAMES[NUM_DATA_SECTIONS]; // Name of each section

    /**
     * @brief State of execution in Comm Task
     */
    enum class State : uint8_t
    {
        WAIT_FOR_COMM_REQUEST,                      // Initial State -
                                                    // waiting for request
        OPEN_POST_REQUEST,                          // Open Post request
                                                    // if not already open
        TRANSFER_DATA_HEADER,                       // Transfer binary
                                                    // data file header
        WAITING_FOR_TRANSFER_DATA_HEADER_RESPONSE,  // Wait for wav header
                                                    // upload response
        TRANSFER_DATA_SECTION,                      // Transfer section data
        WAITING_FOR_TRANSFER_DATA_SECTION_RESPONSE, // Wait for section data
                                                    // transfer response
        TRANSFER_WAV_HEADER,                        // Transfer wav file header
        WAITING_FOR_TRANSFER_WAV_HEADER_RESPONSE,   // Wait for wav header
                                                    // upload response
        TRANSFER_WAV_DATA,                          // Make upload to HAL
        WAITING_FOR_TRANSFER_WAV_DATA_RESPONSE,     // Wait for upload response
        CLOSE_POST_REQUEST,                         // Close post request if
                                                    // last buffer in
                                                    // request series
    };

    // Prepare data header for transfer
    uint32_t           prepare_data_header();

    State              m_state;      // State of execution in Comm Task
    wGsmTransferHandle m_handle;     // Transfer handle
    comm_request_id_t  m_request_id; // Request tracker

    binpack::total_header_t<NUM_DATA_SECTIONS, SECTION_NAMES_SIZE>
                 m_binary_header;              // Header for binary file to send
    wav_header_t m_wav_header;                 // Header for WAV file
    uint16_t     m_remaining_buffers_to_write; // Remaining audio buffers
                                               // to transfer
    uint32_t     m_section_index;              // Indicates current section
                                               // that is being transferred

    uint8_t *    m_section_pointers[NUM_DATA_SECTIONS]; // Section data pointers
    uint32_t     m_section_sizes[NUM_DATA_SECTIONS];    // Sizes of each
                                                        // data section

    char m_device_name[DEVICE_NAME_STRING_MAX_LENGTH + 1]; // Device name string
    char m_time_string[TIME_STRING_MAX_LENGTH + 1];        // Time string
    char m_file_name[FILE_NAME_MAX_LENGTH + 1];            // File name string

    CommRequestMsg *m_p_comm_msgs;           // Array of comm request messages
    CommFifoQueue * m_p_comm_request_queue;  // request queue from audio task
    CommFifoQueue * m_p_comm_response_queue; // response queue to audio task
};

#endif // _COMM_TASK_HPP