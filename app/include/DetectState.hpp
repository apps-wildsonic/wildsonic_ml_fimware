#ifndef _DETECT_STATE_HPP
#define _DETECT_STATE_HPP

#include <ctype.h>
#include <stdint.h>
#include <string.h>

// What AI detection is doing since boot. DetectTask publishes it and
// GET_DEV_INFO reports it as the MLSTATE line.
enum class DetectState : uint8_t
{
    OFF = 0,   // switched off by the user
    RUNNING,   // model loaded, windows are being classified
    NOWEIGHTS, // weights.bin is missing, unreadable or corrupt
    BADAUDIO,  // recording settings are not 48 kHz / 16-bit / mono
    FAILED     // model failed its self-test
};

// Outcome of loading the model
enum class ModelLoad : uint8_t
{
    OK,
    NO_WEIGHTS,
    FAILED
};

inline DetectState detect_state_at_boot(bool      config_present,
                                        bool      switched_off,
                                        bool      audio_ok,
                                        ModelLoad load)
{
    if (!config_present)
    {
        return DetectState::FAILED;
    }
    if (switched_off)
    {
        return DetectState::OFF;
    }
    if (!audio_ok)
    {
        return DetectState::BADAUDIO;
    }
    if (load == ModelLoad::NO_WEIGHTS)
    {
        return DetectState::NOWEIGHTS;
    }
    return (load == ModelLoad::OK) ? DetectState::RUNNING : DetectState::FAILED;
}

inline const char *detect_state_name(DetectState state)
{
    switch (state)
    {
        case DetectState::OFF:
            return "OFF";
        case DetectState::RUNNING:
            return "RUNNING";
        case DetectState::NOWEIGHTS:
            return "NOWEIGHTS";
        case DetectState::BADAUDIO:
            return "BADAUDIO";
        default:
            return "FAILED";
    }
}

// Reads "ON" or "OFF" (any case) from the first `length` characters. Leaves
// `on` unchanged and returns false for anything else.
inline bool parse_on_off(const char *p_text, size_t length, bool &on)
{
    if (length == 2 && toupper(p_text[0]) == 'O' && toupper(p_text[1]) == 'N')
    {
        on = true;
        return true;
    }
    if (length == 3 && toupper(p_text[0]) == 'O' && toupper(p_text[1]) == 'F' &&
        toupper(p_text[2]) == 'F')
    {
        on = false;
        return true;
    }
    return false;
}

// The "ML ON" / "ML OFF" command
inline bool parse_ml_command(const char *p_text, bool &on)
{
    return strncmp(p_text, "ML ", 3) == 0 &&
           parse_on_off(p_text + 3, strlen(p_text + 3), on);
}

#endif // _DETECT_STATE_HPP
