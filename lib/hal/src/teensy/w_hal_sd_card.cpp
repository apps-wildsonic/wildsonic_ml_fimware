#include "w_hal_sd_card.hpp"
#include "SdFs.h" //SD card library
#include "string.h"
#include "w_hal_error_code.hpp"
#include <stdint.h>

/**
 * @brief : Common function to open or create file on the basis of the mode
 * selected
 *
 * @param p_folder_name : Pointer to folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to file name
 * @param file_name_length : Length of the file name string
 * @param file_handle [out] : Stores the file handle
 * @param mode : Mode in which file needs to be opened
 * @return wHalErrorCode : return enum type error code value
 */
static wHalErrorCode w_hal_sd_open_file(char *       p_folder_name,
                                        uint32_t     folder_name_length,
                                        char *       p_file_name,
                                        uint32_t     file_name_length,
                                        wFileHandle &file_handle,
                                        uint8_t      mode);

/**
 * @brief : Function to get the last folder or file created
 *
 * @param p_folder_name : Pointer to folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to file name
 * @param file_name_length : Length of the file name string
 * @param is_folder : If the value is true then find the 'folder' or else
 * find the 'file' created
 * @return wHalErrorCode : return enum type error code value
 */
static wHalErrorCode w_hal_sd_card_last_folder_file(char *   p_folder_name,
                                                    uint32_t folder_name_length,
                                                    char *   p_file_name,
                                                    uint32_t file_name_length,
                                                    bool     is_folder);

// SDCARD_SS_PIN is defined for the built-in SD on some boards.
#ifndef SDCARD_SS_PIN
const uint8_t SD_CS_PIN = SS;
#else  // SDCARD_SS_PIN
// Assume built-in SD is used.
const uint8_t SD_CS_PIN = SDCARD_SS_PIN;
#endif // SDCARD_SS_PIN

// Try to select the best SD card configuration.
#if HAS_SDIO_CLASS
#define SD_CONFIG SdioConfig(FIFO_SDIO)
#elif ENABLE_DEDICATED_SPI
#define SD_CONFIG SdSpiConfig(SD_CS_PIN, DEDICATED_SPI)
#else // HAS_SDIO_CLASS
#define SD_CONFIG SdSpiConfig(SD_CS_PIN, SHARED_SPI)
#endif // HAS_SDIO_CLASS

static SdFs   sd_card_inst;
static FsFile folder_inst;
static FsFile file_inst; // File Object

// Structure to store the file pointer and whether the file is closed or opened
struct file_t
{
    FsFile file; // File Object
    bool   open; // Variable to check whether the file
                 // is created : true-Open, false-Close.
};

static const uint32_t VARLEN = 35;
static const uint32_t MAXLEN = 256;
static uint64_t       total_memory;
static uint64_t       free_memory;
static const uint32_t MIN_MEMORY_SPACE          = 1000000; // In bytes
static char           cwd[MAXLEN]               = "/";
static const uint32_t NUMBER_OF_FILES           = 3;
static const uint32_t SECTOR_SIZE               = 512;
static const uint32_t MINIMUM_CARD_SECTOR_COUNT = 67108864;
static uint8_t        sectorBuffer[512];
static file_t         file_instance[NUMBER_OF_FILES]; // Variable to store
                                                      // the file pointers

/**
 * @brief : Initialises the SD card, Mounts the SD card and formats if
 * filesystem doesn't match
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode         w_hal_sd_card_init()
{
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    // Mount the sd card with the following configuration
    if (!(sd_card_inst.begin(SD_CONFIG)))
    {
        return (wHalErrorCode::SD_CARD_MOUNT_FAILED);
    }

    error_code = w_hal_sd_card_goto_folder(cwd, MAXLEN);

    for (int iter = 0; iter < NUMBER_OF_FILES; iter++)
    {
        file_instance[iter].open = false;
    }
    return (error_code);
}

/**
 * @brief : Unmount the SD card
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_tear_down()
{
    // Check successful of unmounting the SD card
    sd_card_inst.end();

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Get the total size of SD card in bytes
 *
 * @return uint64_t : Return the size of total SD card memory in bytes
 */
uint64_t w_hal_sd_card_get_size()
{
    // Get the total clusters in the volume
    total_memory = sd_card_inst.clusterCount();
    // Get the total memory in the volume
    total_memory =
        SECTOR_SIZE * total_memory * sd_card_inst.sectorsPerCluster();

    return (total_memory);
}

/**
 * @brief : Get the available free bytes in SD card
 *
 * @return uint64_t : Return the bytes left in SD card.
 */
