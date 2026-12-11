// BLE firmware upgrade for the custom HC-42 build, included by BleComm.cpp.
//
// Follows wildsonic-nano-firmware app/BleComm.cpp (commit a56451d), with the
// same protocol the companion app speaks:
//   FW_START <name> <size> <crc32 hex>  -> FW_READY <block size>
//   binary frames AA 55 | seq | len | data | CRC16  -> FW_ACK / FW_NACK
//   FW_FINALIZE -> FW_COMPLETE, FW_ABORT -> FW_ABORTED
// RTS/CTS flow control is on only while a transfer is running.
//
// Differences from the nano: the unused base64 FW_DATA path is left out; the
// UART interrupt never reads the clock; "wildsonic_ml_vX.Y.Z.bin" is saved as
// "wildsonic_vX.Y.Z.bin", the only name the bootloader accepts.

static const uint8_t  FW_FRAME_SYNC_BYTE0 = 0xAA;
static const uint8_t  FW_FRAME_SYNC_BYTE1 = 0x55;
static const uint16_t FW_FRAME_HEADER_LEN = 6; // sync(2) + seq(2) + len(2)
static const uint16_t FW_FRAME_CRC_LEN    = 2;
// 2 KB, not the nano's 4 KB: the larger buffer does not fit in this chip's RAM.
// The app uses whatever size FW_READY announces.
static const uint16_t FW_BLOCK_SIZE       = 2048;
static const uint16_t FW_MAX_FRAME_SIZE =
    FW_FRAME_HEADER_LEN + FW_BLOCK_SIZE + FW_FRAME_CRC_LEN;
static const uint64_t FW_TRANSFER_TIMEOUT_MS     = 10000;
static const uint64_t FW_PARTIAL_FRAME_TIMEOUT_MS = 500;

enum class BleRxMode : uint8_t
{
    COMMAND,
    BINARY,
    BLOCK_PENDING // a whole frame is waiting to be written
};

struct BleFwTransfer
{
    volatile BleRxMode rx_mode;
    // 2 spare bytes in front, so the data after the 6-byte header is
    // 4-byte aligned for the SD driver
    uint8_t            storage[2 + FW_MAX_FRAME_SIZE] __attribute__((aligned(4)));
    volatile uint16_t  rx_index;
    uint16_t           frame_length;
    volatile uint8_t   rx_activity; // set by the interrupt, timed by the task
    uint8_t            write_started;

    char               name[48];
    char               tmp_path[64];
    char               final_path[64];
    wFileHandle        file;

    uint32_t           size;
    uint32_t           received;
    uint32_t           expected_crc32;
    uint32_t           crc32;
    uint16_t           next_seq;
    uint64_t           last_activity_ms;

    volatile uint8_t   start_pending;
    volatile uint8_t   finalize_pending;
    volatile uint8_t   abort_pending;
};

static BleFwTransfer s_fw;
static uint8_t *const s_fw_frame = s_fw.storage + 2;

static uint16_t fw_crc16(const uint8_t *p_data, uint16_t length)
{
    uint16_t crc = 0xFFFF;
    while (length--)
    {
        crc ^= static_cast<uint16_t>(*p_data++) << 8;
        for (int i = 0; i < 8; i++)
        {
            crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) : (crc << 1);
        }
    }
    return crc;
}

/**
 * @brief Take one received byte while a transfer is running (UART interrupt).
 * @return true if the byte belonged to the transfer
 */
