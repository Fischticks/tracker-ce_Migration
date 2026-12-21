#ifdef MOD_CHORD_PAD_HARMONY

#include "harmony/harmonyPadContext.h"

namespace harmonyPad
{
static Mode currentMode = Mode::Default; // runtime only; every power-up / project load starts Default

Mode mode()
{
    return currentMode;
}

void setMode(Mode m)
{
    currentMode = m;
}
} // namespace harmonyPad

#endif // MOD_CHORD_PAD_HARMONY
