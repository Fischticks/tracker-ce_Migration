#ifndef MODULAR_AUDIO_MODULARAUDIO_H_
#define MODULAR_AUDIO_MODULARAUDIO_H_

// Firmware glue for the modular audio engine: an AudioStream source that renders the patch and is
// mixed into the Tracker final mixer (free slot kModularInstrument) next to the existing sources.
#ifdef MODULAR_INSTRUMENT

#include "../model/PatchModel.h"
#include "PatchEngine.h"

namespace modular::audio
{

// Creates the stream and connects it to the final mixer. Call once, after the Tracker audio
// engine has been initialised (TrackerImpl::init).
void begin();
// UI thread: recompile the patch into the engine (call after every edit; cheap).
void sync(const model::PatchModel& patch);
// MIDI input: a note event from the Tracker's MIDI input (channel 1..16), for the MIDI Notes In modules.
void onMidiNote(uint8_t channel, uint8_t note, uint8_t velocity, bool on);
// MIDI input: a controller change (channel 1..16), for the MIDI CC In modules.
void onMidiCc(uint8_t channel, uint8_t controller, uint8_t value);
// MIDI input: pitch bend (14-bit, 8192 = centre) and channel pressure, for the Pitch Bend and Pressure modules.
void onMidiPitchBend(uint8_t channel, uint16_t value);
void onMidiPressure(uint8_t channel, uint8_t value);
// Main loop: the next message queued by the MIDI Out modules; false when there is none.
bool popMidiOut(MidiOut* out);
// UI thread: a UI Button module is pressed or released.
void uiButton(model::ModuleId id, bool down);

// Looper / CV Loop contents (project save and open, export).
bool loopInfo(model::ModuleId id, PatchEngine::LoopInfo* out);
bool loopRestoreBegin(model::ModuleId id);
void loopRestoreApply(model::ModuleId id, uint32_t filled);

// Main loop: follow edits of the Tracker pattern editor's pattern (converted for the pattern sequencer).
void updatePattern();

// Master page: the level (RMS, 0..1) of a group (0..7), the signal of the Output modules sent to it.
float groupLevel(uint8_t group);
float limiterGain(); // average gain of the master limiter over the last block (1 = no reduction)

// Master page oscilloscope: captures the master output while on (nothing is done while off). The capture is a ring of
// kScopeSamples points; `writePos` is the next position to be written.
void scopeSet(bool on, uint8_t source, uint8_t decimate);
const int8_t* scopeData();
uint16_t scopeWritePos();
// The waveform control's data for the picture (strTrackerSpectrum; the Master page fills it).
void* scopeSpectrum();

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_AUDIO_MODULARAUDIO_H_ */
