#if __CORE__ == CORE_0

#include "OfflineBenchTask.hpp"

#include "Buffer.hpp"
#include "assert.hpp"
#include "globals.hpp"
#include "model_manifest.h"
#include "mxc.h"
#include "mxc_delay.h"
#include "shared.hpp"
#include "w_hal_cnn.hpp"
#include "w_hal_i2s.hpp"
#include "w_hal_system.hpp"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint32_t SystemCoreClock;

namespace
{
    constexpr uint32_t kWindowBytes = MODEL_CLIP_SAMPLES * sizeof(int16_t);
    constexpr uint32_t kIoBytes     = BUFFER_SIZE;

    uint32_t           cycle_count()
    {
        return DWT->CYCCNT;
    }

    uint32_t cycles_to_us(uint32_t cycles)
    {
        return SystemCoreClock ?
                   static_cast<uint32_t>(
                       (static_cast<uint64_t>(cycles) * 1000000u) /
                       SystemCoreClock) :
                   0;
    }

    uint32_t read_u32le(const uint8_t *p)
    {
        return static_cast<uint32_t>(p[0]) |
               (static_cast<uint32_t>(p[1]) << 8) |
               (static_cast<uint32_t>(p[2]) << 16) |
               (static_cast<uint32_t>(p[3]) << 24);
    }

    uint16_t read_u16le(const uint8_t *p)
    {
        return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
    }
} // namespace

void OfflineBenchTask::initialize(bool model_ready)
{
    Task::initialize();
    m_model_ready = model_ready;
}

bool OfflineBenchTask::read_exact(wFileHandle file, void *buffer, uint32_t size)
{
    uint8_t *p    = static_cast<uint8_t *>(buffer);
    uint32_t done = 0;
    while (done < size)
    {
        uint32_t            bytes_read = 0;
        const uint32_t      before     = cycle_count();
        const wHalErrorCode error      = w_hal_sd_card_read_from_file(p + done,
                                                                 size - done,
                                                                 bytes_read,
                                                                 file);
        m_sd_cycles += cycle_count() - before;
        if (error == wHalErrorCode::BUSY)
        {
            continue;
        }
        if (error != wHalErrorCode::NO_ERROR || bytes_read == 0)
        {
            return false;
        }
        done += bytes_read;
    }
    return true;
}

bool OfflineBenchTask::next_manifest_line(char *line, uint32_t capacity)
{
    if (capacity < 2 || m_manifest == nullptr)
    {
        return false;
    }
    uint32_t used = 0;
    while (true)
    {
        if (m_manifest_index >= m_manifest_length)
        {
            uint32_t            bytes_read = 0;
            const uint32_t      before     = cycle_count();
            const wHalErrorCode error =
                w_hal_sd_card_read_from_file(m_manifest_buffer,
                                             sizeof(m_manifest_buffer),
                                             bytes_read,
                                             m_manifest);
            m_sd_cycles += cycle_count() - before;
            if (error == wHalErrorCode::BUSY)
            {
                continue;
            }
            if (error != wHalErrorCode::NO_ERROR || bytes_read == 0)
            {
                if (used == 0)
                {
                    return false;
                }
                break;
            }
            m_manifest_index  = 0;
            m_manifest_length = bytes_read;
        }

        const char c = static_cast<char>(m_manifest_buffer[m_manifest_index++]);
        if (c == '\n' || c == '\r')
        {
            if (used == 0)
            {
                continue;
            }
            break;
        }
        if (used + 1 >= capacity)
        {
            return false;
        }
        line[used++] = c;
    }
    line[used] = '\0';
    return used != 0;
}

bool OfflineBenchTask::open_pcm_data(wFileHandle file,
                                     uint32_t &  data_offset,
                                     uint32_t &  data_size)
{
    uint8_t riff[12];
    if (!read_exact(file, riff, sizeof(riff)) || memcmp(riff, "RIFF", 4) != 0 ||
        memcmp(riff + 8, "WAVE", 4) != 0)
    {
        return false;
    }

    bool     valid_fmt = false;
    uint32_t offset    = sizeof(riff);
    uint8_t  chunk[8];
    while (true)
    {
        if (!read_exact(file, chunk, sizeof(chunk)))
        {
            return false;
        }
        const uint32_t chunk_size     = read_u32le(chunk + 4);
        const uint32_t payload_offset = offset + sizeof(chunk);
        if (memcmp(chunk, "fmt ", 4) == 0)
        {
            uint8_t fmt[16];
            if (chunk_size < sizeof(fmt) || !read_exact(file, fmt, sizeof(fmt)))
            {
                return false;
            }
            valid_fmt = read_u16le(fmt) == 1 && read_u16le(fmt + 2) == 1 &&
                        read_u32le(fmt + 4) == MODEL_SAMPLE_RATE_HZ &&
                        read_u16le(fmt + 14) == 16;
            if (w_hal_sd_card_seek(file,
                                   payload_offset + chunk_size +
                                       (chunk_size & 1u)) !=
                wHalErrorCode::NO_ERROR)
            {
                return false;
            }
        }
        else if (memcmp(chunk, "data", 4) == 0)
        {
            if (!valid_fmt || chunk_size == 0 || (chunk_size & 1u))
            {
                return false;
            }
            data_offset = payload_offset;
            data_size   = chunk_size;
            return w_hal_sd_card_seek(file, data_offset) ==
                   wHalErrorCode::NO_ERROR;
        }
        else
        {
            if (w_hal_sd_card_seek(file,
                                   payload_offset + chunk_size +
                                       (chunk_size & 1u)) !=
                wHalErrorCode::NO_ERROR)
            {
                return false;
            }
        }
        offset = payload_offset + chunk_size + (chunk_size & 1u);
    }
}

