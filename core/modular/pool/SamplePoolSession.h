#ifndef MODULAR_POOL_SAMPLEPOOLSESSION_H_
#define MODULAR_POOL_SAMPLEPOOLSESSION_H_

// Sample pool session of the Modular Instrument.
//
// The pool reuses the Tracker CE slot structure (mtProject.instrument[48] / sampleMemory[48]) and
// the Tracker CE Sample Load / Sample Edit / Sample Rec pages. Those pages expect a Tracker
// workspace project, so the modular firmware keeps one of its own in the hidden folder
// ModularWorkspace/pool (see FM_WORKSPACE_ROOT in core/FileManager/fileManagerDefs.h). The Tracker
// CE "Workspace" and "Projects" folders are never touched.
//
// update() is called from the main loop. Once an SD card is present it opens the pool workspace
// left by the previous session, or creates an empty one (48 empty slots).
#ifdef MODULAR_INSTRUMENT

namespace modular::pool
{

enum class State
{
    kWaitingForCard,
    kWaitingForManager,
    kLoading,
    kReady,
    kFailed,
};

void update();
State state();
inline bool ready() { return state() == State::kReady; }

} // namespace modular::pool

#endif // MODULAR_INSTRUMENT
#endif
