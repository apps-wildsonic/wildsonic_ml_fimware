#ifndef LIB_HAL_W_HAL_ERROR_CODE_HPP
#define LIB_HAL_W_HAL_ERROR_CODE_HPP

#include <stdint.h>
enum class wHalErrorCode : uint32_t
{
    NO_ERROR,

    I2S_INITIALISATION_FAILED,
    I2S_SHUTDOWN_FAILED,

    SD_CARD_MOUNT_FAILED,
    SD_CARD_INVALID_FORMAT,
    SD_CARD_UNMOUNT_FAILED,
    SD_CARD_FOLDER_EXIST,
    SD_CARD_FOLDER_DOES_NOT_EXIST,
    SD_CARD_INVALID_PATH,
    SD_CARD_INVALID_FOLDER_NAME,
    SD_CARD_FILE_EXIST,
    SD_CARD_FILE_DOES_NOT_EXIST,
    SD_CARD_FILE_NOT_OPEN,
    SD_CARD_FILE_NOT_CREATED,
    SD_CARD_COULD_NOT_CHECK_DIRECTORY,
    SD_CARD_INVALID_NAME,
    SD_CARD_TOO_MANY_FILES_OPEN,
    SD_CARD_MKFS_ABORTED,
    SD_CARD_TIMEOUT,

    GSM_REGISTRATION_FAILED,   // If registration to the network fail
    GSM_WRITE_FAIL,            // If write to EFS fail
    GSM_EFS_TIMEOUT,           // If EFS timeout
    GSM_INITIALISATION_FAILED, // GSM initialisation fail
    GSM_GPRS_FAIL,             // If GPRS connection lost
    GSM_NETWORK_FAIL,          // If the quality of the network strength is low
};

#endif
