#ifndef AUDIOENGINE_EFFECTBUS_CONTROL_H_
#define AUDIOENGINE_EFFECTBUS_CONTROL_H_

// Control side of the Effect Bus: project settings in, mixer gains and effect coefficients out.

#include "effectBusConfig.h"

#ifdef EFFECT_BUS

#include "effectBusLayout.h"

namespace effectBus
{

// Byte store over the reserved project bytes. Writing marks the project as changed.
struct ProjectStore
{
    uint8_t get(int offset) const;
    void set(int offset, uint8_t value);
};
extern ProjectStore project;

// Per instrument, stored with the instrument.
uint8_t instrumentSend1(int instrument);
uint8_t instrumentBus(int instrument); // 0 = Master, 1..3 = Bus FX
void setInstrumentSend1(int instrument, int value);
void setInstrumentBus(int instrument, int bus);

// Per project.
uint8_t synthSend1(int part);
uint8_t synthBus(int part);
void setSynthSend1(int part, int value);
void setSynthBus(int part, int bus);

uint8_t busSend(int bus, int send);
uint8_t busVolume(int bus);
bool busMuted(int bus);
void setBusSend(int bus, int send, int value);
void setBusVolume(int bus, int value);
void setBusMuted(int bus, bool muted);

uint8_t send1Volume();
bool send1Muted();
void setSend1Volume(int value);
void setSend1Muted(bool muted);

uint8_t inputDestination(); // 0 = Master, 1..3 = Bus FX
uint8_t lineSend1();
bool lineSend1Muted();
void setInputDestination(int bus);
void setLineSend1(int value);
void setLineSend1Muted(bool muted);

// Physical input monitored outside the recorder: 0 = Line In, 1 = Lowgain Mic, 2 = Highgain Mic.
uint8_t inputSource();
int inputGainDb(); // -24 .. +24, 0 by default
void setInputGainDb(int db);
void setInputSource(int source);

uint8_t sendRouting();
uint8_t sendReturns();
uint8_t busRouting();
void setSendRouting(int routing);
void setSendReturns(int returns);
void setBusRouting(int routing);
// Ends the headphone mute that covers switching to the mic.
void unmuteHeadphonesLater();

const char* destinationName(int bus);

// Called once from audioEngine::init(), after the graph is connected.
void init();
// Applies whatever changed since the last call. Cheap when nothing changed; called from the main loop.
void sync();

// A sample voice on 'track' starts playing 'instrument'.
void routeTrack(int track, int instrument, bool voiceSilent);
bool trackOnBus(int track);

// Line-in dry gain, as the stock code would apply it to the master mixer.
void setLineInDry(float gain);
void setLineInEnabled(bool enabled);

// RMS since the last call, -1 when nothing new.
float busLevel(int bus);
void sendLevels(int send, float& left, float& right);

} // namespace effectBus

#endif
#endif
