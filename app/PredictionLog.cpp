#include "PredictionLog.hpp"

PredictionRecord  PredictionLog::s_ring[PredictionLog::CAPACITY];
volatile uint32_t PredictionLog::s_head = 0;
volatile uint32_t PredictionLog::s_tail = 0;

void              PredictionLog::push(const PredictionRecord &rec)
{
    s_ring[s_head % CAPACITY] = rec;
    s_head                    = s_head + 1;
    if ((s_head - s_tail) > CAPACITY)
    {
        s_tail = s_head - CAPACITY; // drop oldest
    }
}

bool PredictionLog::pop(PredictionRecord &rec)
{
    if (s_tail == s_head)
    {
        return false;
    }
    rec    = s_ring[s_tail % CAPACITY];
    s_tail = s_tail + 1;
    return true;
}

bool PredictionLog::peek(PredictionRecord &rec)
{
    if (s_tail == s_head)
    {
        return false;
    }
    rec = s_ring[s_tail % CAPACITY];
    return true;
}

uint32_t PredictionLog::count()
{
    return (s_head - s_tail);
}

bool PredictionLog::isEmpty()
{
    return (s_head == s_tail);
}
