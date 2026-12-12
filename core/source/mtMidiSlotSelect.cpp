#include "mtMidiSlotSelect.h"
#include "mtMidiSlotSelectMapping.h"
#include "mtStructs.h"
void midiSlotSelectResetConfig()
{
    mtConfig.midi.midiSlotSelectEnabled=0; mtConfig.midi.midiSlotSelectMode=midiSlotSelectModeDrum;
    mtConfig.midi.midiSlotSelectStartNote=kMidiSlotSelectDefaultStartNote;
    mtConfig.midi.midiSlotSelectWhiteKeyOctave=kMidiSlotSelectDefaultWhiteKeyOctave;
    mtConfig.midi.midiSlotSelectConfigMarker=kMidiSlotSelectConfigMarker; mtConfig.midi.midiSlotSelectReserved=0;
}
void midiSlotSelectCheckConfig()
{
    if(mtConfig.midi.midiSlotSelectConfigMarker!=kMidiSlotSelectConfigMarker){midiSlotSelectResetConfig();return;}
    if(mtConfig.midi.midiSlotSelectEnabled>1)mtConfig.midi.midiSlotSelectEnabled=0;
    if(mtConfig.midi.midiSlotSelectMode>=midiSlotSelectModeCount)mtConfig.midi.midiSlotSelectMode=midiSlotSelectModeDrum;
    if(mtConfig.midi.midiSlotSelectStartNote>127)mtConfig.midi.midiSlotSelectStartNote=kMidiSlotSelectDefaultStartNote;
    if(mtConfig.midi.midiSlotSelectWhiteKeyOctave>10)mtConfig.midi.midiSlotSelectWhiteKeyOctave=kMidiSlotSelectDefaultWhiteKeyOctave;
    mtConfig.midi.midiSlotSelectReserved=0;
}
#ifdef MOD_MIDI_SLOT_SELECT
#include "core/interface.h"
#include "patternEditor/patternEditor.h"
#include "scales.h"
#include <stdio.h>
extern cPatternEditor patternEditor;
bool midiSlotSelectContextActive(){return mtConfig.midi.midiSlotSelectEnabled==1&&mtInterface.isPatternScreenActive()&&patternEditor.editParam==cPatternEditor::EditInstr;}
int16_t midiSlotSelectMapNote(uint8_t n){return midiSlotSelectMapRawNote(n,mtConfig.midi.midiSlotSelectMode,mtConfig.midi.midiSlotSelectStartNote,mtConfig.midi.midiSlotSelectWhiteKeyOctave,kTotalInstrumentsCount);}
namespace {
struct HeldSlotNote{uint8_t inputSource,channel,rawPitch,slot,count;bool recording,active;};
static constexpr uint8_t kHeldSlotNoteCapacity=32;
static HeldSlotNote heldSlotNotes[kHeldSlotNoteCapacity]{};
HeldSlotNote* findHeld(uint8_t s,uint8_t c,uint8_t p){for(auto& h:heldSlotNotes)if(h.active&&h.inputSource==s&&h.channel==c&&h.rawPitch==p)return &h;return nullptr;}
HeldSlotNote* allocateHeld(){for(auto& h:heldSlotNotes)if(!h.active)return &h;return nullptr;}
bool anotherHeldForSlot(uint8_t slot){for(const auto& h:heldSlotNotes)if(h.active&&h.slot==slot)return true;return false;}
}
bool midiSlotSelectBeginNote(uint8_t src,uint8_t ch,uint8_t pitch,bool isRecording,int16_t& slot,bool& startSlot,bool& recording)
{
    if(!midiSlotSelectContextActive())return false;
    slot=midiSlotSelectMapNote(pitch);startSlot=false;recording=false;
    if(auto* old=findHeld(src,ch,pitch)){if(old->count<255)++old->count;slot=old->slot==0xFF?-1:old->slot;recording=old->recording;return true;}
    auto* entry=allocateHeld();if(!entry){slot=-1;return true;}
    if(slot<0){*entry={src,ch,pitch,0xFF,1,false,true};return true;}
    bool already=false;
    for(const auto& h:heldSlotNotes)if(h.active&&h.slot==static_cast<uint8_t>(slot)){already=true;recording=h.recording;break;}
    if(!already){recording=isRecording;startSlot=true;}
    *entry={src,ch,pitch,static_cast<uint8_t>(slot),1,recording,true};return true;
}
bool midiSlotSelectEndNote(uint8_t src,uint8_t ch,uint8_t pitch,int16_t& slot,bool& releaseSlot,bool& recording)
{
    auto* entry=findHeld(src,ch,pitch);if(!entry)return false;
    slot=entry->slot==0xFF?-1:entry->slot;releaseSlot=false;recording=entry->recording;
    if(entry->count>1){--entry->count;return true;}
    const uint8_t released=entry->slot;entry->active=false;
    if(released!=0xFF&&!anotherHeldForSlot(released))releaseSlot=true;
    return true;
}
static char noteLabelBuffer[128][12];
#define MIDI_SLOT_LABELS_8(i) noteLabelBuffer[i],noteLabelBuffer[i+1],noteLabelBuffer[i+2],noteLabelBuffer[i+3],noteLabelBuffer[i+4],noteLabelBuffer[i+5],noteLabelBuffer[i+6],noteLabelBuffer[i+7]
const char* const midiSlotSelectNoteLabels[128]={MIDI_SLOT_LABELS_8(0),MIDI_SLOT_LABELS_8(8),MIDI_SLOT_LABELS_8(16),MIDI_SLOT_LABELS_8(24),MIDI_SLOT_LABELS_8(32),MIDI_SLOT_LABELS_8(40),MIDI_SLOT_LABELS_8(48),MIDI_SLOT_LABELS_8(56),MIDI_SLOT_LABELS_8(64),MIDI_SLOT_LABELS_8(72),MIDI_SLOT_LABELS_8(80),MIDI_SLOT_LABELS_8(88),MIDI_SLOT_LABELS_8(96),MIDI_SLOT_LABELS_8(104),MIDI_SLOT_LABELS_8(112),MIDI_SLOT_LABELS_8(120)};
const char* const midiSlotSelectOctaveLabels[11]={noteLabelBuffer[0],noteLabelBuffer[12],noteLabelBuffer[24],noteLabelBuffer[36],noteLabelBuffer[48],noteLabelBuffer[60],noteLabelBuffer[72],noteLabelBuffer[84],noteLabelBuffer[96],noteLabelBuffer[108],noteLabelBuffer[120]};
#undef MIDI_SLOT_LABELS_8
void midiSlotSelectRefreshLabels()
{
    static uint8_t previousMiddleC=0xFF;const uint8_t mc=mtConfig.midi.middleC;if(previousMiddleC==mc)return;
    const int transposition=12*(static_cast<int>(mc)-2);
    for(int n=0;n<128;++n){int shown=n+transposition;if(shown<0)shown=0;else if(shown>127)shown=127;snprintf(noteLabelBuffer[n],sizeof(noteLabelBuffer[n]),"%d - %s",n,allNotes[shown]);}
    previousMiddleC=mc;
}
#endif
