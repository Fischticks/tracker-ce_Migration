// Harmony Engine core -- scale/chord theory helpers (isolated, no dependencies).
#pragma once
#include "harmonyTypes.h"

namespace harmonyEngine {

uint16_t scaleMask(const Key& key);                       // bit per absolute pitch class
uint8_t scaleDegreeOfPc(const Key& key, uint8_t pc);      // 0..6 or kNoDegree
uint8_t scaleDegreeRoot(const Key& key, uint8_t degree);  // absolute pitch class
Quality diatonicQuality(Scale scale, uint8_t degree, bool seventh);
Function functionOfDegree(uint8_t degree);
const char* scaleName(Scale scale);                        // UI/diagnostic name
uint8_t scaleInterval(Scale scale, uint8_t degree);        // semitones above the tonic of degree 0..6

bool validateKey(const Key& key);
bool validateChord(const Chord& c);

// Build a fully-populated Chord (relRoot, scaleDegree derived from key).
Chord makeChord(const Key& key, uint8_t rootPc, Quality q, uint8_t ext, Function f);
Chord makeDiatonic(const Key& key, uint8_t degree, bool seventh);

uint16_t chordToneMask(const Chord& c);                   // absolute pcs of all chord tones
bool isDiatonic(const Chord& c, const Key& key);          // every chord tone inside the scale

// Voicing roles for each ABSOLUTE pitch class: 0 excluded, 1 optional,
// 2 preferred, 3 required. Pitch classes outside the chord are excluded.
void chordRoles(const Chord& c, uint8_t roles[12]);
uint8_t chordFifthPc(const Chord& c);
// Third and seventh pitch classes of the chord's own tones (0xFF when it has none, as for sus and quartal chords).
void guideTones(const Chord& c, uint8_t& third, uint8_t& seventh);
// chordRoles, but chosen natural extensions (9, 11, 13) become required while at most four tones are required.
void chordRolesAudible(const Chord& c, uint8_t roles[12]);

// Display helpers (diagnostics only). Return length written (without NUL).
size_t chordName(const Chord& c, const Key& key, char* buf, size_t cap);
size_t romanName(const Chord& c, const Key& key, char* buf, size_t cap);
const char* functionName(Function f);
uint8_t qualityStackStep(Quality q);                       // interval of the stacked step that defines a chord's shape (5 = quartal), 0 = none
bool qualityPlanes(Quality q);                             // voicing shape is kept when consecutive chords share this quality
const char* qualityLongName(Quality q);                   // identity name, e.g. "Dom7sus4" (UI / diagnostics)

} // namespace harmonyEngine
