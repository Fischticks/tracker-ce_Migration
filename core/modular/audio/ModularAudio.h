#ifndef MODULAR_AUDIO_MODULARAUDIO_H_
#define MODULAR_AUDIO_MODULARAUDIO_H_

// Firmware glue for the modular audio engine: an AudioStream source that renders the patch and is
// mixed into the Tracker final mixer (free slot kModularInstrument) next to the existing sources.
#ifdef MODULAR_INSTRUMENT

#include "../model/PatchModel.h"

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

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_AUDIO_MODULARAUDIO_H_ */
