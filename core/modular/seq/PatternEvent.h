#ifndef MODULAR_SEQ_PATTERNEVENT_H_
#define MODULAR_SEQ_PATTERNEVENT_H_

// A note event of the pattern sequencer, stamped with its sample offset inside the audio block it belongs to.
// Shared by the sequencer host (which produces them) and the audio engine's Pattern Notes modules.
#include <stdint.h>

namespace modular::seq
{
constexpr uint16_t kMaxBlockEvents = 128;

struct PatternEvent
{
    uint16_t offset; // sample within the block, ascending in a list
    uint8_t on;      // 1 = note on, 0 = note off
    uint8_t track;
    uint8_t slot;    // instrument slot 0..47
    uint8_t note;    // MIDI note
    uint8_t velocity; // 1..127 for note on
};
} // namespace modular::seq

#endif
