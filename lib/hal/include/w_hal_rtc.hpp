#ifndef LIB_HAL_INCLUDE_W_HAL_RTC_HPP
#define LIB_HAL_INCLUDE_W_HAL_RTC_HPP

#include "w_hal_error_code.hpp"

#include <time.h>

#define SECS_PER_MIN  (60)
#define MINS_PER_HR   (60)
#define HOURS_PER_DAY (24)
#define SECS_PER_HR   (MINS_PER_HR * SECS_PER_MIN)
#define SECS_PER_DAY  (HOURS_PER_DAY * SECS_PER_HR)

/**
 * @brief POD Structure containing time difference between two time structures
 */
class w_hal_rtc_time_delta_st
{
  public:
    // Default constructor
    w_hal_rtc_time_delta_st()                                     = default;

    // Default copy constructor
    w_hal_rtc_time_delta_st(const w_hal_rtc_time_delta_st &delta) = default;

    // Constructor from seconds and milliseconds
    w_hal_rtc_time_delta_st(const time_t &time, const uint32_t ms)
    {
        seconds      = time;
        milliseconds = ms;
    }

    bool operator>(const w_hal_rtc_time_delta_st &delta)
    {
        return (seconds > delta.seconds) ||
               ((seconds == delta.seconds) &&
                (milliseconds > delta.milliseconds));
    }

    bool operator>=(const w_hal_rtc_time_delta_st &delta)
    {
        return (seconds > delta.seconds) ||
               ((seconds == delta.seconds) &&
                (milliseconds >= delta.milliseconds));
    }

    bool operator<(const w_hal_rtc_time_delta_st &delta)
    {
        return (seconds < delta.seconds) ||
               ((seconds == delta.seconds) &&
                (milliseconds < delta.milliseconds));
    }

    bool operator<=(const w_hal_rtc_time_delta_st &delta)
    {
        return (seconds < delta.seconds) ||
               ((seconds == delta.seconds) &&
                (milliseconds <= delta.milliseconds));
    }

    w_hal_rtc_time_delta_st &operator=(const w_hal_rtc_time_delta_st &delta)
    {
        seconds      = delta.seconds;
        milliseconds = delta.milliseconds;
        return *this;
    }

    w_hal_rtc_time_delta_st &operator+=(const w_hal_rtc_time_delta_st &delta)
    {
        seconds += delta.seconds;
        milliseconds += delta.milliseconds;

        // check if we need to carry to seconds
        if (milliseconds >= 1000)
        {
            seconds++;
            milliseconds -= 1000;
        }

        return *this;
    }

    int64_t  seconds;
    uint32_t milliseconds;
};

/**
 * @brief POD Structure containing time information
 */
class w_hal_rtc_time_st
{
  public:
    // Use default constructor
    w_hal_rtc_time_st()                              = default;

    // Use default copy constructor
    w_hal_rtc_time_st(const w_hal_rtc_time_st &time) = default;

    operator time_t() const
    {
        return time_seconds;
    }

    void clear()
    {
        time_seconds      = 0;
        time_milliseconds = 0;
    }

    void invalidate()
    {
        time_seconds      = INVALID_SECONDS;
        time_milliseconds = INVALID_MILLISECONDS;
    }

    bool is_valid() const
    {
        return (time_seconds != INVALID_SECONDS) &&
               (time_milliseconds != INVALID_MILLISECONDS);
    }

    w_hal_rtc_time_st &operator+=(const w_hal_rtc_time_delta_st &delta)
    {
        if (is_valid())
        {
            time_seconds += delta.seconds;
            time_milliseconds += delta.milliseconds;

            // check if we need to carry to seconds
            if (time_milliseconds >= 1000)
            {
                time_seconds++;
                time_milliseconds -= 1000;
            }
        }

        return *this;
    }

    w_hal_rtc_time_st &operator-=(const w_hal_rtc_time_delta_st &delta)
    {
        if (is_valid())
        {
            // check if we need to borrow from seconds
            if (time_milliseconds < delta.milliseconds)
            {
                time_seconds--;
                time_milliseconds += 1000;
            }

            time_seconds -= delta.seconds;
            time_milliseconds -= delta.milliseconds;

            // check if we need to carry to seconds
            if (time_milliseconds >= 1000)
            {
                time_seconds++;
                time_milliseconds -= 1000;
            }
        }

        return *this;
    }

    w_hal_rtc_time_st &operator=(const time_t &time)
    {
        time_seconds      = time;
        time_milliseconds = 0;
        return *this;
    }

    w_hal_rtc_time_st &operator=(const w_hal_rtc_time_st &time)
    {
        time_seconds      = time.time_seconds;
        time_milliseconds = time.time_milliseconds;
        return *this;
    }

