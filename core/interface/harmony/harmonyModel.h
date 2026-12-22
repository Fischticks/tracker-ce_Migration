#ifndef INTERFACE_HARMONY_MODEL_H_
#define INTERFACE_HARMONY_MODEL_H_

#include "harmony/harmonyPadContext.h"
#include "harmonyEngine.h"

#include <stdint.h>

// Runtime adapter between the isolated Harmony Engine and the Harmony UI/pad layer.
// Generation is explicit and runs from the UI action, never from the audio callback.
namespace harmonyModel
{
void initialize();
harmonyEngine::Status generate();

bool hasGenerated();
bool hasAttempted();
harmonyEngine::Status lastStatus();
uint32_t lastSeed();

const harmonyPad::NoteGrid& noteGrid();
uint8_t noteAt(uint8_t column, uint8_t voice);
const char* chordLabel(uint8_t column);
} // namespace harmonyModel

#endif // INTERFACE_HARMONY_MODEL_H_
