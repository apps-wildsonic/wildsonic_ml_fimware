#if __CORE__ == OFF_CHIP_MEMORY_CORE

#include "w_hal_ocm.hpp"
#include "w_hal_error_code.hpp" //Header file to enum of errors
#include "w_hal_spi_shared.hpp"

#include "assert.hpp"

#include "board.h"
#include "spi.h"

#include <climits>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

static const uint32_t        SPI_SRAM_FREQ     = 3000000;
static mxc_spi_regs_t *const MXC_SPI           = MXC_SPI0;
static const uint32_t        SRAM_SIZE         = 0x20000;
static const uint32_t        DUAL_DUMMY_CYCLES = 4;
static const uint32_t        QUAD_DUMMY_CYCLES = 2;
#if defined(BOARD_WS_Rev1)
static const uint32_t GPIO_CS_MASK = MXC_GPIO_PIN_11;
#else
static const uint32_t GPIO_CS_MASK = MXC_GPIO_PIN_10;
#endif
static const uint32_t GPIO_HOLD_MASK = MXC_GPIO_PIN_9;

/**
 * @brief Indicates the transfer mode to use for the SPI SRAM
 */
enum class spi_mode_t : uint8_t
{
    SINGLE,
    DUAL,
    QUAD
};

static const spi_mode_t spi_mode = spi_mode_t::QUAD; // SPI transfer mode

/**
 * @brief instruction opcodes for serial sram
 */
enum class sram_opcode_t : uint8_t
{
    WRMR  = 0x01, // Write mode register
    WRITE = 0x02, // Write (program) data to memory starting at selected address
    READ  = 0x03, // Read data from memory starting at selected address
    RDMR  = 0x05, // Read mode register
    EQIO  = 0x38, // Enable QUAD I/O access
    EDIO  = 0x3B, // Enable DUAL I/O access
    RSTQIO = 0xFF, // Reset from QUAD and DUAL to SPI I/O access
};

/**
 * @brief Off-chip memory HAL state
 */
enum class ocm_state_t : uint8_t
{
    NONE, // No operation is going on
    SEQUENCE_FIRST,
    CHIP_SELECT = SEQUENCE_FIRST,        // Select chip
    SEND_COMMAND_SEQUENCE,               // Send a read or write command
    WAIT_FOR_SEND_COMMAND_SEQUENCE_DONE, // Wait for read or write command to be
                                         // sent
    DUMMY_CYCLES,                        // Create dummy cycles for reads
                                         // in dual and quad modes
    WAIT_FOR_DUMMY_CYCLES,               // Wait for dummy cycles
    READ_WRITE_DATA,                     // Send or receive requested data
    WAIT_FOR_READ_WRITE_DATA,            // Wait for transfer done
    DONE                                 // Transfer is done
};

/**
 * @brief Off-chip memory information structure
 */
struct ocm_info_st
{
    ocm_state_t   state; // state

    mxc_spi_req_t spi_req;        // spi request structure
    uint8_t       command_mem[4]; // command data

    uint32_t      memory_address;   // memory address to read or write
    void *        p_current_buffer; // request buffer
    uint32_t      buffer_size;      // request size

    bool          read_write; // true if write, false if read
    int           spi_result; // HAL result of spi transfer when done
};

static ocm_info_st   ocm_info;

static volatile bool ocm_spi_waiting_for_interrupt; // indicates if spi
                                                    // transfer is outstanding

static wHalErrorCode
transfer_data(void *p_buffer, uint32_t size, bool read_write);

/**
 * @brief Enable chip select for SRAM
 *
 * @param select set enable for SRAM
 */
static inline void w_hal_ocm_cs(bool select)
{
    if (select)
    {
        MXC_GPIO0->out_clr = GPIO_CS_MASK;
    }
    else
    {
        MXC_GPIO0->out_set = GPIO_CS_MASK;
    }
}

