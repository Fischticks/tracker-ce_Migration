#ifdef MOD_CHORD_PAD_HARMONY
#include "harmony/harmonyModel.h"
#include <stdio.h>
#include <string.h>
#ifdef PLATFORM_IMX
#include <cr_section_macros.h>
#include <new>
#endif
namespace harmonyModel {
namespace {
// All model state is plain data with default initializers. On the device it lives in one block in
// external RAM (DTC has almost no headroom) and is placement-constructed by initialize(); the
// references below only bind addresses. On the host the same names are ordinary statics.
struct State
{
    harmonyEngine::Workspace workspace;
    Settings currentSettings;
    Settings generatedSettings;
    harmonyEngine::Result currentResult;
    harmonyPad::NoteGrid currentGrid;
    char currentLabels[harmonyEngine::kMaxPositions][24] = {};
    char seedText[12] = {};
    char spanText[12] = {};
    bool generated = false;
    bool attempted = false;
    bool settingsDirty = true;
    harmonyEngine::Status generationStatus = harmonyEngine::Status::InvalidParam;
    uint32_t nextSeed = 1;
    uint32_t usedSeed = 0;
    char projectPath[256] = {};
    char projectName[64] = {};
    bool projectIdentitySet = false;
};
#ifdef PLATFORM_IMX
__NOINIT(EXTERNAL_RAM) uint8_t stateRaw[sizeof(State)] __attribute__((aligned(8)));
bool stateInitialized = false;
State& S = *reinterpret_cast<State*>(stateRaw);
#else
State hostState;
State& S = hostState;
#endif
harmonyEngine::Workspace& workspace() { return S.workspace; }
Settings& currentSettings = S.currentSettings;
Settings& generatedSettings = S.generatedSettings;
harmonyEngine::Result& currentResult = S.currentResult;
harmonyPad::NoteGrid& currentGrid = S.currentGrid;
char (&currentLabels)[harmonyEngine::kMaxPositions][24] = S.currentLabels;
char (&seedText)[12] = S.seedText;
char (&spanText)[12] = S.spanText;
bool& generated = S.generated;
bool& attempted = S.attempted;
bool& settingsDirty = S.settingsDirty;
harmonyEngine::Status& generationStatus = S.generationStatus;
uint32_t& nextSeed = S.nextSeed;
uint32_t& usedSeed = S.usedSeed;
char (&projectPath)[256] = S.projectPath;
char (&projectName)[64] = S.projectName;
bool& projectIdentitySet = S.projectIdentitySet;
bool sameSettings(const Settings& a, const Settings& b) {
    return a.key == b.key && a.scale == b.scale && a.adventurousness == b.adventurousness &&
           a.voiceLeadingFreedom == b.voiceLeadingFreedom && a.low == b.low && a.high == b.high;
}
const char* qualityName(harmonyEngine::Quality q) {
    using harmonyEngine::Quality;
    switch (q) {
        case Quality::Major: return "Major";
        case Quality::Minor: return "Minor";
        case Quality::Diminished: return "Diminished";
        case Quality::Augmented: return "Augmented";
        case Quality::Sus4: return "Sus4";
        case Quality::Maj7: return "Maj7";
        case Quality::Dom7: return "Dom7";
        case Quality::Min7: return "Min7";
        case Quality::HalfDim7: return "Half-dim7";
        case Quality::Dim7: return "Dim7";
        case Quality::MinMaj7: return "MinMaj7";
        default: return "?";
    }
}
}
void initialize() {
#ifdef PLATFORM_IMX
    if (!stateInitialized) {
        new (stateRaw) State();
        stateInitialized = true;
    }
#endif
}
bool setProjectIdentity(const char* path, const char* name) {
    const char* safePath = path ? path : "";
    const char* safeName = name ? name : "";
    if (projectIdentitySet && strcmp(projectPath, safePath) == 0 && strcmp(projectName, safeName) == 0)
        return false;
    snprintf(projectPath, sizeof(projectPath), "%s", safePath);
    snprintf(projectName, sizeof(projectName), "%s", safeName);
    projectIdentitySet = true;
    currentSettings = Settings();
    generatedSettings = Settings();
    currentResult = harmonyEngine::Result();
    currentGrid = harmonyPad::NoteGrid();
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i)
        currentLabels[i][0] = 0;
    generated = false;
    attempted = false;
    settingsDirty = true;
    generationStatus = harmonyEngine::Status::InvalidParam;
    nextSeed = 1;
    usedSeed = 0;
    return true;
}
harmonyEngine::Status generate() {
    initialize();
    harmonyEngine::Request request;
    request.generator.key = {currentSettings.key, static_cast<harmonyEngine::Scale>(currentSettings.scale)};
    request.generator.length = harmonyEngine::kMaxPositions;
    request.generator.adventurousness = currentSettings.adventurousness;
    request.generator.seed = nextSeed++;
    request.voicing = harmonyEngine::VoicingParams();
    request.voicing.voiceLeadingFreedom = currentSettings.voiceLeadingFreedom;
    request.voicing.low = currentSettings.low;
    request.voicing.high = currentSettings.high;
    harmonyEngine::Result candidate;
    const harmonyEngine::Status status = harmonyEngine::generate(request, workspace(), candidate);
    attempted = true;
    generationStatus = status;
    usedSeed = request.generator.seed;
    if (status != harmonyEngine::Status::Ok) return status;
    currentResult = candidate;
    currentGrid.valid = true;
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v)
            currentGrid.notes[c][v] = currentResult.voicing[c].notes[v];
        harmonyEngine::romanName(currentResult.progression.chords[c], currentResult.progression.key,
                                 currentLabels[c], sizeof(currentLabels[c]));
    }
    generatedSettings = currentSettings;
    settingsDirty = false;
    generated = true;
    return status;
}
Settings getSettings() { return currentSettings; }
bool setSettings(const Settings& s) {
    if (s.key >= 12 || s.scale > 1 || s.adventurousness > 4 || s.voiceLeadingFreedom > 4 ||
        s.low >= s.high || s.high > 127) return false;
    currentSettings = s;
    settingsDirty = !generated || !sameSettings(currentSettings, generatedSettings);
    return true;
}
bool hasGenerated() { return generated; }
bool hasAttempted() { return attempted; }
harmonyEngine::Status lastStatus() { return generationStatus; }
uint32_t lastSeed() { return usedSeed; }
const char* statusLabel() {
    if (!generated) return attempted ? harmonyEngine::statusName(generationStatus) : "Not generated";
    if (generationStatus != harmonyEngine::Status::Ok) return "Failed; previous kept";
    return settingsDirty ? "Needs Generate" : "Ready";
}
const char* seedLabel() {
    if (!attempted) return "--";
    snprintf(seedText, sizeof(seedText), "%lu", static_cast<unsigned long>(usedSeed));
    return seedText;
}
const harmonyPad::NoteGrid& noteGrid() { return currentGrid; }
uint8_t noteAt(uint8_t c, uint8_t v) {
    if (!generated || c >= harmonyEngine::kMaxPositions || v >= harmonyEngine::kVoices) return 0;
    return currentGrid.notes[c][v];
}
const char* chordLabel(uint8_t c) {
    return (!generated || c >= harmonyEngine::kMaxPositions) ? "--" : currentLabels[c];
}
const char* qualityLabel(uint8_t c) {
    return (!generated || c >= harmonyEngine::kMaxPositions) ? "--" : qualityName(currentResult.progression.chords[c].quality);
}
const char* functionLabel(uint8_t c) {
    return (!generated || c >= harmonyEngine::kMaxPositions) ? "--" :
           harmonyEngine::functionName(currentResult.progression.chords[c].function);
}
const char* spanLabel(uint8_t c) {
    if (!generated || c >= harmonyEngine::kMaxPositions) return "--";
    const uint8_t* n = currentResult.voicing[c].notes;
    snprintf(spanText, sizeof(spanText), "%u st", static_cast<unsigned>(n[3] - n[0]));
    return spanText;
}
const char* noteRoleLabel(uint8_t c, uint8_t v) {
    if (!generated || c >= harmonyEngine::kMaxPositions || v >= harmonyEngine::kVoices) return "--";
    uint8_t roles[12];
    harmonyEngine::chordRoles(currentResult.progression.chords[c], roles);
    const uint8_t role = roles[currentResult.voicing[c].notes[v] % 12];
    switch (role) {
        case 3: return "Required";
        case 2: return "Preferred";
        case 1: return "Optional";
        default: return "Excluded";
    }
}
}
#endif