static bool fw_consume_byte(uint8_t byte)
{
    if (s_fw.rx_mode == BleRxMode::COMMAND)
    {
        return false;
    }
    s_fw.rx_activity = 1;
    if (s_fw.rx_mode == BleRxMode::BLOCK_PENDING)
    {
        return true;
    }

    if (s_fw.rx_index == 0)
    {
        if (byte == FW_FRAME_SYNC_BYTE0)
        {
            s_fw_frame[0] = byte;
            s_fw.rx_index = 1;
        }
        return true;
    }
    if (s_fw.rx_index == 1)
    {
        if (byte == FW_FRAME_SYNC_BYTE1)
        {
            s_fw_frame[1] = byte;
            s_fw.rx_index = 2;
        }
        else if (byte != FW_FRAME_SYNC_BYTE0)
        {
            s_fw.rx_index = 0;
        }
        return true;
    }

    s_fw_frame[s_fw.rx_index++] = byte;
    if (s_fw.rx_index == FW_FRAME_HEADER_LEN)
    {
        const uint16_t length = static_cast<uint16_t>(s_fw_frame[4]) |
                                (static_cast<uint16_t>(s_fw_frame[5]) << 8);
        if ((length == 0) || (length > FW_BLOCK_SIZE))
        {
            s_fw.rx_index     = 0;
            s_fw.frame_length = 0;
            return true;
        }
        s_fw.frame_length =
            FW_FRAME_HEADER_LEN + length + FW_FRAME_CRC_LEN;
    }
    if ((s_fw.rx_index >= FW_FRAME_HEADER_LEN) &&
        (s_fw.rx_index >= s_fw.frame_length))
    {
        s_fw.rx_mode = BleRxMode::BLOCK_PENDING;
    }
    return true;
}

/**
 * @brief Check FW_START and ask for the recording to pause (UART interrupt).
 * No SD card access here.
 */
static void fw_handle_start(const char *p_args)
{
    char          name[48] = {0};
    unsigned long size     = 0;
    unsigned long crc32    = 0;

    if ((sscanf(p_args, "%47s %lu %lx", name, &size, &crc32) < 3) ||
        (size == 0))
    {
        ble_printf("FW_ERROR BAD_ARGS\r\n");
        return;
    }

    const size_t name_length = strlen(name);
    bool         name_ok =
        (name_length <= 40) && (strstr(name, "..") == nullptr);
    for (size_t i = 0; name_ok && (i < name_length); i++)
    {
        name_ok = isalnum(static_cast<unsigned char>(name[i])) ||
                  (name[i] == '.') || (name[i] == '_') || (name[i] == '-');
    }
    if (!name_ok)
    {
        ble_printf("FW_ERROR INVALID_FILENAME\r\n");
        return;
    }

    // The phone repeats FW_START if it missed FW_READY
    const bool same = (strcmp(name, s_fw.name) == 0) && (size == s_fw.size) &&
                      (static_cast<uint32_t>(crc32) == s_fw.expected_crc32);
    if (s_fw.start_pending == 1)
    {
        if (!same)
        {
            ble_printf("FW_ERROR BUSY\r\n");
        }
        return;
    }
    if (s_fw.file != nullptr)
    {
        if (same && (s_fw.received == 0))
        {
            ble_printf("FW_READY %u\r\n", FW_BLOCK_SIZE);
        }
        else
        {
            ble_printf("FW_ERROR BUSY\r\n");
        }
        return;
    }

    static const char ML_PREFIX[] = "wildsonic_ml_v";
    const bool        is_ml =
        (strncmp(name, ML_PREFIX, sizeof(ML_PREFIX) - 1) == 0);

    snprintf(s_fw.name, sizeof(s_fw.name), "%s", name);
    snprintf(s_fw.tmp_path, sizeof(s_fw.tmp_path), "/%s.tmp", name);
    snprintf(s_fw.final_path,
             sizeof(s_fw.final_path),
             "/%s%s",
             is_ml ? "wildsonic_v" : "",
             is_ml ? name + sizeof(ML_PREFIX) - 1 : name);
    s_fw.size           = static_cast<uint32_t>(size);
    s_fw.expected_crc32 = static_cast<uint32_t>(crc32);

    w_hal_uart_set_flow_control(0, true);
    shared_glbl.firmware_upgrade_state =
        firmware_upgrade_state_t::QUIESCE_AUDIO;
    s_fw.rx_activity   = 1;
    s_fw.start_pending = 1;
}

/**
 * @brief Leave transfer mode and let recording resume
 */
static void fw_end_session()
{
    s_fw.rx_mode          = BleRxMode::COMMAND;
    s_fw.rx_index         = 0;
    s_fw.frame_length     = 0;
    s_fw.write_started    = 0;
    s_fw.start_pending    = 0;
    s_fw.finalize_pending = 0;
    s_fw.abort_pending    = 0;
    w_hal_uart_set_flow_control(0, false);
    shared_glbl.firmware_upgrade_state = firmware_upgrade_state_t::IDLE;
}

