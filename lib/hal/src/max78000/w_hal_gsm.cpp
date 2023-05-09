#if __CORE__ == COMM_CORE

#include "w_hal_gsm.hpp"
#include "w_hal_error_code.hpp"
#include "w_hal_gsm_internal.hpp"
#include "w_hal_rtc.hpp"
#include "w_hal_system.hpp"
#include "w_hal_uart.hpp"

#include "assert.hpp"
#include "constants.hpp"
#include "trace.hpp"

#include "re.h"

#include <algorithm>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const uint32_t INITIAL_BAUD_RATE   = 115200;  // Baud rate to the
                                                     // ublox module
static const uint32_t SARA_MAX_BAUD_RATE  = 921600;  // Baud rate to use only
                                                     // for SARA ublox module
static const uint32_t BAUD_RATE           = 3000000; // Baud rate to the
                                                     // ublox module
static const uint32_t BAUD_MARGIN_FACTOR  = 18;      // Factor specifying
                                                     // how much margin is
                                                     // needed to keep up
                                                     // with rate of data
                                                     // that needs to be
                                                     // transferred.
static const uint32_t BAUD_MARGIN_DIVISOR = 5;       // Divisor specifying
                                                     // how much margin is
                                                     // needed to keep up
                                                     // with rate of data
                                                     // that needs to be
                                                     // transferred.
static const uint32_t MAX_FILENAME_LENGTH =
    64; // Self-imposed restriction for space saving. Ublox allows 248.
static const uint32_t BUFF_SIZE = 256; // Max internal TX and RX buffer size
static const uint32_t IDENTIFIER_LENGTH = 30; // max length for all
                                              // types of identifiers
static const uint32_t MIN_IMEI_LENGTH =
    15; // IMEI number length is either 15 or 16 characters
static const uint32_t MAX_IMEI_LENGTH =
    16; // IMEI number length is either 15 or 16 characters
static const uint32_t LAC_LENGTH =
    4; // Buffer size for location area code string
static const uint32_t CI_LENGTH = 8; // Buffer size for Cell ID code string

static const char     COMMAND_PREFIX[]  = "AT"; // Command prefix for all
                                           // commands sent to the ublox module

static const char     SET_CHARACTER     = '=';  // Used for Set Command Type
static const char     READ_CHARACTER    = '?';  // Used for Read Command Type
static const char     TEST_CHARACTERS[] = "=?"; // Used for Test Command Type

static const char     IGNORE_CHARACTER  = 255; // Sometimes this comes on
                                               // the UART possibly due to
                                               // pull-up
static const char     S3_CHARACTER = '\r'; // Command line termination character
static const char     S4_CHARACTER = '\n'; // Search character to
                                           // look up till in response
static const uint32_t S3_S4_LENGTH = 2;    // Includes S3 and S4 characters
static const char     DOWNLOAD_RESPONSE_CHARACTER = '>'; // On UDWNFILE command,
                                                         // this character will
                                                         // show when ublox is
                                                         // ready to receive
                                                         // data
static const uint32_t NUM_RESPONSE_TERMINATORS    = 2;   // Max number of
                                                         // possible terminators
                                                         // for end of response

static const char     NULL_TERMINATOR             = '\0'; // Null character

static const char     OK_RESPONSE_MATCH[] =
    "OK[\r\n]+"; // Expected successful response

static const char ERROR_RESPONSE_MATCH[] =
    "[Ee][Rr][Rr][Oo][Rr][\r\n]+"; // Expected failure response

const uint32_t MAX_GSM_HANDLES     = 3; // Max number of handles for open
                                        // http requests

const uint32_t MAX_HANDLE_TRACKERS = MAX_GSM_HANDLES;
const uint32_t INVALID_HANDLE_TRACKER_INDEX = MAX_HANDLE_TRACKERS;

const uint32_t UDWNFILE_MAX_TRANSFER =
    std::min(AUDIO_DATA_BYTE_RATE,
             128ul * 1024); // Either every 1
                            // second or 128K.
                            // This allows for
                            // opportunity to
                            // do housekeeping
                            // between transfers

// Baud rate values to try and see if modem responds. Prioritize
// the baud rates that this firmware configures first.
static const int init_bauds_rates_to_try[] = {INITIAL_BAUD_RATE,
                                              BAUD_RATE,
                                              SARA_MAX_BAUD_RATE,
                                              INITIAL_BAUD_RATE,
                                              BAUD_RATE,
                                              SARA_MAX_BAUD_RATE,
                                              1200,
                                              2400,
                                              4800,
                                              9600,
                                              19200,
                                              38400,
                                              57600,
                                              115200,
                                              230400,
                                              460800,
                                              921600,
                                              3000000,
                                              3250000,
                                              6000000,
                                              6500000};

// Number of baud rates to try and see if modem responds
static const int NUM_INIT_BAUD_RATES_TO_TRY =
    sizeof(init_bauds_rates_to_try) / sizeof(init_bauds_rates_to_try[0]);

/**
 * @brief activation error code enum
 * Not all error codes are enumerated here.
 * See ublox commands manual for definitions.
 */
enum activation_error_code_t : uint32_t
{
    ACTIVATION_ERROR_CODE_NONE     = 0,                         // No error
    ACTIVATION_ERROR_CODE_NON_ZERO = static_cast<uint32_t>(-2), // Placeholder
                                                                // value used
                                                                // to mean
                                                                // error is set
                                                                // but this is
                                                                // not defined
                                                                // by ublox
    ACTIVATION_ERROR_CODE_INVALID  = static_cast<uint32_t>(-1), // Undefined
                                                                // or not set
};

/**
 * @brief Result code formatting on response
 * See ublox commands manual for definitions.
 */
enum class at_result_code_format_t : uint8_t
{
    DISABLED,      // Just look for "ERROR"
    NUMERIC_ERROR, // Numeric error code returned
    VERBOSE_ERROR  // Verbose error code returned
};

/**
 * @brief Power saving mode of ublox module
 * See ublox commands manual for definitions.
 */
enum class power_saving_mode_t : uint8_t
{
    DISABLED,
    ENABLED,
    RTS_ENABLED,
    DTR_ENABLED_1,
    DTR_ENABLED_2
};

/**
 * @brief Facility lock status of ublox module
 * See ublox commands manual for definitions.
 */
enum class facility_lock_status_t : uint8_t
{
    NOT_ACTIVE,
    ACTIVE
};

/**
 * @brief Operator mode for +COPS response.
 * See ublox commands manual for definitions.
 */
enum class operator_mode_t : uint8_t
{
    AUTOMATIC,
    MANUAL,
    DEREGISTER,
    SET_FORMAT,
    MANUAL_AUTOMATIC,
    EXT_NETWORK_SEARCH,
    EXT_NETWORK_SEARCH_WO_TAGS,
    NETWORK_TIMING_ADVANCE_SEARCH,
};

/**
 * @brief Operator name format on +COPS response.
 * See ublox commands manual for definitions.
 */
enum class operator_format_t : uint8_t
{
    LONG_ALPHANUMERIC,
    SHORT_FORMAT_ALPHANUMERIC,
    NUMERIC,
};

/**
 * @brief Indicates the state of GPRS attachment.
 * See ublox commands manual for definitions.
 */
enum class gprs_attachment_t : uint8_t
{
    DETACHED, // Detached
    ATTACHED, // Attached (default)
};

/**
 * @brief Registration status on +CREG URC.
 * See ublox commands manual for definitions.
 */
enum class registration_status_t : uint8_t
{
    NOT_REGISTERED,
    REGISTERED,
    SEARCHING,
    DENIED,
    UNKNOWN,
    ROAMING,
    SMS_ONLY,
    ROAMING_SMS_ONLY,
    ATTACHED_EMERGENCY,
    CSFB_NOT_PREFERRED,
    ROAMING_CSFB_NOT_PREFERRED,
};

/**
 * @brief Registration configuration on +CREG URC.
 * See ublox commands manual for definitions.
 */
enum class registration_urc_config_t : uint8_t
{
    DISABLED,
    NETWORK_ENABLED,
    NETWORK_AND_LOCATION_ENABLED,
    NETWORK_AND_REJECT_CAUSE_ENABLED,
};

/**
 * @brief Command types with different operating behavior
 */
enum class at_command_type_t : uint8_t
{
    ACTION, // Forces the ublox module to print information text or execute a
            // specific action for the command
    SET,    // Configures the preferred settings for the specified command
    SET_NO_EQUAL, // Configures the preferred settings for the specified
                  // command. There is no equal sign in this command
    READ,         // Provides the current setting of the command parameters
    TEST, // Provides the list of the values allowed by each parameter of the
          // command.
    URC,  // Unsolicited Result Code
    IRC   // Intermediate Result Code
};

enum class command_state_t : uint8_t
{
    NOT_ACTIVE,           // No active command
    SEND_COMMAND,         // Send command to ublox
    WAITING_FOR_RESPONSE, // Wait for command response from ublox
};

/**
 * @brief Operator enum.
 * This is not defined by ublox
 */
enum class operator_t : uint16_t
{
    FIRST,
    US_TMOBILE = FIRST,
    US_ATT,
    INDIA_AIRTEL,
    INDIA_BSNL,
    INDIA_IDEA,
    INDIA_JIO,
    INDIA_VODAFONE,
    NUM_OPERATORS,
};

/**
 * @brief Operator name regex patterns for each operator
 */
const char *OPERATOR_NAME_RE_PATTERNS[static_cast<uint16_t>(
    operator_t::NUM_OPERATORS)] = {
    "[Tt]-?[Mm][Oo][Bb][Ii][Ll][Ee]",
    "[Aa][Tt]&?[Tt]",
    "[Aa][Ii][Rr][Tt][Ee][Ll]",
    "[Bb][Ss][Nn][Ll]",
    "[Ii][Dd][Ee][Aa]",
    "[Jj][Ii][Oo]",
    "[Vv][Oo][Dd][Aa][Ff][Oo][Nn][Ee]",
};

/**
 * @brief APN for each operator
 */
const char *OPERATOR_APNS[static_cast<uint16_t>(operator_t::NUM_OPERATORS)] = {
    "fast.t-mobile.com",
    "NXTGENPHONE",
    "airtelgprs.com",
    "bsnlnet",
    "imis",
    "jionet",
    "portalnmms",
};

/**
 * @brief Tracker for current command
 */
struct command_tracker_st
{
    command_state_t command_state;
    at_result_code_format_t
         result_code_format; // Result code format on response
    char response_terminator[NUM_RESPONSE_TERMINATORS]; // Response terminating
                                                        // character
    bool received_response;                 // indicates if proper response
                                            // received for command
    wHalErrorCode response_error;           // response code for when response
                                            // received
    uint32_t      command_buffer_length;    // Number of bytes populated
                                            // in command buffer
    uint32_t      response_processed_index; // Indicates number of bytes in
                                            // response buffer that has been
                                            // processed
    uint32_t      response_scan_index;      // Next byte in response buffer to
                                            // scan for S3/S4 or NULL
};

/**
 * @brief Structure for holding response of +CESQ command
 */
union signal_quality_t
{
    uint8_t fields[6];
    struct
    {
        uint8_t rxlev; // Received Signal Strength Indicator index
        uint8_t ber;   // Bit error rate
        uint8_t rscp;  // Received Signal Code Power
        uint8_t ecn0;  // Ratio of received energy per network personalization
                       // chip to the total received power spectral density
        uint8_t rsrq;  // Reference Signal Received Quality
        uint8_t rsrp;  // Current Reference Signal Received Power
    };
};

/**
 * @brief Structure for holding response of +CREG command
 */
struct ublox_network_st
{
    registration_urc_config_t registration_urc_config; // Network registration
                                                       // urc configuration
    registration_status_t     registration_status;     // Network registration
                                                       // status
    char     location_area_code[LAC_LENGTH];           // Two bytes location
                                                       // area code or
                                                       // tracking area
                                                       // code
                                                       // (if <AcTStatus>=7)
                                                       // in hexadecimal format
    char     cell_id[CI_LENGTH];                       // From 2 to 4 bytes
                                                       // cell ID in hexadecimal
                                                       // format. The value FFFF
                                                       // means that the current
                                                       // value is invalid
    uint32_t radio_access_tech_status;                 // Indicates the radio
                                                       // access technology
};

struct ublox_command_info_st;
using ublox_command_send_func_t =
    wHalErrorCode (*)(char *, uint32_t, const ublox_command_info_st *);

using ublox_response_func_t = wHalErrorCode (*)(char *,
                                                uint32_t,
                                                char *,
                                                uint32_t);

/**
 * @brief Command information needed to issue command to and process response
 * from the ublox module
 */
struct ublox_command_info_st
{
    const char *      p_command; // Command string (not including AT prefix)
    uint8_t           command_length; // Length of command string
    at_command_type_t type;           // AT command operating type
    char response_terminator[NUM_RESPONSE_TERMINATORS]; // Response terminator
                                                        // characters
    const char *              p_set_value; // Used only for SET command type
    ublox_command_send_func_t command_send_func; // Used for preparing and
                                                 // sending the command
                                                 // in buffer
    ublox_response_func_t     response_func;     // Response function handler
};

/**
 * @brief Tracking information for executing a sequence of commands
 */
struct command_sequence_tracker_st
{
    const ublox_command_info_st *p_sequence; // Array of commands to be executed
    uint8_t                      count;      // Number of commands in sequence
    uint8_t current_index; // Indicates current command to execute or complete
};

/**
 * @brief HTTP server configuration information
 */
struct ublox_http_server_info_st
{
    const char *p_server_name; // server name
    uint32_t    port;          // port on server
    const char *p_user_name;   // username
    const char *p_password;    // password
};

/**
 * @brief
 * Static information extracted from responses on initialization
 */
struct ublox_info_st
{
    char manufacturer_name[IDENTIFIER_LENGTH];         // manufacturer name
    char model_name[IDENTIFIER_LENGTH];                // Model name
    char fw_version[IDENTIFIER_LENGTH];                // Firmware version
    char modem_application_version[IDENTIFIER_LENGTH]; // Modem and application
                                                       // version
    char imei[MAX_IMEI_LENGTH + 1];                    // IMEI, include one
                                                       // entry for null char
    operator_mode_t        operator_mode;              // operator mode
    operator_format_t      operator_format;            // operator format
    char                   operator_name[IDENTIFIER_LENGTH]; // Operator name
    gprs_attachment_t      gprs_attachment;   // GPRS attachment state
    ublox_network_st       network;           // Network information
    ublox_network_st       gprs_network;      // GPRS network info
    ublox_network_st       eps_network;       // EPS network info
    signal_quality_t       signal_quality;    // Signal quality
    power_saving_mode_t    power_saving_mode; // Power saving mode
    facility_lock_status_t sim_lock_status;   // SIM status
    time_t init_time_value; // Time observed during initialization
};

/**
 * @brief Tracking for initialization of GSM HAL
 */
struct init_tracker_st
{
    uint32_t   activation_error_code; // CME error code on UPSDA
    operator_t operator_type;         // Operator type enum
    bool       has_files_to_delete;   // Indicates the file system needs cleanup
    bool       activation_needed;     // Indicates if PDP activation is needed
    bool       done;                  // Indicates initialization is done
};

/**
 * @brief Tracker information for a handle that is active, closing, or deleting
 */
struct handle_tracker_st
{
    wGsmTransferHandle handle;      // Handle value
    int      expected_upload_bytes; // total bytes of upload data for this
                                    // handle
    uint32_t uploaded_bytes;        // requested data to send for this handle
    char     filename[MAX_FILENAME_LENGTH]; // Filename for handle
};

/**
 * @brief Tracking for requests to HAL
 */
struct request_tracker_st
{
    handle_tracker_st
             handle_trackers[MAX_HANDLE_TRACKERS]; // Current
                                                   // outstanding handles
    uint8_t  deleting_index;                       // Handle to delete
    uint8_t  closing_index;                        // Current closing handle
    uint8_t  upload_index;                         // Current handle
                                                   // for uploading

    uint8_t  closing_queue_head;                     // Closing queue
                                                     // head pointer
    uint8_t  closing_queue_tail;                     // Closing queue
                                                     // tail pointer
    uint8_t  closing_queue[MAX_HANDLE_TRACKERS + 1]; // Closing queue of
                                                     // tracker indices

    uint8_t  deleting_queue_head;                     // Deleting queue
                                                      // head pointer
    uint8_t  deleting_queue_tail;                     // Deleting queue
                                                      // tail pointer
    uint8_t  deleting_queue[MAX_HANDLE_TRACKERS + 1]; // Deleting queue of
                                                      // tracker indices