/**
 * @brief Check if spi request is in progress
 *
 * @return true if spi has in progress operation
 * @return false otherwise
 */
static inline bool w_hal_ocm_check_spi_in_progress()
{
    return ocm_spi_waiting_for_interrupt ||
           (MXC_SPI_GetRXFIFOAvailable(MXC_SPI) != 0) ||
           (MXC_SPI_GetTXFIFOAvailable(MXC_SPI) != MXC_SPI_FIFO_DEPTH);
}

/**
 * @brief Off-chip memory initialization
 *
 * @return wHalErrorCode NO_ERROR
 */
wHalErrorCode w_hal_ocm_init()
{
    int            master    = 1;
    int            numSlaves = 0;
    int            ssPol     = 0;

    mxc_spi_pins_t spi_pins;
    mxc_gpio_cfg_t gpio;

    spi_pins.clock = true;
    spi_pins.ss0   = false;
    spi_pins.ss1   = false;
    spi_pins.ss2   = false;
    spi_pins.miso  = true; ///< miso pin
    spi_pins.mosi  = true; ///< mosi pin
    if (spi_mode == spi_mode_t::QUAD)
    {
        spi_pins.sdio2 = true; ///< SDIO2 pin
        spi_pins.sdio3 = true; ///< SDIO3 pin
    }
    else
    {
        spi_pins.sdio2 = false; ///< SDIO2 pin
        spi_pins.sdio3 = false; ///< SDIO3 pin
    }
    spi_pins.vddioh = true;

    gpio.port       = MXC_GPIO0;
    gpio.mask       = GPIO_CS_MASK;
    gpio.func       = MXC_GPIO_FUNC_OUT;
    gpio.pad        = MXC_GPIO_PAD_NONE;
    gpio.vssel      = MXC_GPIO_VSSEL_VDDIOH;
    MXC_GPIO_Config(&gpio);

    // Set HOLD_ to be high
    gpio.mask = GPIO_HOLD_MASK;
    MXC_GPIO_Config(&gpio);
    MXC_GPIO0->out_set = GPIO_HOLD_MASK;

    w_hal_ocm_cs(false);

    MXC_SPI_Init(MXC_SPI,
                 master,
                 false,
                 numSlaves,
                 ssPol,
                 SPI_SRAM_FREQ,
                 spi_pins);

    MXC_SPI_SetDataSize(MXC_SPI, 8);
    MXC_SPI_SetWidth(MXC_SPI, SPI_WIDTH_STANDARD);

    // While chip is not selected, do dummy cycles over SPI
    ocm_info.command_mem[0] = 0xFF;
    wHalErrorCode error     = transfer_data(ocm_info.command_mem, 1, false);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    // Wait for completion
    while (w_hal_ocm_check_spi_in_progress())
    {
        // Do nothing
    }

    w_hal_ocm_cs(true);

    // Send command sequence for reset
    ocm_info.command_mem[0] = static_cast<uint8_t>(sram_opcode_t::RSTQIO);
    error                   = transfer_data(ocm_info.command_mem, 1, true);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    // Wait for completion
    while (w_hal_ocm_check_spi_in_progress())
    {
        // Do nothing
    }

    w_hal_ocm_cs(false);

    // Enable Dual/Quad I/O access
    if (spi_mode != spi_mode_t::SINGLE)
    {
        sram_opcode_t opcode = (spi_mode == spi_mode_t::QUAD) ?
                                   sram_opcode_t::EQIO :
                                   sram_opcode_t::EDIO;

        w_hal_ocm_cs(true);

        // Send command sequence for mode change
        ocm_info.command_mem[0] = static_cast<uint8_t>(opcode);
        wHalErrorCode error     = transfer_data(ocm_info.command_mem, 1, true);
        SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

        // Wait for completion
        while (w_hal_ocm_check_spi_in_progress())
        {
            // Do nothing
        }

        w_hal_ocm_cs(false);

        if (spi_mode == spi_mode_t::QUAD)
        {
            // HOLD is no longer needed, and needs to reconfigured as SDIO-3
            gpio.port  = MXC_GPIO0;
            gpio.mask  = GPIO_HOLD_MASK;
            gpio.func  = MXC_GPIO_FUNC_ALT1;
            gpio.pad   = MXC_GPIO_PAD_NONE;
            gpio.vssel = MXC_GPIO_VSSEL_VDDIOH;
            MXC_GPIO_Config(&gpio);
        }

        // Switch to new mode on maxim side
        mxc_spi_width_t spi_width;
        switch (spi_mode)
        {
            case spi_mode_t::DUAL:
            {
                spi_width = mxc_spi_width_t::SPI_WIDTH_DUAL;
                break;
            }
            case spi_mode_t::QUAD:
            {
                spi_width = mxc_spi_width_t::SPI_WIDTH_QUAD;
                break;
            }
            default:
            {
                spi_width = mxc_spi_width_t::SPI_WIDTH_STANDARD;
                break;
            }
        }
        MXC_SPI_SetWidth(MXC_SPI, spi_width);
    }

    // Initialize structures
    memset(&ocm_info, 0, sizeof(ocm_info));
    ocm_info.state = ocm_state_t::NONE;

    error          = w_hal_spi_shared_initialize();
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Get off-chip memory size
 *
 * @return uint32_t size of memory
 */
uint32_t w_hal_ocm_get_size()
{
    return SRAM_SIZE;
}

/**
 * @brief Call back function for SPI transfer completion
 *
 * @param req UART request information
 * @param result E_ABORT, E_COMM_ERR, or E_NO_ERROR
 */
static void ocm_spi_callback(void *req, int result)
{
    ocm_spi_waiting_for_interrupt = false;
    ocm_info.spi_result           = result;
}

/**
 * @brief Perform SPI transfer data request
 *
 * @param p_buffer buffer data
 * @param size buffer size
 * @param read_write true if write, false if read
 * @return wHalErrorCode OCM_TRANSFER_FAILED if failed, NO_ERROR otherwise
 */
static wHalErrorCode
transfer_data(void *p_buffer, uint32_t size, bool read_write)
{
    // RX and TX FIFO should be empty
    SYSTEM_ASSERT_EQUAL(MXC_SPI_GetRXFIFOAvailable(MXC_SPI), 0);
    SYSTEM_ASSERT_EQUAL(MXC_SPI_GetTXFIFOAvailable(MXC_SPI),
                        MXC_SPI_FIFO_DEPTH);

    SYSTEM_ASSERT_FALSE(ocm_spi_waiting_for_interrupt);

    mxc_spi_req_t *p_req = &ocm_info.spi_req;

    p_req->spi           = MXC_SPI;
    p_req->ssIdx         = 1;
    p_req->ssDeassert    = 0;
    if (read_write)
    {
        p_req->txData = reinterpret_cast<uint8_t *>(p_buffer);
        p_req->rxData = 0;
        p_req->txLen  = size;
        p_req->rxLen  = 0;
    }
    else
    {
        p_req->txData = 0;
        p_req->rxData = reinterpret_cast<uint8_t *>(p_buffer);
        p_req->txLen  = 0;
        p_req->rxLen  = size;
    }
    p_req->txCnt                  = 0;
    p_req->rxCnt                  = 0;
    p_req->completeCB             = ocm_spi_callback;
    p_req->ssDeassert             = 0;

    ocm_spi_waiting_for_interrupt = true;
    int err                       = MXC_SPI_MasterTransactionDMA(p_req);
    if (err != E_NO_ERROR)
    {
        ocm_spi_waiting_for_interrupt = false;
        return wHalErrorCode::OCM_TRANSFER_FAILED;
    }

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Handler for processing current OCM requests
 *
 * @return wHalErrorCode BUSY if ocm request outstanding, NO_ERROR otherwise
 */
wHalErrorCode w_hal_ocm_handler()
{
    wHalErrorCode return_error = wHalErrorCode::BUSY;
    wHalErrorCode error;

    switch (ocm_info.state)
    {
        case ocm_state_t::CHIP_SELECT:
        {
            if (w_hal_spi_shared_request_baton_for_ocm() == wHalErrorCode::BUSY)
            {
                return return_error;
            }

            w_hal_ocm_cs(true);
            ocm_info.state = ocm_state_t::SEND_COMMAND_SEQUENCE;
        }
        // FALL-THROUGH
        case ocm_state_t::SEND_COMMAND_SEQUENCE:
        {
            sram_opcode_t opcode = ocm_info.read_write ? sram_opcode_t::WRITE :
                                                         sram_opcode_t::READ;

            ocm_info.command_mem[0] = static_cast<uint8_t>(opcode);
            for (uint8_t index = 1; index < sizeof(ocm_info.command_mem);
                 index++)
            {
                ocm_info.command_mem[index] =
                    ocm_info.memory_address >>
                    (CHAR_BIT * (sizeof(ocm_info.command_mem) - 1 - index));
            }

            // Send command sequence for Write/Read
            error = transfer_data(ocm_info.command_mem,
                                  sizeof(ocm_info.command_mem),
                                  true);
            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            ocm_info.state = ocm_state_t::WAIT_FOR_SEND_COMMAND_SEQUENCE_DONE;
        }
        // FALL-THROUGH
        case ocm_state_t::WAIT_FOR_SEND_COMMAND_SEQUENCE_DONE:
        {
            if (w_hal_ocm_check_spi_in_progress())
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(ocm_info.spi_result, 0);

            ocm_info.state = ocm_state_t::DUMMY_CYCLES;
        }
        // FALL-THROUGH
        case ocm_state_t::DUMMY_CYCLES:
        {
            // Dummy cycles are only needed for reads in dual and quad modes
            if ((spi_mode != spi_mode_t::SINGLE) && !ocm_info.read_write)
            {
                // Send dummy data
                uint32_t bytes =
                    ((spi_mode == spi_mode_t::QUAD) ? (QUAD_DUMMY_CYCLES * 4) :
                                                      (DUAL_DUMMY_CYCLES * 2)) /
                    CHAR_BIT;

                ocm_info.command_mem[0] = 0;
                error = transfer_data(ocm_info.command_mem, bytes, false);
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            }

            ocm_info.state = ocm_state_t::WAIT_FOR_DUMMY_CYCLES;
        }
        // FALL-THROUGH
        case ocm_state_t::WAIT_FOR_DUMMY_CYCLES:
        {
            if (w_hal_ocm_check_spi_in_progress())
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(ocm_info.spi_result, 0);

            ocm_info.state = ocm_state_t::READ_WRITE_DATA;
        }
        // FALL-THROUGH
        case ocm_state_t::READ_WRITE_DATA:
        {
            error = transfer_data(ocm_info.p_current_buffer,
                                  ocm_info.buffer_size,
                                  ocm_info.read_write);
            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            ocm_info.state = ocm_state_t::WAIT_FOR_READ_WRITE_DATA;
        }
        // FALL-THROUGH
        case ocm_state_t::WAIT_FOR_READ_WRITE_DATA:
        {
            if (w_hal_ocm_check_spi_in_progress())
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(ocm_info.spi_result, 0);

            w_hal_ocm_cs(false);

            error = w_hal_spi_shared_release_baton_for_ocm();
            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            ocm_info.state = ocm_state_t::DONE;
        }
        // FALL-THROUGH
        case ocm_state_t::DONE:
        {
            // Wait for clear
            return_error = wHalErrorCode::NO_ERROR;
            break;
        }
        default:
        {
            SYSTEM_ASSERT_EQUAL(ocm_info.state, ocm_state_t::NONE);
            return_error = wHalErrorCode::NO_ERROR;
            break;
        }
    }

    return return_error;
}

/**
 * @brief Setup and perform read or write of data from/to address in memory
 *
 * @param address byte address in memory
 * @param p_buffer buffer data
 * @param size buffer size
 * @param read_write true if write, false if read
 * @return wHalErrorCode OCM_ADDRESS_OUT_OF_RANGE if address out of range, BUSY
 * if command is already pending, OCM_WRITE_IN_PROGRESS if read_write=true,
 * OCM_READ_IN_PROGRESS if read_write=false
 */
static wHalErrorCode w_hal_ocm_read_write_data(uint32_t address,
                                               void *   p_buffer,
                                               uint32_t size,
                                               bool     read_write)
{
    if ((address >= SRAM_SIZE) || (address + size > SRAM_SIZE))
    {
        return wHalErrorCode::OCM_ADDRESS_OUT_OF_RANGE;
    }

    if (ocm_info.state != ocm_state_t::NONE)
    {
        return wHalErrorCode::BUSY;
    }

    SYSTEM_ASSERT_NOT_EQUAL(p_buffer, static_cast<void *>(nullptr));
    SYSTEM_ASSERT_NOT_EQUAL(size, 0);

    ocm_info.memory_address   = address;
    ocm_info.p_current_buffer = p_buffer;
    ocm_info.buffer_size      = size;
    ocm_info.read_write       = read_write;
    ocm_info.state            = ocm_state_t::SEQUENCE_FIRST;

    wHalErrorCode error       = w_hal_ocm_handler();
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::BUSY);

    if (read_write)
    {
        return wHalErrorCode::OCM_WRITE_IN_PROGRESS;
    }
    else
    {
        return wHalErrorCode::OCM_READ_IN_PROGRESS;
    }
}

/**
 * @brief Setup and perform read of data from address in memory
 *
 * @param address byte address in memory
 * @param p_buffer buffer data
 * @param size buffer size
 * @return wHalErrorCode OCM_ADDRESS_OUT_OF_RANGE if address out of range, BUSY
 * if command is already pending, OCM_READ_IN_PROGRESS otherwise
 */
wHalErrorCode
w_hal_ocm_read_data(uint32_t address, void *p_buffer, uint32_t size)
{
    return w_hal_ocm_read_write_data(address, p_buffer, size, false);
}

/**
 * @brief Setup and perform write of data to address in memory
 *
 * @param address byte address in memory
 * @param p_buffer buffer data
 * @param size buffer size
 * @return wHalErrorCode OCM_ADDRESS_OUT_OF_RANGE if address out of range, BUSY
 * if command is already pending, OCM_WRITE_IN_PROGRESS otherwise
 */
wHalErrorCode
w_hal_ocm_write_data(uint32_t address, void *p_buffer, uint32_t size)
{
    return w_hal_ocm_read_write_data(address, p_buffer, size, true);
}

/**
 * @brief Check if ocm request is done
 *
 * @return wHalErrorCode OCM_COMMAND_DONE if done, BUSY otherwise
 */
wHalErrorCode w_hal_ocm_check_status()
{
    return (ocm_info.state == ocm_state_t::DONE) ?
               wHalErrorCode::OCM_COMMAND_DONE :
               wHalErrorCode::BUSY;
}

/**
 * @brief Clear completion status after ocm request is done
 *
 * @return wHalErrorCode NO_ERROR
 */
wHalErrorCode w_hal_ocm_clear_completion_status()
{
    SYSTEM_ASSERT_EQUAL(ocm_info.state, ocm_state_t::DONE);

    ocm_info.state = ocm_state_t::NONE;

    return wHalErrorCode::NO_ERROR;
}

#endif // __CORE__ == OFF_CHIP_MEMORY_CORE