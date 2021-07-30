#include "w_hal_sd_card.hpp"
#include "w_hal_error_code.hpp" //Header file to enum of errors

#include "ff.h" //Header file for file handling
#include <gpio.h>
#include <mxc_delay.h>  //Header file for MAX78000 delay
#include <mxc_device.h> //Header file for MAX78000 device
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <uart.h>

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
                                        BYTE         mode);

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
                                                    bool     is_folder);

// Structure to store the file pointer and whether the file is closed or opened
struct file_t
{
    FIL  file; // FFat File Object
    bool open; // Variable to check whether the file is created : true-Open,
               // false-Close.
};

/***** Globals *****/
static FATFS          file_system_object;
static FILINFO        file_info_object; // FFat File Information Object
static DIR            folder;           // FFat Directory Object

static const uint32_t MAXLEN           = 256; // Maximum length of string
static char           volume           = '0';
static char           cwd[MAXLEN]      = "/";
static const uint32_t MIN_MEMORY_SPACE = 1000000; // In bytes
static const int      NUMBER_OF_FILES  = 3;

static DWORD          clusters_free    = 0; // Variable to store clusters free
static uint64_t       free_memory      = 0; // Variable to store free memory
static uint64_t       total_memory     = 0; // Variable to store total memory
static BYTE           work[4096];

static file_t
    file_instance[NUMBER_OF_FILES]; // Variable to store the file pointer

/**
 * @brief : Initialises the SD card, Mounts the SD card and formats if
 * filesystem doesn't match
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_init()
{
    FATFS *file_system; // FFat Filesystem Object
    // Create file system object
    file_system = &file_system_object;
    // If mounting failed mount to default or unmount
    if (!(int)(f_mount(file_system, "", 1)))
    {
        // Unmount the default drive from its mount point
        f_unmount("");
        return (wHalErrorCode::SD_CARD_MOUNT_FAILED);
    }
    // Set the Current working directory
    f_getcwd(cwd, sizeof(cwd));
    // Set the default value of file instance as "Close"
    for (int iter = 0; iter < NUMBER_OF_FILES; iter++)
    {
        file_instance[iter].open = false;
    }
    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Unmount the SD card
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_tear_down()
{
    // Unmount the default drive from its mount point
    if (!(int)(f_unmount("")))
    {
        return (wHalErrorCode::SD_CARD_UNMOUNT_FAILED);
    }

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief : Get the total size of SD card in bytes
 *
 * @return uint64_t : Return the size of total SD card memory in bytes.If return
 * is ZERO, then error occurred while fetching the information.
 */
uint64_t w_hal_sd_card_get_size()
{
    FATFS *file_system; // FFat Filesystem Object
    // Create file system object
    file_system  = &file_system_object;
    // Get the total memory
    total_memory = ((file_system->n_fatent - 2) * file_system->csize) / 2;

    return (total_memory);
}

/**
 * @brief : Get the available free bytes in SD card
 *
 * @return uint64_t : Return the bytes left in SD card.If return is ZERO, then
 * error occurred while fetching the information.
 */