bool OfflineBenchTask::run_file(uint16_t expected_class, const char *path)
{
    wFileHandle   file = nullptr;
    wHalErrorCode error =
        w_hal_sd_card_open_file(path,
                                static_cast<uint32_t>(strlen(path)),
                                file);
    if (error != wHalErrorCode::NO_ERROR)
    {
        printf("AIBENCH open_failed path=%s error=%d\n",
               path,
               static_cast<int>(error));
        print_skip(path, "open_failed");
        return false;
    }

    uint32_t data_offset = 0;
    uint32_t data_size   = 0;
    if (!open_pcm_data(file, data_offset, data_size))
    {
        w_hal_sd_card_close_file(file);
        print_skip(path, "wav_must_be_pcm_48k_mono_s16");
        return false;
    }

    const uint32_t windows = (data_size + kWindowBytes - 1) / kWindowBytes;
    for (uint32_t window = 0; window < windows; ++window)
    {
        w_hal_cnn_begin_window();
        uint32_t remaining = (data_size - window * kWindowBytes);
        if (remaining > kWindowBytes)
        {
            remaining = kWindowBytes;
        }

        const uint32_t total_start     = cycle_count();
        const uint32_t sd_start        = m_sd_cycles;
        uint32_t       bytes_in_window = 0;
        while (bytes_in_window < remaining)
        {
            uint32_t bytes = remaining - bytes_in_window;
            if (bytes > kIoBytes)
            {
                bytes = kIoBytes;
            }
            uint8_t *buffer = get_buffer_address(0);
            if (!read_exact(file, buffer, bytes) ||
                !w_hal_cnn_feed_pcm(
                    reinterpret_cast<int16_t *>(static_cast<void *>(buffer)),
                    bytes / sizeof(int16_t)))
            {
                w_hal_sd_card_close_file(file);
                print_skip(path, "read_or_pcm_feed_failed");
                return false;
            }
            bytes_in_window += bytes;
        }

        // Last short clip is zero-padded to the model's fixed 3-second input.
        while (bytes_in_window < kWindowBytes)
        {
            uint32_t bytes = kWindowBytes - bytes_in_window;
            if (bytes > kIoBytes)
            {
                bytes = kIoBytes;
            }
            uint8_t *buffer = get_buffer_address(0);
            memset(buffer, 0, bytes);
            if (!w_hal_cnn_feed_pcm(
                    reinterpret_cast<int16_t *>(static_cast<void *>(buffer)),
                    bytes / sizeof(int16_t)))
            {
                w_hal_sd_card_close_file(file);
                print_skip(path, "zero_pad_failed");
                return false;
            }
            bytes_in_window += bytes;
        }

        const uint32_t frontend_start = cycle_count();
        for (uint32_t frame = 0; frame < MODEL_N_FRAMES_PADDED; ++frame)
        {
            w_hal_cnn_frontend_step(static_cast<int>(frame));
        }
        const uint32_t frontend_cycles = cycle_count() - frontend_start;

        const uint32_t cnn_start       = cycle_count();
        w_hal_cnn_start();
        while (!w_hal_cnn_poll_complete())
        {
        }
        DetectResult result{};
        w_hal_cnn_finish(result);
        const uint32_t cnn_cycles       = cycle_count() - cnn_start;
        const uint32_t total_cycles     = cycle_count() - total_start;

        const uint32_t sd_window_cycles = m_sd_cycles - sd_start;
        const uint16_t scored_class     = result.top1_class_id;
        const bool     correct          = scored_class == expected_class;
        ++m_window_count;
        if (correct)
        {
            ++m_correct_windows;
        }
        m_total_samples += MODEL_CLIP_SAMPLES;
        printf("AIBENCH file=%lu path=%s window=%lu expected=%u:%s top1=%u:%s "
               "q8=%u top2=%u:%s q8=%u correct=%u cpu=core0:100%%,core1:idle "
               "sd_us=%lu frontend_us=%lu cnn_us=%lu cnn_hw_cycles=%lu "
               "total_us=%lu "
               "peripherals=UART:console,SD:read,CNN:compute,I2S:off,OCM:"
               "paused,RTC:clock,I2C:idle,PM:paused,BLE/GSM:tasks-paused\n",
               static_cast<unsigned long>(m_file_count + 1),
               path,
               static_cast<unsigned long>(window + 1),
               static_cast<unsigned>(expected_class),
               model_class_label(expected_class),
               static_cast<unsigned>(result.top1_class_id),
               model_class_label(result.top1_class_id),
               static_cast<unsigned>(result.top1_confidence_q8),
               static_cast<unsigned>(result.top2_class_id),
               model_class_label(result.top2_class_id),
               static_cast<unsigned>(result.top2_confidence_q8),
               correct ? 1u : 0u,
               static_cast<unsigned long>(cycles_to_us(sd_window_cycles)),
               static_cast<unsigned long>(cycles_to_us(frontend_cycles)),
               static_cast<unsigned long>(cycles_to_us(cnn_cycles)),
               static_cast<unsigned long>(result.cnn_time_cycles),
               static_cast<unsigned long>(cycles_to_us(total_cycles)));
    }
    ++m_file_count;
    w_hal_sd_card_close_file(file);
    return true;
}

