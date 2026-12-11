#ifndef _SPECIES_TABLE_HPP
#define _SPECIES_TABLE_HPP

#include <stdint.h>

/** One bird the detector has heard. 8 bytes. */
struct SpeciesEntry
{
    uint32_t last_heard; // device clock, seconds
    uint16_t count;      // windows in which it was the top result
    uint8_t  class_id;
    uint8_t  best_q8; // highest confidence, 256 = 100 % (capped at 255)
};

/**
 * Counts of the most heard birds since the last ML CLEAR. Holds CAPACITY
 * species; a new one then replaces the least heard.
 * An all-zero object is an empty table.
 */
class SpeciesTable
{
  public:
    static const uint8_t  CAPACITY = 20;
    static const uint16_t MIN_Q8   = 180; // 70 %
    // Class ids below this are birds; the model's "Background" comes after them
    static const uint16_t NUM_BIRDS = 126;

    /** @return true if the detection was counted */
    bool add(uint16_t class_id, uint16_t confidence_q8, uint32_t time_seconds)
    {
        if (confidence_q8 < MIN_Q8 || class_id >= NUM_BIRDS)
        {
            return false;
        }
        const uint8_t best =
            confidence_q8 > 255 ? 255 : static_cast<uint8_t>(confidence_q8);

        SpeciesEntry *p_entry = find(static_cast<uint8_t>(class_id));
        if (p_entry == nullptr)
        {
            if (m_size < CAPACITY)
            {
                p_entry = &m_entries[m_size++];
            }
            else
            {
                p_entry = &m_entries[0];
                for (uint8_t i = 1; i < CAPACITY; i++)
                {
                    const SpeciesEntry &e = m_entries[i];
                    if (e.count < p_entry->count ||
                        (e.count == p_entry->count &&
                         e.last_heard < p_entry->last_heard))
                    {
                        p_entry = &m_entries[i];
                    }
                }
            }
            p_entry->class_id = static_cast<uint8_t>(class_id);
            p_entry->count    = 0;
            p_entry->best_q8  = 0;
        }

        if (p_entry->count < UINT16_MAX)
        {
            p_entry->count++;
        }
        if (best > p_entry->best_q8)
        {
            p_entry->best_q8 = best;
        }
        p_entry->last_heard = time_seconds;
        m_changed           = true;
        return true;
    }

    /** Puts back an entry read from the card. Invalid or repeated: ignored */
    void restore(const SpeciesEntry &entry)
    {
        if (entry.class_id < NUM_BIRDS && entry.count > 0 &&
            m_size < CAPACITY && find(entry.class_id) == nullptr)
        {
            m_entries[m_size++] = entry;
        }
    }

    void clear()
    {
        m_size    = 0;
        m_changed = false;
    }

    uint8_t             size() const { return m_size; }
    const SpeciesEntry &entry(uint8_t index) const { return m_entries[index]; }

    /** True if something was counted since mark_saved() */
    bool changed() const { return m_changed; }
    void mark_changed() { m_changed = true; }
    void mark_saved() { m_changed = false; }

    /** Entry indexes, most heard first. @return how many */
    uint8_t order(uint8_t (&indexes)[CAPACITY]) const
    {
        for (uint8_t i = 0; i < m_size; i++)
        {
            uint8_t j = i;
            while (j > 0 && m_entries[indexes[j - 1]].count < m_entries[i].count)
            {
                indexes[j] = indexes[j - 1];
                j--;
            }
            indexes[j] = i;
        }
        return m_size;
    }

  private:
    SpeciesEntry *find(uint8_t class_id)
    {
        for (uint8_t i = 0; i < m_size; i++)
        {
            if (m_entries[i].class_id == class_id)
            {
                return &m_entries[i];
            }
        }
        return nullptr;
    }

    SpeciesEntry m_entries[CAPACITY];
    uint8_t      m_size;
    bool         m_changed;
};

#endif // _SPECIES_TABLE_HPP
