#ifndef AUDIOENGINE_EFFECTBUS_CONFIG_H_
#define AUDIOENGINE_EFFECTBUS_CONFIG_H_

// Effect Bus (MOD_EFFECT_BUS): Send 1-3, Bus FX 1-3 and a Master FX slot.
// Only the i.MX targets (Tracker+ and Tracker Mini) have the RAM and CPU for it; on MK66 the flag does nothing.
#if defined(MOD_EFFECT_BUS) && defined(PLATFORM_IMX)
#define EFFECT_BUS 1
#endif

// Per block processing functions of the effects go to the fast code RAM (the same section the audio engine's
// update() functions use) so they do not have to be fetched from flash after the other audio code has pushed them out
// of the instruction cache. They are static (an inline function would be emitted in a COMDAT section, which cannot share
// the audio RAM section). Only the section is dropped on the host and where the effect bus is off.
// "used" must match AUDIO_CORE_RAM (different section flags conflict), but it would also emit unused copies in every
// file that includes the headers, so only the file that runs the effects (it defines FXBUS_DSP_TU) sets it.
#ifdef EFFECT_BUS
#ifdef FXBUS_DSP_TU
#define FXBUS_FAST __attribute__((section(".audio_ram_functions"), used, unused))
#else
#define FXBUS_FAST __attribute__((section(".audio_ram_functions"), unused))
#endif
#else
#define FXBUS_FAST __attribute__((unused))
#endif

#endif