    uint8_t *p_upload_buffer;           // Current upload buffer
                                        // for post request
    uint32_t upload_buffer_size;        // Upload buffer size
                                        // for post request
    uint32_t upload_buffer_transferred; // Number of bytes transferred
                                        // from the buffer
                                        // in post request
    uint32_t cmd_size;                  // Total bytes to be sent in
                                        // +UDWNFILE command
    uint32_t cmd_bytes_transferred;     // Number of bytes transferred
                                        // for +UDWNFILE command
    uint32_t send_size;                 // Number of bytes to
                                        // send in current command
};

static wHalErrorCode generic_send_command(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info);

static wHalErrorCode
disable_message_waiting_urc(char *                       p_command_buffer,
                            uint32_t                     buffer_size,
                            const ublox_command_info_st *p_info);

static wHalErrorCode
                     send_uart_parity_setup(char *                       p_command_buffer,
                                            uint32_t                     buffer_size,
                                            const ublox_command_info_st *p_info);

static wHalErrorCode send_uart_baud_setup(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info);

static wHalErrorCode get_signal_quality(char *   p_command_buffer,
                                        uint32_t buffer_size,
                                        const ublox_command_info_st *p_info);

static wHalErrorCode set_apn_name(char *                       p_command_buffer,
                                  uint32_t                     buffer_size,
                                  const ublox_command_info_st *p_info);

static wHalErrorCode set_http_server_name(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info);

static wHalErrorCode set_http_server_port(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info);

static wHalErrorCode write_to_ublox_file(char *   p_command_buffer,
                                         uint32_t buffer_size,
                                         const ublox_command_info_st *p_info);

static wHalErrorCode
send_init_delete_file_command(char *                       p_command_buffer,
                              uint32_t                     buffer_size,
                              const ublox_command_info_st *p_info);

static wHalErrorCode
                     send_data_to_ublox_file(char *                       p_command_buffer,
                                             uint32_t                     buffer_size,
                                             const ublox_command_info_st *p_info);

static wHalErrorCode send_post_command(char *   p_command_buffer,
                                       uint32_t buffer_size,
                                       const ublox_command_info_st *p_info);

static wHalErrorCode
                     send_delete_file_command(char *                       p_command_buffer,
                                              uint32_t                     buffer_size,
                                              const ublox_command_info_st *p_info);

static wHalErrorCode handle_generic_response(char *   p_command_buffer,
                                             uint32_t command_length,
                                             char *   p_response_buffer,
                                             uint32_t response_length);

static wHalErrorCode handle_uart_frame_setup_response(char *   p_command_buffer,
                                                      uint32_t command_length,
                                                      char *p_response_buffer,
                                                      uint32_t response_length);

static wHalErrorCode handle_uart_baud_setup_response(char *   p_command_buffer,
                                                     uint32_t command_length,
                                                     char *   p_response_buffer,
                                                     uint32_t response_length);

static wHalErrorCode handle_cmee_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length);

static wHalErrorCode handle_cgmi_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length);

static wHalErrorCode handle_cgmm_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length);

static wHalErrorCode handle_cgmr_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length);

static wHalErrorCode
handle_modem_application_version_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length);

static wHalErrorCode handle_imei_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length);

static wHalErrorCode handle_cops_read_response(char *   p_command_buffer,
                                               uint32_t command_length,
                                               char *   p_response_buffer,
                                               uint32_t response_length);

static wHalErrorCode handle_cgatt_read_response(char *   p_command_buffer,
                                                uint32_t command_length,
                                                char *   p_response_buffer,
                                                uint32_t response_length);

static wHalErrorCode handle_cgact_response(char *   p_command_buffer,
                                           uint32_t command_length,
                                           char *   p_response_buffer,
                                           uint32_t response_length);

static wHalErrorCode handle_signal_quality_response(char *   p_command_buffer,
                                                    uint32_t command_length,
                                                    char *   p_response_buffer,
                                                    uint32_t response_length);

static wHalErrorCode handle_power_saving_response(char *   p_command_buffer,
                                                  uint32_t command_length,
                                                  char *   p_response_buffer,
                                                  uint32_t response_length);

static wHalErrorCode handle_facility_lock_response(char *   p_command_buffer,
                                                   uint32_t command_length,
                                                   char *   p_response_buffer,
                                                   uint32_t response_length);

static wHalErrorCode handle_sim_pin_status(char *   p_command_buffer,
                                           uint32_t command_length,
                                           char *   p_response_buffer,
                                           uint32_t response_length);

static wHalErrorCode handle_real_time_clock_response(char *   p_command_buffer,
                                                     uint32_t command_length,
                                                     char *   p_response_buffer,
                                                     uint32_t response_length);

static wHalErrorCode
handle_init_list_files_for_delete_response(char *   p_command_buffer,
                                           uint32_t command_length,
                                           char *   p_response_buffer,
                                           uint32_t response_length);

static wHalErrorCode        handle_download_prompt(char *   p_command_buffer,
                                                   uint32_t command_length,
                                                   char *   p_response_buffer,
                                                   uint32_t response_length);

static wHalErrorCode        handle_download_completion(char *   p_command_buffer,
                                                       uint32_t command_length,
                                                       char *   p_response_buffer,
                                                       uint32_t response_length);

static wHalErrorCode        handle_delete_file_response(char *   p_command_buffer,
                                                        uint32_t command_length,
                                                        char *   p_response_buffer,
                                                        uint32_t response_length);

/**
 * @brief Sequence for power-on initialization of the ublox module
 */
const ublox_command_info_st init_sequence[] = {
    // No op
    {"",
     sizeof("") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_generic_response},
    // Disable echo
    {"E",
     sizeof("E") - 1,
     at_command_type_t::SET_NO_EQUAL,
     {S3_CHARACTER, S4_CHARACTER},
     "0",
     &generic_send_command,
     &handle_generic_response},
    // Get ublox model name
    {"+CGMM",
     sizeof("+CGMM") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_cgmm_response},
    // Get manufacturer name
    {"+CGMI",
     sizeof("+CGMI") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_cgmi_response},
    // Disable message waiting indicator URC
    {"+UMWI",
     sizeof("+UMWI") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0",
     &disable_message_waiting_urc,
     &handle_generic_response},
    // Enable even parity
    {"+ICF",
     sizeof("+ICF") - 1,
     at_command_type_t::SET,
     {S4_CHARACTER, IGNORE_CHARACTER},
     "2,1",
     &send_uart_parity_setup,
     &handle_uart_frame_setup_response},
    // Set target baud rate
    {"+IPR",
     sizeof("+IPR") - 1,
     at_command_type_t::SET,
     {S4_CHARACTER, IGNORE_CHARACTER},
     "%d",
     &send_uart_baud_setup,
     &handle_uart_baud_setup_response},
    // User numeric error values
    {"+CMEE",
     sizeof("+CMEE") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1",
     &generic_send_command,
     &handle_cmee_response},
    // Get firmware version
    {"+CGMR",
     sizeof("+CGMR") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_cgmr_response},
    // Get modem and application versions
    {"I9",
     sizeof("I9") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_modem_application_version_response},
    // Get IMEI number
    {"+CGSN",
     sizeof("+CGSN") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0",
     &generic_send_command,
     &handle_imei_response},
    // Enable network registration and location information URC
    {"+CREG",
     sizeof("+CREG") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "2",
     &generic_send_command,
     &handle_generic_response},
    // Enable gprs network registration and location information URC
    {"+CGREG",
     sizeof("+CGREG") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "2",
     &generic_send_command,
     &handle_generic_response},
    // Enable eps network registration and location information URC
    {"+CEREG",
     sizeof("+CEREG") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "2",
     &generic_send_command,
     &handle_generic_response},
    // Get Extended signal quality information
    {"+CESQ",
     sizeof("+CESQ") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &get_signal_quality,
     &handle_signal_quality_response},
    // Read power saving value
    {"+UPSV",
     sizeof("+UPSV") - 1,
     at_command_type_t::READ,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_power_saving_response},
};

/**
 * @brief Sequence for initialization time registration check sequence of module
 */
const ublox_command_info_st check_registration_sequence[] = {
    // Get operator information
    {"+COPS",
     sizeof("+COPS") - 1,
     at_command_type_t::READ,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_cops_read_response},
    // Check GPRS attach
    {"+CGATT",
     sizeof("+CGATT") - 1,
     at_command_type_t::READ,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_cgatt_read_response},
    // Get sim lock status
    {"+CLCK",
     sizeof("+CLCK") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "\"SC\",2",
     &generic_send_command,
     &handle_facility_lock_response},
    // Get sim pin status
    {"+CPIN",
     sizeof("+CPIN") - 1,
     at_command_type_t::READ,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_sim_pin_status},
    // Read current time from GSM
    {"+CCLK",
     sizeof("+CCLK") - 1,
     at_command_type_t::READ,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_real_time_clock_response},
};

/**
 * @brief Sequence for real time clock acquisition
 */
const ublox_command_info_st get_time_sequence[] = {
    // Read current time from GSM
    {"+CCLK",
     sizeof("+CCLK") - 1,
     at_command_type_t::READ,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &generic_send_command,
     &handle_real_time_clock_response},
};

/**
 * @brief Sequence for removing registration for ublox module
 */
const ublox_command_info_st manual_deregistration_sequence[] = {
    // Remove registration from network if not already
    {"+COPS",
     sizeof("+COPS") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "2",
     &generic_send_command,
     &handle_generic_response},
};

/**
 * @brief Sequence for initialization time registration setup sequence of the
 * ublox module
 */
const ublox_command_info_st manual_registration_sequence[] = {
    // Start network registration
    {"+COPS",
     sizeof("+COPS") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0",
     &generic_send_command,
     &handle_generic_response},
};

/**
 * @brief Sequence for initialization time apn setup sequence of the ublox
 * module for external pdp context
 */
const ublox_command_info_st external_pdp_apn_sequence[] = {
    // Deactivate External PDP Context
    {"+CGACT",
     sizeof("+CGACT") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0",
     &generic_send_command,
     &handle_generic_response},
    {"+CGDCONT",
     sizeof("+CGDCONT") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1,\"IPV4V6\",\"%s\"",
     &set_apn_name,
     &handle_generic_response},
    // Set IP-V4 APN for CID=8
    {"+CGDCONT",
     sizeof("+CGDCONT") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "8,\"IP\",\"%s\"",
     &set_apn_name,
     &handle_generic_response},
    // Activate External PDP Context
    {"+CGACT",
     sizeof("+CGACT") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1,1",
     &generic_send_command,
     &handle_cgact_response},
};

/**
 * @brief Sequence for initialization time apn setup sequence of the ublox
 * module for internal pdp context
 */
const ublox_command_info_st internal_pdp_apn_sequence[] = {
    // Deactivate Internal PDP Context
    {"+UPSDA",
     sizeof("+UPSDA") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,4",
     &generic_send_command,
     &handle_generic_response},
    // Profile #0 is mapped on CID=8.
    {"+UPSD",
     sizeof("+UPSD") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,100,8",
     &generic_send_command,
     &handle_generic_response},
    // IP-V4V6 with IP-V4 preferred for internal sockets
    {"+UPSD",
     sizeof("+UPSD") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,0,2",
     &generic_send_command,
     &handle_generic_response},
    // APN for internal PDP Context
    {"+UPSD",
     sizeof("+UPSD") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,1,\"%s\"",
     &set_apn_name,
     &handle_generic_response},
    // Activate Internal PDP Context
    {"+UPSDA",
     sizeof("+UPSDA") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,3",
     &generic_send_command,
     &handle_generic_response},
};

/**
 * @brief Sequence for initialization test sequence of the ublox
 * module
 */
const ublox_command_info_st test_sequence[] = {
    {"+UHTTP",
     sizeof("+UHTTP") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0",
     &generic_send_command,
     &handle_generic_response},
    {"+UHTTP",
     sizeof("+UHTTP") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,1,\"httpbin.org\"",
     &generic_send_command,
     &handle_generic_response},
    {"+UHTTP",
     sizeof("+UHTTP") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,5,80",
     &generic_send_command,
     &handle_generic_response},
    {"+UHTTPC",
     sizeof("+UHTTPC") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0,0,\"/\",\"head.ffs\"",
     &generic_send_command,
     &handle_generic_response},
};

/**
 * @brief Sequence for initialization time file cleanup sequence of the ublox
 * filesystem
 */
const ublox_command_info_st init_file_cleanup_sequence[] = {
    // List files in file system
    {"+ULSTFILE",
     sizeof("+ULSTFILE") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "0",
     &generic_send_command,
     &handle_init_list_files_for_delete_response},
    // Delete first file
    {"+UDELFILE",
     sizeof("+UDELFILE") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "%s",
     &send_init_delete_file_command,
     &handle_generic_response},
};

/**
 * @brief Sequence for sending file data to the ublox module
 */
const ublox_command_info_st file_send_sequence[] = {
    // Send command to download file to file system
    {"+UDWNFILE",
     sizeof("+UDWNFILE") - 1,
     at_command_type_t::SET,
     {DOWNLOAD_RESPONSE_CHARACTER, S4_CHARACTER},
     "\"post_data_%x_%s\",%d",
     &write_to_ublox_file,
     &handle_download_prompt},
    // Send data for file download
    {"",
     sizeof("") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &send_data_to_ublox_file,
     &handle_download_completion},
};

/**
 * @brief Sequence for sending file data to the ublox module
 */
const ublox_command_info_st file_portion_send_sequence[] = {
    // Send data for file download
    {"",
     sizeof("") - 1,
     at_command_type_t::ACTION,
     {0, 0},
     "",
     &send_data_to_ublox_file,
     nullptr},
};

/**
 * @brief Sequence for sending file data to the ublox module
 */
const ublox_command_info_st file_first_portion_send_sequence[] = {
    // Send command to download file to file system
    {"+UDWNFILE",
     sizeof("+UDWNFILE") - 1,
     at_command_type_t::SET,
     {DOWNLOAD_RESPONSE_CHARACTER, S4_CHARACTER},
     "\"post_data_%x_%s\",%d",
     &write_to_ublox_file,
     &handle_download_prompt},
    // Send data for file download
    {"",
     sizeof("") - 1,
     at_command_type_t::ACTION,
     {0, 0},
     "",
     &send_data_to_ublox_file,
     nullptr},
};

/**
 * @brief Sequence for sending file data to the ublox module
 */
const ublox_command_info_st file_last_portion_send_sequence[] = {
    // Send data for file download
    {"",
     sizeof("") - 1,
     at_command_type_t::ACTION,
     {S3_CHARACTER, S4_CHARACTER},
     "",
     &send_data_to_ublox_file,
     &handle_download_completion},
};

/**
 * @brief Sequence for initialization post sequence of the ublox module
 */
const ublox_command_info_st http_init_profile_sequence[] = {
    // Reset HTTP profile #1
    {"+UHTTP",
     sizeof("+UHTTP") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1",
     &generic_send_command,
     &handle_generic_response},
    // Set HTTP server name
    {"+UHTTP",
     sizeof("+UHTTP") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1,0,\"%s\"", // TODO : Switch to wildsonic url (Use 1 as second parameter
                   // to set server name instead of ip address)
     &set_http_server_name,
     &handle_generic_response},
    // Set HTTP server port
    {"+UHTTP",
     sizeof("+UHTTP") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1,5,%d",
     &set_http_server_port,
     &handle_generic_response},
    // Set no username/password authentication
    {"+UHTTP",
     sizeof("+UHTTP") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1,4,0",
     &generic_send_command,
     &handle_generic_response},
};

/**
 * @brief Sequence for post sequence of the ublox module
 */
const ublox_command_info_st http_post_sequence[] = {
    // Trigger HTTP command
    {"+UHTTPC",
     sizeof("+UHTTPC") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "1,4,\"/api/upload\",\"post.ffs\",\"post_data_%x_%s\",3,\"%s\"", // TODO :
                                                                      // Switch
                                                                      // to
                                                                      // official
                                                                      // wildsonic
                                                                      // route
     &send_post_command,
     &handle_generic_response},
};

/**
 * @brief Sequence for post sequence of the ublox module
 */
const ublox_command_info_st file_cleanup_sequence[] = {
    // Delete file from filesystem
    {"+UDELFILE",
     sizeof("+UDELFILE") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "\"post_data_%x_%s\"",
     &send_delete_file_command,
     &handle_delete_file_response},
};

