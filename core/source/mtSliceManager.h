#ifndef SOURCE_MTSLICEMANAGER_H_
#define SOURCE_MTSLICEMANAGER_H_
#include "mtStructs.h"

class mtSliceManager
{
  public:
    void addSlice(strInstrument* instr);
#ifdef MOD_LAZY_CHOP
    // Explicit-position batch insert (normalised 0..65534 positions). Existing boundaries are retained.
    // Returns the number inserted; returns 0 without modifying the instrument if none are valid.
    uint8_t insertSlicesAtPositions(strInstrument* instr, const uint16_t* positions, uint8_t count);
#endif
    void removeSlice(strInstrument* instr);
    void adjustSlice(strInstrument* instr, int32_t val);
    void autoSlice(strInstrument* instr);
    void equalSlice(strInstrument* instr, uint8_t n);

    uint8_t getAutoSliceProgress();
    uint8_t getAutoSliceState();
};

extern mtSliceManager sliceManager;

#endif /* SOURCE_MTSLICEMANAGER_H_ */
