#ifndef AUDIOENGINE_EFFECTBUS_CONFIG_H_
#define AUDIOENGINE_EFFECTBUS_CONFIG_H_

// Effect Bus (MOD_EFFECT_BUS): Send 1-3, Bus FX 1-3 and a Master FX slot.
// Only the i.MX targets (Tracker+ and Tracker Mini) have the RAM and CPU for it; on MK66 the flag does nothing.
#if defined(MOD_EFFECT_BUS) && defined(PLATFORM_IMX)
#define EFFECT_BUS 1
#endif

#endif