/**
 * @brief Sequence for shutdown the ublox module
 */
const ublox_command_info_st shutdown_sequence[] = {
    // Shutdown and reset command
    {"+CFUN",
     sizeof("+CFUN") - 1,
     at_command_type_t::SET,
     {S3_CHARACTER, S4_CHARACTER},
     "10,0",
     &generic_send_command,
     &handle_generic_response},
};

static init_tracker_st             init_tracker;
static request_tracker_st          request_tracker;
static command_tracker_st          command_tracker;          // Command tracker
static command_sequence_tracker_st command_sequence_tracker; // Sequence tracker
static ublox_info_st ublox_info; // Static data retrieved from ublox module
static ublox_http_server_info_st server_info = {
    // TODO : Switch to wildsonic url
    "34.221.132.131",
    80,
    "wildsonic_dev_01",
    "password"}; // Configured server information

static char command_buffer[BUFF_SIZE];  // Used to populate entire
                                        // command in buffer
static char response_buffer[BUFF_SIZE]; // Used to populate
                                        // response in buffer
static char scratch_buffer[BUFF_SIZE];  // Used as intermediate
                                        // between commands
/**
 * @brief Check if response terminates with S3/S4 characters
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response terminates with S3/S4 characters
 * @return false otherwise
 */
static bool is_response_S_terminated(char *   p_response_buffer,
                                     uint32_t response_length)
{
    return (response_length >= 1) &&
           ((p_response_buffer[response_length - 1] == S4_CHARACTER) ||
            (p_response_buffer[response_length - 1] == S3_CHARACTER));
}

/**
 * @brief Check if response is "OK"
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response matches "OK"
 * @return false otherwise
 */
static bool is_response_OK(char *p_response_buffer, uint32_t response_length)
{
    int match_length;
    int match_index = re_match(OK_RESPONSE_MATCH,
                               p_response_buffer,
                               response_length,
                               &match_length);

    return (match_index != RE_NO_MATCH_INDEX);
}

/**
 * @brief Check if response is "ERROR"
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response matches "ERROR"
 * @return false otherwise
 */
static bool is_response_ERROR(char *p_response_buffer, uint32_t response_length)
{
    int match_length;
    int match_index = re_match(ERROR_RESPONSE_MATCH,
                               p_response_buffer,
                               response_length,
                               &match_length);

    return (match_index != RE_NO_MATCH_INDEX);
}

/**
 * @brief Check if command and response match
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if command and response match
 * @return false otherwise
 */
static bool is_command_echo(char *   p_command_buffer,
                            uint32_t command_length,
                            char *   p_response_buffer,
                            uint32_t response_length)
{
    int match_length;
    int match_index =
        re_match("[\r\n]+", p_response_buffer, response_length, &match_length);

    // command does not have S4 character, so just compare up to S3 character
    if ((command_length == static_cast<uint32_t>(match_index) + 1) &&
        !strncmp(p_command_buffer, p_response_buffer, command_length))
    {
        return true;
    }
    else
    {
        return false;
    }
}

/**
 * @brief Check if response only has S3, S4 characters
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response is empty
 * @return false otherwise
 */
static bool is_response_empty(char *p_response_buffer, uint32_t response_length)
{
    int match_length;
    int match_index =
        re_match("[\r\n]+", p_response_buffer, response_length, &match_length);

    return (match_index == 0) &&
           (static_cast<uint32_t>(match_length) == response_length);
}

/**
 * @brief Check if response is +CSCON URC
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response is +CSCON URC
 * @return false otherwise
 */
static bool is_connection_status_response(char *   p_response_buffer,
                                          uint32_t response_length)
{
    int match_length;

    return (re_match("\\+CSCON: \\d",
                     p_response_buffer,
                     response_length,
                     &match_length) != RE_NO_MATCH_INDEX);
}

/**
 * @brief Check if response is +UMWI URC
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response is +UMWI URC
 * @return false otherwise
 */
static bool is_message_waiting_indicator_response(char *   p_response_buffer,
                                                  uint32_t response_length)
{
    int match_length;

    return (re_match("\\+UMWI",
                     p_response_buffer,
                     response_length,
                     &match_length) != RE_NO_MATCH_INDEX);
}

/**
 * @brief Check if response is +CREG URC
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response is +CREG URC
 * @return false otherwise
 */
static bool is_network_registration_status_response(char *   p_response_buffer,
                                                    uint32_t response_length)
{
    const char        prefix_pattern[]      = "\\+CREG\\s*:\\s*";
    const char        gprs_prefix_pattern[] = "\\+CGREG\\s*:\\s*";
    const char        eps_prefix_pattern[]  = "\\+CEREG\\s*:\\s*";

    ublox_network_st *pNetwork;

    int               prefix_length;
    int               prefix_index;

    // Check if expected prefix has shown up
    prefix_index = re_match(prefix_pattern,
                            p_response_buffer,
                            response_length,
                            &prefix_length);

    if (prefix_index != RE_NO_MATCH_INDEX)
    {
        pNetwork = &ublox_info.network;
    }
    else
    {
        // Check if expected prefix has shown up
        prefix_index = re_match(gprs_prefix_pattern,
                                p_response_buffer,
                                response_length,
                                &prefix_length);

        if (prefix_index != RE_NO_MATCH_INDEX)
        {
            pNetwork = &ublox_info.gprs_network;
        }
        else
        {
            // Check if expected prefix has shown up
            prefix_index = re_match(eps_prefix_pattern,
                                    p_response_buffer,
                                    response_length,
                                    &prefix_length);

            if (prefix_index != RE_NO_MATCH_INDEX)
            {
                pNetwork = &ublox_info.eps_network;
            }
            else
            {
                // Not a network registration status
                return false;
            }
        }
    }

    // skip over the prefix
    p_response_buffer += prefix_index + prefix_length;
    SYSTEM_ASSERT_GTEQ(response_length,
                       static_cast<uint32_t>(prefix_index + prefix_length));
    response_length -= prefix_index + prefix_length;

    int match_length;
    int match_index;

    // Check if response has network registration URC configuration
    if (re_match("\\d+\\s*,\\s*\\d+\\s*,?",
                 p_response_buffer,
                 response_length,
                 &match_length) != RE_NO_MATCH_INDEX)
    {
        // Parse network registration URC configuration
        match_index = re_match("\\d+\\s*,\\s*",
                               p_response_buffer,
                               response_length,
                               &match_length);

        SYSTEM_ASSERT_NOT_EQUAL(match_index, RE_NO_MATCH_INDEX)

        // Get network registration URC configuration
        pNetwork->registration_urc_config =
            static_cast<registration_urc_config_t>(
                atoi(&p_response_buffer[match_index]));
        p_response_buffer += match_index + match_length;
        SYSTEM_ASSERT_GTEQ(response_length,
                           static_cast<uint32_t>(match_index + match_length));
        response_length -= match_index + match_length;
    }

    // Parse network status
    match_index = re_match("\\d+\\s*,?\\s*",
                           p_response_buffer,
                           response_length,
                           &match_length);

    if (match_index == RE_NO_MATCH_INDEX)
    {
        return true;
    }

    // Get network registration status
    pNetwork->registration_status = static_cast<registration_status_t>(
        atoi(&p_response_buffer[match_index]));
    p_response_buffer += match_index + match_length;
    SYSTEM_ASSERT_GTEQ(response_length,
                       static_cast<uint32_t>(match_index + match_length));
    response_length -= match_index + match_length;

    // Parse location area code
    const uint32_t quotes_length = 2; // Two quotes
    match_index                  = re_match("\"[a-fA-F0-9]+\"",
                           p_response_buffer,
                           response_length,
                           &match_length);

    if (match_index == RE_NO_MATCH_INDEX)
    {
        return true;
    }

    // Get location area code
    SYSTEM_ASSERT_GT(static_cast<uint32_t>(match_length), quotes_length);
    SYSTEM_ASSERT_LTEQ(static_cast<uint32_t>(match_length - quotes_length),
                       LAC_LENGTH);

    // copy everything except beginning quote,
    // end quote, and tail comma
    memcpy(pNetwork->location_area_code,
           &p_response_buffer[match_index + 1],
           match_length - quotes_length);
    p_response_buffer += match_index + match_length;
    SYSTEM_ASSERT_GTEQ(response_length,
                       static_cast<uint32_t>(match_index + match_length));
    response_length -= match_index + match_length;

    // Skip over spaces and commas
    match_index = re_match("\\s*,\\s*",
                           p_response_buffer,
                           response_length,
                           &match_length);

    if (match_index == RE_NO_MATCH_INDEX)
    {
        return true;
    }

    p_response_buffer += match_index + match_length;
    response_length -= match_index + match_length;

    // Parse cell ID
    match_index = re_match("\"[a-fA-F0-9]+\"",
                           p_response_buffer,
                           response_length,
                           &match_length);

    if (match_index == RE_NO_MATCH_INDEX)
    {
        return true;
    }

    // Get cell ID
    SYSTEM_ASSERT_GT(static_cast<uint32_t>(match_length), quotes_length);
    SYSTEM_ASSERT_LTEQ(static_cast<uint32_t>(match_length - quotes_length),
                       CI_LENGTH);
    // copy everything except beginning quote,
    // end quote, and tail comma
    memcpy(pNetwork->cell_id,
           &p_response_buffer[match_index + 1],
           match_length - quotes_length);
    p_response_buffer += match_index + match_length;
    SYSTEM_ASSERT_GTEQ(response_length,
                       static_cast<uint32_t>(match_index + match_length));
    response_length -= match_index + match_length;

    // Skip over spaces and commas
    match_index = re_match("\\s*,\\s*",
                           p_response_buffer,
                           response_length,
                           &match_length);

    if (match_index == RE_NO_MATCH_INDEX)
    {
        return true;
    }

    p_response_buffer += match_index + match_length;
    response_length -= match_index + match_length;

    // Parse ActStatus
    match_index =
        re_match("\\d+", p_response_buffer, response_length, &match_length);

    if (match_index == RE_NO_MATCH_INDEX)
    {
        return true;
    }

    // Get ActStatus
    pNetwork->radio_access_tech_status = atoi(&p_response_buffer[match_index]);

    return true;
}

/**
 * @brief Check if response is +UUPSDD or +UUPSDA URC
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response is +UUPSDD or +UUPSDA URC
 * @return false otherwise
 */
static bool is_psd_activation_response(char *   p_response_buffer,
                                       uint32_t response_length)
{
    const char activation_pattern[]    = "\\+UUPSDA\\s*:\\s*";
    const char deactivation_pattern1[] = "\\+UUPSDD\\s*:\\s*";
    // The below pattern is not documented in spec, but has been observed
    const char deactivation_pattern2[] = "\\+UUPSD";

    int        prefix_length;
    int        prefix_index;

    // Check if expected prefix has shown up
    prefix_index = re_match(activation_pattern,
                            p_response_buffer,
                            response_length,
                            &prefix_length);

    if (prefix_index != RE_NO_MATCH_INDEX)
    {
        // skip over the prefix
        p_response_buffer += prefix_index + prefix_length;
        response_length -= prefix_index + prefix_length;

        prefix_index = re_match("\\d+",
                                p_response_buffer,
                                response_length,
                                &prefix_length);

        if (prefix_index != RE_NO_MATCH_INDEX)
        {
            // Activation result
            init_tracker.activation_error_code = atoi(p_response_buffer);

            // If activation error didn't happen during initialization
            // then retry
            init_tracker.activation_needed =
                (init_tracker.activation_error_code !=
                 ACTIVATION_ERROR_CODE_NONE);
        }

        return true;
    }
    else if ((re_match(deactivation_pattern1,
                       p_response_buffer,
                       response_length,
                       &prefix_length) != RE_NO_MATCH_INDEX) ||
             (re_match(deactivation_pattern2,
                       p_response_buffer,
                       response_length,
                       &prefix_length) != RE_NO_MATCH_INDEX))
    {
        // Set activation error code to be non-zero
        init_tracker.activation_error_code = ACTIVATION_ERROR_CODE_NON_ZERO;

        // Reactivate
        init_tracker.activation_needed     = true;

        return true;
    }

    return false;
}

/**
 * @brief Check if response is +UHTTPC URC
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return true if response is +UHTTPC URC
 * @return false otherwise
 */
static bool is_http_response(char *p_response_buffer, uint32_t response_length)
{
    int prefix_length;
    int prefix_index;

    prefix_index = re_match("\\+UUHTTPCR\\s*:\\s*",
                            p_response_buffer,
                            response_length,
                            &prefix_length);

    bool matched = (prefix_index != RE_NO_MATCH_INDEX);
    if (matched)
    {
        int good_http_status = false;

        p_response_buffer += prefix_index + prefix_length;
        response_length -= prefix_index + prefix_length;

        // Skip over profile id and command type
        prefix_index = re_match("\\d+\\s*,\\s*\\d+\\s*,\\s*",
                                p_response_buffer,
                                response_length,
                                &prefix_length);

        if (prefix_index != RE_NO_MATCH_INDEX)
        {
            p_response_buffer += prefix_index + prefix_length;
            response_length -= prefix_index + prefix_length;

            prefix_index     = re_match("\\d+",
                                    p_response_buffer,
                                    response_length,
                                    &prefix_length);

            good_http_status = atoi(p_response_buffer);
        }

        if (init_tracker.done)
        {
            uint8_t closing_index = request_tracker.closing_index;
            SYSTEM_ASSERT_NOT_EQUAL(closing_index,
                                    INVALID_HANDLE_TRACKER_INDEX);
            SYSTEM_ASSERT_LT(closing_index, MAX_HANDLE_TRACKERS);

            if (good_http_status)
            {
                // Clear closing handle from active handles
                SYSTEM_ASSERT_NOT_EQUAL(
                    request_tracker.handle_trackers[closing_index].handle,
                    INVALID_GSM_HANDLE);

                // Clear closing handle and mark it for delete
                request_tracker
                    .deleting_queue[request_tracker.deleting_queue_tail] =
                    request_tracker.closing_index;
                if (++request_tracker.deleting_queue_tail ==
                    MAX_HANDLE_TRACKERS + 1)
                {
                    request_tracker.deleting_queue_tail = 0;
                }
                SYSTEM_ASSERT_NOT_EQUAL(request_tracker.deleting_queue_head,
                                        request_tracker.deleting_queue_tail);
            }
            else
            {
                LOG_MSG_WITH_ARGS(
                    TraceFile::W_HAL_GSM_CPP,
                    "Failed to perform HTTP request for file %s. Retrying...\n",
                    request_tracker.handle_trackers[closing_index].filename);
                // TODO : Send +UHTTPER to check error status

                // Enqueue to the front of the closing queue
                // to retry. Decrement the head pointer and place
                // it there.
                if (request_tracker.closing_queue_head == 0)
                {
                    request_tracker.closing_queue_head = MAX_HANDLE_TRACKERS;
                }
                else
                {
                    --request_tracker.closing_queue_head;
                }

                // Queue shouldn't go from full to empty (overflow)
                SYSTEM_ASSERT_NOT_EQUAL(request_tracker.closing_queue_head,
                                        request_tracker.closing_queue_tail);

                request_tracker
                    .closing_queue[request_tracker.closing_queue_head] =
                    closing_index;
            }

            request_tracker.closing_index = INVALID_HANDLE_TRACKER_INDEX;
        }
        else
        {
            if (good_http_status)
            {
                init_tracker.activation_error_code = ACTIVATION_ERROR_CODE_NONE;
                init_tracker.activation_needed     = false;
            }
            else
            {
                // If this is during test sequence, then flag to move onto
                // another operator
                init_tracker.activation_error_code =
                    ACTIVATION_ERROR_CODE_NON_ZERO;
                init_tracker.activation_needed = true;
            }
        }
    }

    return matched;
}

/**
 * @brief Check if model name is SARA
 *
 * @return true if model name is SARA
 * @return false otherwise
 */
static bool is_sara_module()
{
    int match_index;
    int match_length;

    SYSTEM_ASSERT_NOT_EQUAL(ublox_info.model_name[0], '\0');

    match_index = re_match("SARA",
                           ublox_info.model_name,
                           sizeof(ublox_info.model_name),
                           &match_length);

    return (match_index != RE_NO_MATCH_INDEX);
}

/**
 * @brief Check if model name is LARA-R6
 *
 * @return true if model name is LARA-R6
 * @return false otherwise
 */