void OfflineBenchTask::print_skip(const char *path, const char *reason)
{
    ++m_skipped_files;
    printf("AIBENCH file=%s status=SKIP reason=%s cpu=core0:100%%,core1:idle "
           "peripherals=UART:console,SD:active,CNN:idle,I2S:off,OCM:paused,RTC:"
           "clock,I2C:idle,PM:paused,BLE/GSM:tasks-paused\n",
           path,
           reason);
}

bool OfflineBenchTask::start_run()
{
    if (!m_model_ready)
    {
        printf("AIBENCH ERROR model_not_ready (AI init/KAT did not pass)\n");
        return false;
    }

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

#if AUDIO_CORE == CORE_0
    if (w_hal_i2s_teardown() != wHalErrorCode::NO_ERROR)
    {
        printf("AIBENCH ERROR could_not_stop_i2s\n");
        return false;
    }
#endif

    // Reset current working directory to SD root so absolute or relative paths
    // resolve cleanly
    w_hal_sd_card_goto_folder("/", 1);

    const char *        manifest = shared_glbl.offline_bench_manifest;
    const wHalErrorCode error =
        w_hal_sd_card_open_file(manifest,
                                static_cast<uint32_t>(strlen(manifest)),
                                m_manifest);
    if (error != wHalErrorCode::NO_ERROR)
    {
        printf("AIBENCH ERROR manifest_open_failed path=%s error=%d\n",
               manifest,
               static_cast<int>(error));
        return false;
    }
    printf("AIBENCH START manifest=%s classes=%u sample_rate=%u "
           "window_samples=%u\n",
           manifest,
           static_cast<unsigned>(MODEL_NUM_CLASSES),
           static_cast<unsigned>(MODEL_SAMPLE_RATE_HZ),
           static_cast<unsigned>(MODEL_CLIP_SAMPLES));
    return true;
}

void OfflineBenchTask::finish_and_reset()
{
    if (m_manifest != nullptr)
    {
        w_hal_sd_card_close_file(m_manifest);
        m_manifest = nullptr;
    }
    printf(
        "AIBENCH DONE files=%lu windows=%lu correct=%lu skipped=%lu "
        "top1_pct=%lu samples=%llu; rebooting to restore normal operation\n",
        static_cast<unsigned long>(m_file_count),
        static_cast<unsigned long>(m_window_count),
        static_cast<unsigned long>(m_correct_windows),
        static_cast<unsigned long>(m_skipped_files),
        static_cast<unsigned long>(
            m_window_count ? (100u * m_correct_windows) / m_window_count : 0u),
        static_cast<unsigned long long>(m_total_samples));
    MXC_Delay(MXC_DELAY_MSEC(300));
    w_hal_system_reset();
    while (true)
    {
        __WFI();
    }
}

TaskErrorCode OfflineBenchTask::run()
{
    if (!m_started)
    {
        m_started = true;
        if (!start_run())
        {
            finish_and_reset();
            return TaskErrorCode::NoError;
        }
    }

    char line[192];
    if (!next_manifest_line(line, sizeof(line)))
    {
        finish_and_reset();
        return TaskErrorCode::NoError;
    }

    char *comma = strchr(line, ',');
    if (comma == nullptr)
    {
        print_skip(line, "manifest_row_expected_class,path");
        return TaskErrorCode::NoError;
    }
    *comma++ = '\0';
    while (isspace(static_cast<unsigned char>(*comma)))
    {
        ++comma;
    }
    char *end = comma + strlen(comma);
    while (end > comma && isspace(static_cast<unsigned char>(end[-1])))
    {
        *--end = '\0';
    }
    char *              id_end = nullptr;
    const unsigned long id     = strtoul(line, &id_end, 10);
    if (id_end == line || *id_end != '\0' || id >= MODEL_NUM_CLASSES ||
        comma[0] == '\0')
    {
        // A header row is permitted and ignored.
        if (strcmp(line, "class_id") == 0)
        {
            return TaskErrorCode::NoError;
        }
        print_skip(line, "invalid_manifest_row");
        return TaskErrorCode::NoError;
    }

    run_file(static_cast<uint16_t>(id), comma);
    return TaskErrorCode::NoError;
}

#endif
