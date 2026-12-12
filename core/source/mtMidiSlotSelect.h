#ifndef SOURCE_MTMIDISLOTSELECT_H_
#define SOURCE_MTMIDISLOTSELECT_H_
#include <stdint.h>
void midiSlotSelectResetConfig();
void midiSlotSelectCheckConfig();
#ifdef MOD_MIDI_SLOT_SELECT
bool midiSlotSelectContextActive();
int16_t midiSlotSelectMapNote(uint8_t rawNote);
enum : uint8_t { kMidiSlotSelectInputJack=0, kMidiSlotSelectInputUsb=1 };
bool midiSlotSelectBeginNote(uint8_t inputSource,uint8_t channel,uint8_t rawPitch,bool isRecording,int16_t& slot,bool& startSlot,bool& recording);
bool midiSlotSelectEndNote(uint8_t inputSource,uint8_t channel,uint8_t rawPitch,int16_t& slot,bool& releaseSlot,bool& recording);
extern const char* const midiSlotSelectNoteLabels[128];
extern const char* const midiSlotSelectOctaveLabels[11];
void midiSlotSelectRefreshLabels();
#endif
#endif