static bool is_lara_R6_module()
{
    int match_index;
    int match_length;

    SYSTEM_ASSERT_NOT_EQUAL(ublox_info.model_name[0], '\0');

    match_index = re_match("LARA-R6",
                           ublox_info.model_name,
                           sizeof(ublox_info.model_name),
                           &match_length);

    return (match_index != RE_NO_MATCH_INDEX);
}

/**
 * @brief Perform preliminary checks on response buffer. This may generate
 * an error code if applicable
 *
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @param error_code [out] : if done, then this is the error code to be
 * returned
 * @param error_code_valid [out] : Indicates that the response is a
 * predefined string
 * @return true if response is valid
 * @return false if response is invalid
 */
static bool response_precheck(char *         p_response_buffer,
                              uint32_t       response_length,
                              wHalErrorCode &error_code,
                              bool &         error_code_valid)
{
    bool valid       = false;
    error_code_valid = false;

    if (is_response_S_terminated(p_response_buffer, response_length))
    {
        valid = true;

        if (is_response_empty(p_response_buffer, response_length))
        {
            error_code       = wHalErrorCode::BUSY;
            error_code_valid = true;
        }
        else if (is_response_OK(p_response_buffer, response_length))
        {
            error_code       = wHalErrorCode::NO_ERROR;
            error_code_valid = true;
        }
        else if (is_response_ERROR(p_response_buffer, response_length))
        {
            // Since response buffer not null-terminated, copy to another
            // buffer where it can be null-terminated

            const uint32_t TEMP_BUFFER_SIZE = 32;
            char           temp_buffer[TEMP_BUFFER_SIZE + 1];

            uint32_t copy_length = std::min(TEMP_BUFFER_SIZE, response_length);
            memcpy(temp_buffer, p_response_buffer, copy_length);
            temp_buffer[copy_length] = NULL_TERMINATOR;

            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                              "%s\n",
                              &temp_buffer[0]);

            error_code       = wHalErrorCode::GSM_ERROR;
            error_code_valid = true;
        }
    }

    // Check if a +UMWI response arrived
    // Check if a +HTTPC response arrived
    // This response may not be S3/S4 terminated
    if (!error_code_valid)
    {
        if (is_connection_status_response(p_response_buffer, response_length) ||
            is_message_waiting_indicator_response(p_response_buffer,
                                                  response_length) ||
            is_http_response(p_response_buffer, response_length) ||
            is_network_registration_status_response(p_response_buffer,
                                                    response_length) ||
            is_psd_activation_response(p_response_buffer, response_length))
        {
            valid            = true;
            error_code       = wHalErrorCode::BUSY;
            error_code_valid = true;
        }
    }

    return valid;
}

/**
 * @brief Handler for non-specific command processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if nothing to do, NO_ERROR if successful
 * response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_generic_response(char *   p_command_buffer,
                                             uint32_t command_length,
                                             char *   p_response_buffer,
                                             uint32_t response_length)
{
    wHalErrorCode error_code;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error_code,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error_code;
        }
        // Ignore echo
        else if (is_command_echo(p_command_buffer,
                                 command_length,
                                 p_response_buffer,
                                 response_length))
        {

            return wHalErrorCode::BUSY;
        }
    }

    return wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
}

/**
 * @brief Handler for +ICF command response processing
 *
 * @param p_command_buffer the command sent to ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if nothing to do, NO_ERROR if successful
 * response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_uart_frame_setup_response(char *   p_command_buffer,
                                                      uint32_t command_length,
                                                      char *p_response_buffer,
                                                      uint32_t response_length)
{
    wHalErrorCode error;

    error = handle_generic_response(p_command_buffer,
                                    command_length,
                                    p_response_buffer,
                                    response_length);

    if (error == wHalErrorCode::NO_ERROR)
    {
        // Wait 100 ms before adjusting settings
        w_hal_system_delay_ms(100);

        // Now adjust the parity on this side
        error = w_hal_uart_set_parity_bits(GSM_UART_CHANNEL,
                                           whal_uart_parity::EVEN_1);

        SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR); // wait for S4
    }

    return error;
}

/**
 * @brief Handler for +IPR command response processing
 *
 * @param p_command_buffer the command sent to ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if nothing to do, NO_ERROR if successful
 * response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_uart_baud_setup_response(char *   p_command_buffer,
                                                     uint32_t command_length,
                                                     char *   p_response_buffer,
                                                     uint32_t response_length)
{
    wHalErrorCode error;

    error = handle_generic_response(p_command_buffer,
                                    command_length,
                                    p_response_buffer,
                                    response_length);

    if (error == wHalErrorCode::NO_ERROR)
    {
        // On the UART AT interface, after the reception of the "OK" result
        // code for the +IPR command, the DTE shall wait for at least 100 ms
        // before issuing a new AT command; this is to guarantee a proper
        // baud rate reconfiguration.
        w_hal_system_delay_ms(100);

        // Now adjust the baud rate on DTE side
        // SARA only supports lower baud rate
        uint32_t baud_rate = is_sara_module() ? SARA_MAX_BAUD_RATE : BAUD_RATE;
        error = w_hal_uart_set_baud_rate(GSM_UART_CHANNEL, baud_rate);

        SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
    }

    return error;
}

/**
 * @brief Handler for +CMEE command response processing
 *
 * @param p_command_buffer the command sent to ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if nothing to do, NO_ERROR if successful
 * response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_cmee_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length)
{
    wHalErrorCode error = handle_generic_response(p_command_buffer,
                                                  command_length,
                                                  p_response_buffer,
                                                  response_length);

    if (error == wHalErrorCode::NO_ERROR)
    {
        command_tracker.result_code_format =
            at_result_code_format_t::NUMERIC_ERROR;
    }

    return error;
}

/**
 * @brief Handler function for responses that need to be stored
 * in a buffer
 *
 * @param p_store_buffer permanent storage response buffer
 * @param store_buffer_size size of response storage buffer
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_store_response(char *   p_store_buffer,
                                           uint32_t store_buffer_size,
                                           char *   p_command_buffer,
                                           uint32_t command_length,
                                           char *   p_response_buffer,
                                           uint32_t response_length)
{
    wHalErrorCode error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error;
        }
        else
        {
            // Copy over identifier
            // Don't include S3 or S4 suffix
            uint32_t copy_length =
                std::min(store_buffer_size - 1, response_length - 1);
            memcpy(p_store_buffer, p_response_buffer, copy_length);
            p_store_buffer[copy_length] = NULL_TERMINATOR;

            // Wait for OK response
            error                       = wHalErrorCode::BUSY;
        }
    }

    return error;
}

/**
 * @brief Handler for +CGMI command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_cgmi_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length)
{
    return handle_store_response(ublox_info.manufacturer_name,
                                 sizeof(ublox_info.manufacturer_name),
                                 p_command_buffer,
                                 command_length,
                                 p_response_buffer,
                                 response_length);
}

/**
 * @brief Handler for +CGMM command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_cgmm_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length)
{
    return handle_store_response(ublox_info.model_name,
                                 sizeof(ublox_info.model_name),
                                 p_command_buffer,
                                 command_length,
                                 p_response_buffer,
                                 response_length);
}

/**
 * @brief Handler for +CGMR command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_cgmr_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length)
{
    return handle_store_response(ublox_info.fw_version,
                                 sizeof(ublox_info.fw_version),
                                 p_command_buffer,
                                 command_length,
                                 p_response_buffer,
                                 response_length);
}

/**
 * @brief Handler for command response processing for modem and application
 * version request
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode
handle_modem_application_version_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length)
{
    return handle_store_response(ublox_info.modem_application_version,
                                 sizeof(ublox_info.modem_application_version),
                                 p_command_buffer,
                                 command_length,
                                 p_response_buffer,
                                 response_length);
}

/**
 * @brief Handler for command response processing for IMEI number request
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_imei_response(char *   p_command_buffer,
                                          uint32_t command_length,
                                          char *   p_response_buffer,
                                          uint32_t response_length)
{
    return handle_store_response(ublox_info.imei,
                                 MAX_IMEI_LENGTH,
                                 p_command_buffer,
                                 command_length,
                                 p_response_buffer,
                                 response_length);
}

/**
 * @brief Handler for +COPS command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_cops_read_response(char *   p_command_buffer,
                                               uint32_t command_length,
                                               char *   p_response_buffer,
                                               uint32_t response_length)
{
    wHalErrorCode error_code = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error_code,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error_code;
        }
        else
        {
            do
            {
                const char prefix_pattern[] = "\\+COPS\\s*:\\s*";
                int        match_length;
                int        match_index;

                // Check if expected prefix has shown up
                match_index = re_match(prefix_pattern,
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // Wait for OK response
                error_code = wHalErrorCode::BUSY;

                // Skip over prefix
                p_response_buffer += match_index + match_length;
                response_length -= match_index + match_length;

                // Get operator mode
                match_index = re_match("\\d+",
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                ublox_info.operator_mode = static_cast<operator_mode_t>(
                    atoi(&p_response_buffer[match_index]));

                p_response_buffer += match_index + match_length;
                response_length -= match_index + match_length;

                // Skip over spaces and commas
                match_index = re_match("\\s*,\\s*",
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                p_response_buffer += match_index + match_length;
                response_length -= match_index + match_length;

                // Get operator format
                match_index = re_match("\\d+\\s*,\\s*\"",
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                ublox_info.operator_format = static_cast<operator_format_t>(
                    atoi(&p_response_buffer[match_index]));

                // Skip over operator format and punctuation
                p_response_buffer += match_index + match_length;
                response_length -= match_index + match_length;

                // Get operator name or MCC/MNC
                match_index = re_match("[^\"]+",
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                memcpy(ublox_info.operator_name,
                       &p_response_buffer[match_index],
                       match_length);

                for (operator_t op = operator_t::FIRST;
                     op != operator_t::NUM_OPERATORS;
                     op = static_cast<operator_t>(static_cast<int>(op) + 1))
                {
                    int op_match_length;

                    if (re_match(
                            OPERATOR_NAME_RE_PATTERNS[static_cast<int>(op)],
                            ublox_info.operator_name,
                            match_length,
                            &op_match_length) != RE_NO_MATCH_INDEX)
                    {
                        init_tracker.operator_type = op;
                        break;
                    }
                }

            } while (false);
        }
    }

    return error_code;
}

/**
 * @brief Handler for +CGATT command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_cgatt_read_response(char *   p_command_buffer,
                                                uint32_t command_length,
                                                char *   p_response_buffer,
                                                uint32_t response_length)
{
    wHalErrorCode error_code = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error_code,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error_code;
        }
        else
        {
            do
            {
                const char prefix_pattern[] = "\\+CGATT\\s*:\\s*";
                int        match_length;
                int        match_index;

                // Check if expected prefix has shown up
                match_index = re_match(prefix_pattern,
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // Skip over prefix
                p_response_buffer += match_index + match_length;
                response_length -= match_index + match_length;

                // Get GPRS attachment state
                match_index = re_match("\\d+",
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                ublox_info.gprs_attachment = static_cast<gprs_attachment_t>(
                    atoi(&p_response_buffer[match_index]));

                // Wait for OK response
                error_code = wHalErrorCode::BUSY;
            } while (false);
        }
    }

    return error_code;
}

/**
 * @brief Handler for +CGACT command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_cgact_response(char *   p_command_buffer,
                                           uint32_t command_length,
                                           char *   p_response_buffer,
                                           uint32_t response_length)
{
    wHalErrorCode error = handle_generic_response(p_command_buffer,
                                                  command_length,
                                                  p_response_buffer,
                                                  response_length);

    if (error != wHalErrorCode::BUSY)
    {
        if (error == wHalErrorCode::NO_ERROR)
        {
            init_tracker.activation_error_code = ACTIVATION_ERROR_CODE_NONE;
        }
        else
        {
            init_tracker.activation_error_code = ACTIVATION_ERROR_CODE_NON_ZERO;
        }

        // If activation error didn't happen during initialization
        // then retry
        init_tracker.activation_needed = (error != wHalErrorCode::NO_ERROR);
    }

    return error;
}

/**
 * @brief Handler for +CESQ command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_signal_quality_response(char *   p_command_buffer,
                                                    uint32_t command_length,
                                                    char *   p_response_buffer,
                                                    uint32_t response_length)
{
    wHalErrorCode error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error;
        }
        else
        {
            do
            {
                const char prefix_pattern[] = "\\+CESQ\\s*:\\s*\"?";

                int        prefix_length;
                int        prefix_index;

                // Check if expected prefix has shown up
                prefix_index = re_match(prefix_pattern,
                                        p_response_buffer,
                                        response_length,
                                        &prefix_length);

                if (prefix_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // skip over the prefix
                p_response_buffer += prefix_index + prefix_length;
                response_length -= prefix_index + prefix_length;

                const uint32_t num_fields =
                    sizeof(ublox_info.signal_quality.fields);

                uint32_t field_index;
                for (field_index = 0; field_index < num_fields; field_index++)
                {
                    int match_length;
                    int match_index;

                    // Look for field
                    match_index = re_match("\\d+,?",
                                           p_response_buffer,
                                           response_length,
                                           &match_length);

                    if (match_index == RE_NO_MATCH_INDEX)
                    {
                        break;
                    }

                    // Get field
                    ublox_info.signal_quality.fields[field_index] =
                        atoi(&p_response_buffer[match_index]);
                    p_response_buffer += match_index + match_length;
                    response_length -= match_index + match_length;
                }

                if (field_index == num_fields)
                {
                    // Wait for OK response
                    error = wHalErrorCode::BUSY;
                }
            } while (false);
        }
    }

    return error;
}

/**
 * @brief Handler for +UPSV command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_power_saving_response(char *   p_command_buffer,
                                                  uint32_t command_length,
                                                  char *   p_response_buffer,
                                                  uint32_t response_length)
{
    wHalErrorCode error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error;
        }
        else
        {
            do
            {
                const char prefix_pattern[] = "\\+UPSV\\s*:\\s*";

                int        prefix_length;
                int        prefix_index;

                // Check if expected prefix has shown up
                prefix_index = re_match(prefix_pattern,
                                        p_response_buffer,
                                        response_length,
                                        &prefix_length);

                if (prefix_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // skip over the prefix
                p_response_buffer += prefix_index + prefix_length;
                response_length -= prefix_index + prefix_length;

                int match_length;
                int match_index;

                // Look for number
                match_index = re_match("\\d+",
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // Get number
                ublox_info.power_saving_mode = static_cast<power_saving_mode_t>(
                    atoi(&p_response_buffer[match_index]));

                // Wait for OK response
                error = wHalErrorCode::BUSY;
            } while (false);
        }
    }

    return error;
}

/**
 * @brief Handler for +CLCK command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_facility_lock_response(char *   p_command_buffer,
                                                   uint32_t command_length,
                                                   char *   p_response_buffer,
                                                   uint32_t response_length)
{
    wHalErrorCode error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error;
        }
        else
        {
            do
            {
                const char prefix_pattern[] = "\\+CLCK\\s*:\\s*";

                int        prefix_length;
                int        prefix_index;

                // Check if expected prefix has shown up
                prefix_index = re_match(prefix_pattern,
                                        p_response_buffer,
                                        response_length,
                                        &prefix_length);

                if (prefix_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // skip over the prefix
                p_response_buffer += prefix_index + prefix_length;
                response_length -= prefix_index + prefix_length;

                int match_length;
                int match_index;

                // Look for number
                match_index = re_match("\\d+",
                                       p_response_buffer,
                                       response_length,
                                       &match_length);

                if (match_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // Get number
                ublox_info.sim_lock_status =
                    static_cast<facility_lock_status_t>(
                        atoi(&p_response_buffer[match_index]));

                // Wait for OK response
                error = wHalErrorCode::BUSY;
            } while (false);
        }
    }

    return error;
}

/**
 * @brief Handler for +CPIN command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_sim_pin_status(char *   p_command_buffer,
                                           uint32_t command_length,
                                           char *   p_response_buffer,
                                           uint32_t response_length)
{
    wHalErrorCode error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error;
        }
        else
        {
            int match_length;
            int match_index;

            // Parse status
            match_index = re_match("\\+CPIN\\s*:\\s*READY",
                                   p_response_buffer,
                                   response_length,
                                   &match_length);

            if (match_index == RE_NO_MATCH_INDEX)
            {
                // Unhandled code
                error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
            }
            else
            {
                error = wHalErrorCode::BUSY;
            }
        }
    }

    return error;
}

/**
 * @brief Handler for +CCLK command response processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_real_time_clock_response(char *   p_command_buffer,
                                                     uint32_t command_length,
                                                     char *   p_response_buffer,
                                                     uint32_t response_length)
{
    wHalErrorCode error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error;
        }
        else
        {
            do
            {
                const char prefix_pattern[] = "\\+CCLK\\s*:\\s*\"";

                int        prefix_length;
                int        prefix_index;

                // Check if expected prefix has shown up
                prefix_index = re_match(prefix_pattern,
                                        p_response_buffer,
                                        response_length,
                                        &prefix_length);

                if (prefix_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // skip over the prefix
                p_response_buffer += prefix_index + prefix_length;
                response_length -= prefix_index + prefix_length;

                const uint32_t num_time_fields = 7;
                uint32_t       field_index;
                int            clk_field[num_time_fields];

                for (field_index = 0; field_index < num_time_fields;
                     field_index++)
                {
                    int match_length;
                    int match_index;

                    // Look for field, skipping over delimiters
                    match_index = re_match("\\-?\\d+[/,:\"]?",
                                           p_response_buffer,
                                           response_length,
                                           &match_length);

                    if (match_index == RE_NO_MATCH_INDEX)
                    {
                        break;
                    }

                    // Get field
                    clk_field[field_index] =
                        atoi(&p_response_buffer[match_index]);
                    p_response_buffer += match_index + match_length;
                    response_length -= match_index + match_length;
                }

                if (field_index != num_time_fields)
                {
                    break;
                }

                // In string form, year is only two digits representing
                // years since 2000. In the time structure, year is the
                // number of years since 1900
                const uint32_t base_year = 2000 - 1900;
                tm             time      = {0};

                time.tm_year             = clk_field[0] + base_year;
                time.tm_mon              = clk_field[1] - 1; // 0-based
                time.tm_mday             = clk_field[2];

                // The Time Zone information (last field) is expressed
                // in steps of 15 minutes
                int time_shift           = clk_field[6];
                time.tm_hour             = clk_field[3] - (time_shift / 4);
                time.tm_min = clk_field[4] - (15 * (time_shift % 4));
                time.tm_sec = clk_field[5];

                ublox_info.init_time_value = w_hal_rtc_timegm(&time);

                // Wait for OK response
                error                      = wHalErrorCode::BUSY;
            } while (false);
        }
    }

    return error;
}

/**
 * @brief Handler for +ULSTFILE on initialization time command response
 * processing
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode
handle_init_list_files_for_delete_response(char *   p_command_buffer,
                                           uint32_t command_length,
                                           char *   p_response_buffer,
                                           uint32_t response_length)
{
    wHalErrorCode error = wHalErrorCode::GSM_UNEXPECTED_RESPONSE;
    bool          error_code_valid;

    if (response_precheck(p_response_buffer,
                          response_length,
                          error,
                          error_code_valid))
    {
        if (error_code_valid)
        {
            return error;
        }
        else
        {
            do
            {
                const char prefix_pattern[] = "\\+ULSTFILE:\\s*";

                int        prefix_length;
                int        prefix_index;

                // Check if expected prefix has shown up
                prefix_index = re_match(prefix_pattern,
                                        p_response_buffer,
                                        response_length,
                                        &prefix_length);

                if (prefix_index == RE_NO_MATCH_INDEX)
                {
                    break;
                }

                // skip over the prefix
                p_response_buffer += prefix_index + prefix_length;
                response_length -= prefix_index + prefix_length;

                int len;
                int first_quote_index;

                // Check if filename has shown up
                first_quote_index =
                    re_match("\"", p_response_buffer, response_length, &len);

                if (first_quote_index == RE_NO_MATCH_INDEX)
                {
                    // No files to delete
                    init_tracker.has_files_to_delete = false;
                }
                else
                {
                    int end_quote_index =
                        re_match("\"",
                                 &p_response_buffer[first_quote_index + 1],
                                 response_length - (first_quote_index + 1),
                                 &len);

                    if (end_quote_index == RE_NO_MATCH_INDEX)
                    {
                        // No files to delete
                        init_tracker.has_files_to_delete = false;
                    }
                    else
                    {
                        // Increment by 1 since we started searching at
                        // offset 1
                        end_quote_index++;

                        int filename_length =
                            end_quote_index - first_quote_index + 1;

                        memcpy(scratch_buffer,
                               &p_response_buffer[first_quote_index],
                               filename_length);
                        scratch_buffer[filename_length] = NULL_TERMINATOR;
                    }
                }
                // Wait for OK response
                error = wHalErrorCode::BUSY;
            } while (false);
        }
    }

    return error;
}

/**
 * @brief Handler for +UDWNFILE command response prompt
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_download_prompt(char *   p_command_buffer,
                                            uint32_t command_length,
                                            char *   p_response_buffer,
                                            uint32_t response_length)
{
    if ((response_length == 1) &&
        (*p_response_buffer == DOWNLOAD_RESPONSE_CHARACTER))
    {
        // Sequence should be set up such that after this command response,
        // file data should be sent
        return wHalErrorCode::NO_ERROR;
    }
    else
    {
        // This is to handle potential URCs that may come in before prompt
        return handle_generic_response(p_command_buffer,
                                       command_length,
                                       p_response_buffer,
                                       response_length);
    }
}

/**
 * @brief On buffer transfer completion, increment counts, check if the buffer
 * needs to be released, and check if the required bytes for for +UDWNFILE has
 * been sent.
 */
