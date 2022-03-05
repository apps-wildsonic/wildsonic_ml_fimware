#include "w_hal_sd_card.hpp"
#include "w_hal_error_code.hpp" //Header file to enum of errors

#include "WAVFile.hpp"
#include "assert.hpp"

#include <climits>

// Structure to store the file pointer and whether the file is closed or opened
struct file_t
{
    bool     open; // Variable to check whether the file is created : true-Open,
                   // false-Close.
    uint32_t remainingExpectedBytes; // Remaining sample bytes left in file
};

/***** Globals *****/

static const uint32_t SIZE_1KB = 1024;
static const uint32_t SIZE_1GB = SIZE_1KB * SIZE_1KB * SIZE_1KB;

static file_t         file;         // Variable to store the
                                    // file pointer
static uint16_t       data_counter; // Counter to use to check
                                    // sample value against

/**
 * @brief : Initialises the SD card, Mounts the SD card and formats if
 * filesystem doesn't match
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode         w_hal_sd_card_init()
{
    file.open                   = false;
    file.remainingExpectedBytes = 0;

    data_counter                = 0;

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Unmount the SD card
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_tear_down()
{
    SYSTEM_ASSERT_FALSE(file.open);
    SYSTEM_ASSERT_EQUAL(file.remainingExpectedBytes, 0);

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Get the total size of SD card in bytes
 *
 * @return uint64_t : Return the size of total SD card memory in bytes. If ZERO
 * is returned, then error occurred while fetching the information.
 */
uint64_t w_hal_sd_card_get_size()
{
    return SIZE_1GB;
}

/**
 * @brief : Get the available free bytes in SD card
 *
 * @return uint64_t : Return the bytes left in SD card. If ZERO is returned,
 * then error occurred while fetching the information.
 */
uint64_t w_hal_sd_card_get_free_space()
{
    return w_hal_sd_card_get_size();
}

/**
 * @brief : Check there is sufficient memory is available to write one file
 *
 * @return true : Sufficient memory is available
 * @return false : Sufficient memory is not available
 */
bool w_hal_sd_card_check_space()
{
    return (true);
}

