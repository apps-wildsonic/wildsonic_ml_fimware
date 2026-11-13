#ifndef _PREDICTION_LOG_HPP
#define _PREDICTION_LOG_HPP

#include "w_hal_rtc.hpp"
#include <stdint.h>

/**
 * Small single-producer/single-consumer ring of per-window detection results.
 * DetectTask pushes, StorageTask pops and appends them to /predictions_v2.csv.
 * Producer and consumer must run on the same core (DETECT_CORE == STORAGE_CORE,
 * the default). Oldest entries are dropped if the SD card cannot keep up.
 */
struct PredictionRecord
{
    uint32_t window; // window counter since boot
    w_hal_rtc_time_st
        window_start_utc; // UTC time when first sample entered window
    w_hal_rtc_time_st
             window_end_utc; // UTC time when audio window ended [start, end)
    uint32_t window_samples; // exactly 144000 for valid window
    w_hal_rtc_time_st
             inference_completed_utc; // UTC time when CNN inference completed
    uint16_t top1_id;
    uint16_t top1_q8; // full uint16_t Q8 (0..256), no truncation
    uint16_t top2_id;
    uint16_t top2_q8; // full uint16_t Q8 (0..256), no truncation
    uint32_t cnn_us;  // CNN accelerator time
};

class PredictionLog
{
  public:
    static const uint32_t CAPACITY = 32;
    static void           push(const PredictionRecord &rec);
    static bool           pop(PredictionRecord &rec);
    static bool           peek(PredictionRecord &rec);
    static uint32_t       count();
    static bool           isEmpty();

  private:
    static PredictionRecord  s_ring[CAPACITY];
    static volatile uint32_t s_head; // next write
    static volatile uint32_t s_tail; // next read
};

#endif
