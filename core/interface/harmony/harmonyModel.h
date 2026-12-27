#ifndef INTERFACE_HARMONY_MODEL_H_
#define INTERFACE_HARMONY_MODEL_H_
#include "harmony/harmonyConfigModel.h"
#include "harmony/harmonyPadContext.h"
#include "harmonyEngine.h"
#include <stdint.h>
namespace harmonyModel {
struct Settings {
    uint8_t key = 0;
    uint8_t scale = 0; // harmonyEngine::Scale value: 0 Major, 1 Natural minor, 2 Dorian, 3 Mixolydian, 4 Lydian, 5 Phrygian, 6 Harmonic minor, 7 Melodic minor
    uint8_t adventurousness = 2;
    uint8_t voiceLeadingFreedom = 2;
    uint8_t low = 36;
    uint8_t high = 84;
    uint8_t length = 12;        // 1..12 positions (a preset overrides this with its own length)
    uint8_t source = 0;         // 0 = generated, 1..presetCount() = preset progression
    bool fixedSeed = false;     // false: every Generate uses a new seed; true: reuse the last seed
    bool optimizeProgression = true;
    uint8_t scoring = 0;        // 0 = Musical, 1 = Classic
    uint8_t influence = 0;      // harmonyEngine::Influence: 0 None, 1 Evans, 2 Debussy (a profile of permissions and weights; independent of vocabulary)
    uint8_t vocabulary = 0;     // harmonyEngine::Vocabulary: 0 Diatonic, 1 Expanded (Generated source only)
    uint8_t cadence = 0;        // 0 = Auto, 1..6 = harmonyEngine::Ending + 1 (Generated source only; a preset keeps its own ending)
    // Harmonic anchors per position (harmonyConfig anchor options: 0 Auto, 1 Lock, 2.. = scale degree chords).
    // They constrain Generated progressions only; a preset's harmony is fixed.
    uint8_t anchor[harmonyEngine::kMaxPositions] = {};
};

// Progression state model. Empty = no progression (cleared / project start); Initialized = a fresh,
// valid progression of the configured length with no chords or notes yet; Generated = engine result.
enum class ProgressionState : uint8_t { Empty = 0, Initialized, Generated };
// The single mapping from Config screen state to engine-facing settings (host-tested).
Settings settingsFromConfig(const harmonyConfig::State& cfg);
void initialize();
// The model is owned by the project: it is reset when a project is created and replaced when one is opened or the
// workspace is resumed (core/FileManager/HarmonyStorage). It is NOT reset by a project rename or Save As.
void resetToDefaults();
// Advances on every resetToDefaults() and successful importState(), so the UI can tell when the project changed under it.
uint32_t loadGeneration();
// True when the model holds nothing a project file would need to keep (as after resetToDefaults()).
bool isPristine();
harmonyEngine::Status generate();
// Revoice: keep every chord (including planned slash basses) and generate a different voicing with the current
// range / freedom / scoring settings. Needs a generated progression; on failure the previous voicing is kept.
harmonyEngine::Status revoice();
uint32_t revoiceCount();           // revoices since the last Generate (0 = the voicing generated with the progression)
harmonyEngine::Status lastRevoiceStatus();
// Regenerate part of the progression on screen. The chord at `column` (or the four-position phrase that contains it:
// positions 1-4, 5-8, 9-12) gets new harmony that connects to its neighbours; every other position keeps its chord and
// its exact notes. Positions whose Chord field is set to anything but Auto (an anchor or a lock) are protected and
// never change. Generated source only. On any failure the progression on screen is untouched.
enum class EditResult : uint8_t { Ok = 0, NotGenerated, Preset, Protected, NoAlternative, Failed };
EditResult regenerateChord(uint8_t column);
// Substitute (Task 17): replace the Auto chord at `column` with a related one (tritone substitute, relative major/minor,
// parallel mode, suspended) and revoice. Repeated calls rotate through the candidates. Refused for anchored columns and presets.
EditResult substituteChord(uint8_t column);
EditResult regenerateSection(uint8_t column);
EditResult lastEditResult();
harmonyEngine::Status lastEditStatus();   // engine status behind EditResult::Failed
uint32_t editCount();                     // successful regenerations since the last Generate / New Progression
uint8_t sectionStart(uint8_t column);     // first position of the phrase containing `column`
uint8_t sectionEnd(uint8_t column);       // one past the last position of that phrase (limited to the progression length)
// New Progression: a fresh start. Removes the progression, every anchor and lock, and resets the seed counter, so the
// next Generate is reproducible. Key, scale, length, range and the other settings are kept. Leaves the Initialized state.
void newProgression();
// Clear anchors (Task 13): every position becomes Auto and every lock/structural capture is dropped, but the generated
// progression, its voicing and the other settings are kept (a later Generate is then unconstrained).
void clearAnchors();
void clearProgression();       // Empty: removes all chords/notes; settings are kept
void initializeProgression();  // Initialized: N empty positions, seed counter reset; settings are kept
// Lock the chord currently generated at `column` as that column's anchor: root, quality, extensions and a planned
// slash bass; the voicing stays free. Returns false (and changes nothing) if no chord exists there.
// Four-chord expansion (Task 11): turn the generated progression of n chords into a skeleton for a longer one. Chord i
// becomes a Structural chord at column floor(i * newLength / n) (n = 4, length 12: columns 0, 3, 6, 9), every other
// anchor and lock is cleared, and Length becomes newLength. Nothing is generated here: call generate() next. False (and
// no change) unless a generated, non-preset progression of at least 2 chords exists and n < newLength <= 12.
bool expandSkeleton(uint8_t newLength);
// Shift + Generate: expandSkeleton(12) then generate(). All or nothing: returns false (settings, locks and the previous
// progression untouched) when there is nothing to expand or the new progression cannot be generated.
bool expandGenerate();
bool lockColumn(uint8_t column);
// Same, and also keep the exact four notes now sounding there: later Generate and Revoice calls reproduce them
// (while the column's anchor option is "Lock + voicing").
bool lockColumnVoicing(uint8_t column);
// Text for the SELECTED CHORD > Chord field: the generated chord, or "*<chord>" when the column is anchored.
const char* chordFieldLabel(uint8_t column);
// ---- Project persistence (see harmonyPersist.h) -------------------------------------------------------------------
// Everything that makes up the Harmony project state, in plain engine-typed form. Statuses and messages, the pad
// mode, scoring diagnostics, labels and the note grid are NOT part of it (labels and the grid are rebuilt from the
// chords and notes). Restoring never runs the generator or the voicing optimizer.
struct PersistentState {
    Settings current;
    Settings generated;                       // the settings behind the progression on screen ("Needs Generate" compares)
    ProgressionState progState = ProgressionState::Empty;
    uint8_t progLength = 0;
    bool hasResult = false;                   // a generated progression exists (progState == Generated)
    harmonyEngine::Progression progression;
    uint8_t notes[harmonyEngine::kMaxPositions][harmonyEngine::kVoices] = {};
    harmonyEngine::Chord lockChord[harmonyEngine::kMaxPositions];
    bool lockValid[harmonyEngine::kMaxPositions] = {};
    bool lockNotesValid[harmonyEngine::kMaxPositions] = {};
    uint8_t lockNotes[harmonyEngine::kMaxPositions][harmonyEngine::kVoices] = {};
    uint32_t nextSeed = 1, usedSeed = 0, voicingSeed = 0, revoices = 0, edits = 0;
};
void exportState(PersistentState& out);
// Install a state. Rejects (returns false, model untouched) anything the engine could not have produced or could not
// operate on: bad settings, an invalid chord, notes that are not ascending MIDI values, inconsistent lengths or masks.
// Notes are NOT checked against the current key range or chord tones: they are the saved composition.
bool importState(const PersistentState& in);
// Fill a Config state from semantic settings (the inverse of settingsFromConfig for every value Config can produce);
// focus and column are kept. Values Config has no choice for (a low/high note outside its lists) map to the nearest choice.
void configFromSettings(const Settings& settings, harmonyConfig::State& cfg);
ProgressionState progressionState();
uint8_t progressionLength();   // positions currently populated/reserved (0 when Empty)
Settings getSettings();
bool setSettings(const Settings& settings);
bool hasGenerated();
bool hasAttempted();
harmonyEngine::Status lastStatus();
uint32_t lastSeed();
const char* statusLabel();
const char* seedLabel();
const harmonyPad::NoteGrid& noteGrid();
uint8_t noteAt(uint8_t column, uint8_t voice);
const char* chordLabel(uint8_t column);
const char* qualityLabel(uint8_t column);
const char* functionLabel(uint8_t column);
const char* spanLabel(uint8_t column);
const char* noteRoleLabel(uint8_t column, uint8_t voice);
}
#endif
