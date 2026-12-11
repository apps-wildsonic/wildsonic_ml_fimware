#ifndef _SPECIES_STORE_HPP
#define _SPECIES_STORE_HPP

#include <stdint.h>

// The detector, the storage task and Bluetooth share the table without locks,
// so counting exists only when all three run on the same core, and only in that
// core's program.
#if (DETECT_CORE != INVALID_CORE_NUM) && (DETECT_CORE == STORAGE_CORE) &&      \
    (BLE_CORE == STORAGE_CORE) && (__CORE__ == STORAGE_CORE)
#define SPECIES_COUNTING 1

#include "SpeciesTable.hpp"

extern SpeciesTable species_table;

/** Reads the saved counts. Call once, from the storage task, at startup. */
void species_store_load();

/**
 * Call from the storage task whenever the SD card is idle. Saves the counts
 * when they changed and 5 minutes have passed, once at shutdown, and at once
 * after a clear request.
 *
 * @return true while a save is in progress
 */
bool species_store_step(uint32_t now_seconds,
                        bool     periodic_allowed,
                        bool     shutting_down);

/** Empties the table and has the empty table saved. */
void species_store_request_clear();

enum class SpeciesClear : uint8_t
{
    NONE,
    PENDING,
    DONE,
    FAILED
};

/** DONE or FAILED is returned once, then NONE. */
SpeciesClear species_store_clear_result();

#endif
#endif // _SPECIES_STORE_HPP