uint64_t w_hal_sd_card_get_free_space()
{
    // Get the free clusters in the volume
    free_memory = sd_card_inst.freeClusterCount();
    // Get the free memory in the volume
    free_memory = SECTOR_SIZE * free_memory * sd_card_inst.sectorsPerCluster();

    return (free_memory);
}

/**
 * @brief : Check there is sufficient memory is available to write one file
 *
 * @return true : Sufficient memory is available
 * @return false : Sufficient memory is not available
 */
bool w_hal_sd_card_check_space()
{
    // Return true if the memory available is more
    // than minimum required memory space
    return (w_hal_sd_card_get_free_space() > MIN_MEMORY_SPACE);
}

/**
 * @brief : Create folder in SD card
 *
 * @param p_folder_name : Pointer to name of the folder name
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 * */

wHalErrorCode w_hal_sd_card_create_folder(char *   p_folder_name,
                                          uint32_t folder_name_length)
{
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    // Return error if folder exists
    if (sd_card_inst.exists(p_folder_name))
    {
        return (wHalErrorCode::SD_CARD_FOLDER_EXIST);
    }
    // Create folder
    if (!(sd_card_inst.mkdir(p_folder_name)))
    {
        // Unmount the default drive from its mount point
        sd_card_inst.end();
        return (wHalErrorCode::SD_CARD_FOLDER_CREATE_FAILED);
    }
    // Go to folder created
    error_code = w_hal_sd_card_goto_folder(p_folder_name, folder_name_length);

    return (error_code);
}

/**
 * @brief : List all the files within the directory
 *
 * @param p_folder_name : Pointer to path of the folder
 * @param folder_name_length : Length of the folder path string
 * @param p_file_name : Pointer to store folder name
 * @param file_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_last_folder_created(char *   p_folder_name,
                                                uint32_t folder_name_length,
                                                char *   p_file_name,
                                                uint32_t file_name_length)
{
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    bool is_folder = true;    // Flag to identify to get last folder created
    // Store the last folder created
    error_code     = w_hal_sd_card_last_folder_file(p_folder_name,
                                                folder_name_length,
                                                p_file_name,
                                                file_name_length,
                                                is_folder);

    return (error_code);
}

/**
 * @brief : Giving the absolute path as the input to the directory, then that
 * will be the present working directory
 *
 * @param p_folder_name : Pointer to name of the folder
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_goto_folder(char *   p_folder_name,
                                        uint32_t folder_name_length)
{
    // Return error if folder does not exists
    if (!sd_card_inst.exists(p_folder_name))
    {
        return (wHalErrorCode::SD_CARD_FOLDER_DOES_NOT_EXIST);
    }
    // Send error if change directory is not successful
    if (!(sd_card_inst.chdir(p_folder_name)))
    {
        // Unmount the default drive from its mount point
        sd_card_inst.end();
        return (wHalErrorCode::SD_CARD_FOLDER_CHANGE_FAILED);
    }

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Deleting the folder in SD card
 *
 * @param p_folder_name : Pointer to name of the folder name
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 */

