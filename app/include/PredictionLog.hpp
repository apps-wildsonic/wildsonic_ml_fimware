#ifndef _PREDICTION_LOG_HPP
#define _PREDICTION_LOG_HPP

#include <stdint.h>

/**
 * Small single-producer/single-consumer ring of per-window detection results.
 * DetectTask pushes, StorageTask pops and appends them to /predictions.csv.
 * Producer and consumer must run on the same core (DETECT_CORE == STORAGE_CORE,
 * the default). Oldest entries are dropped if the SD card cannot keep up.
 */
struct PredictionRecord
{
    uint32_t window;      // window counter since boot
    uint32_t utc_seconds; // RTC time (UTC) when the window completed
    uint32_t cnn_us;      // CNN accelerator time
    uint8_t  top1_id;
    uint8_t  top1_q8;
    uint8_t  top2_id;
    uint8_t  top2_q8;
};

class PredictionLog
{
  public:
    static void push(const PredictionRecord &rec);
    static bool pop(PredictionRecord &rec);

  private:
    static const uint32_t CAPACITY = 32;
    static PredictionRecord s_ring[CAPACITY];
    static volatile uint32_t s_head; // next write
    static volatile uint32_t s_tail; // next read
};

#endif