static void write_transfer_completion(void)
{
    if (request_tracker.upload_buffer_size > 0)
    {
        handle_tracker_st *p_handle_tracker =
            &request_tracker.handle_trackers[request_tracker.upload_index];

        p_handle_tracker->uploaded_bytes += request_tracker.send_size;
        request_tracker.cmd_bytes_transferred += request_tracker.send_size;
        request_tracker.upload_buffer_transferred += request_tracker.send_size;

        if (request_tracker.upload_buffer_transferred ==
            request_tracker.upload_buffer_size)
        {
            // release buffer
            request_tracker.upload_index       = INVALID_HANDLE_TRACKER_INDEX;
            request_tracker.p_upload_buffer    = nullptr;
            request_tracker.upload_buffer_size = 0;
            request_tracker.upload_buffer_transferred = 0;
        }

        if (request_tracker.cmd_bytes_transferred == request_tracker.cmd_size)
        {
            request_tracker.cmd_size              = 0;
            request_tracker.cmd_bytes_transferred = 0;
        }
    }
}

/**
 * @brief Handler for completion of sending data for +UDWNFILE command
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_download_completion(char *   p_command_buffer,
                                                uint32_t command_length,
                                                char *   p_response_buffer,
                                                uint32_t response_length)
{
    wHalErrorCode error = handle_generic_response(p_command_buffer,
                                                  command_length,
                                                  p_response_buffer,
                                                  response_length);

    if (error == wHalErrorCode::NO_ERROR)
    {
        write_transfer_completion();
    }

    return error;
}

/**
 * @brief Handler for completion of deleting file on ublox filesystem
 *
 * @param p_command_buffer the command sent to the ublox module
 * @param command_length the length of the command string
 * @param p_response_buffer the response from the ublox module
 * @param response_length the length of the response string
 * @return wHalErrorCode BUSY if command not complete yet, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode handle_delete_file_response(char *   p_command_buffer,
                                                 uint32_t command_length,
                                                 char *   p_response_buffer,
                                                 uint32_t response_length)
{
    wHalErrorCode error = handle_generic_response(p_command_buffer,
                                                  command_length,
                                                  p_response_buffer,
                                                  response_length);

    if (error == wHalErrorCode::NO_ERROR)
    {
        // release handle
        uint8_t deleting_index = request_tracker.deleting_index;
        SYSTEM_ASSERT_NOT_EQUAL(deleting_index, INVALID_HANDLE_TRACKER_INDEX);

        // Clear tracker here
        request_tracker.handle_trackers[deleting_index].handle =
            INVALID_GSM_HANDLE;
        request_tracker.handle_trackers[deleting_index].filename[0] =
            NULL_TERMINATOR;

        request_tracker.deleting_index = INVALID_HANDLE_TRACKER_INDEX;
    }

    return error;
}

/**
 * @brief Check for response
 *
 * @param response_handler response handler for specific command
 * @return wHalErrorCode BUSY if response not fulfilled, NO_ERROR if
 * successful response received, GSM_ERROR if error response received,
 * GSM_UNEXPECTED_RESPONSE if unknown response received
 */
static wHalErrorCode check_for_response(ublox_response_func_t response_handler)
{

    wHalErrorCode status_error;

    status_error = w_hal_uart_check_write_status(GSM_UART_CHANNEL);

    switch (status_error)
    {
        case wHalErrorCode::UART_WRITE_IN_PROGRESS:
            // Still waiting for write data to be transferred
            return wHalErrorCode::BUSY;
        case wHalErrorCode::UART_WRITE_COMPLETE:
            w_hal_uart_clear_write_completion_status(GSM_UART_CHANNEL);
            if (response_handler == nullptr)
            {
                // This is a write transfer that is part of a larger +UDWNFILE
                // command
                write_transfer_completion();
                return wHalErrorCode::NO_ERROR;
            }
            // FALL-THROUGH
        case wHalErrorCode::UART_NO_ACTIVE_WRITE:
            break;
        default:
            SYSTEM_ASSERT_TRUE(false);
    }

    status_error = w_hal_uart_check_read_status(GSM_UART_CHANNEL);

    wHalErrorCode response_error;

    if (status_error == wHalErrorCode::UART_NO_ACTIVE_READ)
    {
        // Always read max length and abort when last line of response
        // has been received
        wHalErrorCode error =
            w_hal_uart_read_data(GSM_UART_CHANNEL,
                                 reinterpret_cast<uint8_t *>(response_buffer),
                                 BUFF_SIZE);

        // This would be an unhandled exception
        SYSTEM_ASSERT_NOT_EQUAL(error, wHalErrorCode::UART_READ_FAILED);
        SYSTEM_ASSERT_NOT_EQUAL(error, wHalErrorCode::BUSY);

        if (error != wHalErrorCode::UART_READ_COMPLETE)
        {
            return wHalErrorCode::BUSY;
        }

        // Check read status
        status_error = w_hal_uart_check_read_status(GSM_UART_CHANNEL);

        SYSTEM_ASSERT_EQUAL(status_error, wHalErrorCode::UART_READ_COMPLETE);
    }

    const wHalErrorCode valid_status_errors[] = {
        wHalErrorCode::UART_READ_IN_PROGRESS,
        wHalErrorCode::UART_READ_COMPLETE};
    SYSTEM_ASSERT_IN_SET(status_error,
                         valid_status_errors,
                         sizeof(valid_status_errors) / sizeof(wHalErrorCode));

    if (status_error == wHalErrorCode::UART_READ_COMPLETE)
    {
        w_hal_uart_clear_read_completion_status(GSM_UART_CHANNEL);
    }

    response_error                            = wHalErrorCode::BUSY;

    const wHalErrorCode valid_stop_statuses[] = {
        wHalErrorCode::UART_READ_STOPPED,
        wHalErrorCode::UART_READ_COMPLETE};

    // Search for the end
    uint32_t index;
    bool     found_response_terminator = false;
    bool     found_null_terminator     = false;
    for (index = command_tracker.response_scan_index; index < BUFF_SIZE;
         index++)
    {
        char response_char = response_buffer[index];

        // If null terminator is found, then there is nothing more to scan
        if (response_char == NULL_TERMINATOR)
        {
            found_null_terminator = true;
            break;
        }

        // If null terminator has not been seen, but response terminator has
        // been seen, then break
        if (found_response_terminator)
        {
            break;
        }

        // Check if character matches any of the possible accepted response
        // terminators
        for (uint32_t terminator_index = 0;
             terminator_index < NUM_RESPONSE_TERMINATORS;
             terminator_index++)
        {
            if (response_char ==
                command_tracker.response_terminator[terminator_index])
            {
                found_response_terminator = true;
                break;
            }
        }
    }

    command_tracker.response_scan_index = index;

    if (found_response_terminator)
    {
        response_error = response_handler(
            command_buffer,
            command_tracker.command_buffer_length,
            &response_buffer[command_tracker.response_processed_index],
            command_tracker.response_scan_index -
                command_tracker.response_processed_index);

        command_tracker.response_processed_index =
            command_tracker.response_scan_index;

        // BUSY code means no actual response information received
        if (response_error != wHalErrorCode::BUSY)
        {
            command_tracker.received_response = true;

            // Any error code will supersede NO_ERROR code
            if (command_tracker.response_error != wHalErrorCode::NO_ERROR)
            {
                command_tracker.response_error = response_error;
            }
        }

        if (command_tracker.received_response && found_null_terminator &&
            (status_error == wHalErrorCode::UART_READ_IN_PROGRESS))
        {
            // Try to stop read
            wHalErrorCode stop_status = w_hal_uart_stop_read(GSM_UART_CHANNEL);
            SYSTEM_ASSERT_IN_SET(stop_status,
                                 valid_stop_statuses,
                                 sizeof(valid_stop_statuses) /
                                     sizeof(wHalErrorCode));

            // If more characters came in after stopping the read,
            // then resume the read to get the remaining response
            if ((index < BUFF_SIZE) &&
                (response_buffer[index] != NULL_TERMINATOR))
            {
                // Since read needs to continue, flags need to be
                // adjusted to not move on to next command
                found_null_terminator = false;
                response_error        = wHalErrorCode::BUSY;

                // Search for the last character received
                uint32_t resume_index;
                for (resume_index = index; resume_index < BUFF_SIZE;
                     resume_index++)
                {
                    if (response_buffer[resume_index] == NULL_TERMINATOR)
                    {
                        break;
                    }
                }

                // Resume read from after last character
                w_hal_uart_read_data(
                    GSM_UART_CHANNEL,
                    reinterpret_cast<uint8_t *>(&response_buffer[resume_index]),
                    BUFF_SIZE - resume_index);
            }
        }
    }
    else if (index == BUFF_SIZE)
    {
        wHalErrorCode error = w_hal_uart_check_read_status(GSM_UART_CHANNEL);

        switch (error)
        {
            case wHalErrorCode::UART_READ_COMPLETE:
            {
                w_hal_uart_clear_read_completion_status(GSM_UART_CHANNEL);
                break;
            }
            case wHalErrorCode::UART_READ_IN_PROGRESS:
            {
                // Try to stop read
                wHalErrorCode stop_status =
                    w_hal_uart_stop_read(GSM_UART_CHANNEL);
                SYSTEM_ASSERT_IN_SET(stop_status,
                                     valid_stop_statuses,
                                     sizeof(valid_stop_statuses) /
                                         sizeof(wHalErrorCode));
                break;
            }
            default:
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::UART_NO_ACTIVE_READ);
                break;
            }
        }

        // Try to restart the read while keeping the portion that has not yet
        // been processed.
        index = BUFF_SIZE - command_tracker.response_processed_index;
        uint32_t read_resume_size = command_tracker.response_processed_index;

        // Keep the unprocessed portion of the buffer
        memcpy(response_buffer,
               &response_buffer[command_tracker.response_processed_index],
               index);
        memset(&response_buffer[index], 0, read_resume_size);

        command_tracker.response_processed_index = 0;
        command_tracker.response_scan_index      = index;

        // Resume read from after last character
        w_hal_uart_read_data(
            GSM_UART_CHANNEL,
            reinterpret_cast<uint8_t *>(&response_buffer[index]),
            read_resume_size);
    }

    // If response has been received and processed, reset tracker
    if (command_tracker.received_response && found_null_terminator &&
        (index == command_tracker.response_processed_index))
    {
        SYSTEM_ASSERT_EQUAL(index, command_tracker.response_scan_index);

        // Use response code from the line that gave actual
        // response information
        response_error = command_tracker.response_error;

        // If error, then leave the response buffer for further debug
        if (response_error == wHalErrorCode::NO_ERROR)
        {
            memset(response_buffer, 0, index);
        }
        else
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                              "Response error code: %u\n",
                              response_error);
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                              "Command buffer:\n%s\n",
                              command_buffer);
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                              "Response buffer:\n%s\n",
                              response_buffer);
        }
        command_tracker.response_error           = wHalErrorCode::NO_ERROR;
        command_tracker.received_response        = false;
        command_tracker.command_buffer_length    = 0;
        command_tracker.response_processed_index = 0;
        command_tracker.response_scan_index      = 0;

        // Always keep a read going on to make sure any URC is received
        wHalErrorCode error =
            w_hal_uart_read_data(GSM_UART_CHANNEL,
                                 reinterpret_cast<uint8_t *>(response_buffer),
                                 BUFF_SIZE);

        // This would be an unhandled exception
        SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::UART_READ_IN_PROGRESS);
    }
    else
    {
        response_error = wHalErrorCode::BUSY;
    }

    return response_error;
}

