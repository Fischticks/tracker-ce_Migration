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
    char anchorText[28] = {};
    harmonyEngine::Chord locked[harmonyEngine::kMaxPositions];
    bool lockedValid[harmonyEngine::kMaxPositions] = {};
    uint8_t lockedNotes[harmonyEngine::kMaxPositions][harmonyEngine::kVoices] = {};
    bool lockedNotesValid[harmonyEngine::kMaxPositions] = {};
    bool generated = false;
    ProgressionState progState = ProgressionState::Empty;
    uint8_t progLength = 0;
    bool attempted = false;
    bool settingsDirty = true;
    harmonyEngine::Status generationStatus = harmonyEngine::Status::InvalidParam;
    uint32_t nextSeed = 1;
    uint32_t usedSeed = 0;
    uint32_t revoiceCount = 0;
    uint32_t voicingSeed = 0;           // voicing seed behind the voicing on screen (Generate or the latest Revoice)
    uint32_t editCount = 0;
    EditResult editResult = EditResult::Ok;
    harmonyEngine::Status editStatus = harmonyEngine::Status::Ok;
    harmonyEngine::Status revoiceStatus = harmonyEngine::Status::Ok;
    uint32_t loadGeneration = 0;        // advances whenever project state is loaded or reset (see loadGeneration())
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
char (&anchorText)[28] = S.anchorText;
harmonyEngine::Chord (&lockedChord)[harmonyEngine::kMaxPositions] = S.locked;
bool (&lockedValid)[harmonyEngine::kMaxPositions] = S.lockedValid;
uint8_t (&lockedNotes)[harmonyEngine::kMaxPositions][harmonyEngine::kVoices] = S.lockedNotes;
bool (&lockedNotesValid)[harmonyEngine::kMaxPositions] = S.lockedNotesValid;
bool& generated = S.generated;
ProgressionState& progState = S.progState;
uint8_t& progLength = S.progLength;
bool& attempted = S.attempted;
bool& settingsDirty = S.settingsDirty;
harmonyEngine::Status& generationStatus = S.generationStatus;
uint32_t& nextSeed = S.nextSeed;
uint32_t& usedSeed = S.usedSeed;
uint32_t& revoices = S.revoiceCount;
uint32_t& voicingSeedUsed = S.voicingSeed;
uint32_t& edits = S.editCount;
EditResult& editResult = S.editResult;
harmonyEngine::Status& editStatus = S.editStatus;
harmonyEngine::Status& revoiceStatus = S.revoiceStatus;
uint32_t& loadGen = S.loadGeneration;
bool sameSettings(const Settings& a, const Settings& b) {
    return a.key == b.key && a.scale == b.scale && a.adventurousness == b.adventurousness &&
           a.voiceLeadingFreedom == b.voiceLeadingFreedom && a.low == b.low && a.high == b.high &&
           a.length == b.length && a.source == b.source && a.fixedSeed == b.fixedSeed &&
           a.optimizeProgression == b.optimizeProgression && a.scoring == b.scoring && a.cadence == b.cadence && a.vocabulary == b.vocabulary && a.influence == b.influence &&
           memcmp(a.anchor, b.anchor, sizeof(a.anchor)) == 0;
}
bool columnUsed(uint8_t c) {
    return c < harmonyEngine::kMaxPositions && (generated ? ((currentResult.progression.usedMask >> c) & 1u) != 0
                                                          : c < progLength);
}
const char* qualityName(harmonyEngine::Quality q) { return harmonyEngine::qualityLongName(q); }
}
Settings settingsFromConfig(const harmonyConfig::State& cfg) {
    Settings s;
    s.key = cfg.value[harmonyConfig::kKey];
    s.scale = cfg.value[harmonyConfig::kScale];
    s.adventurousness = cfg.value[harmonyConfig::kAdventure];
    s.voiceLeadingFreedom = cfg.value[harmonyConfig::kFreedom];
    s.low = harmonyConfig::lowPitchValue(cfg.value[harmonyConfig::kLow]);
    s.high = harmonyConfig::highPitchValue(cfg.value[harmonyConfig::kHigh]);
    s.length = harmonyConfig::lengthValue(cfg);
    s.source = cfg.value[harmonyConfig::kSource];
    s.fixedSeed = cfg.value[harmonyConfig::kVariation] != 0;
    s.optimizeProgression = cfg.value[harmonyConfig::kOptimize] == 0;
    s.scoring = cfg.value[harmonyConfig::kScoring];
    s.cadence = cfg.value[harmonyConfig::kCadence];
    s.vocabulary = cfg.value[harmonyConfig::kVocab];
    s.influence = cfg.value[harmonyConfig::kInfluence];
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions && i < harmonyConfig::kColumns; ++i)
        s.anchor[i] = cfg.anchor[i];
    return s;
}
void initialize() {
#ifdef PLATFORM_IMX
    if (!stateInitialized) {
        new (stateRaw) State();
        stateInitialized = true;
    }
#endif
}
void resetRuntime() {
    currentResult = harmonyEngine::Result();
    currentGrid = harmonyPad::NoteGrid();
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i)
        currentLabels[i][0] = 0;
    generated = false;
    progState = ProgressionState::Empty;
    progLength = 0;
    attempted = false;
    generationStatus = harmonyEngine::Status::InvalidParam;
    usedSeed = 0;
    revoices = 0;
    revoiceStatus = harmonyEngine::Status::Ok;
    voicingSeedUsed = 0;
    edits = 0;
    editResult = EditResult::Ok;
    editStatus = harmonyEngine::Status::Ok;
}
void resetToDefaults() {
    initialize();
    currentSettings = Settings();
    generatedSettings = Settings();
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i) lockedValid[i] = lockedNotesValid[i] = false;
    resetRuntime();
    settingsDirty = true;
    nextSeed = 1;
    ++loadGen;
}
uint32_t loadGeneration() { return loadGen; }
bool isPristine() {
    if (generated || attempted || progState != ProgressionState::Empty || nextSeed != 1) return false;
    if (!sameSettings(currentSettings, Settings())) return false;
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i)
        if (lockedValid[i] || lockedNotesValid[i]) return false;
    return true;
}
void clearProgression() {
    initialize();
    resetRuntime();             // chords, notes, labels, grid, status; settings and seed counter untouched
    settingsDirty = true;
}
void newProgression() {
    initialize();
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i) {
        lockedValid[i] = lockedNotesValid[i] = false;
        currentSettings.anchor[i] = 0;
        generatedSettings.anchor[i] = 0;
    }
    initializeProgression();
}
void clearAnchors() {
    initialize();
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i) {
        lockedValid[i] = lockedNotesValid[i] = false;
        currentSettings.anchor[i] = harmonyConfig::kAnchorAuto;
    }
    settingsDirty = true;
}
void initializeProgression() {
    initialize();
    resetRuntime();
    progState = ProgressionState::Initialized;
    progLength = currentSettings.source ? harmonyEngine::preset(currentSettings.source - 1).length
                                        : currentSettings.length;
    nextSeed = 1;
    settingsDirty = true;
}
harmonyEngine::Status generate() {
    initialize();
    harmonyEngine::Request request;
    request.generator.key = {currentSettings.key, static_cast<harmonyEngine::Scale>(currentSettings.scale)};
    request.generator.length = currentSettings.length;
    request.generator.adventurousness = currentSettings.adventurousness;
    uint32_t seed;
    if (currentSettings.fixedSeed && usedSeed != 0) seed = usedSeed;   // "Fixed": repeat the last seed
    else seed = nextSeed++;
    request.generator.seed = seed;
    request.generator.vocabulary = currentSettings.vocabulary;
    request.generator.influence = currentSettings.influence;
    request.generator.ending = currentSettings.cadence ? static_cast<uint8_t>(currentSettings.cadence - 1) : harmonyEngine::kEndingAuto;
    request.voicing = harmonyEngine::VoicingParams();
    request.voicing.influence = currentSettings.influence;          // after the reset: it was lost here in the first Task 10 commit
    request.voicing.voiceLeadingFreedom = currentSettings.voiceLeadingFreedom;
    request.voicing.low = currentSettings.low;
    request.voicing.high = currentSettings.high;
    request.voicing.optimizeProgression = currentSettings.optimizeProgression;
    request.voicing.profile = currentSettings.scoring ? harmonyEngine::ScoreProfile::Classic
                                                      : harmonyEngine::ScoreProfile::Musical;
    request.voicing.extendedPersonas = currentSettings.vocabulary != harmonyEngine::VocabDiatonic;   // Drop 2/3 personas + planing
    request.voicing.voicingSeed = seed;      // personality + near-optimal variation follow the seed (new seed => new character)
    if (!currentSettings.source) {
        // Anchors: only positions inside the progression; a Lock without a captured chord counts as Auto.
        for (uint8_t i = 0; i < currentSettings.length && i < harmonyEngine::kMaxPositions; ++i) {
            const uint8_t opt = currentSettings.anchor[i];
            harmonyEngine::Chord c;
            if (harmonyConfig::capturesChord(opt)) {
                if (!lockedValid[i]) continue;
                c = lockedChord[i];
                if (opt == harmonyConfig::kAnchorLockVoicing && lockedNotesValid[i]) {
                    request.voicing.pinMask = static_cast<uint16_t>(request.voicing.pinMask | (1u << i));
                    for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) request.voicing.pinNotes[i][v] = lockedNotes[i][v];
                }
            } else {
                uint8_t degree, flags;
                if (!harmonyConfig::anchorStep(opt, degree, flags)) continue;
                c = harmonyEngine::chordForStep(request.generator.key, degree, flags);
            }
            if (harmonyConfig::isStructuralOption(opt)) request.generator.anchors.structMask = static_cast<uint16_t>(request.generator.anchors.structMask | (1u << i));
            request.generator.anchors.mask = static_cast<uint16_t>(request.generator.anchors.mask | (1u << i));
            request.generator.anchors.chord[i] = c;
        }
    }
    harmonyEngine::Result candidate;
    harmonyEngine::Status status;
    if (currentSettings.source) {
        // A preset fixes the harmony; the seed varies only the voicing.
        status = harmonyEngine::generatePreset(static_cast<uint8_t>(currentSettings.source - 1), request,
                                               workspace(), candidate);
    } else {
        status = harmonyEngine::generate(request, workspace(), candidate);
    }
    attempted = true;
    generationStatus = status;
    usedSeed = seed;
    if (status != harmonyEngine::Status::Ok) return status;      // no partial result: previous state is kept
    currentResult = candidate;
    currentGrid = harmonyPad::NoteGrid();
    currentGrid.valid = true;
    currentGrid.usedMask = currentResult.progression.usedMask;
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        currentLabels[c][0] = 0;
        if (!(currentResult.progression.usedMask & (1u << c))) continue;
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v)
            currentGrid.notes[c][v] = currentResult.voicing[c].notes[v];
        harmonyEngine::romanName(currentResult.progression.chords[c], currentResult.progression.key,
                                 currentLabels[c], sizeof(currentLabels[c]));
    }
    progState = ProgressionState::Generated;
    progLength = currentResult.progression.length;
    revoices = 0;
    revoiceStatus = harmonyEngine::Status::Ok;
    voicingSeedUsed = seed;
    edits = 0;
    editResult = EditResult::Ok;
    editStatus = harmonyEngine::Status::Ok;
    generatedSettings = currentSettings;
    settingsDirty = false;
    generated = true;
    return status;
}
harmonyEngine::Status revoice() {
    initialize();
    if (!generated || progState != ProgressionState::Generated) return harmonyEngine::Status::InvalidParam;
    editResult = EditResult::Ok;           // an earlier regenerate message no longer applies
    harmonyEngine::VoicingParams vp;
    vp.voiceLeadingFreedom = currentSettings.voiceLeadingFreedom;
    vp.low = currentSettings.low;
    vp.high = currentSettings.high;
    vp.optimizeProgression = currentSettings.optimizeProgression;
    vp.profile = currentSettings.scoring ? harmonyEngine::ScoreProfile::Classic : harmonyEngine::ScoreProfile::Musical;
    // New seed => new voicing character and near-optimal variation; the harmony is untouched.
    uint32_t vseed = usedSeed * 2654435761u + (revoices + 1u) * 40503u;
    if (vseed == 0) vseed = 1;
    vp.extendedPersonas = currentSettings.vocabulary != harmonyEngine::VocabDiatonic;
    vp.influence = currentSettings.influence;
    vp.voicingSeed = vseed;
    // Exact-voicing locks: a column set to "Lock + voicing" keeps its notes, provided the chord there is still the one
    // that was locked (otherwise the pin would no longer describe this chord).
    for (uint8_t i = 0; i < currentResult.progression.length && i < harmonyEngine::kMaxPositions; ++i) {
        if (currentSettings.anchor[i] != harmonyConfig::kAnchorLockVoicing || !lockedValid[i] || !lockedNotesValid[i]) continue;
        const harmonyEngine::Chord& a = currentResult.progression.chords[i];
        const harmonyEngine::Chord& b = lockedChord[i];
        if (a.rootPc != b.rootPc || a.quality != b.quality || a.ext != b.ext || a.bassPc != b.bassPc) continue;
        vp.pinMask = static_cast<uint16_t>(vp.pinMask | (1u << i));
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) vp.pinNotes[i][v] = lockedNotes[i][v];
    }
    harmonyEngine::Result candidate;
    const harmonyEngine::Status status = harmonyEngine::revoice(currentResult.progression, vp, workspace(), candidate);
    revoiceStatus = status;
    if (status != harmonyEngine::Status::Ok) return status;        // no partial result: the previous voicing is kept
    ++revoices;
    voicingSeedUsed = vseed;
    currentResult = candidate;
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        if (!(currentResult.progression.usedMask & (1u << c))) continue;
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v)
            currentGrid.notes[c][v] = currentResult.voicing[c].notes[v];
    }
    return status;
}
namespace {
// Install a regenerated result: new chords, notes and labels. Generation settings, seed and revoice count stay.
void installEdited(const harmonyEngine::Result& r) {
    currentResult = r;
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        currentLabels[c][0] = 0;
        if (!(currentResult.progression.usedMask & (1u << c))) continue;
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) currentGrid.notes[c][v] = currentResult.voicing[c].notes[v];
        harmonyEngine::romanName(currentResult.progression.chords[c], currentResult.progression.key, currentLabels[c], sizeof(currentLabels[c]));
    }
}
EditResult regenerateRange(uint8_t first, uint8_t end) {
    initialize();
    if (!generated || progState != ProgressionState::Generated) return editResult = EditResult::NotGenerated;
    if (generatedSettings.source != 0) return editResult = EditResult::Preset;
    const uint8_t len = currentResult.progression.length;
    if (first >= len) return editResult = EditResult::NotGenerated;
    uint16_t freeMask = 0;
    for (uint8_t i = first; i < end && i < len; ++i)
        if (currentSettings.anchor[i] == harmonyConfig::kAnchorAuto) freeMask = static_cast<uint16_t>(freeMask | (1u << i));
    if (freeMask == 0) return editResult = EditResult::Protected;
    harmonyEngine::GeneratorParams gp;
    gp.adventurousness = currentSettings.adventurousness;
    gp.vocabulary = currentSettings.vocabulary;
    gp.influence = currentSettings.influence;
    for (uint8_t i = 0; i < len; ++i)
        if (harmonyConfig::isStructuralOption(currentSettings.anchor[i])) gp.anchors.structMask = static_cast<uint16_t>(gp.anchors.structMask | (1u << i));
    gp.ending = currentSettings.cadence ? static_cast<uint8_t>(currentSettings.cadence - 1) : harmonyEngine::kEndingAuto;
    uint32_t seed = usedSeed * 2246822519u + (edits + 1u) * 3266489917u;
    if (seed == 0) seed = 1;
    gp.seed = seed;
    harmonyEngine::VoicingParams vp;
    vp.voiceLeadingFreedom = currentSettings.voiceLeadingFreedom;
    vp.low = currentSettings.low;
    vp.high = currentSettings.high;
    vp.optimizeProgression = currentSettings.optimizeProgression;
    vp.profile = currentSettings.scoring ? harmonyEngine::ScoreProfile::Classic : harmonyEngine::ScoreProfile::Musical;
    vp.extendedPersonas = currentSettings.vocabulary != harmonyEngine::VocabDiatonic;
    vp.influence = currentSettings.influence;
    vp.voicingSeed = voicingSeedUsed;          // keep the progression's voicing character
    harmonyEngine::Result candidate;
    const harmonyEngine::Status st = harmonyEngine::regenerate(currentResult, freeMask, gp, vp, workspace(), candidate);
    editStatus = st;
    if (st == harmonyEngine::Status::NoAlternative) return editResult = EditResult::NoAlternative;
    if (st != harmonyEngine::Status::Ok) return editResult = EditResult::Failed;     // no partial result: nothing changed
    ++edits;
    installEdited(candidate);
    return editResult = EditResult::Ok;
}
}
uint8_t sectionStart(uint8_t column) { return static_cast<uint8_t>(column / 4 * 4); }
uint8_t sectionEnd(uint8_t column) {
    const uint8_t e = static_cast<uint8_t>(sectionStart(column) + 4);
    const uint8_t len = progLength ? progLength : harmonyEngine::kMaxPositions;
    return e < len ? e : len;
}
EditResult regenerateChord(uint8_t column) {
    if (column >= harmonyEngine::kMaxPositions) return editResult = EditResult::NotGenerated;
    return regenerateRange(column, static_cast<uint8_t>(column + 1));
}
EditResult substituteChord(uint8_t column) {
    initialize();
    if (column >= harmonyEngine::kMaxPositions || !generated || progState != ProgressionState::Generated) return editResult = EditResult::NotGenerated;
    if (generatedSettings.source != 0) return editResult = EditResult::Preset;
    const harmonyEngine::Progression& pr = currentResult.progression;
    if (column >= pr.length) return editResult = EditResult::NotGenerated;
    if (currentSettings.anchor[column] != harmonyConfig::kAnchorAuto) return editResult = EditResult::Protected;
    using harmonyEngine::Quality;
    using harmonyEngine::Function;
    const harmonyEngine::Chord cur = pr.chords[column];
    const uint8_t prevRoot = column ? pr.chords[column - 1].rootPc : 0xFF;
    const uint8_t nextRoot = column + 1 < pr.length ? pr.chords[column + 1].rootPc : (pr.length > 1 ? pr.chords[0].rootPc : 0xFF);
    const bool dom = cur.quality == Quality::Dom7;
    const bool maj = cur.quality == Quality::Major || cur.quality == Quality::Maj7;
    const bool min = cur.quality == Quality::Minor || cur.quality == Quality::Min7;
    const bool sev = cur.quality == Quality::Maj7 || cur.quality == Quality::Min7 || dom;
    harmonyEngine::Chord cand[8]; uint8_t m = 0;
    auto add = [&](uint8_t root, Quality q, Function f, bool moves) {
        if (m >= 8) return;
        if (moves && (root == prevRoot || root == nextRoot)) return;               // no repeated adjacent roots
        if (root == cur.rootPc && q == cur.quality) return;
        const harmonyEngine::Chord c = harmonyEngine::makeChord(pr.key, root, q, 0, f);
        if (!harmonyEngine::validateChord(c)) return;
        cand[m++] = c;
    };
    if (dom) add(static_cast<uint8_t>((cur.rootPc + 6) % 12), Quality::Dom7, Function::TritoneSub, true);             // tritone substitute
    if (maj) add(static_cast<uint8_t>((cur.rootPc + 9) % 12), sev ? Quality::Min7 : Quality::Minor, Function::Tonic, true);   // relative minor
    if (min) add(static_cast<uint8_t>((cur.rootPc + 3) % 12), sev ? Quality::Maj7 : Quality::Major, Function::Tonic, true);   // relative major
    if (maj) add(cur.rootPc, sev ? Quality::Min7 : Quality::Minor, Function::Borrowed, false);                        // parallel minor
    if (min) add(cur.rootPc, sev ? Quality::Maj7 : Quality::Major, Function::Borrowed, false);                        // parallel major
    if (dom) add(cur.rootPc, Quality::Dom7Sus4, Function::Prolongation, false);
    else if (maj || min) { add(cur.rootPc, Quality::Sus4, Function::Sustain, false); add(cur.rootPc, Quality::Sus2, Function::Sustain, false); }
    if (cur.quality == Quality::Dom7Sus4) add(cur.rootPc, Quality::Dom7, Function::Dominant, false);                   // resolve a suspension
    if (cur.quality == Quality::Sus2 || cur.quality == Quality::Sus4 || cur.quality == Quality::Quartal3 || cur.quality == Quality::Quartal4) {
        add(cur.rootPc, Quality::Major, Function::Tonic, false); add(cur.rootPc, Quality::Minor, Function::Tonic, false);
    }
    if (cur.quality == Quality::HalfDim7) add(cur.rootPc, Quality::Min7, Function::Predominant, false);
    if (cur.quality == Quality::Diminished) add(cur.rootPc, Quality::Minor, Function::Borrowed, false);
    if (!m) return editResult = EditResult::NoAlternative;
    harmonyEngine::Progression next = pr;
    next.chords[column] = cand[edits % m];
    harmonyEngine::VoicingParams vp;
    vp.voiceLeadingFreedom = currentSettings.voiceLeadingFreedom;
    vp.low = currentSettings.low;
    vp.high = currentSettings.high;
    vp.optimizeProgression = currentSettings.optimizeProgression;
    vp.profile = currentSettings.scoring ? harmonyEngine::ScoreProfile::Classic : harmonyEngine::ScoreProfile::Musical;
    vp.extendedPersonas = currentSettings.vocabulary != harmonyEngine::VocabDiatonic;
    vp.influence = currentSettings.influence;
    vp.voicingSeed = voicingSeedUsed;
    harmonyEngine::Result candidate;
    const harmonyEngine::Status st = harmonyEngine::revoice(next, vp, workspace(), candidate);
    editStatus = st;
    if (st != harmonyEngine::Status::Ok) return editResult = EditResult::Failed;     // no partial result: nothing changed
    ++edits;
    installEdited(candidate);
    return editResult = EditResult::Ok;
}
EditResult regenerateSection(uint8_t column) {
    if (column >= harmonyEngine::kMaxPositions) return editResult = EditResult::NotGenerated;
    return regenerateRange(sectionStart(column), sectionEnd(column));
}
EditResult lastEditResult() { return editResult; }
harmonyEngine::Status lastEditStatus() { return editStatus; }
uint32_t editCount() { return edits; }
uint32_t revoiceCount() { return revoices; }
harmonyEngine::Status lastRevoiceStatus() { return revoiceStatus; }
bool lockColumn(uint8_t c) {
    initialize();
    if (!generated || c >= harmonyEngine::kMaxPositions || !((currentResult.progression.usedMask >> c) & 1u)) return false;
    lockedChord[c] = currentResult.progression.chords[c];      // identity, including a planned slash bass
    lockedValid[c] = true;
    lockedNotesValid[c] = false;                                // chord lock only: the voicing stays free
    return true;
}
bool lockColumnVoicing(uint8_t c) {
    if (!lockColumn(c)) return false;
    for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) lockedNotes[c][v] = currentResult.voicing[c].notes[v];
    lockedNotesValid[c] = true;
    return true;
}
bool expandSkeleton(uint8_t newLength) {
    initialize();
    if (!generated || progState != ProgressionState::Generated) return false;
    const uint8_t n = currentResult.progression.length;      // a preset's chords expand the same way (Task 15); the source then becomes Generated
    if (n < 2 || newLength <= n || newLength > harmonyEngine::kMaxPositions ||
        currentResult.progression.usedMask != static_cast<uint16_t>((1u << n) - 1u)) return false;
    harmonyEngine::Chord skel[harmonyEngine::kMaxPositions];
    for (uint8_t i = 0; i < n; ++i) skel[i] = currentResult.progression.chords[i];     // identity incl. a planned slash bass
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        lockedValid[c] = lockedNotesValid[c] = false;
        currentSettings.anchor[c] = harmonyConfig::kAnchorAuto;
    }
    currentSettings.length = newLength;
    currentSettings.source = 0;
    for (uint8_t i = 0; i < n; ++i) {                                                    // chord i of n sits at floor(i * newLength / n)
        const uint8_t col = static_cast<uint8_t>(i * newLength / n);
        lockedChord[col] = skel[i];
        lockedValid[col] = true;
        currentSettings.anchor[col] = harmonyConfig::kAnchorStructural;
    }
    settingsDirty = true;
    return true;                                                                          // the caller generates (Generate / Regenerate)
}
bool expandGenerate() {
    initialize();
    const Settings savedSettings = currentSettings;
    harmonyEngine::Chord savedChord[harmonyEngine::kMaxPositions];
    bool savedValid[harmonyEngine::kMaxPositions], savedNotesValid[harmonyEngine::kMaxPositions];
    uint8_t savedNotes[harmonyEngine::kMaxPositions][harmonyEngine::kVoices];
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        savedChord[c] = lockedChord[c]; savedValid[c] = lockedValid[c]; savedNotesValid[c] = lockedNotesValid[c];
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) savedNotes[c][v] = lockedNotes[c][v];
    }
    const bool wasDirty = settingsDirty;
    // Target length (Task 19): the Length setting when it is longer than the progression on screen (set Length first,
    // then Shift + Generate); otherwise 12. The skeleton chords are spread evenly over the target.
    const uint8_t have = generated ? currentResult.progression.length : 0;
    const uint8_t target = currentSettings.length > have ? currentSettings.length : harmonyEngine::kMaxPositions;
    if (!expandSkeleton(target)) return false;
    if (generate() == harmonyEngine::Status::Ok) return true;
    currentSettings = savedSettings;                       // a failed expansion leaves the settings and locks as they were
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        lockedChord[c] = savedChord[c]; lockedValid[c] = savedValid[c]; lockedNotesValid[c] = savedNotesValid[c];
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) lockedNotes[c][v] = savedNotes[c][v];
    }
    settingsDirty = wasDirty;
    return false;
}
const char* chordFieldLabel(uint8_t c) {
    if (c >= harmonyEngine::kMaxPositions) return "";
    const uint8_t opt = currentSettings.anchor[c];
    if (opt == harmonyConfig::kAnchorAuto || currentSettings.source != 0) return chordLabel(c);   // a preset ignores anchors
    harmonyEngine::Chord ch;
    harmonyEngine::Key key = {currentSettings.key, static_cast<harmonyEngine::Scale>(currentSettings.scale)};
    uint8_t degree, flags;
    if (harmonyConfig::capturesChord(opt)) {
        if (!lockedValid[c]) return "*(none)";
        ch = lockedChord[c];
    } else if (harmonyConfig::anchorStep(opt, degree, flags)) {
        ch = harmonyEngine::chordForStep(key, degree, flags);
    } else {
        return "";
    }
    anchorText[0] = harmonyConfig::isStructuralOption(opt) ? '#' : '*';      // '#' marks a structural (skeleton) chord
    harmonyEngine::romanName(ch, key, anchorText + 1, sizeof(anchorText) - 1);
    if (opt == harmonyConfig::kAnchorLockVoicing) {            // "+v": the exact notes are kept too
        const size_t n = strlen(anchorText);
        if (n + 3 < sizeof(anchorText)) { anchorText[n] = '+'; anchorText[n + 1] = 'v'; anchorText[n + 2] = 0; }
    }
    return anchorText;
}
void exportState(PersistentState& out) {
    initialize();
    out = PersistentState();
    out.current = currentSettings;
    out.generated = generatedSettings;
    out.progState = progState;
    out.progLength = progLength;
    out.hasResult = generated;
    if (generated) {
        out.progression = currentResult.progression;
        for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
            if (!((out.progression.usedMask >> c) & 1u)) continue;
            for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) out.notes[c][v] = currentResult.voicing[c].notes[v];
        }
    }
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        out.lockValid[c] = lockedValid[c];
        out.lockNotesValid[c] = lockedValid[c] && lockedNotesValid[c];
        if (lockedValid[c]) out.lockChord[c] = lockedChord[c];
        if (out.lockNotesValid[c])
            for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) out.lockNotes[c][v] = lockedNotes[c][v];
    }
    out.nextSeed = nextSeed;
    out.usedSeed = usedSeed;
    out.voicingSeed = voicingSeedUsed;
    out.revoices = revoices;
    out.edits = edits;
}
namespace {
bool settingsValid(const Settings& s) {
    if (s.key >= 12 || s.scale >= static_cast<uint8_t>(harmonyEngine::Scale::kCount) || s.adventurousness > 4 ||
        s.voiceLeadingFreedom > 4 || s.low >= s.high || s.high > 127 || s.length < 1 ||
        s.length > harmonyEngine::kMaxPositions || s.source > harmonyEngine::presetCount() || s.scoring > 1 ||
        s.cadence > harmonyEngine::kEndingCount || s.vocabulary >= harmonyEngine::kVocabCount || s.influence >= harmonyEngine::kInfluenceCount)
        return false;
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i)
        if (s.anchor[i] >= harmonyConfig::kAnchorOptions) return false;
    return true;
}
bool notesValid(const uint8_t* n) {
    for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) {
        if (n[v] > 127) return false;
        if (v > 0 && n[v] <= n[v - 1]) return false;
    }
    return true;
}
}
bool importState(const PersistentState& in) {
    initialize();
    if (!settingsValid(in.current) || !settingsValid(in.generated)) return false;
    if (static_cast<uint8_t>(in.progState) > static_cast<uint8_t>(ProgressionState::Generated)) return false;
    if ((in.progState == ProgressionState::Generated) != in.hasResult) return false;
    if (in.hasResult) {
        const harmonyEngine::Progression& p = in.progression;
        if (!harmonyEngine::validateKey(p.key) || p.length < 1 || p.length > harmonyEngine::kMaxPositions ||
            p.usedMask != static_cast<uint16_t>((1u << p.length) - 1u) || in.progLength != p.length)
            return false;
        for (uint8_t c = 0; c < p.length; ++c)
            if (!harmonyEngine::validateChord(p.chords[c]) || !notesValid(in.notes[c])) return false;
    } else if (in.progState == ProgressionState::Initialized) {
        if (in.progLength < 1 || in.progLength > harmonyEngine::kMaxPositions) return false;
    } else if (in.progLength != 0) {
        return false;
    }
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        if (in.lockNotesValid[c] && !in.lockValid[c]) return false;
        if (in.lockValid[c] && !harmonyEngine::validateChord(in.lockChord[c])) return false;
        if (in.lockNotesValid[c] && !notesValid(in.lockNotes[c])) return false;
    }
    // Accepted: install. Nothing below runs the generator or the voicing optimizer.
    resetRuntime();
    currentSettings = in.current;
    generatedSettings = in.generated;
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        lockedValid[c] = in.lockValid[c];
        lockedNotesValid[c] = in.lockNotesValid[c];
        lockedChord[c] = in.lockValid[c] ? in.lockChord[c] : harmonyEngine::Chord();
        for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) lockedNotes[c][v] = in.lockNotesValid[c] ? in.lockNotes[c][v] : 0;
    }
    nextSeed = in.nextSeed;
    usedSeed = in.usedSeed;
    voicingSeedUsed = in.voicingSeed;
    revoices = in.revoices;
    edits = in.edits;
    progState = in.progState;
    progLength = in.progLength;
    if (in.hasResult) {
        currentResult = harmonyEngine::Result();
        currentResult.status = harmonyEngine::Status::Ok;
        currentResult.progression = in.progression;
        currentGrid = harmonyPad::NoteGrid();
        currentGrid.valid = true;
        currentGrid.usedMask = in.progression.usedMask;
        for (uint8_t c = 0; c < in.progression.length; ++c) {
            for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) {
                currentResult.voicing[c].notes[v] = in.notes[c][v];
                currentGrid.notes[c][v] = in.notes[c][v];
            }
            harmonyEngine::romanName(in.progression.chords[c], in.progression.key, currentLabels[c], sizeof(currentLabels[c]));
        }
        generated = true;
        attempted = true;
        generationStatus = harmonyEngine::Status::Ok;
    }
    settingsDirty = !generated || !sameSettings(currentSettings, generatedSettings);
    ++loadGen;
    return true;
}
void configFromSettings(const Settings& s, harmonyConfig::State& cfg) {
    auto nearest = [](uint8_t (*valueOf)(uint8_t), uint8_t count, uint8_t want) {
        uint8_t best = 0;
        int bestDist = 1000;
        for (uint8_t i = 0; i < count; ++i) {
            const int d = valueOf(i) > want ? valueOf(i) - want : want - valueOf(i);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        return best;
    };
    cfg.value[harmonyConfig::kLength] = static_cast<uint8_t>(s.length - 1);
    cfg.value[harmonyConfig::kKey] = s.key;
    cfg.value[harmonyConfig::kScale] = s.scale;
    cfg.value[harmonyConfig::kAdventure] = s.adventurousness;
    cfg.value[harmonyConfig::kSource] = s.source;
    cfg.value[harmonyConfig::kVariation] = s.fixedSeed ? 1 : 0;
    cfg.value[harmonyConfig::kFreedom] = s.voiceLeadingFreedom;
    cfg.value[harmonyConfig::kOptimize] = s.optimizeProgression ? 0 : 1;
    cfg.value[harmonyConfig::kScoring] = s.scoring;
    cfg.value[harmonyConfig::kLow] = nearest(harmonyConfig::lowPitchValue, harmonyConfig::kLowChoices, s.low);
    cfg.value[harmonyConfig::kHigh] = nearest(harmonyConfig::highPitchValue, harmonyConfig::kHighChoices, s.high);
    cfg.value[harmonyConfig::kCadence] = s.cadence;
    cfg.value[harmonyConfig::kVocab] = s.vocabulary;
    cfg.value[harmonyConfig::kInfluence] = s.influence;
    for (uint8_t i = 0; i < harmonyConfig::kColumns && i < harmonyEngine::kMaxPositions; ++i) cfg.anchor[i] = s.anchor[i];
}
ProgressionState progressionState() { return progState; }
uint8_t progressionLength() { return progLength; }
Settings getSettings() { return currentSettings; }
bool setSettings(const Settings& s) {
    if (s.key >= 12 || s.scale >= static_cast<uint8_t>(harmonyEngine::Scale::kCount) || s.adventurousness > 4 || s.voiceLeadingFreedom > 4 ||
        s.low >= s.high || s.high > 127 || s.length < 1 || s.length > harmonyEngine::kMaxPositions ||
        s.source > harmonyEngine::presetCount() || s.scoring > 1 || s.cadence > harmonyEngine::kEndingCount || s.vocabulary >= harmonyEngine::kVocabCount || s.influence >= harmonyEngine::kInfluenceCount) return false;
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i)
        if (s.anchor[i] >= harmonyConfig::kAnchorOptions) return false;
    currentSettings = s;
    settingsDirty = !generated || !sameSettings(currentSettings, generatedSettings);
    return true;
}
bool hasGenerated() { return generated; }
bool hasAttempted() { return attempted; }
harmonyEngine::Status lastStatus() { return generationStatus; }
uint32_t lastSeed() { return usedSeed; }
const char* statusLabel() {
    if (!generated) {
        if (attempted) return harmonyEngine::statusName(generationStatus);
        return progState == ProgressionState::Initialized ? "Initialized" : (progState == ProgressionState::Empty ? "Empty" : "Not generated");
    }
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
    if (!generated || !columnUsed(c) || v >= harmonyEngine::kVoices) return 0;
    return currentGrid.notes[c][v];
}
const char* chordLabel(uint8_t c) {
    if (c >= harmonyEngine::kMaxPositions || progState == ProgressionState::Empty) return "";
    if (!columnUsed(c)) return "";
    return generated ? currentLabels[c] : "--";
}
const char* qualityLabel(uint8_t c) {
    return (!generated || !columnUsed(c)) ? "--" : qualityName(currentResult.progression.chords[c].quality);
}
const char* functionLabel(uint8_t c) {
    return (!generated || !columnUsed(c)) ? "--" :
           harmonyEngine::functionName(currentResult.progression.chords[c].function);
}
const char* spanLabel(uint8_t c) {
    if (!generated || !columnUsed(c)) return "--";
    const uint8_t* n = currentResult.voicing[c].notes;
    snprintf(spanText, sizeof(spanText), "%u st", static_cast<unsigned>(n[3] - n[0]));
    return spanText;
}
const char* noteRoleLabel(uint8_t c, uint8_t v) {
    if (!generated || !columnUsed(c) || v >= harmonyEngine::kVoices) return "--";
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
