#ifndef LIB_HAL_INCLUDE_W_HAL_SD_CARD_HPP
#define LIB_HAL_INCLUDE_W_HAL_SD_CARD_HPP

#include "w_hal_error_code.hpp"
#include <stdint.h>

using wFileHandle = void *;
/**
 * @brief : Initialises the SD card, Mounts the SD card and formats if
 * filesystem doesn't match
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_init();

/**
 * @brief : Unmount the SD card
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_tear_down();

/**
 * @brief : Get the total size of SD card in bytes
 *
 * @return uint64_t : Return the size of total SD card memory in bytes
 */
uint64_t      w_hal_sd_card_get_size();

/**
 * @brief : Get the available free bytes in SD card
 *
 * @return uint64_t : Return the bytes left in SD card.
 */
uint64_t      w_hal_sd_card_get_free_space();

/**
 * @brief : Check there is sufficient memory is available to write one file
 *
 * @return true : Sufficient memory is available
 * @return false : Sufficient memory is not available
 */
bool          w_hal_sd_card_check_space();

/**
 * @brief : Create folder in SD card
 *
 * @param p_folder_name : Pointer to name of the folder name
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 * */

wHalErrorCode w_hal_sd_card_create_folder(char *   p_folder_name,
                                          uint32_t folder_name_length);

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
                                                uint32_t file_name_length);

/**
 * @brief : Giving the absolute path as the input to the directory, then that
 * will be the present working directory
 *
 * @param p_folder_name : Pointer to name of the folder
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_goto_folder(char *   p_folder_name,
                                        uint32_t folder_name_length);

/**
 * @brief : Deleting the folder in SD card
 *
 * @param p_folder_name : Pointer to name of the folder name
 * @param folder_name_length : Length of the folder name string
 * @return wHalErrorCode : return enum type error code value
 */

wHalErrorCode w_hal_sd_card_delete_folder(char *   p_folder_name,
                                          uint32_t folder_name_length);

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
                                        wFileHandle &file_handle);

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
                                      wFileHandle &file_handle);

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
                                              uint32_t file_name_length);

/**
 * @brief : Close the open file
 *
 * @param file_handle : Pointer to the file object.
 * @return wHalErrorCode : return enum type error code value
 */

wHalErrorCode w_hal_sd_card_close_file(wFileHandle file_handle);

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
                                          wFileHandle file_handle);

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
                                           wFileHandle file_handle);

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
                                        uint32_t file_name_length);

/**
 * @brief : Format the SD card
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_sd_card_format();

#endif