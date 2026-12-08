#ifndef _OFFLINE_BENCH_TASK_HPP
#define _OFFLINE_BENCH_TASK_HPP

#include "Task.hpp"
#include "w_hal_sd_card.hpp"
#include <stdint.h>

class OfflineBenchTask :
    public Task
{
  public:
    void          initialize(bool model_ready);
    TaskErrorCode run() override;
    bool          is_detect_enabled() const
    {
        return m_model_ready;
    }

  private:
    bool start_run();
    bool next_manifest_line(char *line, uint32_t capacity);
    bool read_exact(wFileHandle file, void *buffer, uint32_t size);
    bool
    open_pcm_data(wFileHandle file, uint32_t &data_offset, uint32_t &data_size);
    bool        run_file(uint16_t expected_class, const char *path);
    void        print_skip(const char *path, const char *reason);
    void        finish_and_reset();

    bool        m_model_ready     = false;
    bool        m_started         = false;
    uint32_t    m_file_count      = 0;
    uint32_t    m_window_count    = 0;
    uint32_t    m_correct_windows = 0;
    uint32_t    m_skipped_files   = 0;
    uint64_t    m_total_samples   = 0;
    wFileHandle m_manifest        = nullptr;
    uint8_t     m_manifest_buffer[512]{};
    uint32_t    m_manifest_index  = 0;
    uint32_t    m_manifest_length = 0;
    uint32_t    m_sd_cycles       = 0;
};

#endif
