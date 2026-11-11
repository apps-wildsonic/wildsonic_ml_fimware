/*
 * PCM clip storage in CNN data memory - see pcm_store.h.
 */
#include "pcm_store.h"
#include <string.h>

static uint32_t s_count;
static int16_t  s_min, s_max;

#ifdef PCM_STORE_HOST
static uint32_t host_mem[PCM_STORE_NUM_INSTANCES][PCM_STORE_WORDS_PER_INST];
static inline volatile uint32_t *instance_base(uint32_t inst)
{
    return host_mem[inst];
}
#else
static inline volatile uint32_t *instance_base(uint32_t inst)
{
    return (volatile uint32_t *)CNN_DATA_INSTANCE(PCM_STORE_FIRST_INSTANCE +
                                                  inst);
}
#endif

void pcm_store_reset(void)
{
    s_count = 0;
    s_min   = INT16_MAX;
    s_max   = INT16_MIN;
}

uint32_t pcm_store_count(void)
{
    return s_count;
}
int16_t pcm_store_min(void)
{
    return s_count ? s_min : 0;
}
int16_t pcm_store_max(void)
{
    return s_count ? s_max : 0;
}

int pcm_store_append(const int16_t *samples, uint32_t n)
{
    if ((n & 1u) || (s_count & 1u) || s_count + n > PCM_STORE_CAPACITY)
        return -1;

    uint32_t word = s_count / 2u;
    uint32_t i    = 0;
    while (i < n)
    {
        volatile uint32_t *dst =
            instance_base(word / PCM_STORE_WORDS_PER_INST) +
            (word % PCM_STORE_WORDS_PER_INST);
        uint32_t room =
            PCM_STORE_WORDS_PER_INST - (word % PCM_STORE_WORDS_PER_INST);
        uint32_t todo = (n - i) / 2u;
        if (todo > room)
            todo = room;
        for (uint32_t k = 0; k < todo; k++)
        {
            int16_t a = samples[i + 2 * k], b = samples[i + 2 * k + 1];
            if (a < s_min)
                s_min = a;
            if (a > s_max)
                s_max = a;
            if (b < s_min)
                s_min = b;
            if (b > s_max)
                s_max = b;
            dst[k] = (uint32_t)(uint16_t)a | ((uint32_t)(uint16_t)b << 16);
        }
        i += 2u * todo;
        word += todo;
    }
    s_count += n;
    return 0;
}

static void store_read(void *ctx, uint32_t start, int16_t *dst, uint32_t n)
{
    (void)ctx;
    uint32_t idx = start;
    while (n)
    {
        if (idx >= s_count)
        {
            memset(dst, 0, n * sizeof(int16_t));
            return;
        }
        uint32_t                 word = idx / 2u;
        const volatile uint32_t *src =
            instance_base(word / PCM_STORE_WORDS_PER_INST) +
            (word % PCM_STORE_WORDS_PER_INST);
        uint32_t words_left =
            PCM_STORE_WORDS_PER_INST - (word % PCM_STORE_WORDS_PER_INST);

        if (idx & 1u)
        { /* odd start: take the high half */
            *dst++ = (int16_t)(uint16_t)(*src >> 16);
            idx++;
            n--;
            continue;
        }
        uint32_t pairs = n / 2u;
        if (pairs > words_left)
            pairs = words_left;
        if (pairs > (s_count - idx) / 2u)
            pairs = (s_count - idx) / 2u;
        for (uint32_t k = 0; k < pairs; k++)
        {
            uint32_t v     = src[k];
            dst[2 * k]     = (int16_t)(uint16_t)(v & 0xffffu);
            dst[2 * k + 1] = (int16_t)(uint16_t)(v >> 16);
        }
        dst += 2u * pairs;
        idx += 2u * pairs;
        n -= 2u * pairs;
        if (n == 1u && idx < s_count)
        { /* odd tail: low half only */
            *dst++ = (int16_t)(uint16_t)(instance_base((idx / 2u) /
                                                       PCM_STORE_WORDS_PER_INST)
                                             [(idx / 2u) %
                                              PCM_STORE_WORDS_PER_INST] &
                                         0xffffu);
            idx++;
            n--;
        }
    }
}

const pcm_source_t pcm_store_source = {store_read, 0};
