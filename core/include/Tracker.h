#ifndef TRACKER_H_
#define TRACKER_H_

#include "Platform.h"
#include <stdint.h>

// Input handlers the platform registers on its buttons, pads and encoder.
// Supplied by the application (Tracker::getInputHandlers) so the platform layer does not depend
// on any particular application. All members are required: the drivers invoke them without a
// null check, so the platform must never be given a null entry.
// Handlers are invoked from the platform's main-loop hardware update (read from the drivers; not
// verified at runtime).
struct InputHandlers
{
    void (*buttonPush)(uint8_t button);
    void (*buttonRelease)(uint8_t button);
    void (*buttonHold)(uint8_t button);
    void (*padPush)(uint8_t pad);
    void (*padRelease)(uint8_t pad);
    void (*padHold)(uint8_t pad);
    void (*potChange)(uint8_t pot, int16_t delta);
};

class Tracker
{
  public:
    virtual void init(Platform* platform) = 0;
    virtual void update() = 0;
    virtual void updateAudioBuffers(void* left, void* right, int length) = 0;
    virtual void updateInputAudioBuffers(void* dataI2s, void* dataUsb, int length) = 0;
    virtual void (*getStartDisplayFunc())(Platform*) = 0;
    virtual Platform* getPlatform() = 0;
    virtual InputHandlers getInputHandlers() = 0;

    static Tracker* getInstance();

    static const char* getVersion();
};

#endif /* GROOVEBOX_H_ */