/**
 * @brief Send command to the ublox module over UART
 *
 * @tparam Args typename for array of set value args
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_command command (not including AT prefix)
 * @param length length of the command (not including null-terminator)
 * @param type AT command type
 * @param p_set_value_format parameter format string for SET AT command type
 * @param args arguments to set value format
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
template <typename... Args>
wHalErrorCode send_command(char *            p_command_buffer,
                           uint32_t          buffer_size,
                           const char *      p_command,
                           uint32_t          length,
                           at_command_type_t type,
                           const char *      p_set_value_format = "",
                           Args... set_value_args)
{
    uint32_t total_size    = 0;

    // Set up prefix
    uint32_t prefix_length = sizeof(COMMAND_PREFIX) - 1;
    SYSTEM_ASSERT_LT(prefix_length, buffer_size - total_size);
    memcpy(p_command_buffer, COMMAND_PREFIX, prefix_length);
    total_size += prefix_length;

    SYSTEM_ASSERT_LT(length, buffer_size - total_size);
    strncpy(&p_command_buffer[total_size], p_command, length);
    total_size += length;

    SYSTEM_ASSERT_GT(buffer_size - total_size, 1);
    switch (type)
    {
        case at_command_type_t::ACTION:
        {
            // No added parameters
            // needed here
            break;
        }
        case at_command_type_t::SET:
        {
            p_command_buffer[total_size] = SET_CHARACTER;
            total_size++;
        }
        // FALL-THROUGH
        case at_command_type_t::SET_NO_EQUAL:
        {
            uint32_t set_str_length = snprintf(&p_command_buffer[total_size],
                                               buffer_size - total_size,
                                               p_set_value_format,
                                               set_value_args...);
            SYSTEM_ASSERT_LT(set_str_length, buffer_size - total_size);
            total_size += set_str_length;
            break;
        }
        case at_command_type_t::READ:
        {
            p_command_buffer[total_size] = READ_CHARACTER;
            total_size++;
            break;
        }
        case at_command_type_t::TEST:
        {
            uint32_t test_str_length = sizeof(TEST_CHARACTERS) - 1;
            SYSTEM_ASSERT_LT(test_str_length, buffer_size - total_size);
            memcpy(&p_command_buffer[total_size],
                   TEST_CHARACTERS,
                   test_str_length);
            total_size += test_str_length;
            break;
        }
        default:
        {
            SYSTEM_ASSERT_TRUE(false);
            break;
        }
    }

    // Add carriage return to complete command
    SYSTEM_ASSERT_GT(buffer_size - total_size, 1);
    p_command_buffer[total_size] = S3_CHARACTER;
    total_size++;

    // Set length of the command buffer
    command_tracker.command_buffer_length = total_size;

    // Null-terminator (not sent over UART but used for comparison
    // against response)
    p_command_buffer[total_size]          = NULL_TERMINATOR;

    return w_hal_uart_write_data(GSM_UART_CHANNEL,
                                 reinterpret_cast<uint8_t *>(p_command_buffer),
                                 total_size);
}

/**
 * @brief Send command to the ublox module over UART
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode generic_send_command(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info)
{
    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value);
}

/**
 * @brief Send command to disable message waiting indicator URC
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode
disable_message_waiting_urc(char *                       p_command_buffer,
                            uint32_t                     buffer_size,
                            const ublox_command_info_st *p_info)
{
    // LARA-R6 does not support MT storage
    if (is_lara_R6_module())
    {
        return wHalErrorCode::GSM_SKIP_COMMAND;
    }

    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value);
}

/**
 * @brief Send command to the ublox module over UART to setup uart frame
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode send_uart_parity_setup(char *   p_command_buffer,
                                            uint32_t buffer_size,
                                            const ublox_command_info_st *p_info)
{
    if (is_lara_R6_module())
    {
        return wHalErrorCode::GSM_SKIP_COMMAND;
    }
    else
    {
        return send_command(p_command_buffer,
                            buffer_size,
                            p_info->p_command,
                            p_info->command_length,
                            p_info->type,
                            p_info->p_set_value);
    }
}

/**
 * @brief Send command to the ublox module over UART to set uart baud rate
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode send_uart_baud_setup(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info)
{
    uint32_t baud_rate = is_sara_module() ? SARA_MAX_BAUD_RATE : BAUD_RATE;

    // Incoming audio data rate plus margin cannot exceed baud rate
    SYSTEM_ASSERT_LTEQ((AUDIO_DATA_BIT_RATE * BAUD_MARGIN_FACTOR) /
                           BAUD_MARGIN_DIVISOR,
                       baud_rate);

    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value,
                        baud_rate);
}

/**
 * @brief Send command to the ublox module over UART to get signal quality
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode get_signal_quality(char *   p_command_buffer,
                                        uint32_t buffer_size,
                                        const ublox_command_info_st *p_info)
{
    if (is_sara_module())
    {
        // Workaround for SARA
        // SARA does not support AT+CESQ command, so skip this step
        return wHalErrorCode::GSM_SKIP_COMMAND;
    }
    else
    {
        // Send AT+CESQ command
        return send_command(p_command_buffer,
                            buffer_size,
                            p_info->p_command,
                            p_info->command_length,
                            p_info->type,
                            p_info->p_set_value);
    }
}

/**
 * @brief Set the apn name for the operator
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode
 */
static wHalErrorCode set_apn_name(char *                       p_command_buffer,
                                  uint32_t                     buffer_size,
                                  const ublox_command_info_st *p_info)
{
    // Send AT+CGDCONT or AT+UPSD command
    return send_command(
        p_command_buffer,
        buffer_size,
        p_info->p_command,
        p_info->command_length,
        p_info->type,
        p_info->p_set_value,
        OPERATOR_APNS[static_cast<int>(init_tracker.operator_type)]);
}

/**
 * @brief Send command to the ublox module over UART to set http server name
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode set_http_server_name(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info)
{
    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value,
                        server_info.p_server_name);
}

/**
 * @brief Send command to the ublox module over UART to set http server port
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode set_http_server_port(char *   p_command_buffer,
                                          uint32_t buffer_size,
                                          const ublox_command_info_st *p_info)
{
    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value,
                        server_info.port);
}

/**
 * @brief Send command to the ublox module over UART to write data to the
 * ublox filesystem
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode write_to_ublox_file(char *   p_command_buffer,
                                         uint32_t buffer_size,
                                         const ublox_command_info_st *p_info)
{
    uint8_t upload_index = request_tracker.upload_index;
    SYSTEM_ASSERT_NOT_EQUAL(upload_index, INVALID_HANDLE_TRACKER_INDEX);

    wGsmTransferHandle upload_handle =
        request_tracker.handle_trackers[upload_index].handle;
    SYSTEM_ASSERT_NOT_EQUAL(upload_handle, INVALID_GSM_HANDLE);

    char *p_upload_filename =
        request_tracker.handle_trackers[upload_index].filename;
    SYSTEM_ASSERT_NOT_EQUAL(p_upload_filename[0], NULL_TERMINATOR);

    SYSTEM_ASSERT_GT(request_tracker.upload_buffer_size, 0);
    SYSTEM_ASSERT_GT(request_tracker.cmd_size, 0);

    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value,
                        static_cast<uint32_t>(upload_handle),
                        p_upload_filename,
                        request_tracker.cmd_size);
}

/**
 * @brief Send write data to the ublox filesystem
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode
send_data_to_ublox_file(char *                       p_command_buffer,
                        uint32_t                     buffer_size,
                        const ublox_command_info_st *p_info)
{
    SYSTEM_ASSERT_GT(request_tracker.send_size, 0);

    return w_hal_uart_write_data(GSM_UART_CHANNEL,
                                 request_tracker.p_upload_buffer +
                                     request_tracker.upload_buffer_transferred,
                                 request_tracker.send_size);
}

/**
 * @brief Send post command data to the ublox filesystem
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode send_post_command(char *   p_command_buffer,
                                       uint32_t buffer_size,
                                       const ublox_command_info_st *p_info)
{
    uint8_t closing_index = request_tracker.closing_index;

    SYSTEM_ASSERT_NOT_EQUAL(closing_index, INVALID_HANDLE_TRACKER_INDEX);

    wGsmTransferHandle closing_handle =
        request_tracker.handle_trackers[closing_index].handle;
    SYSTEM_ASSERT_NOT_EQUAL(closing_handle, INVALID_GSM_HANDLE);

    char *p_closing_filename =
        request_tracker.handle_trackers[closing_index].filename;
    SYSTEM_ASSERT_NOT_EQUAL(p_closing_filename[0], NULL_TERMINATOR);

    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value,
                        static_cast<uint32_t>(closing_handle),
                        p_closing_filename,
                        p_closing_filename);
}

/**
 * @brief Send delete file command data to the ublox filesystem
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode
send_init_delete_file_command(char *                       p_command_buffer,
                              uint32_t                     buffer_size,
                              const ublox_command_info_st *p_info)
{

    if (init_tracker.has_files_to_delete)
    {
        // Send AT+UDELFILE command
        LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                          "Deleting file %s\n",
                          scratch_buffer);
        return send_command(p_command_buffer,
                            buffer_size,
                            p_info->p_command,
                            p_info->command_length,
                            p_info->type,
                            p_info->p_set_value,
                            scratch_buffer);
    }
    else
    {
        // No file to delete. Skip sending AT command
        return wHalErrorCode::GSM_SKIP_COMMAND;
    }
}

/**
 * @brief Send delete file command data to the ublox filesystem
 *
 * @param p_command_buffer command write buffer
 * @param buffer_size size of command buffer in bytes
 * @param p_info command information to prepare into write buffer
 * @return wHalErrorCode UART_WRITE_FAILED if failed to write, BUSY if
 * another write is occurring, UART_WRITE_COMPLETE if write completed,
 * NO_ERROR otherwise
 */
static wHalErrorCode
send_delete_file_command(char *                       p_command_buffer,
                         uint32_t                     buffer_size,
                         const ublox_command_info_st *p_info)
{
    uint8_t deleting_tracker_index = request_tracker.deleting_index;
    SYSTEM_ASSERT_NOT_EQUAL(deleting_tracker_index,
                            INVALID_HANDLE_TRACKER_INDEX);

    wGsmTransferHandle deleting_handle =
        request_tracker.handle_trackers[deleting_tracker_index].handle;
    SYSTEM_ASSERT_NOT_EQUAL(deleting_handle, INVALID_GSM_HANDLE);

    char *p_deleting_filename =
        request_tracker.handle_trackers[deleting_tracker_index].filename;
    SYSTEM_ASSERT_NOT_EQUAL(p_deleting_filename[0], NULL_TERMINATOR);

    return send_command(p_command_buffer,
                        buffer_size,
                        p_info->p_command,
                        p_info->command_length,
                        p_info->type,
                        p_info->p_set_value,
                        static_cast<uint32_t>(deleting_handle),
                        p_deleting_filename);
}

/**
 * @brief Send command sequence serially to the ublox module and
 * handle response after each command
 *
 * @param p_sequence Array of commands to issue
 * @param num_commands Number of commands in array
 */
static void send_sequence(const ublox_command_info_st *p_sequence,
                          uint32_t                     num_commands,
                          bool                         block_for_response)
{
    uint32_t index;
    for (index = command_sequence_tracker.current_index; index < num_commands;
         index++)
    {
        wHalErrorCode error;
        bool          break_from_loop = false;

        switch (command_tracker.command_state)
        {
            case command_state_t::NOT_ACTIVE:
            {
                // This portion is to handle URCs that may come before a
                // command has been sent
                do
                {
                    check_for_response(handle_generic_response);
                    error = w_hal_uart_check_read_status(GSM_UART_CHANNEL);
                } while ((block_for_response &&
                          (command_tracker.response_processed_index !=
                           command_tracker.response_scan_index)) ||
                         (error == wHalErrorCode::UART_READ_COMPLETE));

                if (error == wHalErrorCode::UART_NO_ACTIVE_READ)
                {
                    // Always read max length and abort when last line of
                    // response has been received
                    error = w_hal_uart_read_data(
                        GSM_UART_CHANNEL,
                        reinterpret_cast<uint8_t *>(response_buffer),
                        BUFF_SIZE);

                    // This would be an unhandled exception
                    SYSTEM_ASSERT_NOT_EQUAL(error,
                                            wHalErrorCode::UART_READ_FAILED);
                }

                command_tracker.command_state = command_state_t::SEND_COMMAND;
                // FALL-THROUGH
            }
            case command_state_t::SEND_COMMAND:
            {
                error =
                    p_sequence[index].command_send_func(command_buffer,
                                                        sizeof(command_buffer),
                                                        &p_sequence[index]);

                if (error == wHalErrorCode::GSM_SKIP_COMMAND)
                {
                    command_tracker.command_state = command_state_t::NOT_ACTIVE;
                    break;
                }

                const wHalErrorCode valid_errors[] = {
                    wHalErrorCode::UART_WRITE_COMPLETE,
                    wHalErrorCode::UART_WRITE_IN_PROGRESS};
                SYSTEM_ASSERT_IN_SET(error,
                                     valid_errors,
                                     sizeof(valid_errors) /
                                         sizeof(wHalErrorCode));

                memcpy(command_tracker.response_terminator,
                       p_sequence[index].response_terminator,
                       sizeof(p_sequence[index].response_terminator));
                command_tracker.command_state =
                    command_state_t::WAITING_FOR_RESPONSE;
                // FALL-THROUGH
            }
            case command_state_t::WAITING_FOR_RESPONSE:
            {
                do
                {
                    error = check_for_response(p_sequence[index].response_func);
                } while (block_for_response && (error == wHalErrorCode::BUSY));

                if (error == wHalErrorCode::BUSY)
                {
                    break_from_loop = true;
                }
                else
                {
                    command_tracker.command_state = command_state_t::NOT_ACTIVE;
                    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
                }
                break;
            }
            default:
            {
                SYSTEM_ASSERT_TRUE(false);
                break;
            }
        }

        if (break_from_loop)
        {
            break;
        }
    }

    command_sequence_tracker.current_index = index;

    // If all commands have been issued, sequence tracking can be cleared
    if (index == command_sequence_tracker.count)
    {
        command_sequence_tracker.p_sequence = nullptr;
    }
}

/**
 * @brief Set up an array of commands to be issued in order
 *
 * @param p_sequence Array of commands to issue
 * @param num_commands Number of commands in array
 */
void w_hal_gsm_setup_sequence(const ublox_command_info_st *p_sequence,
                              uint32_t                     num_commands)
{
    SYSTEM_ASSERT_EQUAL(command_sequence_tracker.p_sequence,
                        static_cast<const ublox_command_info_st *>(nullptr));

    command_sequence_tracker.p_sequence    = p_sequence;
    command_sequence_tracker.count         = num_commands;
    command_sequence_tracker.current_index = 0;
}

/**
 * @brief Get the apn sequence to use for set up
 *
 * @param p_apn_sequence [out] : The apn setup sequence
 * @param num_commands_in_apn_sequence [out] : The number of commands in the
 * sequence
 */
static void
w_hal_gsm_get_apn_sequence(const ublox_command_info_st *&p_apn_sequence,
                           uint32_t &num_commands_in_apn_sequence)
{
    if (is_lara_R6_module())
    {
        p_apn_sequence = external_pdp_apn_sequence;
        num_commands_in_apn_sequence =
            sizeof(external_pdp_apn_sequence) / sizeof(ublox_command_info_st);
    }
    else
    {
        p_apn_sequence = internal_pdp_apn_sequence;
        num_commands_in_apn_sequence =
            sizeof(internal_pdp_apn_sequence) / sizeof(ublox_command_info_st);
    }
}

/**
 * @brief Try to setup apn for specified operator
 *
 * @param op operator type
 * @return true if the apn setup was successful
 * @return false if apn setup was not successful
 */
