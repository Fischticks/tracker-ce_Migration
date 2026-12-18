#include "effectBusControl.h"

#ifdef EFFECT_BUS

#include "ampLogarythmicValues.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "mtStructs.h"
#include <stddef.h>
#include <string.h>

namespace effectBus
{
namespace
{
constexpr int kTracks = audioEngine::kVoices;
constexpr int kBytesPerMidiSlot = sizeof(mtProject.values.midiInstrument[0].reserved);
static_assert(kBytesPerMidiSlot * kMidiInstrumentsCount >= fxbus::kProjectBytes,
              "reserved MIDI instrument bytes changed size");

constexpr float kSampleRate = 44100.0f;

// Everything sync() depends on. Compared byte for byte, so it only holds bytes.
struct Snapshot
{
    uint8_t store[fxbus::kOffEnd];
    uint8_t reverbVolume, delayVolume, reverbMute, delayMute, sendsMode, lineInVolume, lineInMute, lineInEnabled;
    uint8_t inputGain; // stored mic gain of the selected input
    uint8_t trackBus[kTracks];
    uint8_t trackSend1[kTracks];
};

Snapshot applied;
bool initialised = false;
int8_t trackInstrument[kTracks] = { -1, -1, -1, -1, -1, -1, -1, -1 };
uint8_t trackRoute[kTracks] = {};
float lineDryGain = 0.0f;
bool lineInEnabled = true;
constexpr uint32_t kMicSettleMs = 200;
elapsedMillis mutedFor;
bool unmutePending = false;

MixerAndFxs<audioEngine::kVoices>* mixers()
{
    return engine.getMixerAndFx();
}

bool validInstrument(int instrument)
{
    return instrument >= 0 && instrument < kSampleInstrumentsCount;
}

float volumeGain(uint8_t value)
{
    return mixAmpLogValues[fxbus::percent(value)];
}

void applyTrackRoute(int track, bool immediate)
{
    for (int ch = 0; ch < (int)MixerAndFxChannelType::kChannelCount; ch++)
    {
        const MixerAndFxChannelType channel = (MixerAndFxChannelType)ch;
        for (int i = 0; i < (immediate ? 2 : 1); i++) // twice skips the gain ramp
        {
            mixers()->getTracksMixer(channel)->gain(track, trackRoute[track] == 0 ? 1.0f : 0.0f);
            for (int b = 0; b < fxbus::kBuses; b++)
                mixers()->getBusMixer(b, channel)->gain(track, trackRoute[track] == b + 1 ? 1.0f : 0.0f);
        }
    }
}

void applyLineRoute()
{
    const int destination = inputDestination();
    for (int ch = 0; ch < (int)MixerAndFxChannelType::kChannelCount; ch++)
    {
        const MixerAndFxChannelType channel = (MixerAndFxChannelType)ch;
        mixers()->getTracksAndSendsMixer(channel)->gain(MixerAndFxs<audioEngine::kVoices>::kInputChannel,
                                                        destination == 0 ? lineDryGain : 0.0f);
        for (int b = 0; b < fxbus::kBuses; b++)
        {
            mixers()->getBusMixer(b, channel)->gain(MixerAndFxs<audioEngine::kVoices>::kBusLineInput,
                                                    destination == b + 1 ? lineDryGain : 0.0f);
        }
    }
}

// The live input feeds the same three generic Send slots as instruments and Bus FX.
// The legacy Reverb and Delay pre-FX mixers are the physical mixer inputs for Send 2 and Send 3.
void applyLineSend(int send)
{
    float gain = 0.0f;
    if (lineInEnabled && (send != 0 || !send1Muted()))
    {
        gain = volumeGain(lineSend(send)) / 2.0f;
        if (mtProject.values.sendsMode == sendsModePostFader)
            gain *= mtProject.values.lineInMute ? 0.0f : volumeGain(mtProject.values.lineInVolume);
        if (gain < 0.01f)
            gain = 0.0f;
    }

    AudioMixer<MixerAndFxs<audioEngine::kVoices>::kSendsInputsCount>* mixer =
      send == 0 ? mixers()->getSend1Mixer()
                : mixers()->getPreFxMixer(send == 1 ? MixerAndFxs<audioEngine::kVoices>::FxType::kReverb
                                                    : MixerAndFxs<audioEngine::kVoices>::FxType::kDelay);
    mixer->gain(8, gain);
    mixer->gain(9, gain);
}

void applyLineSends()
{
    for (int send = 0; send < fxbus::kSends; send++)
        applyLineSend(send);
}

void applyEffects()
{
    AudioEffectRack* rack = mixers()->getRack();
    for (int slot = 0; slot < fxbus::kSlotCount; slot++)
    {
        const uint8_t type = fxbus::slotType(project, slot);
        int params[fxbus::kAllParams] = {};
        for (int i = 0; i < fxbus::paramCount(type); i++)
            params[i] = fxbus::getParam(project, slot, i);
        const fxbus::Coeffs coeffs = fxbus::makeCoeffs(type, params, kSampleRate);

        FxSlot& target = slot <= fxbus::kSlotSend3   ? rack->send[slot - fxbus::kSlotSend1]
                         : slot <= fxbus::kSlotBus3 ? rack->bus[slot - fxbus::kSlotBus1]
                                                     : mixers()->getMasterFx()->slot;
        target.publish(coeffs);
    }
}

void applyLevels()
{
    AudioEffectRack* rack = mixers()->getRack();
    const uint8_t routing = sendRouting();
    const uint8_t returns = sendReturns();
    const uint8_t busRoute = busRouting();
    int delaySlot = -1;
    int reverbSlot = -1;
    for (int s = 0; s < fxbus::kSends; s++)
    {
        const uint8_t type = fxbus::slotType(project, s);
        if (type == fxbus::kDelay)
            delaySlot = s;
        else if (type == fxbus::kReverb)
            reverbSlot = s;
    }
    const bool delayToMaster =
      delaySlot < 0 || fxbus::sendDestination(routing, delaySlot) == fxbus::kSendDestinationMaster;
    const bool reverbToMaster =
      reverbSlot < 0 || fxbus::sendDestination(routing, reverbSlot) == fxbus::kSendDestinationMaster;
    const bool preMaster = returns == fxbus::kSendReturnsPreMaster;
    const bool postMaster = returns == fxbus::kSendReturnsPostMaster;
    for (int ch = 0; ch < (int)MixerAndFxChannelType::kChannelCount; ch++)
    {
        const MixerAndFxChannelType channel = (MixerAndFxChannelType)ch;
        auto* trackSends = mixers()->getTracksAndSendsMixer(channel);
        trackSends->gain(MixerAndFxs<audioEngine::kVoices>::TrackAndFxsChannels::kDelayChannel,
                         delayToMaster && preMaster ? 1.0f : 0.0f);
        trackSends->gain(MixerAndFxs<audioEngine::kVoices>::TrackAndFxsChannels::kReverbChannel,
                         reverbToMaster && preMaster ? 1.0f : 0.0f);
        auto* postMixer = mixers()->getPostMasterMixer(channel);
        postMixer->gain(2, delayToMaster && postMaster ? 1.0f : 0.0f);
        postMixer->gain(3, reverbToMaster && postMaster ? 1.0f : 0.0f);
    }

    // Publish the rack routing after the direct stock-return gains have begun their
    // block-ramped transition, avoiding a full-block duplicate or missing return.
    rack->sendRouting = routing;
    rack->sendReturns = returns;
    rack->busRouting = busRoute;

    const bool postFader = mtProject.values.sendsMode == sendsModePostFader;
    const float sendVolume[fxbus::kSends] = {
        send1Muted() ? 0.0f : volumeGain(send1Volume()),
        mtProject.values.reverbMute ? 0.0f : volumeGain(mtProject.values.reverbVolume),
        mtProject.values.delayMute ? 0.0f : volumeGain(mtProject.values.delayVolume),
    };
    for (int b = 0; b < fxbus::kBuses; b++)
    {
        const float level = busMuted(b) ? 0.0f : volumeGain(busVolume(b));
        rack->busGain[b] = level;
        for (int s = 0; s < fxbus::kSends; s++)
            rack->busSendGain[b][s] = volumeGain(busSend(b, s)) * sendVolume[s] * (postFader ? level : 1.0f);
    }
}

#ifdef FEATURE_SYNTH
void applySynths()
{
    const float sendVolume = send1Muted() ? 0.0f : volumeGain(send1Volume());
    for (int part = 0; part < kSynthParts; part++)
    {
        const int bus = synthBus(part);
        const float send = volumeGain(synthSend1(part)) * sendVolume * 0.5f; // L and R are summed
        mixers()->getSynthSend1Mixer()->gain(part, send);
        mixers()->getSynthSend1Mixer()->gain(kSynthParts + part, send);
        for (int ch = 0; ch < (int)MixerAndFxChannelType::kChannelCount; ch++)
        {
            const MixerAndFxChannelType channel = (MixerAndFxChannelType)ch;
            mixers()->getTracksMixer(channel)->gain(kTracks + part, bus == 0 ? 1.0f : 0.0f);
            for (int b = 0; b < fxbus::kBuses; b++)
                mixers()->getBusMixer(b, channel)->gain(kTracks + part, bus == b + 1 ? 1.0f : 0.0f);
        }
    }
}
#endif

void takeSnapshot(Snapshot& s)
{
    memset(&s, 0, sizeof(s));
    for (int i = 0; i < fxbus::kOffEnd; i++)
        s.store[i] = project.get(i);
    s.reverbVolume = mtProject.values.reverbVolume;
    s.delayVolume = mtProject.values.delayVolume;
    s.reverbMute = mtProject.values.reverbMute;
    s.delayMute = mtProject.values.delayMute;
    s.sendsMode = mtProject.values.sendsMode;
    s.lineInVolume = mtProject.values.lineInVolume;
    s.lineInMute = mtProject.values.lineInMute;
    s.lineInEnabled = lineInEnabled;
    s.inputGain = inputSource() == 1   ? mtProject.values.gainMicLow
                  : inputSource() == 2 ? mtProject.values.gainMicHigh
                                       : 0;
    for (int t = 0; t < kTracks; t++)
    {
        s.trackBus[t] = instrumentBus(trackInstrument[t]);
        s.trackSend1[t] = instrumentSend1(trackInstrument[t]);
    }
}
} // namespace

ProjectStore project;

uint8_t ProjectStore::get(int offset) const
{
    return mtProject.values.midiInstrument[offset / kBytesPerMidiSlot].reserved[offset % kBytesPerMidiSlot];
}

void ProjectStore::set(int offset, uint8_t value)
{
    if (get(offset) == value)
        return;
    mtProject.values.midiInstrument[offset / kBytesPerMidiSlot].reserved[offset % kBytesPerMidiSlot] = value;
    newFileManager.setProjectStructChanged();
}

uint8_t instrumentSend1(int instrument)
{
    return validInstrument(instrument) ? fxbus::percent(mtProject.instrument[instrument].sampleModReserved[0]) : 0;
}

uint8_t instrumentBus(int instrument)
{
    if (!validInstrument(instrument))
        return 0;
    const uint8_t bus = mtProject.instrument[instrument].sampleModReserved[1];
    return bus <= fxbus::kBuses ? bus : 0;
}

void setInstrumentSend1(int instrument, int value)
{
    if (validInstrument(instrument))
        mtProject.instrument[instrument].sampleModReserved[0] = fxbus::percent(value);
}

void setInstrumentBus(int instrument, int bus)
{
    if (validInstrument(instrument) && bus >= 0 && bus <= fxbus::kBuses)
        mtProject.instrument[instrument].sampleModReserved[1] = (uint8_t)bus;
}

uint8_t synthSend1(int part) { return fxbus::percent(project.get(fxbus::kOffSynthSend1 + part)); }
uint8_t synthBus(int part)
{
    const uint8_t bus = project.get(fxbus::kOffSynthBus + part);
    return bus <= fxbus::kBuses ? bus : 0;
}
void setSynthSend1(int part, int value) { project.set(fxbus::kOffSynthSend1 + part, fxbus::percent(value)); }
void setSynthBus(int part, int bus)
{
    if (bus >= 0 && bus <= fxbus::kBuses)
        project.set(fxbus::kOffSynthBus + part, (uint8_t)bus);
}

uint8_t busSend(int bus, int send)
{
    return fxbus::percent(project.get(fxbus::kOffBusSend + bus * fxbus::kSends + send));
}
uint8_t busVolume(int bus) { return fxbus::decodeVolume(project.get(fxbus::kOffBusVolume + bus)); }
bool busMuted(int bus) { return project.get(fxbus::kOffBusMute) & (1 << bus); }
void setBusSend(int bus, int send, int value)
{
    project.set(fxbus::kOffBusSend + bus * fxbus::kSends + send, fxbus::percent(value));
}
void setBusVolume(int bus, int value) { project.set(fxbus::kOffBusVolume + bus, fxbus::encodeVolume(value)); }
void setBusMuted(int bus, bool muted)
{
    const uint8_t mask = project.get(fxbus::kOffBusMute);
    project.set(fxbus::kOffBusMute, muted ? (mask | (1 << bus)) : (mask & ~(1 << bus)));
}

uint8_t send1Volume() { return fxbus::decodeVolume(project.get(fxbus::kOffSend1Volume)); }
bool send1Muted() { return project.get(fxbus::kOffSend1Mute) != 0; }
void setSend1Volume(int value) { project.set(fxbus::kOffSend1Volume, fxbus::encodeVolume(value)); }
void setSend1Muted(bool muted) { project.set(fxbus::kOffSend1Mute, muted); }

uint8_t inputDestination()
{
    const uint8_t bus = project.get(fxbus::kOffInputDestination);
    return bus <= fxbus::kBuses ? bus : 0;
}
uint8_t lineSend(int send)
{
    if (send < 0 || send >= fxbus::kSends)
        return 0;
    const int offset = send == 0 ? fxbus::kOffLineSend1
                       : send == 1 ? fxbus::kOffLineSend2
                                   : fxbus::kOffLineSend3;
    return fxbus::percent(project.get(offset));
}
void setInputDestination(int bus)
{
    if (bus >= 0 && bus <= fxbus::kBuses)
        project.set(fxbus::kOffInputDestination, (uint8_t)bus);
}
void setLineSend(int send, int value)
{
    if (send < 0 || send >= fxbus::kSends)
        return;
    const int offset = send == 0 ? fxbus::kOffLineSend1
                       : send == 1 ? fxbus::kOffLineSend2
                                   : fxbus::kOffLineSend3;
    project.set(offset, fxbus::percent(value));
}

void refreshLineSends()
{
    if (initialised)
        applyLineSends();
}

uint8_t inputSource()
{
    const uint8_t source = project.get(fxbus::kOffInputSource);
    return source < fxbus::kInputSources ? source : 0;
}

int inputGainDb()
{
    const uint8_t raw = project.get(fxbus::kOffInputGain);
    if (raw == 0)
        return 0;
    const int db = (int)raw - 1 + fxbus::kInputGainMin;
    return db > fxbus::kInputGainMax ? 0 : db;
}

void setInputGainDb(int db)
{
    db = db < fxbus::kInputGainMin ? fxbus::kInputGainMin : (db > fxbus::kInputGainMax ? fxbus::kInputGainMax : db);
    project.set(fxbus::kOffInputGain, db == 0 ? 0 : (uint8_t)(db - fxbus::kInputGainMin + 1));
}

void setInputSource(int source)
{
    if (source >= 0 && source < fxbus::kInputSources)
        project.set(fxbus::kOffInputSource, (uint8_t)source);
}

uint8_t sendRouting() { return fxbus::sendRouting(project); }
uint8_t sendReturns() { return fxbus::sendReturns(project); }
uint8_t busRouting() { return fxbus::busRouting(project); }
void setSendRouting(int routing) { fxbus::setSendRouting(project, routing); }
void setSendReturns(int returns) { fxbus::setSendReturns(project, returns); }
void setBusRouting(int routing) { fxbus::setBusRouting(project, routing); }

void unmuteHeadphonesLater()
{
    mutedFor = 0;
    unmutePending = true;
}

const char* destinationName(int bus)
{
    static const char* const kNames[] = { "Master", "Bus FX 1", "Bus FX 2", "Bus FX 3" };
    return kNames[bus >= 0 && bus <= fxbus::kBuses ? bus : 0];
}

void init()
{
    // Convert the three former per-input mute states into silence at -infinity dB.
    // This marker is separate from the earlier Send 1 migration so projects already
    // opened by an intermediate Effect Bus build are migrated exactly once.
    if (project.get(fxbus::kOffLineSendMigration) == 0)
    {
        if (project.get(fxbus::kOffLineSend1Mute) != 0)
            project.set(fxbus::kOffLineSend1, 0);
        project.set(fxbus::kOffLineSend2,
                    mtProject.values.lineInReverbSendMute ? 0 : fxbus::percent(mtProject.values.lineInReverbSend));
        project.set(fxbus::kOffLineSend3,
                    mtProject.values.lineInDelaySendMute ? 0 : fxbus::percent(mtProject.values.lineInDelaySend));
        project.set(fxbus::kOffLineSendMigration, 1);
    }

    mixers()->getRack()->begin();
    mixers()->getMasterFx()->begin();
    for (int ch = 0; ch < (int)MixerAndFxChannelType::kChannelCount; ch++)
    {
        mixers()->getPostMasterMixer((MixerAndFxChannelType)ch)->gain(0, 1.0f);
        mixers()->getPostMasterMixer((MixerAndFxChannelType)ch)->gain(1, 1.0f);
        mixers()->getPostMasterMixer((MixerAndFxChannelType)ch)->gain(2, 0.0f);
        mixers()->getPostMasterMixer((MixerAndFxChannelType)ch)->gain(3, 0.0f);
    }

    // Mixer inputs start at unity gain: silence everything that is not routed yet.
    for (int i = 0; i < MixerAndFxs<audioEngine::kVoices>::kSendsInputsCount; i++)
    {
        mixers()->getSend1Mixer()->gain(i, 0.0f);
        mixers()->getSend1Mixer()->gain(i, 0.0f);
    }
    for (int i = 0; i < MixerAndFxs<audioEngine::kVoices>::kSynthSend1Inputs; i++)
    {
        mixers()->getSynthSend1Mixer()->gain(i, 0.0f);
        mixers()->getSynthSend1Mixer()->gain(i, 0.0f);
    }
    for (int b = 0; b < fxbus::kBuses; b++)
    {
        for (int ch = 0; ch < (int)MixerAndFxChannelType::kChannelCount; ch++)
        {
            for (int i = 0; i < MixerAndFxs<audioEngine::kVoices>::kBusInputs; i++)
            {
                mixers()->getBusMixer(b, (MixerAndFxChannelType)ch)->gain(i, 0.0f);
                mixers()->getBusMixer(b, (MixerAndFxChannelType)ch)->gain(i, 0.0f);
            }
        }
    }
    initialised = true;
    memset(&applied, 0xff, sizeof(applied)); // force the first sync
    sync();
}

void sync()
{
    if (!initialised)
        return;

    // The mic path pops when selected, so the headphones stay muted for a moment (as in the recorder).
    if (unmutePending && mutedFor > kMicSettleMs)
    {
        unmutePending = false;
        engine.endInputSettleMute();
    }
    Snapshot now;
    takeSnapshot(now);
    if (memcmp(&now, &applied, sizeof(now)) == 0)
        return;

    bool volumeChanged = false;
    for (int t = 0; t < kTracks; t++)
    {
        if (now.trackBus[t] != trackRoute[t])
        {
            trackRoute[t] = now.trackBus[t];
            applyTrackRoute(t, false);
            volumeChanged = true; // Dry Mix only applies to tracks on Master
        }
    }
    // Project settings come first in the snapshot, the per track instrument values last.
    const bool settingsChanged = memcmp(&now, &applied, offsetof(Snapshot, trackBus)) != 0;
    // While the recorder or sample editor owns the input (line in disabled), leave the codec alone.
    const bool inputChanged = now.store[fxbus::kOffInputSource] != applied.store[fxbus::kOffInputSource] ||
                              now.inputGain != applied.inputGain;
    applied = now;
    if (inputChanged && lineInEnabled)
        engine.setInputConfigOutsideRecorderInterfaceModule();

    if (settingsChanged)
    {
        applyEffects();
        applyLevels();
#ifdef FEATURE_SYNTH
        applySynths();
#endif
        applyLineRoute();
        applyLineSends();
        engine.setInputStreamGain(powf(10.0f, inputGainDb() / 20.0f));
    }

    if (volumeChanged)
        engine.refreshTrackVolume();
    engine.refreshDelayVolume(); // re-evaluates every voice's Send 1 and Send 3 level
}

void routeTrack(int track, int instrument, bool voiceSilent)
{
    trackInstrument[track] = validInstrument(instrument) ? instrument : -1;
    trackRoute[track] = instrumentBus(instrument);
    applyTrackRoute(track, voiceSilent);
    // Already applied here (the note-on also refreshes Send 1), so sync() has nothing left to do.
    applied.trackBus[track] = trackRoute[track];
    applied.trackSend1[track] = instrumentSend1(trackInstrument[track]);
}

bool trackOnBus(int track)
{
    return trackRoute[track] != 0;
}

void setLineInDry(float gain)
{
    lineDryGain = gain;
    applyLineRoute();
}

void setLineInEnabled(bool enabled)
{
    lineInEnabled = enabled;
    applyLineSends();
}

float busLevel(int bus) { return mixers()->getRack()->busMeter[bus].read(); }

void sendLevels(int send, float& left, float& right)
{
    mixers()->getRack()->sendMeter[send].read(left, right);
}

} // namespace effectBus

#endif
