#include "SpeciesStore.hpp"

#ifdef SPECIES_COUNTING

#include "SpeciesFile.hpp"
#include "model_manifest.h"
#include "trace.hpp"
#include "w_hal_sd_card.hpp"
#include <string.h>

static_assert(SpeciesTable::NUM_BIRDS == MODEL_BACKGROUND_ID,
              "Bird class ids must come before Background");

static const char     SPECIES_FILE[]        = "/species_summary.csv";
static const char     SPECIES_TEMP_FILE[]   = "/species_summary.new";
static const uint32_t SPECIES_SAVE_INTERVAL = 300; // seconds

SpeciesTable species_table;

static SpeciesSaver s_saver;
static wFileHandle  s_handle;
static uint32_t     s_last_save;
static bool         s_have_start_time;
static bool         s_shutdown_save_started;

enum class ClearState : uint8_t
{
    NONE,
    REQUESTED,
    SAVING,
    DONE,
    FAILED
};
static ClearState s_clear;

static SpeciesIo to_io(wHalErrorCode error)
{
    if (error == wHalErrorCode::NO_ERROR)
    {
        return SpeciesIo::OK;
    }
    return (error == wHalErrorCode::BUSY) ? SpeciesIo::BUSY : SpeciesIo::FAIL;
}

struct SpeciesCard
{
    SpeciesIo create()
    {
        return to_io(w_hal_sd_card_create_file(SPECIES_TEMP_FILE,
                                               sizeof(SPECIES_TEMP_FILE),
                                               s_handle));
    }
    SpeciesIo write(const char *p_data, uint32_t length)
    {
        return to_io(w_hal_sd_card_write_to_file(p_data, length, s_handle));
    }
    SpeciesIo rewind() { return to_io(w_hal_sd_card_seek(s_handle, 0)); }
    SpeciesIo close() { return to_io(w_hal_sd_card_close_file(s_handle)); }
    SpeciesIo publish()
    {
        return to_io(
            w_hal_sd_card_rename_file(SPECIES_TEMP_FILE, SPECIES_FILE));
    }
};

static bool load_file(const char *p_name, uint32_t name_size)
{
    if (w_hal_sd_card_check_exists(p_name, name_size) !=
        wHalErrorCode::NO_ERROR)
    {
        return false;
    }
    wFileHandle handle = nullptr;
    if (w_hal_sd_card_open_file(p_name, name_size, handle) !=
        wHalErrorCode::NO_ERROR)
    {
        return false;
    }

    SpeciesLoader loader(species_table, MODEL_VERSION);
    char          chunk[SPECIES_LINE_SIZE];
    uint32_t      length = 0;
    uint32_t      total  = 0;
    // A full table is far below 1 KB; stop on anything much larger
    while (total < 1024 &&
           w_hal_sd_card_read_from_file(chunk, sizeof(chunk), length, handle) ==
               wHalErrorCode::NO_ERROR &&
           length > 0)
    {
        loader.feed(chunk, length);
        total += length;
    }
    w_hal_sd_card_close_file(handle);
    w_hal_sd_card_handler();
    return loader.finish();
}

void species_store_load()
{
    // The temporary file is complete if power was lost just before the rename
    if (!load_file(SPECIES_FILE, sizeof(SPECIES_FILE)))
    {
        load_file(SPECIES_TEMP_FILE, sizeof(SPECIES_TEMP_FILE));
    }
}

bool species_store_step(uint32_t now_seconds,
                        bool     periodic_allowed,
                        bool     shutting_down)
{
    if (!s_have_start_time)
    {
        s_have_start_time = true;
        s_last_save       = now_seconds;
    }

    if (!s_saver.busy())
    {
        const bool shutdown_due = shutting_down && !s_shutdown_save_started &&
                                  species_table.changed();
        const bool periodic_due =
            periodic_allowed && species_table.changed() &&
            (now_seconds - s_last_save >= SPECIES_SAVE_INTERVAL);
        if (s_clear != ClearState::REQUESTED && !shutdown_due && !periodic_due)
        {
            return false;
        }
        if (s_clear == ClearState::REQUESTED)
        {
            s_clear = ClearState::SAVING;
        }
        s_shutdown_save_started = s_shutdown_save_started || shutting_down;
        s_last_save             = now_seconds; // also after a failure
        species_table.mark_saved();
        s_saver.start();
    }

    SpeciesCard card;
    s_saver.step(card, species_table, MODEL_VERSION);

    if (!s_saver.busy())
    {
        if (s_saver.failed())
        {
            species_table.mark_changed();
            LOG_MSG(TraceFile::STORAGE_TASK_CPP,
                    "species_summary.csv not saved\n");
        }
        if (s_clear == ClearState::SAVING)
        {
            s_clear = s_saver.failed() ? ClearState::FAILED : ClearState::DONE;
        }
    }
    return true;
}

void species_store_request_clear()
{
    species_table.clear();
    s_clear = ClearState::REQUESTED;
}

SpeciesClear species_store_clear_result()
{
    switch (s_clear)
    {
        case ClearState::NONE:
            return SpeciesClear::NONE;
        case ClearState::DONE:
            s_clear = ClearState::NONE;
            return SpeciesClear::DONE;
        case ClearState::FAILED:
            s_clear = ClearState::NONE;
            return SpeciesClear::FAILED;
        default:
            return SpeciesClear::PENDING;
    }
}

#endif