/**
 * @brief : Create folder in SD card
 *
 * @param p_folder_name : Pointer to name of the folder name
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 * */
wHalErrorCode w_hal_sd_card_create_folder(const char *p_folder_name,
                                          uint32_t    folder_name_length)
{
    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Find the last folder created
 *
 * @param p_search_folder_name : Pointer to path of the folder
 * @param search_folder_name_length : Length of the folder path string
 * @param p_folder_name : Pointer to store folder name
 * @param folder_name_length : Length of the folder name string
 * @param is_file_valid_func : function to tell if folder is valid
 * @param compare_files_func : function to compare folder
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode
w_hal_sd_card_last_folder_created(const char *p_search_folder_name,
                                  uint32_t    search_folder_name_length,
                                  char *      p_folder_name,
                                  uint32_t    folder_name_length,
                                  sd_is_file_valid_func is_folder_valid_func,
                                  sd_compare_files_func compare_folder_func)
{
    return wHalErrorCode::SD_CARD_FOLDER_EMPTY;
}

/**
 * @brief : Giving the absolute path as the input to the directory, then that
 * will be the present working directory
 *
 * @param p_folder_name : Pointer to name of the folder
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_goto_folder(const char *p_folder_name,
                                        uint32_t    folder_name_length)
{
    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Deleting the folder in SD card
 *
 * @param p_folder_name : Pointer to name of the folder name
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_delete_folder(const char *p_folder_name,
                                          uint32_t    folder_name_length)
{
    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : creates and opens file.
 *
 * @param p_folder_name : Pointer to folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to file name
 * @param file_name_length : Length of the file name string
 * @param file_handle [out] : Stores the file handle
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_create_file(const char * p_folder_name,
                                        uint32_t     folder_name_length,
                                        const char * p_file_name,
                                        uint32_t     file_name_length,
                                        wFileHandle &file_handle)
{
    SYSTEM_ASSERT_FALSE(file.open);
    SYSTEM_ASSERT_EQUAL(file.remainingExpectedBytes, 0);

    file.open   = true;

    // setup file handle
    file_handle = &file;

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief : opens file.
 *
 * @param p_folder_name : Pointer to folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to file name
 * @param file_name_length : Length of the file name string
 * @param file_handle [out] : Stores the file handle
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_open_file(const char * p_folder_name,
                                      uint32_t     folder_name_length,
                                      const char * p_file_name,
                                      uint32_t     file_name_length,
                                      wFileHandle &file_handle)
{
    return wHalErrorCode::NOT_IMPLEMENTED;
}

/**
 * @brief : Get the last file created
 *
 * @param p_search_folder_name : Pointer to name of the folder name
 * @param search_folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to store file name
 * @param file_name_length : Length of the file name string
 * @param is_file_valid_func : function to tell if file is valid
 * @param compare_files_func : function to compare files
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode
w_hal_sd_card_last_file_created(const char *          p_search_folder_name,
                                uint32_t              search_folder_name_length,
                                char *                p_file_name,
                                uint32_t              file_name_length,
                                sd_is_file_valid_func is_file_valid_func,
                                sd_compare_files_func compare_files_func)
{
    return (wHalErrorCode::SD_CARD_FOLDER_EMPTY);
}

/**
 * @brief : Close the open file
 *
 * @param file_handle : Pointer to the file object.
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_close_file(wFileHandle file_handle)
{
    SYSTEM_ASSERT_EQUAL(file_handle, static_cast<wFileHandle>(&file));
    SYSTEM_ASSERT_TRUE(file.open);
    SYSTEM_ASSERT_EQUAL(file.remainingExpectedBytes, 0);

    file.open = false;

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Write handler for queued asynchronous writes
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_write_handler()
{
    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief : Write the data of the buffer into the file
 *
 * @param p_buffer : Pointer to data buffer
 * @param buffer_size : Size of the data buffer
 * @param file_handle : Pointer to file object
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_write_to_file(void *      p_buffer,
                                          uint32_t    buffer_size,
                                          wFileHandle file_handle)
{
    SYSTEM_ASSERT_EQUAL(file_handle, static_cast<wFileHandle>(&file));
    SYSTEM_ASSERT_TRUE(file.open);

    const uint16_t NUM_AUDIO_CHANNELS     = 1;
    const uint32_t AUDIO_SAMPLE_RATE      = 16000;
    const uint32_t BITS_PER_AUDIO_SAMPLE  = 16;
    const uint32_t BYTES_PER_AUDIO_SAMPLE = BITS_PER_AUDIO_SAMPLE / CHAR_BIT;
    const uint32_t SECONDS_PER_AUDIO_FILE = 10;
    const uint32_t TOTAL_WAV_FILE_SAMPLE_DATA_SIZE =
        SECONDS_PER_AUDIO_FILE * AUDIO_SAMPLE_RATE * NUM_AUDIO_CHANNELS *
        BYTES_PER_AUDIO_SAMPLE;

    uint32_t data_offset = 0; // start of data in buffer

    if (file.remainingExpectedBytes == 0)
    {
        wav_header_t *p_wav_header = static_cast<wav_header_t *>(p_buffer);

        bool          result       = wav_file_verify_header(*p_wav_header,
                                             NUM_AUDIO_CHANNELS,
                                             AUDIO_SAMPLE_RATE,
                                             BITS_PER_AUDIO_SAMPLE);

        SYSTEM_ASSERT_TRUE(result);

        result = wav_file_verify_data_size(*p_wav_header,
                                           TOTAL_WAV_FILE_SAMPLE_DATA_SIZE);

        SYSTEM_ASSERT_TRUE(result);

        file.remainingExpectedBytes = TOTAL_WAV_FILE_SAMPLE_DATA_SIZE;

        data_offset += sizeof(wav_header_t);
    }

    file.remainingExpectedBytes -= buffer_size - data_offset;

    uint16_t *p_sample = reinterpret_cast<uint16_t *>(
        static_cast<uint8_t *>(p_buffer) + data_offset);

    for (; data_offset < buffer_size; data_offset += sizeof(uint16_t))
    {
        SYSTEM_ASSERT_EQUAL(*p_sample, data_counter);

        p_sample++;
        data_counter++;
    }

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Function to read the data of the file and send the pointer of the
 * buffer
 *
 * @param p_buffer : Pointer to data buffer
 * @param buffer_size : Size of the data buffer
 * @param file_handle : Pointer to file object
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_read_from_file(void *      p_buffer,
                                           uint32_t    buffer_size,
                                           wFileHandle file_handle)
{
    return (wHalErrorCode::NOT_IMPLEMENTED);
}

/**
 * @brief : Delete particular file in the given the absolute path.
 *
 * @param p_folder_name : Pointer to folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to file name
 * @param file_name_length : Length of the file name string
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_delete_file(const char *p_folder_name,
                                        uint32_t    folder_name_length,
                                        const char *p_file_name,
                                        uint32_t    file_name_length)
{
    return (wHalErrorCode::NOT_IMPLEMENTED);
}
/**
 * @brief : Format the SD card
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_format()
{
    return (wHalErrorCode::NOT_IMPLEMENTED);
}