    bool operator==(const w_hal_rtc_time_st &time)
    {
        return (time_seconds == time.time_seconds) &&
               (time_milliseconds == time.time_milliseconds);
    }

    bool operator!=(const w_hal_rtc_time_st &time)
    {
        return (time_seconds != time.time_seconds) ||
               (time_milliseconds != time.time_milliseconds);
    }

    bool operator<(const w_hal_rtc_time_st &time)
    {
        return (time_seconds < time.time_seconds) ||
               ((time_seconds == time.time_seconds) &&
                (time_milliseconds < time.time_milliseconds));
    }

    bool operator<=(const w_hal_rtc_time_st &time)
    {
        return (time_seconds < time.time_seconds) ||
               ((time_seconds == time.time_seconds) &&
                (time_milliseconds <= time.time_milliseconds));
    }

    bool operator>(const w_hal_rtc_time_st &time)
    {
        return (time_seconds > time.time_seconds) ||
               ((time_seconds == time.time_seconds) &&
                (time_milliseconds > time.time_milliseconds));
    }

    bool operator>=(const w_hal_rtc_time_st &time)
    {
        return (time_seconds > time.time_seconds) ||
               ((time_seconds == time.time_seconds) &&
                (time_milliseconds >= time.time_milliseconds));
    }

    /**
     * @brief Subtract two time structures
     *
     * @param time time structure to subtract
     * @param delta [out] : time difference
     */
    void subtract(const w_hal_rtc_time_st &time,
                  w_hal_rtc_time_delta_st &delta) const
    {
        if (!is_valid() || !time.is_valid())
        {
            delta.seconds      = 0;
            delta.milliseconds = 0;
            return;
        }

        if ((time_seconds < time.time_seconds) ||
            ((time_seconds == time.time_seconds) &&
             (time_milliseconds < time.time_milliseconds)))
        {
            delta.seconds      = 0;
            delta.milliseconds = 0;
            return;
        }

        if (time_milliseconds < time.time_milliseconds)
        {
            delta.seconds = time_seconds - time.time_seconds - 1;
            delta.milliseconds =
                time_milliseconds + 1000 - time.time_milliseconds;
        }
        else
        {
            delta.seconds      = time_seconds - time.time_seconds;
            delta.milliseconds = time_milliseconds - time.time_milliseconds;
        }
    }

    /**
     * @brief Subtract delta to time structure. Stores result in result time
     * structure
     *
     * @param delta : time difference
     * @param result [out]: time structure to subtract
     */
    void subtract(const w_hal_rtc_time_delta_st &delta,
                  w_hal_rtc_time_st &            result) const
    {
        result = *this;
        result -= delta;
    }

    /**
     * @brief Add delta to time structure. Stores result in result time
     * structure
     *
     * @param delta : time difference
     * @param result [out]: time structure to subtract
     */
    void add(const w_hal_rtc_time_delta_st &delta, w_hal_rtc_time_st &result)
    {
        result = *this;
        result += delta;
    }

    static const time_t   INVALID_SECONDS      = static_cast<time_t>(-1LL);
    static const uint32_t INVALID_MILLISECONDS = static_cast<uint32_t>(-1);

    time_t                time_seconds;      // seconds since 1970
    uint32_t              time_milliseconds; // milliseconds since last second
};

/**
 * @brief
 * RTC initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_rtc_init(w_hal_rtc_time_st *p_time);

/**
 * @brief
 * Sets base time. This will reset timer count as well
 *
 * @param time base time to set
 * @return wHalErrorCode BUSY if could not set up time, NO_ERROR otherwise
 */
wHalErrorCode w_hal_rtc_set_time(w_hal_rtc_time_st &time);

/**
 * @brief Get the time from the system
 */
time_t        w_hal_rtc_get_time();

/**
 * @brief Get the time in milliseconds from the system
 */
void          w_hal_rtc_get_time(w_hal_rtc_time_st &time);

/**
 * @brief
 * Obtain second timer from time structure
 * @param __time_pointer time structure
 * @return time_t second timer value
 */
inline time_t w_hal_rtc_timegm(tm *__time_pointer)
{
    tm     stage_tm;
    time_t t = mktime(__time_pointer);
    return t + (mktime(localtime_r(&t, &stage_tm)) -
                mktime(gmtime_r(&t, &stage_tm)));
}

/**
 * @brief Teardown of the RTC
 *
 * @return wHalErrorCode BUSY if teardown cannot be completed, No_ERROR
 * otherwise
 */
wHalErrorCode w_hal_rtc_teardown();

#endif // LIB_HAL_INCLUDE_W_HAL_RTC_HPP
