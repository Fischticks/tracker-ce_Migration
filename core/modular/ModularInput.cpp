#include "ModularInput.h"

#ifdef MODULAR_INSTRUMENT

namespace modular::input
{
namespace
{
Event queue[kQueueCapacity];
uint32_t head = 0; // next write
uint32_t tail = 0; // next read
uint32_t dropped = 0;

void push(Source source, uint8_t index, int16_t delta)
{
    if (head - tail >= kQueueCapacity)
    {
        ++dropped;
        return;
    }
    Event& e = queue[head & (kQueueCapacity - 1)];
    e.source = source;
    e.index = index;
    e.delta = delta;
    ++head;
}

void onButtonPush(uint8_t n) { push(Source::kButtonPush, n, 0); }
void onButtonRelease(uint8_t n) { push(Source::kButtonRelease, n, 0); }
void onButtonHold(uint8_t n) { push(Source::kButtonHold, n, 0); }
void onPadPush(uint8_t n) { push(Source::kPadPush, n, 0); }
void onPadRelease(uint8_t n) { push(Source::kPadRelease, n, 0); }
void onPadHold(uint8_t n) { push(Source::kPadHold, n, 0); }
void onPotChange(uint8_t n, int16_t delta) { push(Source::kPot, n, delta); }
} // namespace

InputHandlers handlers()
{
    return { onButtonPush, onButtonRelease, onButtonHold, onPadPush, onPadRelease, onPadHold, onPotChange };
}

bool pop(Event* out)
{
    if (head == tail)
        return false;
    *out = queue[tail & (kQueueCapacity - 1)];
    ++tail;
    return true;
}

uint32_t droppedCount()
{
    return dropped;
}

void reset()
{
    head = tail = dropped = 0;
}
} // namespace modular::input

#endif // MODULAR_INSTRUMENT
