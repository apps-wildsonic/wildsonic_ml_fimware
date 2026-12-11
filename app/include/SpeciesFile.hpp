#ifndef _SPECIES_FILE_HPP
#define _SPECIES_FILE_HPP

// The species table on the SD card:
//   WSSP1,<model version>,<entries>,<CRC32 of the lines below>
//   <class id>,<count>,<best q8>,<last heard>
// compute_crc32 as it is (no final inversion). No SD card calls here, so this
// can be tested on a PC.

#include "SpeciesTable.hpp"
#include "crc32.hpp"
#include <stdio.h>

static const uint32_t SPECIES_LINE_SIZE = 32;

/** Reads a species file given to it in pieces. */
class SpeciesLoader
{
  public:
    SpeciesLoader(SpeciesTable &table, unsigned model_version)
        : m_table(table), m_version(model_version)
    {
        m_table.clear();
    }

    void feed(const char *p_data, uint32_t length)
    {
        for (uint32_t i = 0; i < length && !m_bad; i++)
        {
            m_line[m_length++] = p_data[i];
            if (p_data[i] == '\n')
            {
                m_line[m_length] = '\0';
                read_line();
                m_length = 0;
            }
            else if (m_length >= SPECIES_LINE_SIZE - 1)
            {
                m_bad = true;
            }
        }
    }

    /** @return true if the whole file was good; otherwise the table is empty */
    bool finish()
    {
        const bool good = !m_bad && m_header && m_length == 0 &&
                          m_lines == m_expected_lines &&
                          m_crc == m_expected_crc;
        if (!good)
        {
            m_table.clear();
        }
        m_table.mark_saved();
        return good;
    }

  private:
    void read_line()
    {
        int end = 0;
        if (!m_header)
        {
            unsigned      version = 0, lines = 0;
            unsigned long crc = 0;
            if (sscanf(m_line, "WSSP1,%u,%u,%lx%n", &version, &lines, &crc,
                       &end) != 3 ||
                m_line[end] != '\n' || version != m_version)
            {
                m_bad = true;
                return;
            }
            m_header         = true;
            m_expected_lines = lines;
            m_expected_crc   = static_cast<uint32_t>(crc);
            return;
        }

        unsigned      id = 0, count = 0, best = 0;
        unsigned long last = 0;
        if (sscanf(m_line, "%u,%u,%u,%lu%n", &id, &count, &best, &last, &end) !=
                4 ||
            m_line[end] != '\n' || id > 255 || count > UINT16_MAX || best > 255)
        {
            m_bad = true;
            return;
        }
        m_crc = compute_crc32(m_line, m_length, m_crc);
        m_lines++;
        const SpeciesEntry entry = {static_cast<uint32_t>(last),
                                    static_cast<uint16_t>(count),
                                    static_cast<uint8_t>(id),
                                    static_cast<uint8_t>(best)};
        m_table.restore(entry);
    }

    SpeciesTable &m_table;
    unsigned      m_version;
    char          m_line[SPECIES_LINE_SIZE];
    uint32_t      m_length         = 0;
    uint32_t      m_lines          = 0;
    uint32_t      m_expected_lines = 0;
    uint32_t      m_crc            = 0xFFFFFFFF;
    uint32_t      m_expected_crc   = 0;
    bool          m_header         = false;
    bool          m_bad            = false;
};

/** Result of one card operation. */
enum class SpeciesIo : uint8_t
{
    OK,
    BUSY, // try the same call again later
    FAIL
};

/**
 * Writes the table one card operation per step(), so recording is not held up.
 * Writes a temporary file and publishes it only when complete; any failure
 * gives up and leaves the previous file. An all-zero object is idle.
 *
 * The card object provides create(), write(data, length), rewind(), close() and
 * publish(). Data passed to write() stays valid until the next step().
 */
class SpeciesSaver
{
  public:
    void start()
    {
        m_state  = State::CREATE;
        m_failed = false;
    }
    bool busy() const { return m_state != State::IDLE; }
    bool failed() const { return m_failed; }

    template <class Card>
    void step(Card &card, const SpeciesTable &table, unsigned model_version)
    {
        SpeciesIo result = SpeciesIo::OK;
        State     next   = m_state;
        switch (m_state)
        {
            case State::IDLE:
                return;
            case State::CREATE:
                result  = card.create();
                next    = State::PLACEHOLDER;
                m_index = 0;
                m_crc   = 0xFFFFFFFF;
                break;
            case State::PLACEHOLDER: // same length as the real header
                result = card.write(m_line, header(0, 0, 0));
                next   = State::LINES;
                break;
            case State::LINES:
            {
                if (m_index >= table.size())
                {
                    m_state = State::REWIND;
                    step(card, table, model_version);
                    return;
                }
                const SpeciesEntry &e      = table.entry(m_index);
                const uint32_t      length = static_cast<uint32_t>(
                    snprintf(m_line, sizeof(m_line), "%u,%u,%u,%lu\n",
                             static_cast<unsigned>(e.class_id),
                             static_cast<unsigned>(e.count),
                             static_cast<unsigned>(e.best_q8),
                             static_cast<unsigned long>(e.last_heard)));
                result = card.write(m_line, length);
                if (result == SpeciesIo::OK)
                {
                    m_crc = compute_crc32(m_line, length, m_crc);
                    m_index++;
                }
                break;
            }
            case State::REWIND:
                result = card.rewind();
                next   = State::HEADER;
                break;
            case State::HEADER:
                result =
                    card.write(m_line, header(model_version, m_index, m_crc));
                next = State::CLOSE;
                break;
            case State::CLOSE:
                result = card.close();
                next   = State::PUBLISH;
                break;
            case State::PUBLISH:
                result = card.publish();
                next   = State::IDLE;
                break;
            case State::ABORT:
                if (card.close() != SpeciesIo::BUSY)
                {
                    m_state = State::IDLE;
                }
                return;
        }

        if (result == SpeciesIo::OK)
        {
            m_state = next;
        }
        else if (result == SpeciesIo::FAIL)
        {
            m_failed = true;
            // The file is open between CREATE and CLOSE
            m_state = (m_state > State::CREATE && m_state < State::CLOSE) ?
                          State::ABORT :
                          State::IDLE;
        }
    }

  private:
    enum class State : uint8_t
    {
        IDLE,
        CREATE,
        PLACEHOLDER,
        LINES,
        REWIND,
        HEADER,
        CLOSE,
        PUBLISH,
        ABORT
    };

    uint32_t header(unsigned version, unsigned lines, uint32_t crc)
    {
        return static_cast<uint32_t>(
            snprintf(m_line, sizeof(m_line), "WSSP1,%03u,%02u,%08lX\n",
                     version % 1000u, lines, static_cast<unsigned long>(crc)));
    }

    char     m_line[SPECIES_LINE_SIZE];
    uint32_t m_crc;
    uint8_t  m_index;
    State    m_state;
    bool     m_failed;
};

#endif // _SPECIES_FILE_HPP
