#ifdef MOD_CHORD_PAD_HARMONY

#include "harmony/harmonyPadContext.h"

namespace harmonyPad
{
static Mode currentMode = Mode::Default;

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