uint64_t w_hal_sd_card_get_free_space()
{
    FATFS *file_system; // FFat Filesystem Object
    // Create file system object
    file_system = &file_system_object;
    // Get the free memory
    if (!(int)(f_getfree(&volume, &clusters_free, &file_system)))
    {
        return (0);
    }
    // Calculate the free memory from the free clusters
    free_memory = (clusters_free * file_system->csize) / 2;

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
    // Get the free space or memory
    free_memory = w_hal_sd_card_get_free_space();
    // Return true if the memory available is more than minimum memory space to
    // be present
    if (free_memory > MIN_MEMORY_SPACE)
    {
        return (true);
    }

    return (false);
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
    FRESULT err; // FFat Result (enum)
    // Check whether folder exists
    err = f_stat(p_folder_name, &file_info_object);
    // If folder doesn't exists, create new folder.
    if (err == FR_NO_FILE)
    {
        // Check folder created successfully
        if (!(int)(f_mkdir(p_folder_name)))
        {
            // Unmount the default drive from its mount point
            f_unmount("");
            return (wHalErrorCode::SD_CARD_FOLDER_CREATE_FAILED);
        }
        return (wHalErrorCode::NO_ERROR);
    }

    return (wHalErrorCode::SD_CARD_FOLDER_EXIST);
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
    FRESULT err; // FFat Result (enum)
    // Check whether folder exists
    if ((err = f_stat(p_folder_name, &file_info_object)) == FR_NO_FILE)
    {
        return (wHalErrorCode::SD_CARD_FILE_DOES_NOT_EXIST);
    }
    // Check change directory is successful
    if (!(int)(err = f_chdir(p_folder_name)))
    {
        // Unmount the default drive from its mount point
        f_unmount("");
        return (wHalErrorCode::SD_CARD_FOLDER_CHANGE_FAILED);
    }
    f_getcwd(cwd, sizeof(cwd));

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
    FRESULT err; // FFat Result (enum)
    // Check whether folder exists
    if ((err = f_stat(p_folder_name, &file_info_object)) == FR_NO_FILE)
    {
        return (wHalErrorCode::SD_CARD_FOLDER_DOES_NOT_EXIST);
    }
    // Check detach or delete the folder is successful
    if (!(int)(err = f_unlink(p_folder_name)))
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
    BYTE          mode = (FA_CREATE_ALWAYS | FA_WRITE); // Set type of mode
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
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    BYTE          mode = (FA_READ | FA_WRITE | FA_OPEN_APPEND | FA_OPEN_ALWAYS |
                 FA_OPEN_EXISTING); // Set type of mode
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
 * @brief : Get the last file created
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
 * @param file_handle : Reference to file instance or pointer
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_close_file(wFileHandle file_handle)
{
    // Find the file pointer in the file instance and close the file pointer
    // along with setting 'open' to false.
    for (uint32_t iter = 0; iter < NUMBER_OF_FILES; iter++)
    {
        if (file_instance[iter].open &&
            (&file_instance[iter].file == static_cast<FIL *>(file_handle)))
        {
            // Close the file
            if (!(int)(f_close(static_cast<FIL *>(file_handle))))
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
    static UINT bytes_written = 0; // Variable to store number of bytes written
    FRESULT     err;               // FFat Result (enum)
    // Write data from 'p_buffer' into file
    if (!(int)(err = f_write(static_cast<FIL *>(file_handle),
                             p_buffer,
                             buffer_size,
                             &bytes_written)))
    {
        return (wHalErrorCode::SD_CARD_FILE_WRITE_FAILED);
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
    static UINT bytes_read = 0; // Variable to store number of bytes read
    // Read from file and store it in 'p_buffer'
    if (!(int)(f_read(static_cast<FIL *>(file_handle),
                      p_buffer,
                      buffer_size,
                      &bytes_read)))
    {
        // Unmount the default drive from its mount point
        f_unmount("");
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
    FRESULT       err;        // FFat Result (enum)
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    // Change the working directory to the given folder path
    if ((error_code =
             w_hal_sd_card_goto_folder(p_folder_name, folder_name_length)) !=
        (wHalErrorCode::NO_ERROR))
    {
        return (error_code);
    }
    // Check for file existence
    if ((err = f_stat((const TCHAR *)p_file_name, &file_info_object)) ==
        FR_NO_FILE)
    {
        return (wHalErrorCode::SD_CARD_FILE_DOES_NOT_EXIST);
    }
    // Delete or detach the file
    if (!(int)(err = f_unlink(p_file_name)))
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
    MXC_UART_ClearRXFIFO(MXC_UART0);
    MXC_Delay(MSEC(5000));

    if (MXC_UART_GetRXFIFOAvailable(MXC_UART0) > 0)
    {
        return (wHalErrorCode::SD_CARD_FORMAT_FAILED);
    }
    // Format the default drive to FAT32
    if (!(int)(f_mkfs("", FM_ANY, 0, work, sizeof(work))))
    {
        return (wHalErrorCode::SD_CARD_FORMAT_FAILED);
    }
    // Mount the SD card
    w_hal_sd_card_init();

    // Set the label for the SD card
    f_setlabel("WILDLY");

    // Unmount the SD card
    w_hal_sd_card_tear_down();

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
                                        BYTE         mode)
{
    FRESULT       err;        // FFat Result (enum)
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
            if ((err = f_stat(p_file_name, &file_info_object)) == FR_NO_FILE)
            {
                return (wHalErrorCode::SD_CARD_FILE_EXIST);
            }
            // Open file
            if (!(int)(f_open(&file_instance[iter].file, p_file_name, mode)))
            {
                // Unmount the default drive from its mount point
                f_unmount("");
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
    WORD          file_time  = 0;
    WORD          file_date  = 0;
    bool          found_file = false;

    FRESULT       err;        // FFat Result (enum)
    wHalErrorCode error_code; // Variable to store the
                              // w_hal_error_code enum type
    // Change the working directory to the given folder path
    if ((error_code =
             w_hal_sd_card_goto_folder(p_folder_name, folder_name_length)) !=
        (wHalErrorCode::NO_ERROR))
    {
        return (error_code);
    }
    // Check opening folder
    if (!(f_opendir(&folder, cwd)))
    {
        // Loop until error occur or last file name is fetched
        while (1)
        {
            // Read the file information
            err = f_readdir(&folder, &file_info_object);
            // Check whether there is error while fetching or last file is
            // fetched already
            if (err != FR_OK)
            {
                return (wHalErrorCode::SD_CARD_FOLDER_DOES_NOT_EXIST);
            }
            // Close directory if already last file is fetched
            if (file_info_object.fname[0] == 0)
            {
                f_closedir(&folder);
                // If the file is found,then return no error or else return no
                // file in folder
                if (found_file)
                {
                    return (wHalErrorCode::NO_ERROR);
                }
                else
                {
                    return (wHalErrorCode::SD_CARD_FOLDER_EMPTY);
                }
            }

            if (is_folder)
            {
                // If the date and time is oldest than the variables having the
                // date and time, then store the information into the buffer
                if ((!found_file || ((file_info_object.fdate < file_date) &&
                                     (file_info_object.ftime < file_time))) &&
                    (file_info_object.fattrib & AM_DIR))
                {
                    file_date = file_info_object.fdate;
                    file_time = file_info_object.ftime;
                    memcpy(p_file_name,
                           file_info_object.fname,
                           file_name_length);
                    found_file = true;
                }
            }

            else
            {
                // If the date and time is oldest than the variables having the
                // date and time, then store the information into the buffer
                if ((!found_file || ((file_info_object.fdate < file_date) &&
                                     (file_info_object.ftime < file_time))) &&
                    !(file_info_object.fattrib & AM_DIR))
                {
                    file_date = file_info_object.fdate;
                    file_time = file_info_object.ftime;
                    memcpy(p_file_name,
                           file_info_object.fname,
                           file_name_length);
                    found_file = true;
                }
            }
        }
    }

    else
    {
        return (wHalErrorCode::SD_CARD_FOLDER_OPEN_FAILED);
    }
}