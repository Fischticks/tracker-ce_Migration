#ifndef MODULARINPUT_H_
#define MODULARINPUT_H_

// Modular application input path (platform seam A).
//
// The platform invokes the handlers returned by modular::input::handlers() for every button,
// pad and encoder event. Handlers append to a small fixed ring buffer; the application drains
// it with pop(). No Tracker symbols are used.
//
// Threading: every handler is called from the platform's main-loop hardware update (read from
// the drivers, NOT verified at runtime), and pop() is called from the application update in the
// same loop, so the queue is single-context and unsynchronised. If a handler is ever shown to
// run from an interrupt, the queue must be revisited.
#ifdef MODULAR_INSTRUMENT

#include "InputEvent.h"
#include "Tracker.h"
#include <stdint.h>

namespace modular::input
{
constexpr uint32_t kQueueCapacity = 64; // power of two

InputHandlers handlers();
bool pop(Event* out);
uint32_t droppedCount(); // events discarded because the queue was full (newest dropped)
void reset();
} // namespace modular::input

#endif // MODULAR_INSTRUMENT

#endif /* MODULARINPUT_H_ */
