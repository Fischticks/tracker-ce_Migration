// Tracker application external-RAM allocation (sample memory, delay, reverb, scratch).
//
// Split out of Tracker.cpp. These arrays are placed in linker-script sections and are owned by
// the Tracker application's sample, effects and file-manager code. The modular application does not
// use them (it has no sample memory or effects bus yet), so the whole file is compiled out of the
// modular build. That decision is about Tracker-specific allocation only; the memory layout
// itself (linker script, budgets) is the deferred R2/R6 work and is not touched here.
#include "mtStructs.h"

#ifndef MODULAR_INSTRUMENT

#include <cr_section_macros.h>
#include <stdint.h>

//-----------------------------------  EXTERNAL RAM CONFIGURATION --------------------------------
// clang-format off
__attribute__((section(".sample_memory"), used)) int16_t externalRamSampleMemory[SAMPLE_MEMORY_SIZE / 2];
__attribute__((section(".delay_memory"), used)) int16_t externalRamDelayBuff[DELAY_MEMORY_SIZE / 2];
__attribute__((section(".reverb_memory"), used)) uint16_t externalRamReverbBuff[REVERB_MEMORY_SIZE / 2];
__attribute__((section(".scratch_memory"), aligned(32), used)) uint8_t externalRamScratchBuff[SHARED_SCRATCH_MEMORY_SIZE];

// clang-format on
int16_t* externalRamEffectsBuff = externalRamSampleMemory + (EDIT_BUFF_OFFSET / 2);
int16_t* externalRamSampleMemoryBegin = externalRamSampleMemory;

//--------------------------------------------------------------------------------------------------------------

#endif // !MODULAR_INSTRUMENT