/**
 * @brief Close and delete the partial file, then end the session
 */
static void fw_fail(const char *p_reason)
{
    if (s_fw.file != nullptr)
    {
        if (w_hal_sd_card_close_file(s_fw.file) == wHalErrorCode::BUSY)
        {
            s_fw.abort_pending = 1; // try again on the next pass
            return;
        }
        s_fw.file = nullptr;
    }
    w_hal_sd_card_delete_file(s_fw.tmp_path, strlen(s_fw.tmp_path));
    fw_end_session();
    ble_printf("%s\r\n", p_reason);
}

/**
 * @brief Ready to receive the next frame
 */
static void fw_next_frame()
{
    s_fw.rx_index     = 0;
    s_fw.frame_length = 0;
    s_fw.rx_mode      = (s_fw.received >= s_fw.size) ? BleRxMode::COMMAND :
                                                       BleRxMode::BINARY;
}

/**
 * @brief SD card work and replies, in AdminTask context
 */
static void fw_process_transfer()
{
    const uint64_t now_ms = get_ble_ms_tick();
    if (s_fw.rx_activity == 1)
    {
        s_fw.rx_activity      = 0;
        s_fw.last_activity_ms = now_ms;
    }
    const uint64_t idle_ms = (now_ms > s_fw.last_activity_ms) ?
                                 (now_ms - s_fw.last_activity_ms) :
                                 0;

    if (s_fw.abort_pending == 1)
    {
        // The SD driver still holds the frame buffer until its write is done
        if ((s_fw.write_started != 0) &&
            (w_hal_sd_card_get_write_buffer_status(
                 &s_fw_frame[FW_FRAME_HEADER_LEN],
                 s_fw.frame_length - FW_FRAME_HEADER_LEN - FW_FRAME_CRC_LEN) ==
             wHalErrorCode::BUSY))
        {
            return;
        }
        fw_fail("FW_ABORTED");
        return;
    }

    if (s_fw.start_pending == 1)
    {
        if (shared_glbl.firmware_upgrade_state !=
            firmware_upgrade_state_t::READY)
        {
            if (idle_ms > FW_TRANSFER_TIMEOUT_MS)
            {
                fw_end_session();
                ble_printf("FW_ERROR QUIESCE_TIMEOUT\r\n");
            }
            return;
        }

        const wHalErrorCode error = w_hal_sd_card_create_file(
            s_fw.tmp_path, strlen(s_fw.tmp_path), s_fw.file);
        if (error == wHalErrorCode::BUSY)
        {
            return;
        }
        if ((error != wHalErrorCode::NO_ERROR) || (s_fw.file == nullptr))
        {
            fw_fail("FW_ERROR SD_CREATE_FAILED");
            return;
        }

        s_fw.start_pending    = 0;
        s_fw.next_seq         = 0;
        s_fw.received         = 0;
        s_fw.crc32            = 0xFFFFFFFF;
        s_fw.rx_index         = 0;
        s_fw.frame_length     = 0;
        s_fw.last_activity_ms = now_ms;
        s_fw.rx_mode          = BleRxMode::BINARY;
        ble_printf("FW_READY %u\r\n", FW_BLOCK_SIZE);
        return;
    }

    if (s_fw.finalize_pending == 1)
    {
        if (s_fw.received != s_fw.size)
        {
            fw_fail("FW_ERROR SIZE_MISMATCH");
            return;
        }
        if (s_fw.file != nullptr)
        {
            const wHalErrorCode error = w_hal_sd_card_close_file(s_fw.file);
            if (error == wHalErrorCode::BUSY)
            {
                return;
            }
            s_fw.file = nullptr;
            if (error != wHalErrorCode::NO_ERROR)
            {
                fw_fail("FW_ERROR SD_CLOSE_FAILED");
                return;
            }
        }
        if (s_fw.crc32 != s_fw.expected_crc32)
        {
            fw_fail("FW_ERROR CRC_MISMATCH");
            return;
        }

        const wHalErrorCode error =
            w_hal_sd_card_rename_file(s_fw.tmp_path, s_fw.final_path);
        if (error == wHalErrorCode::BUSY)
        {
            return;
        }
        if (error != wHalErrorCode::NO_ERROR)
        {
            fw_fail("FW_ERROR RENAME_FAILED");
            return;
        }
        fw_end_session();
        ble_printf("FW_COMPLETE SIZE=%u CRC=%08X\r\n",
                   static_cast<unsigned>(s_fw.received),
                   static_cast<unsigned>(s_fw.crc32));
        return;
    }

    if (s_fw.file == nullptr)
    {
        return;
    }

    if (s_fw.rx_mode != BleRxMode::BLOCK_PENDING)
    {
        if ((s_fw.rx_index > 0) && (idle_ms > FW_PARTIAL_FRAME_TIMEOUT_MS))
        {
            s_fw.rx_index     = 0;
            s_fw.frame_length = 0;
        }
        if (idle_ms > FW_TRANSFER_TIMEOUT_MS)
        {
            LOG_MSG(TraceFile::BLE_COMM_CPP, "BLE FW transfer timed out\n");
            s_fw.abort_pending = 1;
        }
        return;
    }

    const uint16_t seq = static_cast<uint16_t>(s_fw_frame[2]) |
                         (static_cast<uint16_t>(s_fw_frame[3]) << 8);
    const uint16_t length = static_cast<uint16_t>(s_fw_frame[4]) |
                            (static_cast<uint16_t>(s_fw_frame[5]) << 8);
    uint8_t *p_data = &s_fw_frame[FW_FRAME_HEADER_LEN];

    if (s_fw.write_started == 0)
    {
        const uint16_t received_crc =
            static_cast<uint16_t>(p_data[length]) |
            (static_cast<uint16_t>(p_data[length + 1]) << 8);
        if (fw_crc16(&s_fw_frame[2], 4 + length) != received_crc)
        {
            ble_printf("FW_NACK %u CRC_FAIL\r\n", seq);
            fw_next_frame();
            return;
        }
        if ((s_fw.next_seq > 0) && (seq == s_fw.next_seq - 1))
        {
            ble_printf("FW_ACK %u\r\n", seq); // repeat of a stored block
            fw_next_frame();
            return;
        }
        if (seq != s_fw.next_seq)
        {
            ble_printf("FW_NACK %u SEQ_MISMATCH\r\n", seq);
            fw_next_frame();
            return;
        }
        if (s_fw.received + length > s_fw.size)
        {
            fw_fail("FW_ERROR OVERFLOW");
            return;
        }

        const wHalErrorCode error =
            w_hal_sd_card_write_to_file(p_data, length, s_fw.file);
        if (error == wHalErrorCode::BUSY)
        {
            return;
        }
        if (error != wHalErrorCode::NO_ERROR)
        {
            fw_fail("FW_ERROR SD_WRITE_FAIL");
            return;
        }
        s_fw.write_started = 1;
    }

    // The write runs in the background and keeps using the frame buffer, so
    // only acknowledge (and accept the next frame) once it has finished.
    if (w_hal_sd_card_get_write_buffer_status(p_data, length) ==
        wHalErrorCode::BUSY)
    {
        return;
    }

    s_fw.write_started = 0;
    s_fw.crc32         = compute_crc32(p_data, length, s_fw.crc32);
    s_fw.received += length;
    s_fw.next_seq++;
    s_fw.last_activity_ms = now_ms;
    fw_next_frame();
    ble_printf("FW_ACK %u\r\n", seq);
}

/**
 * @brief Handle a line starting with FW_ (UART interrupt)
 * @return true if it was a firmware upgrade command
 */
static bool fw_handle_command(const char *p_line)
{
    if (strncmp(p_line, "FW_START ", 9) == 0)
    {
        fw_handle_start(p_line + 9);
    }
    else if (strcmp(p_line, "FW_FINALIZE") == 0)
    {
        if (s_fw.file == nullptr)
        {
            ble_printf("FW_ERROR NO_SESSION\r\n");
        }
        else
        {
            s_fw.finalize_pending = 1;
        }
    }
    else if (strcmp(p_line, "FW_ABORT") == 0)
    {
        if ((s_fw.file != nullptr) || (s_fw.start_pending == 1))
        {
            s_fw.abort_pending = 1;
        }
    }
    else
    {
        return false;
    }
    return true;
}
