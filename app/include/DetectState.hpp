#ifndef _DETECT_STATE_HPP
#define _DETECT_STATE_HPP

#include <stdint.h>

// What AI detection is doing since boot. DetectTask publishes it and
// GET_DEV_INFO reports it as the MLSTATE line.
enum class DetectState : uint8_t
{
    OFF = 0,  // not running
    RUNNING,  // model loaded, windows are being classified
    BADAUDIO, // recording settings are not 48 kHz / 16-bit / mono
    FAILED    // model did not load or failed its self-test
};

inline DetectState
detect_state_at_boot(bool config_present, bool audio_ok, bool model_ok)
{
    if (!config_present)
    {
        return DetectState::FAILED;
    }
    if (!audio_ok)
    {
        return DetectState::BADAUDIO;
    }
    return model_ok ? DetectState::RUNNING : DetectState::FAILED;
}

inline const char *detect_state_name(DetectState state)
{
    switch (state)
    {
        case DetectState::OFF:
            return "OFF";
        case DetectState::RUNNING:
            return "RUNNING";
        case DetectState::BADAUDIO:
            return "BADAUDIO";
        default:
            return "FAILED";
    }
}

#endif // _DETECT_STATE_HPP
