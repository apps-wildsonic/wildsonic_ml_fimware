// Host test for the bird count table and its file. Build and run from the root:
//   g++ -std=c++11 -Wall -Wextra -Iapp/include -Ilib/crc
//       tools/host_tests/species_test.cpp lib/crc/crc32.cpp -o /tmp/t && /tmp/t
#include "SpeciesFile.hpp"
#include "SpeciesTable.hpp"
#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0, checks = 0;
#define CHECK(x)                                                               \
    do                                                                         \
    {                                                                          \
        ++checks;                                                              \
        if (!(x))                                                              \
        {                                                                      \
            ++failures;                                                        \
            std::printf("FAIL line %d: %s\n", __LINE__, #x);                   \
        }                                                                      \
    } while (0)

// Memory card stand-in: every call is BUSY once first, one can be made to fail.
struct FakeCard
{
    std::string temp, published;
    size_t      pos = 0;
    bool        busy_next = true;
    int         calls = 0, fail_call = -1;

    SpeciesIo step()
    {
        if (busy_next)
        {
            busy_next = false;
            return SpeciesIo::BUSY;
        }
        busy_next = true;
        return (calls++ == fail_call) ? SpeciesIo::FAIL : SpeciesIo::OK;
    }
    SpeciesIo create()
    {
        const SpeciesIo r = step();
        if (r == SpeciesIo::OK)
        {
            temp.clear();
            pos = 0;
        }
        return r;
    }
    SpeciesIo write(const char *p, uint32_t n)
    {
        const SpeciesIo r = step();
        if (r == SpeciesIo::OK)
        {
            temp.replace(pos, std::min<size_t>(n, temp.size() - pos), p, n);
            pos += n;
        }
        return r;
    }
    SpeciesIo rewind()
    {
        const SpeciesIo r = step();
        if (r == SpeciesIo::OK)
        {
            pos = 0;
        }
        return r;
    }
    SpeciesIo close() { return step(); }
    SpeciesIo publish()
    {
        const SpeciesIo r = step();
        if (r == SpeciesIo::OK)
        {
            published = temp;
        }
        return r;
    }
};

static bool save(SpeciesSaver &saver, FakeCard &card, const SpeciesTable &t)
{
    saver.start();
    for (int i = 0; i < 500 && saver.busy(); i++)
    {
        saver.step(card, t, 3);
    }
    return !saver.busy() && !saver.failed();
}

static bool load(const std::string &text, SpeciesTable &t, unsigned version)
{
    SpeciesLoader loader(t, version);
    for (size_t i = 0; i < text.size(); i += 7) // arbitrary chunk size
    {
        loader.feed(text.data() + i,
                    static_cast<uint32_t>(std::min<size_t>(7, text.size() - i)));
    }
    return loader.finish();
}

static const SpeciesEntry *find(const SpeciesTable &t, unsigned id)
{
    for (unsigned i = 0; i < t.size(); i++)
    {
        if (t.entry(i).class_id == id)
        {
            return &t.entry(i);
        }
    }
    return nullptr;
}

int main()
{
    CHECK(sizeof(SpeciesEntry) * SpeciesTable::CAPACITY == 160);

    SpeciesTable t;
    t.clear();
    CHECK(!t.changed());
    CHECK(!t.add(5, 179, 100));  // below 70 %
    CHECK(!t.add(126, 256, 100)); // Background
    CHECK(!t.add(127, 256, 100)); // not a class
    CHECK(t.size() == 0 && !t.changed());

    CHECK(t.add(5, 180, 100));
    CHECK(t.add(5, 256, 200));
    CHECK(t.add(5, 190, 300));
    CHECK(t.size() == 1 && t.changed());
    CHECK(t.entry(0).count == 3);
    CHECK(t.entry(0).best_q8 == 255); // 256 does not fit in a byte
    CHECK(t.entry(0).last_heard == 300);

    // 25 species: species n is heard 30 - n times, so 0..19 are the commonest
    t.clear();
    for (unsigned id = 0; id < 25; id++)
    {
        for (unsigned n = 0; n < 30 - id; n++)
        {
            t.add(id, 200, 1000 + id);
        }
    }
    CHECK(t.size() == 20);
    // each newcomer replaced the least heard one
    CHECK(find(t, 24) != nullptr && find(t, 19) == nullptr);
    uint8_t order[SpeciesTable::CAPACITY];
    CHECK(t.order(order) == 20);
    CHECK(t.entry(order[0]).class_id == 0);
    for (unsigned i = 1; i < 20; i++)
    {
        CHECK(t.entry(order[i - 1]).count >= t.entry(order[i]).count);
    }

    // Save and load
    FakeCard     card;
    SpeciesSaver saver;
    CHECK(save(saver, card, t));
    CHECK(card.published.compare(0, 13, "WSSP1,003,20,") == 0);
    SpeciesTable back;
    CHECK(load(card.published, back, 3));
    CHECK(back.size() == 20 && !back.changed());
    for (unsigned i = 0; i < 20; i++)
    {
        CHECK(std::memcmp(&back.entry(i), &t.entry(i), sizeof(SpeciesEntry)) ==
              0);
    }

    // Anything wrong leaves the table empty
    CHECK(!load(card.published, back, 4) && back.size() == 0);
    std::string bad = card.published;
    bad[bad.size() - 2] ^= 1;
    CHECK(!load(bad, back, 3) && back.size() == 0);
    CHECK(!load(card.published.substr(0, card.published.size() - 5), back, 3));
    CHECK(!load("", back, 3));
    CHECK(!load("garbage\n", back, 3));

    // A failure at any step keeps the previous file and stops (no retry)
    const std::string good = card.published;
    t.add(0, 200, 5000);
    for (int fail = 0; fail < 26; fail++)
    {
        card.calls     = 0;
        card.fail_call = fail;
        CHECK(!save(saver, card, t));
        CHECK(card.published == good);
    }
    card.fail_call = -1;
    CHECK(save(saver, card, t));
    CHECK(card.published != good);

    // Birds heard while a save is running still give a readable file
    saver.start();
    for (int i = 0; i < 500 && saver.busy(); i++)
    {
        saver.step(card, t, 3);
        t.add(100 + (i % 20), 200, 6000);
    }
    CHECK(!saver.failed());
    CHECK(load(card.published, back, 3));

    // An empty table is a valid file (this is what ML CLEAR writes)
    t.clear();
    CHECK(save(saver, card, t));
    CHECK(load(card.published, back, 3) && back.size() == 0);

    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
