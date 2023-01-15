#ifndef LIB_HAL_INCLUDE_W_HAL_I2C_HPP
#define LIB_HAL_INCLUDE_W_HAL_I2C_HPP

#include "w_hal_error_code.hpp"

/**
 * @brief The list of I2C Parity options supported
 */
enum class whal_i2c_mode
{
    MASTER,
    SLAVE,
};

/**
 * @brief Initializes a I2C interface
 *
 * @param channel I2C channel, must be less than max channels
 * @param mode I2C mode
 * @param frequency interface frequency
 * @param slave_address address of this device (only applicable if slave mode)
 * @return wHalErrorCode I2C_INITIALISATION_FAILED if something went wrong,
 * NO_ERROR otherwise
 */
wHalErrorCode w_hal_i2c_init(uint8_t       channel,
                             whal_i2c_mode mode,
                             uint32_t      frequency,
                             uint16_t      slave_address = 0);

/**
 * @brief Transfer data from data buffer to I2C
 *
 * @param channel I2C channel, must be less than max channels
 * @param p_data data buffer to write
 * @param length length of data in bytes
 * @param restart restart start condition after transfer
 * @param slave_address address of the the peripheral device (if this is master
 * mode)
 * @return wHalErrorCode I2C_WRITE_FAILED if failed to write, BUSY if another
 * operation is occurring, I2C_WRITE_COMPLETE if write completed,
 * I2C_WRITE_IN_PROGRESS otherwise
 */
wHalErrorCode w_hal_i2c_write_data(uint8_t        channel,
                                   const uint8_t *p_data,
                                   uint32_t       length,
                                   bool           restart,
                                   uint16_t       slave_address = 0);

/**
 * @brief Receive data from I2C to data buffer
 *
 * @param channel I2C channel, must be less than max channels
 * @param p_data data buffer to read into
 * @param length length of data in bytes
 * @param restart restart start condition after transfer
 * @param slave_address address of the the peripheral device (if this is master
 * mode)
 * @return wHalErrorCode I2C_READ_FAILED if failed to issue read, BUSY if
 * another operation is occurring, I2C_READ_COMPLETE if read completed,
 * I2C_READ_IN_PROGRESS otherwise
 */
wHalErrorCode w_hal_i2c_read_data(uint8_t  channel,
                                  uint8_t *p_data,
                                  uint32_t length,
                                  bool     restart,
                                  uint16_t slave_address = 0);

/**
 * @brief Transfer data buffer, then receive data from I2C
 *
 * @param channel I2C channel, must be less than max channels
 * @param p_write_data data buffer to write
 * @param write_length length of write data in bytes
 * @param p_read_data data buffer to read into
 * @param read_length length of read data in bytes
 * @param restart restart start condition after transfer
 * @param slave_address address of the the peripheral device (if this is master
 * mode)
 * @return wHalErrorCode I2C_WRITE_FAILED/I2C_READ_FAILED if failed to write or
 * read, BUSY if another operation is occurring,
 * I2C_WRITE_COMPLETE/I2C_READ_COMPLETE if write/read completed,
 * I2C_WRITE_IN_PROGRESS/I2C_READ_IN_PROGRESS otherwise
 */
wHalErrorCode w_hal_i2c_write_read_data(uint8_t        channel,
                                        const uint8_t *p_write_data,
                                        uint32_t       write_length,
                                        uint8_t *      p_read_data,
                                        uint32_t       read_length,
                                        bool           restart,
                                        uint16_t       slave_address = 0);

/**
 * @brief Check if current outstanding operation is done
 *
 * @param channel I2C channel, must be less than max channels
 * @return wHalErrorCode I2C_WRITE_COMPLETE if write is done,
 * I2C_WRITE_IN_PROGRESS if write is in progress, I2C_READ_COMPLETE if read is
 * done, I2C_READ_IN_PROGRESS if read in progress, I2C_NO_ACTIVE_OPERATION
 * otherwise
 */
wHalErrorCode w_hal_i2c_check_status(uint8_t channel);

/**
 * @brief Clear completion status for channel
 *
 * @param channel I2C channel, must be less than max channels
 * @return wHalErrorCode NO_ERROR
 */
wHalErrorCode w_hal_i2c_clear_completion_status(uint8_t channel);

#endif // LIB_HAL_INCLUDE_W_HAL_I2C_HPP