static bool w_hal_gsm_try_apn(operator_t op)
{
    init_tracker.activation_error_code = ACTIVATION_ERROR_CODE_INVALID;
    init_tracker.operator_type         = op;

    const ublox_command_info_st *p_apn_sequence;
    uint32_t                     num_commands_in_apn_sequence;

    if (is_lara_R6_module())
    {
        p_apn_sequence = external_pdp_apn_sequence;
        num_commands_in_apn_sequence =
            sizeof(external_pdp_apn_sequence) / sizeof(ublox_command_info_st);
    }
    else
    {
        p_apn_sequence = internal_pdp_apn_sequence;
        num_commands_in_apn_sequence =
            sizeof(internal_pdp_apn_sequence) / sizeof(ublox_command_info_st);
    }

    // Setup sequence tracker
    w_hal_gsm_setup_sequence(p_apn_sequence, num_commands_in_apn_sequence);

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  true);

    // Wait for +UUPSDA URC or +CGACT response
    while (init_tracker.activation_error_code == ACTIVATION_ERROR_CODE_INVALID)
    {
        check_for_response(handle_generic_response);
    }

    // If activation not successful, try another operator
    if (init_tracker.activation_error_code != ACTIVATION_ERROR_CODE_NONE)
    {
        return false;
    }

    init_tracker.activation_error_code = ACTIVATION_ERROR_CODE_INVALID;

    // Run test sequence to confirm everything is set up correctly
    w_hal_gsm_setup_sequence(test_sequence,
                             sizeof(test_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  true);

    // Wait for +UUHTTPCR URC
    while (init_tracker.activation_error_code == ACTIVATION_ERROR_CODE_INVALID)
    {
        check_for_response(handle_generic_response);
    }

    // Check test sequence result here
    if (init_tracker.activation_error_code == ACTIVATION_ERROR_CODE_NONE)
    {
        // Successful, so done finding the appropriate operator
        return true;
    }
    else
    {
        return false;
    }
}

/**
 * @brief Find and set up the APN that works with SIM
 */
static void w_hal_gsm_find_apn()
{
    // First try apn from detected operator
    if (init_tracker.operator_type != operator_t::NUM_OPERATORS)
    {
        if (w_hal_gsm_try_apn(init_tracker.operator_type))
        {
            return;
        }
    }

    do
    {
        operator_t op;
        for (op = operator_t::FIRST; op < operator_t::NUM_OPERATORS;
             op = static_cast<operator_t>(static_cast<int>(op) + 1))
        {
            if (w_hal_gsm_try_apn(op))
            {
                break;
            }
        }
    } while (init_tracker.activation_error_code != ACTIVATION_ERROR_CODE_NONE);
}

/**
 * @brief Keep sending AT command until device responds with OK
 *
 * @return wHalErrorCode NO_ERROR
 */
static wHalErrorCode w_hal_gsm_wait_for_modem_ready()
{
    static char   init_command[] = "AT\r";
    wHalErrorCode error;
    int           baud_rate_index         = 0;
    int           number_of_tries_at_baud = 0;
    const int     MAX_TRIES_PER_BAUD      = 10; // 1 second of time

    // Always wait for at least one second to avoid glitches in CTS
    w_hal_system_delay(1);

    // Wait for CTS to clear before issuing AT commands
    int cts_value = 1;
    while (cts_value)
    {
        error = w_hal_uart_check_cts(GSM_UART_CHANNEL, cts_value);
        SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
    }
#if defined(BOARD_FTHR_REVA)
    // Re-setup flow control
    error = w_hal_uart_set_flow_control(GSM_UART_CHANNEL, true);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
#endif

    error = w_hal_uart_read_data(GSM_UART_CHANNEL,
                                 reinterpret_cast<uint8_t *>(response_buffer),
                                 BUFF_SIZE);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::UART_READ_IN_PROGRESS);

    while (true)
    {
        error = w_hal_uart_write_data(GSM_UART_CHANNEL,
                                      reinterpret_cast<uint8_t *>(init_command),
                                      sizeof(init_command) - 1);
        SYSTEM_ASSERT_NOT_EQUAL(error, wHalErrorCode::UART_WRITE_FAILED);
        SYSTEM_ASSERT_NOT_EQUAL(error, wHalErrorCode::BUSY);

        // This should be enough time for command to go out and get a
        // response
        w_hal_system_delay_ms(100);

        error = w_hal_uart_check_write_status(GSM_UART_CHANNEL);
        SYSTEM_ASSERT_NOT_EQUAL(error, wHalErrorCode::UART_WRITE_IN_PROGRESS);

        if (error == wHalErrorCode::UART_WRITE_COMPLETE)
        {
            w_hal_uart_clear_write_completion_status(GSM_UART_CHANNEL);
        }

        // Got some response?
        if (response_buffer[0] != NULL_TERMINATOR)
        {
            bool done = is_response_OK(response_buffer, BUFF_SIZE);

            error     = w_hal_uart_stop_read(GSM_UART_CHANNEL);
            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::UART_READ_STOPPED);
            memset(response_buffer, 0, sizeof(response_buffer));

            if (done)
            {
                break;
            }

            // restart read
            error = w_hal_uart_read_data(
                GSM_UART_CHANNEL,
                reinterpret_cast<uint8_t *>(response_buffer),
                BUFF_SIZE);
            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::UART_READ_IN_PROGRESS);
        }
        else
        {
            if (++number_of_tries_at_baud >= MAX_TRIES_PER_BAUD)
            {
                number_of_tries_at_baud = 0;

                // stop outstanding read so baud rate can be changed
                error = w_hal_uart_stop_read(GSM_UART_CHANNEL);
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::UART_READ_STOPPED);
                memset(response_buffer, 0, sizeof(response_buffer));

                // Select next baud rate
                if (++baud_rate_index >= NUM_INIT_BAUD_RATES_TO_TRY)
                {
                    baud_rate_index = 0;
                }
                int next_baud_rate = init_bauds_rates_to_try[baud_rate_index];

                // Don't log these messages as it will overflow the log
                printf("Try switching to baud rate %d\n", next_baud_rate);

                // Change UART to use next baud rate
                error =
                    w_hal_uart_set_baud_rate(GSM_UART_CHANNEL, next_baud_rate);
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

                // restart read that was previously halted
                error = w_hal_uart_read_data(
                    GSM_UART_CHANNEL,
                    reinterpret_cast<uint8_t *>(response_buffer),
                    BUFF_SIZE);
                SYSTEM_ASSERT_EQUAL(error,
                                    wHalErrorCode::UART_READ_IN_PROGRESS);
            }
        }
    }

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Initialize GSM module
 *
 * @return wHalErrorCode NO_ERROR if successful, error code otherwise
 */