wHalErrorCode w_hal_sd_card_delete_folder(char *   p_folder_name,
                                          uint32_t folder_name_length)
{
    // Return error if folder does not exists
    if (!sd_card_inst.exists(p_folder_name))
    {
        return (wHalErrorCode::SD_CARD_FOLDER_DOES_NOT_EXIST);
    }

    if (!(sd_card_inst.rmdir(p_folder_name)))
    {
        return (wHalErrorCode::SD_CARD_FOLDER_DELETE_FAILED);
    }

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
wHalErrorCode w_hal_sd_card_create_file(char *       p_folder_name,
                                        uint32_t     folder_name_length,
                                        char *       p_file_name,
                                        uint32_t     file_name_length,
                                        wFileHandle &file_handle)
{
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    uint8_t       mode = (O_CREAT | O_TRUNC | O_RDWR); // Set type of mode
    // Call function to create file
    error_code         = w_hal_sd_open_file(p_folder_name,
                                    folder_name_length,
                                    p_file_name,
                                    file_name_length,
                                    file_handle,
                                    mode);
    return (error_code);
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
wHalErrorCode w_hal_sd_card_open_file(char *       p_folder_name,
                                      uint32_t     folder_name_length,
                                      char *       p_file_name,
                                      uint32_t     file_name_length,
                                      wFileHandle &file_handle)
{
    wHalErrorCode error_code;                 // Variable to store the
                                              // w_hal_error_code enum type
    uint8_t       mode = (O_RDWR | O_AT_END); // Set type of mode
    // Call function to open file
    error_code         = w_hal_sd_open_file(p_folder_name,
                                    folder_name_length,
                                    p_file_name,
                                    file_name_length,
                                    file_handle,
                                    mode);

    return (error_code);
}

/**
 * @brief : List all the files within the directory
 *
 * @param p_folder_name : Pointer to name of the folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to store file name
 * @param file_name_length : Length of the file name string
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_last_file_created(char *   p_folder_name,
                                              uint32_t folder_name_length,
                                              char *   p_file_name,
                                              uint32_t file_name_length)
{
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    bool is_folder = false;   // Flag to identify to get last file created
    // Store the last file created
    error_code     = w_hal_sd_card_last_folder_file(p_folder_name,
                                                folder_name_length,
                                                p_file_name,
                                                file_name_length,
                                                is_folder);

    return (error_code);
}

/**
 * @brief : Close the open file
 *
 * @param file_handle : Pointer to the file object.
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_close_file(wFileHandle file_handle)
{
    // Find the file pointer in the file instance and close the file pointer
    // along with setting 'open' to false.
    for (uint32_t iter = 0; iter < NUMBER_OF_FILES; iter++)
    {
        if ((file_instance[iter].open) &&
            (&file_instance[iter].file == static_cast<FsFile *>(file_handle)))
        {
            // Close the file
            if (!(file_instance[iter].file.close()))
            {
                return (wHalErrorCode::SD_CARD_FILE_CLOSE_FAILED);
            }
            // Set file pointer as closed
            file_instance[iter].open = false;
            return (wHalErrorCode::NO_ERROR);
        }
    }
    return (wHalErrorCode::SD_CARD_FILE_NOT_OPEN);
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
    static size_t bytes_written =
        0; // Variable to store number of bytes written
    // Convert void pointer to type "FsFile"
    FsFile *p_file = static_cast<FsFile *>(file_handle);
    // Write to file
    bytes_written  = p_file->write(p_buffer, buffer_size);
    if (bytes_written == buffer_size)
    {
        return (wHalErrorCode::NO_ERROR);
    }
    return (wHalErrorCode::SD_CARD_FILE_WRITE_FAILED);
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
    static size_t bytes_read = 0; // Variable to store number of bytes read
    // Convert void pointer to type "FsFile"
    FsFile *      p_file     = static_cast<FsFile *>(file_handle);
    // read from file
    bytes_read               = p_file->read(p_buffer, buffer_size);
    // Check if there is error while reading cause it needs to return '0' as
    // there was no error along end of line reached and less than '0' if error
    // occur
    if (bytes_read == (size_t)(-1))
    {
        // Unmount the default drive from its mount point
        sd_card_inst.end();
        return (wHalErrorCode::SD_CARD_FILE_READ_FAILED);
    }

    return (wHalErrorCode::NO_ERROR);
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
wHalErrorCode w_hal_sd_card_delete_file(char *   p_folder_name,
                                        uint32_t folder_name_length,
                                        char *   p_file_name,
                                        uint32_t file_name_length)
{
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    // Change the working directory to the given folder path
    if ((error_code =
             w_hal_sd_card_goto_folder(p_folder_name, folder_name_length)) !=
        (wHalErrorCode::NO_ERROR))
    {
        return (error_code);
    }

    // Check file existence
    if (!(sd_card_inst.exists(p_file_name)))
    {
        return (wHalErrorCode::SD_CARD_FILE_DOES_NOT_EXIST);
    }

    // Delete the file
    if (!(sd_card_inst.remove(p_file_name)))
    {
        return (wHalErrorCode::SD_CARD_FILE_DELETE_FAILED);
    }

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Format the SD card
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_format()
{
    uint32_t       cardSectorCount = 0;

    ExFatFormatter exFatFormatter;
    FatFormatter   fatFormatter;
    SdCard *       m_card = nullptr;

    // SdCardFactory constructs and initializes the appropriate card.
    SdCardFactory  cardFactory;
    // Select and initialize proper card driver.
    m_card = cardFactory.newCard(SD_CONFIG);
    if (!m_card || m_card->errorCode())
    {
        return (wHalErrorCode::SD_CARD_FORMAT_FAILED);
    }

    cardSectorCount = m_card->sectorCount();

    if (!cardSectorCount)
    {
        return (wHalErrorCode::SD_CARD_FORMAT_FAILED);
    }

    // Format exFAT if larger than 32GB.
    bool rtn = cardSectorCount > MINIMUM_CARD_SECTOR_COUNT ?
                   exFatFormatter.format(m_card, sectorBuffer, &Serial) :
                   fatFormatter.format(m_card, sectorBuffer, &Serial);

    if (!rtn)
    {
        return (wHalErrorCode::SD_CARD_FORMAT_FAILED);
    }

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Common function to open or create file on the basis of the mode
 * selected
 *
 * @param p_folder_name : Pointer to folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to file name
 * @param file_name_length : Length of the file name string
 * @param file_handle [out] : Stores the file handle
 * @param mode : Mode in which file needs to be opened
 * @return wHalErrorCode : return enum type error code value
 */
static wHalErrorCode w_hal_sd_open_file(char *       p_folder_name,
                                        uint32_t     folder_name_length,
                                        char *       p_file_name,
                                        uint32_t     file_name_length,
                                        wFileHandle &file_handle,
                                        uint8_t      mode)
{
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    // Change the working directory to the given folder path
    if ((error_code =
             w_hal_sd_card_goto_folder(p_folder_name, folder_name_length)) !=
        (wHalErrorCode::NO_ERROR))
    {
        return (error_code);
    }
    // Check whether there is free file pointer and maximum number of files are
    // not opened
    for (uint32_t iter = 0; iter < NUMBER_OF_FILES; iter++)
    {
        if (!(file_instance[iter].open))
        {
            // Check file existence
            if (!(sd_card_inst.exists(p_file_name)))
            {
                return (wHalErrorCode::SD_CARD_FILE_EXIST);
            }
            // Open file
            if (!(file_instance[iter].file.open(&sd_card_inst,
                                                p_file_name,
                                                mode)))
            {
                // Unmount the default drive from its mount point
                sd_card_inst.end();
                return (wHalErrorCode::SD_CARD_FILE_NOT_CREATED);
            }
            // Set the file pointer as used
            file_instance[iter].open = true;
            file_handle =
                &file_instance[iter].file; // Set the file handle value
            return (wHalErrorCode::NO_ERROR);
        }
    }
    // Return too many file opened if the file pointer are more than maximum
    // number of files to be opened
    return (wHalErrorCode::SD_CARD_TOO_MANY_FILES_OPEN);
}

/**
 * @brief : Function to get the last folder or file created
 *
 * @param p_folder_name : Pointer to folder name
 * @param folder_name_length : Length of the folder name string
 * @param p_file_name : Pointer to file name
 * @param file_name_length : Length of the file name string
 * @param is_folder : If the value is true then find the 'folder' or else find
 * the 'file' created
 * @return wHalErrorCode : return enum type error code value
 */
static wHalErrorCode w_hal_sd_card_last_folder_file(char *   p_folder_name,
                                                    uint32_t folder_name_length,
                                                    char *   p_file_name,
                                                    uint32_t file_name_length,
                                                    bool     is_folder)
{
    bool          found_file = false;
    uint8_t       file_time[2];
    uint8_t       file_date[2];

    dir_t         dir;
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    // Change the working directory to the given folder path
    if ((error_code =
             w_hal_sd_card_goto_folder(p_folder_name, folder_name_length)) !=
        (wHalErrorCode::NO_ERROR))
    {
        return (error_code);
    }
    // Open directory
    if (!folder_inst.open(p_folder_name))
    {
        return (wHalErrorCode::SD_CARD_FOLDER_OPEN_FAILED);
    }

    while (file_inst.openNext(&folder_inst, O_READ))
    {
        // FIXME
        // if (!dirEntry(&dir))
        // {
        //     return (wHalErrorCode::SD_CARD_FOLDER_OPEN_FAILED);
        // }

        if (is_folder)
        {
            if (file_inst.isDir())
            {
                // If the date and time is oldest than the variables having the
                // date and time, then store the information into the buffer
                if ((!found_file || ((dir.modifyDate < file_date) &&
                                     (dir.modifyTime < file_time))))
                {
                    memcpy(file_date, dir.modifyDate, sizeof(file_date));
                    memcpy(file_time, dir.modifyTime, sizeof(file_date));
                    file_inst.getName(p_file_name, file_name_length);
                    found_file = true;
                }
            }
        }
        else
        {
            if (!file_inst.isDir())
            {
                // If the date and time is oldest than the variables having the
                // date and time, then store the information into the buffer
                if ((!found_file || ((dir.modifyDate < file_date) &&
                                     (dir.modifyTime < file_time))))
                {
                    memcpy(file_date, dir.modifyDate, sizeof(file_date));
                    memcpy(file_time, dir.modifyTime, sizeof(file_date));
                    file_inst.getName(p_file_name, file_name_length);
                    found_file = true;
                }
            }
        }

        return (wHalErrorCode::NO_ERROR);
    }
    return (wHalErrorCode::NO_ERROR);
}