wHalErrorCode w_hal_gsm_init()
{
    static_assert(
        ((AUDIO_DATA_BIT_RATE * BAUD_MARGIN_FACTOR) / BAUD_MARGIN_DIVISOR) <=
            BAUD_RATE,
        "Incoming audio data rate plus margin cannot exceed baud rate");

    command_tracker.command_state         = command_state_t::NOT_ACTIVE;
    command_tracker.result_code_format    = at_result_code_format_t::DISABLED;
    command_tracker.received_response     = false;
    command_tracker.response_error        = wHalErrorCode::NO_ERROR;
    command_tracker.command_buffer_length = 0;
    command_tracker.response_processed_index = 0;
    command_tracker.response_scan_index      = 0;

    for (uint32_t index = 0; index < MAX_HANDLE_TRACKERS; index++)
    {
        request_tracker.handle_trackers[index].handle = INVALID_GSM_HANDLE;
        request_tracker.handle_trackers[index].expected_upload_bytes = 0;
        request_tracker.handle_trackers[index].uploaded_bytes        = 0;
        memset(request_tracker.handle_trackers[index].filename,
               NULL_TERMINATOR,
               MAX_FILENAME_LENGTH);
    }

    request_tracker.deleting_index            = INVALID_HANDLE_TRACKER_INDEX;
    request_tracker.closing_index             = INVALID_HANDLE_TRACKER_INDEX;
    request_tracker.upload_index              = INVALID_HANDLE_TRACKER_INDEX;
    request_tracker.p_upload_buffer           = nullptr;
    request_tracker.upload_buffer_size        = 0;
    request_tracker.upload_buffer_transferred = 0;
    request_tracker.cmd_size                  = 0;
    request_tracker.cmd_bytes_transferred     = 0;
    request_tracker.closing_queue_head        = 0;
    request_tracker.closing_queue_tail        = 0;

    request_tracker.deleting_queue_head       = 0;
    request_tracker.deleting_queue_tail       = 0;

    init_tracker.activation_error_code        = 0;
    init_tracker.done                         = false;
    init_tracker.activation_needed            = true;
    init_tracker.has_files_to_delete          = false;
    init_tracker.operator_type                = operator_t::NUM_OPERATORS;

    memset(&ublox_info, 0, sizeof(ublox_info));
    ublox_info.operator_mode = operator_mode_t::DEREGISTER;

    memset(command_buffer, 0, sizeof(command_buffer));
    memset(response_buffer, 0, sizeof(response_buffer));
    memset(scratch_buffer, 0, sizeof(scratch_buffer));

    wHalErrorCode error;

    // Setup for the  channel
    error = w_hal_uart_init(GSM_UART_CHANNEL, INITIAL_BAUD_RATE);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
    error = w_hal_uart_set_data_bits(GSM_UART_CHANNEL, 8);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
    error = w_hal_uart_set_stop_bits(GSM_UART_CHANNEL,
                                     whal_uart_stop_bits::ONE_BIT);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
    error =
        w_hal_uart_set_parity_bits(GSM_UART_CHANNEL, whal_uart_parity::NONE);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
    error = w_hal_uart_set_flow_control(GSM_UART_CHANNEL, true);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    whal_voltage_select voltage_select;
#if defined(BOARD_WS_Rev1)
    voltage_select = whal_voltage_select::VOLTAGE_1V8;
#else
    voltage_select = whal_voltage_select::VOLTAGE_3V3;
#endif
    error = w_hal_uart_set_voltage(GSM_UART_CHANNEL, voltage_select);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    error = w_hal_uart_flush(GSM_UART_CHANNEL);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    // Reset the ublox module
    w_hal_gsm_reset();

    // Wait for gsm ready
    w_hal_gsm_wait_for_modem_ready();

    // Setup sequence tracker
    w_hal_gsm_setup_sequence(init_sequence,
                             sizeof(init_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  true);

    // Setup check registration tracker
    w_hal_gsm_setup_sequence(check_registration_sequence,
                             sizeof(check_registration_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  true);

    // If there are any anomalies with operator setup, try to
    // register
    tm tm_struct;
    gmtime_r(&ublox_info.init_time_value, &tm_struct);
    if ((ublox_info.operator_mode != operator_mode_t::AUTOMATIC) ||
        (strlen(ublox_info.operator_name) == 0) ||
        ((TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year)) <= 2020))
    {
        // Remove registration from network
        w_hal_gsm_setup_sequence(manual_deregistration_sequence,
                                 sizeof(manual_deregistration_sequence) /
                                     sizeof(ublox_command_info_st));

        send_sequence(command_sequence_tracker.p_sequence,
                      command_sequence_tracker.count,
                      true);

        // Wait for URC
        while (ublox_info.network.registration_status !=
               registration_status_t::NOT_REGISTERED)
        {
            check_for_response(handle_generic_response);
        }

        // Re-register
        w_hal_gsm_setup_sequence(manual_registration_sequence,
                                 sizeof(manual_registration_sequence) /
                                     sizeof(ublox_command_info_st));

        send_sequence(command_sequence_tracker.p_sequence,
                      command_sequence_tracker.count,
                      true);

        // Wait for URC
        while (ublox_info.network.registration_status !=
               registration_status_t::REGISTERED)
        {
            check_for_response(handle_generic_response);
        }

        // Check registration again
        w_hal_gsm_setup_sequence(check_registration_sequence,
                                 sizeof(check_registration_sequence) /
                                     sizeof(ublox_command_info_st));

        send_sequence(command_sequence_tracker.p_sequence,
                      command_sequence_tracker.count,
                      true);
    }

    // Run cleanup sequence until files are deleted
    init_tracker.has_files_to_delete = true;
    while (init_tracker.has_files_to_delete)
    {
        w_hal_gsm_setup_sequence(init_file_cleanup_sequence,
                                 sizeof(init_file_cleanup_sequence) /
                                     sizeof(ublox_command_info_st));

        send_sequence(command_sequence_tracker.p_sequence,
                      command_sequence_tracker.count,
                      true);
    }

    // Find the right operator and set the appropriate APN
    w_hal_gsm_find_apn();

    // Run cleanup sequence until files are deleted
    init_tracker.has_files_to_delete = true;
    while (init_tracker.has_files_to_delete)
    {
        w_hal_gsm_setup_sequence(init_file_cleanup_sequence,
                                 sizeof(init_file_cleanup_sequence) /
                                     sizeof(ublox_command_info_st));

        send_sequence(command_sequence_tracker.p_sequence,
                      command_sequence_tracker.count,
                      true);
    }

    // Setup http profile
    w_hal_gsm_setup_sequence(http_init_profile_sequence,
                             sizeof(http_init_profile_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  true);

    // Get the latest time as the last step
    w_hal_gsm_setup_sequence(get_time_sequence,
                             sizeof(get_time_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  true);

    init_tracker.done = true;

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Get time value that was read during initialization
 *
 * @return time_t the time value in GMT
 */
time_t w_hal_gsm_get_init_time()
{
    return ublox_info.init_time_value;
}

/**
 * @brief Get tracker index for gsm handle
 *
 * @param handle handle for open post request
 * @return tracker index for gsm handle, MAX_HANDLE_TRACKERS otherwise
 */
static uint8_t w_hal_gsm_get_tracker_index(wGsmTransferHandle handle)
{
    if (handle == INVALID_GSM_HANDLE)
    {
        return MAX_HANDLE_TRACKERS;
    }

    // Check if handle is a valid handle
    uint32_t index;
    for (index = 0; index < MAX_HANDLE_TRACKERS; index++)
    {
        if (request_tracker.handle_trackers[index].handle == handle)
        {
            return index;
        }
    }

    return MAX_HANDLE_TRACKERS;
}

/**
 * @brief Get the next transfer size to send over to the GSM
 *
 * @param p_handle_tracker handle tracker
 * @return uint32_t the size of the next transfer
 */
static uint32_t get_next_transfer_size(handle_tracker_st *p_handle_tracker)
{
    uint32_t size = std::min(request_tracker.upload_buffer_size -
                                 request_tracker.upload_buffer_transferred,
                             request_tracker.cmd_size -
                                 request_tracker.cmd_bytes_transferred);
    size          = std::min(size,
                    p_handle_tracker->expected_upload_bytes -
                        p_handle_tracker->uploaded_bytes);

    return size;
}

/**
 * @brief Check if buffer needs to be uploaded for file
 */
static void w_hal_gsm_check_file_upload()
{
    if (command_sequence_tracker.p_sequence != nullptr)
    {
        // Current sequence is active
        return;
    }

    // None of the handles match argument handle?
    uint8_t tracker_index = request_tracker.upload_index;
    if (tracker_index == INVALID_HANDLE_TRACKER_INDEX)
    {
        return;
    }

    // No buffer available to transfer
    if (request_tracker.upload_buffer_transferred ==
        request_tracker.upload_buffer_size)
    {
        return;
    }

    handle_tracker_st *p_handle_tracker =
        &request_tracker.handle_trackers[tracker_index];

    if (p_handle_tracker->expected_upload_bytes == INVALID_GSM_UPLOAD_SIZE)
    {
        request_tracker.cmd_size = request_tracker.upload_buffer_size;
        request_tracker.cmd_bytes_transferred = 0;
        request_tracker.send_size = request_tracker.upload_buffer_size;

        // Setup sequence tracker
        w_hal_gsm_setup_sequence(file_send_sequence,
                                 sizeof(file_send_sequence) /
                                     sizeof(ublox_command_info_st));
    }
    else if (request_tracker.cmd_bytes_transferred == 0)
    {
        const ublox_command_info_st *p_sequence;
        uint32_t                     sequence_count;

        uint32_t                     remaining_bytes_in_file =
            static_cast<uint32_t>(p_handle_tracker->expected_upload_bytes -
                                  p_handle_tracker->uploaded_bytes);

        request_tracker.cmd_size =
            std::min(remaining_bytes_in_file, UDWNFILE_MAX_TRANSFER);
        if ((request_tracker.cmd_size == remaining_bytes_in_file) &&
            ((request_tracker.upload_buffer_size -
              request_tracker.upload_buffer_transferred) >=
             remaining_bytes_in_file))
        {
            // Send command and wait for download completion
            p_sequence = file_send_sequence;
            sequence_count =
                sizeof(file_send_sequence) / sizeof(ublox_command_info_st);
        }
        else
        {
            p_sequence     = file_first_portion_send_sequence;
            sequence_count = sizeof(file_first_portion_send_sequence) /
                             sizeof(ublox_command_info_st);
        }
        request_tracker.cmd_bytes_transferred = 0;

        request_tracker.send_size = get_next_transfer_size(p_handle_tracker);
        SYSTEM_ASSERT_NOT_EQUAL(request_tracker.send_size, 0);

        // Send command and first portion of data. No response is
        // expected.
        w_hal_gsm_setup_sequence(p_sequence, sequence_count);
    }
    else
    {
        request_tracker.send_size = get_next_transfer_size(p_handle_tracker);
        SYSTEM_ASSERT_NOT_EQUAL(request_tracker.send_size, 0);

        SYSTEM_ASSERT_LTEQ(request_tracker.cmd_bytes_transferred +
                               request_tracker.send_size,
                           request_tracker.cmd_size);

        if (request_tracker.cmd_bytes_transferred + request_tracker.send_size ==
            request_tracker.cmd_size)
        {
            // Just send last portion of data. A response is expected.
            w_hal_gsm_setup_sequence(file_last_portion_send_sequence,
                                     sizeof(file_last_portion_send_sequence) /
                                         sizeof(ublox_command_info_st));
        }
        else
        {
            // Just send data. No response is expected.
            w_hal_gsm_setup_sequence(file_portion_send_sequence,
                                     sizeof(file_portion_send_sequence) /
                                         sizeof(ublox_command_info_st));
        }
    }

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  false);
}

/**
 * @brief Check if file that has been posted can now be deleted
 */
static void w_hal_gsm_check_file_cleanup()
{
    if (command_sequence_tracker.p_sequence != nullptr)
    {
        // Current sequence is active
        return;
    }

    if (request_tracker.cmd_bytes_transferred != request_tracker.cmd_size)
    {
        // Can't issue delete file in between file transfers
        return;
    }

    if (request_tracker.deleting_queue_head ==
        request_tracker.deleting_queue_tail)
    {
        // Nothing to process here
        return;
    }

    // Dequeue tracker index
    uint8_t tracker_index =
        request_tracker.deleting_queue[request_tracker.deleting_queue_head];
    if (++request_tracker.deleting_queue_head == MAX_HANDLE_TRACKERS + 1)
    {
        request_tracker.deleting_queue_head = 0;
    }

    request_tracker.deleting_index = tracker_index;

    // Setup sequence tracker for file cleanup
    w_hal_gsm_setup_sequence(file_cleanup_sequence,
                             sizeof(file_cleanup_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  false);
}

/**
 * @brief Check if reactivation of PDP context is needed
 */
static void w_hal_gsm_check_reactivation()
{
    if (command_sequence_tracker.p_sequence != nullptr)
    {
        // Current sequence is active
        return;
    }

    if (request_tracker.cmd_bytes_transferred != request_tracker.cmd_size)
    {
        // Can't issue command in between file transfers
        return;
    }

    // Is reactivation not necessary?
    if (!init_tracker.activation_needed)
    {
        return;
    }

    const ublox_command_info_st *p_apn_sequence;
    uint32_t                     num_commands_in_apn_sequence;
    w_hal_gsm_get_apn_sequence(p_apn_sequence, num_commands_in_apn_sequence);

    // Setup sequence tracker
    w_hal_gsm_setup_sequence(p_apn_sequence, num_commands_in_apn_sequence);

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  false);
}

/**
 * @brief Check if file needs to be posted
 */
static void w_hal_gsm_check_handle_close()
{
    w_hal_gsm_check_reactivation();
    w_hal_gsm_check_file_cleanup();
    w_hal_gsm_check_file_upload();

    if (command_sequence_tracker.p_sequence != nullptr)
    {
        // Current sequence is active
        return;
    }

    if (request_tracker.cmd_bytes_transferred != request_tracker.cmd_size)
    {
        // Can't issue delete file in between file transfers
        return;
    }

    if (request_tracker.closing_index != INVALID_HANDLE_TRACKER_INDEX)
    {
        // Closing another file already
        return;
    }

    if (request_tracker.closing_queue_head ==
        request_tracker.closing_queue_tail)
    {
        // Nothing to process here
        return;
    }

    // Dequeue tracker index
    uint8_t tracker_index =
        request_tracker.closing_queue[request_tracker.closing_queue_head];
    if (++request_tracker.closing_queue_head == MAX_HANDLE_TRACKERS + 1)
    {
        request_tracker.closing_queue_head = 0;
    }

    request_tracker.closing_index = tracker_index;

    // Setup sequence tracker
    w_hal_gsm_setup_sequence(http_post_sequence,
                             sizeof(http_post_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  false);
}

/**
 * @brief Open a post request to be performed
 *
 * @param p_file_name : file name for post request
 * @param handle [out] : handle for open post request
 * @param total_size : total size of all the transfers (optional)
 * @return wHalErrorCode GSM_TRANSFER_NO_HANDLE_AVAILABLE if no handle
 * available. NO_ERROR otherwise.
 */
wHalErrorCode w_hal_gsm_open_post_request(const char *        p_file_name,
                                          wGsmTransferHandle &handle,
                                          int                 total_size)
{
    // Empty filename not valid
    SYSTEM_ASSERT_NOT_EQUAL(p_file_name, static_cast<const char *>(nullptr));
    SYSTEM_ASSERT_NOT_EQUAL(p_file_name[0], NULL_TERMINATOR);

    w_hal_gsm_check_file_cleanup();
    w_hal_gsm_check_handle_close();
    w_hal_gsm_check_file_upload();

    uint32_t index;
    for (index = 0; index < MAX_HANDLE_TRACKERS; index++)
    {
        if (request_tracker.handle_trackers[index].handle == INVALID_GSM_HANDLE)
        {
            break;
        }
    }

    // Ran out of handles?
    if (index == MAX_HANDLE_TRACKERS)
    {
        return wHalErrorCode::GSM_TRANSFER_NO_HANDLE_AVAILABLE;
    }

    handle = w_hal_rtc_get_time();
    SYSTEM_ASSERT_NOT_EQUAL(handle, INVALID_GSM_HANDLE);

    request_tracker.handle_trackers[index].handle                = handle;
    request_tracker.handle_trackers[index].expected_upload_bytes = total_size;
    request_tracker.handle_trackers[index].uploaded_bytes        = 0;

    // File name length does not include NULL character
    uint32_t file_name_length = strlen(p_file_name) + 1;
    SYSTEM_ASSERT_LT(file_name_length, MAX_FILENAME_LENGTH);
    strcpy(request_tracker.handle_trackers[index].filename, p_file_name);

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Add data to post request
 *
 * @param p_buffer buffer data to be transferred
 * @param size size of buffer data
 * @param handle handle for open post request
 * @return wHalErrorCode BUSY if request cannot be serviced now,
 * GSM_INVALID_HANDLE if handle is not open or is invalid, NO_ERROR
 * otherwise
 */
wHalErrorCode w_hal_gsm_upload(const uint8_t *    p_buffer,
                               uint32_t           size,
                               wGsmTransferHandle handle)
{
    w_hal_gsm_check_file_cleanup();
    w_hal_gsm_check_handle_close();
    w_hal_gsm_check_file_upload();

    // If sequence is ongoing, reject request
    if (command_sequence_tracker.p_sequence != nullptr)
    {
        return wHalErrorCode::BUSY;
    }

    // None of the handles match argument handle?
    uint8_t tracker_index = w_hal_gsm_get_tracker_index(handle);
    if (tracker_index == INVALID_HANDLE_TRACKER_INDEX)
    {
        return wHalErrorCode::GSM_INVALID_HANDLE;
    }

    request_tracker.upload_index              = tracker_index;
    request_tracker.p_upload_buffer           = const_cast<uint8_t *>(p_buffer);
    request_tracker.upload_buffer_size        = size;
    request_tracker.upload_buffer_transferred = 0;

    w_hal_gsm_check_file_upload();

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Check if post request for handle is actively uploading
 *
 * @param handle handle for open post request
 * @return true if post request is still open and upload is happening for
 * handle
 * @return false otherwise
 */
bool w_hal_gsm_check_active_upload(wGsmTransferHandle handle)
{
    uint8_t            upload_index  = request_tracker.upload_index;
    wGsmTransferHandle upload_handle = INVALID_GSM_HANDLE;
    if (upload_index != INVALID_HANDLE_TRACKER_INDEX)
    {
        upload_handle = request_tracker.handle_trackers[upload_index].handle;
    }

    return (handle == upload_handle) &&
           (request_tracker.upload_buffer_size != 0);
}

/**
 * @brief Close post request for handle
 *
 * @param handle handle for open post request
 * @return wHalErrorCode BUSY if hal is busy, NO_ERROR otherwise
 */
wHalErrorCode w_hal_gsm_close_post_request(wGsmTransferHandle handle)
{
    // None of the active handles match argument handle?
    uint8_t tracker_index = w_hal_gsm_get_tracker_index(handle);
    if (tracker_index == INVALID_HANDLE_TRACKER_INDEX)
    {
        return wHalErrorCode::GSM_INVALID_HANDLE;
    }

    // We should have no more data to send
    if (request_tracker.handle_trackers[tracker_index].expected_upload_bytes !=
        INVALID_GSM_UPLOAD_SIZE)
    {
        SYSTEM_ASSERT_EQUAL(
            request_tracker.handle_trackers[tracker_index].uploaded_bytes,
            static_cast<uint32_t>(request_tracker.handle_trackers[tracker_index]
                                      .expected_upload_bytes));
    }

    request_tracker.closing_queue[request_tracker.closing_queue_tail] =
        tracker_index;
    if (++request_tracker.closing_queue_tail == MAX_HANDLE_TRACKERS + 1)
    {
        request_tracker.closing_queue_tail = 0;
    }
    SYSTEM_ASSERT_NOT_EQUAL(request_tracker.closing_queue_head,
                            request_tracker.closing_queue_tail);

    w_hal_gsm_check_handle_close();

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Check if post request for handle is not open
 *
 * @param handle handle for open post request
 * @return true if post request is still active
 * @return false if post request does not exist or has closed
 */
bool w_hal_gsm_check_post_request_closed(wGsmTransferHandle handle)
{
    uint8_t            closing_index  = request_tracker.closing_index;
    wGsmTransferHandle closing_handle = INVALID_GSM_HANDLE;
    if (closing_index != INVALID_HANDLE_TRACKER_INDEX)
    {
        closing_handle = request_tracker.handle_trackers[closing_index].handle;
    }

    uint8_t            deleting_index  = request_tracker.deleting_index;
    wGsmTransferHandle deleting_handle = INVALID_GSM_HANDLE;
    if (deleting_index != INVALID_HANDLE_TRACKER_INDEX)
    {
        deleting_handle =
            request_tracker.handle_trackers[deleting_index].handle;
    }

    bool    closing_handle_queued  = false;
    bool    deleting_handle_queued = false;
    uint8_t tracker_index          = w_hal_gsm_get_tracker_index(handle);
    if (tracker_index != INVALID_HANDLE_TRACKER_INDEX)
    {
        for (uint8_t head = request_tracker.closing_queue_head;
             head != request_tracker.closing_queue_tail;)
        {
            if (tracker_index == request_tracker.closing_queue[head])
            {
                closing_handle_queued = true;
                break;
            }

            if (++head == MAX_HANDLE_TRACKERS + 1)
            {
                head = 0;
            }
        }

        for (uint8_t head = request_tracker.deleting_queue_head;
             head != request_tracker.deleting_queue_tail;)
        {
            if (tracker_index == request_tracker.deleting_queue[head])
            {
                deleting_handle_queued = true;
                break;
            }

            if (++head == MAX_HANDLE_TRACKERS + 1)
            {
                head = 0;
            }
        }
    }

    return (tracker_index == INVALID_HANDLE_TRACKER_INDEX) ||
           (handle == closing_handle) || (handle == deleting_handle) ||
           closing_handle_queued || deleting_handle_queued;
}

/**
 * @brief Run background activities for GSM HAL
 *
 * @return wHalErrorCode BUSY if there is work to be done, NO_ERROR
 * otherwise
 */
wHalErrorCode w_hal_gsm_handler()
{
    wHalErrorCode error = wHalErrorCode::NO_ERROR;

    if (command_sequence_tracker.p_sequence != nullptr)
    {
        send_sequence(command_sequence_tracker.p_sequence,
                      command_sequence_tracker.count,
                      false);
    }
    else
    {
        check_for_response(handle_generic_response);

        w_hal_gsm_check_file_cleanup();
        w_hal_gsm_check_handle_close();
        w_hal_gsm_check_file_upload();
    }

    // If there was some work needed, a sequence would have been
    // triggered
    if (command_sequence_tracker.p_sequence != nullptr)
    {
        error = wHalErrorCode::BUSY;
    }

    return error;
}

/**
 * @brief Print GSM Information obtained during Initialization
 */
void w_hal_gsm_print_info()
{
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "Modem Manufacturer Name: %s, Model Name: %s\n",
                      ublox_info.manufacturer_name,
                      ublox_info.model_name);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "Modem FW Version: %s, Modem and App Version: %s\n",
                      ublox_info.fw_version,
                      ublox_info.modem_application_version);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP, "IMEI: %s\n", ublox_info.imei);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "GPRS attachment state: %d\n",
                      ublox_info.gprs_attachment);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "Operator Mode: %d, Format: %d, Name: %s, "
                      "Type detected: %d\n",
                      ublox_info.operator_mode,
                      ublox_info.operator_format,
                      ublox_info.operator_name,
                      init_tracker.operator_type);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "Reg URC Cfg: %d, Status: %d, LAC: %s, "
                      "Cell ID: %s, RAT Status: %d\n",
                      ublox_info.network.registration_urc_config,
                      ublox_info.network.registration_status,
                      ublox_info.network.location_area_code,
                      ublox_info.network.cell_id,
                      ublox_info.network.radio_access_tech_status);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "GPRS Reg URC Cfg: %d, Status: %d, LAC: %s, "
                      "Cell ID: %s, RAT Status: %d\n",
                      ublox_info.gprs_network.registration_urc_config,
                      ublox_info.gprs_network.registration_status,
                      ublox_info.gprs_network.location_area_code,
                      ublox_info.gprs_network.cell_id,
                      ublox_info.gprs_network.radio_access_tech_status);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "EPS Reg URC Cfg: %d, Status: %d, LAC: %s, "
                      "Cell ID: %s, RAT Status: %d\n",
                      ublox_info.eps_network.registration_urc_config,
                      ublox_info.eps_network.registration_status,
                      ublox_info.eps_network.location_area_code,
                      ublox_info.eps_network.cell_id,
                      ublox_info.eps_network.radio_access_tech_status);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "RSSI index: %d, BER: %d, RSCP: %d, "
                      "ECN0 :%d, RSRQ: %d, RSRP: %d\n",
                      ublox_info.signal_quality.rxlev,
                      ublox_info.signal_quality.ber,
                      ublox_info.signal_quality.rscp,
                      ublox_info.signal_quality.ecn0,
                      ublox_info.signal_quality.rsrq,
                      ublox_info.signal_quality.rsrp);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "Modem Power Saving Mode: %d\n",
                      ublox_info.power_saving_mode);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "Sim Lock Status: %d\n",
                      ublox_info.sim_lock_status);

    tm tm_struct;
    gmtime_r(&ublox_info.init_time_value, &tm_struct);
    LOG_MSG_WITH_ARGS(TraceFile::W_HAL_GSM_CPP,
                      "Start Time: %04d/%02d/%02d_%02d:%02d:%02d\n",
                      TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
                      TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
                      tm_struct.tm_mday,
                      tm_struct.tm_hour,
                      tm_struct.tm_min,
                      tm_struct.tm_sec);
}

/**
 * @brief This will teardown the GSM module and set it to minimum functionality
 * mode
 */
void w_hal_gsm_teardown()
{
    wHalErrorCode error = wHalErrorCode::BUSY;

    while (error == wHalErrorCode::BUSY)
    {
        error = w_hal_gsm_handler();
    }

    // shutdown setup for ublox
    w_hal_gsm_setup_sequence(shutdown_sequence,
                             sizeof(shutdown_sequence) /
                                 sizeof(ublox_command_info_st));

    send_sequence(command_sequence_tracker.p_sequence,
                  command_sequence_tracker.count,
                  true);

    w_hal_system_delay_ms(100);

    // UART Teardown function
    w_hal_uart_teardown(GSM_UART_CHANNEL);
}

#endif // __CORE__ == COMM_CORE
