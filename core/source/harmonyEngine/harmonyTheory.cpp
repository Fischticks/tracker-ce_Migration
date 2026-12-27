#include "harmonyTheory.h"

namespace harmonyEngine {

namespace {

const int kScaleCount = static_cast<int>(Scale::kCount);
// Interval tables (semitones above the tonic), indexed by Scale.
const uint8_t kScaleIv[kScaleCount][7] = {
    {0, 2, 4, 5, 7, 9, 11},   // Major
    {0, 2, 3, 5, 7, 8, 10},   // Natural minor
    {0, 2, 3, 5, 7, 9, 10},   // Dorian
    {0, 2, 4, 5, 7, 9, 10},   // Mixolydian
    {0, 2, 4, 6, 7, 9, 11},   // Lydian
    {0, 1, 3, 5, 7, 8, 10},   // Phrygian
    {0, 2, 3, 5, 7, 8, 11},   // Harmonic minor
    {0, 2, 3, 5, 7, 9, 11},   // Melodic minor (ascending collection)
};
const char* const kScaleName[kScaleCount] = {"Major", "Natural minor", "Dorian", "Mixolydian", "Lydian", "Phrygian",
                                             "Harmonic minor", "Melodic minor"};
// Semitones from the tonic up to the tonic of the major key whose signature the scale uses (sharp/flat spelling only).
const uint8_t kSpellOffset[kScaleCount] = {0, 3, 10, 5, 7, 8, 3, 3};

// Identity table: chord tones (n, iv, role) plus the facts other layers need so they never switch on a quality:
// fifth = interval of the tone that plays the "fifth" part in voicing (doubling / bass-cost class), minor = lower-case
// numeral, seventh = counts as a seventh chord, name/suffix = display strings.
struct QDef { uint8_t n; uint8_t iv[4]; uint8_t role[4]; };
// stack = interval of the stacked step that defines the shape (5 = quartal), 0 = none; plane = voicings keep their
// shape when consecutive chords share this quality (planing).
struct QInfo { uint8_t fifth; bool minor; const char* name; const char* suffix; uint8_t stack; bool plane; };
// roles: 3 required, 2 preferred, 1 optional. Root is Preferred, never
// Required; the fifth is Optional on sevenths (omittable).
const QDef kQDef[static_cast<int>(Quality::kCount)] = {
    {3, {0, 4, 7, 0}, {2, 3, 2, 0}},      // Major
    {3, {0, 3, 7, 0}, {2, 3, 2, 0}},      // Minor
    {3, {0, 3, 6, 0}, {2, 3, 3, 0}},      // Diminished
    {3, {0, 4, 8, 0}, {2, 3, 3, 0}},      // Augmented
    {3, {0, 5, 7, 0}, {2, 3, 2, 0}},      // Sus4
    {4, {0, 4, 7, 11}, {2, 3, 1, 3}},     // Maj7
    {4, {0, 4, 7, 10}, {2, 3, 1, 3}},     // Dom7
    {4, {0, 3, 7, 10}, {2, 3, 1, 3}},     // Min7
    {4, {0, 3, 6, 10}, {2, 3, 3, 3}},     // HalfDim7
    {4, {0, 3, 6, 9}, {2, 3, 3, 3}},      // Dim7
    {4, {0, 3, 7, 11}, {2, 3, 1, 3}},     // MinMaj7
    {4, {0, 4, 8, 11}, {2, 3, 3, 3}},     // Maj7Sharp5
    {3, {0, 2, 7, 0}, {2, 3, 2, 0}},      // Sus2
    {4, {0, 5, 7, 10}, {2, 3, 1, 3}},     // Dom7Sus4
    {3, {0, 5, 10, 0}, {2, 3, 3, 0}},     // Quartal3
    {4, {0, 5, 10, 3}, {2, 3, 3, 3}},     // Quartal4
};
const QInfo kQInfo[static_cast<int>(Quality::kCount)] = {
    {7, false, "Major", "", 0, false},       {7, true, "Minor", "m", 0, false},      {6, true, "Diminished", "dim", 0, false}, {8, false, "Augmented", "aug", 0, false},
    {7, false, "Sus4", "sus4", 0, true},     {7, false, "Maj7", "maj7", 0, false},   {7, false, "Dom7", "7", 0, false},         {7, true, "Min7", "m7", 0, false},
    {6, true, "Half-dim7", "m7b5", 0, false},{6, true, "Dim7", "dim7", 0, false},    {7, true, "MinMaj7", "mMaj7", 0, false},  {8, false, "Maj7#5", "maj7#5", 0, false},
    {7, false, "Sus2", "sus2", 0, true},     {7, false, "Dom7sus4", "7sus4", 0, true}, {5, false, "Quartal3", "q3", 5, true},  {5, false, "Quartal4", "q4", 5, true},
};
static_assert(sizeof(kQInfo) / sizeof(kQInfo[0]) == sizeof(kQDef) / sizeof(kQDef[0]), "kQInfo must cover every Quality");

struct ExtDef { uint8_t flag; uint8_t iv; uint8_t role; };
// order = demotion order if more than four tones are Required (last demoted first)
const ExtDef kExtDef[7] = {
    {kExt9, 2, 2}, {kExt11, 5, 2}, {kExt13, 9, 2},
    {kFlat9, 1, 3}, {kSharp9, 3, 3}, {kSharp11, 6, 3}, {kFlat13, 8, 3},
};

const char* const kRootSharp[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char* const kRootFlat[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};

bool useFlats(const Key& key) {
    const uint8_t major = static_cast<uint8_t>((key.tonic + kSpellOffset[static_cast<int>(key.scale)]) % 12);
    switch (major) {                      // sharp keys: G D A E B (F# major only)
        case 7: case 2: case 9: case 4: case 11: return false;
        case 6: return key.scale != Scale::Major;          // D#/Eb minor and the modes on that signature => flats
        default: return true;
    }
}

struct Out {
    char* b; size_t cap; size_t n;
    void put(const char* s) { while (*s) putc(*s++); }
    void putc(char c) { if (n + 1 < cap) b[n] = c; ++n; }
    size_t done() { if (cap) b[n < cap ? n : cap - 1] = 0; return n < cap ? n : (cap ? cap - 1 : 0); }
};

const char* qualitySuffix(Quality q) {
    return static_cast<uint8_t>(q) < static_cast<uint8_t>(Quality::kCount) ? kQInfo[static_cast<int>(q)].suffix : "";
}

void putExt(Out& o, uint8_t ext) {
    if (!ext) return;
    static const char* const tok[7] = {"9", "11", "13", "b9", "#9", "#11", "b13"};
    o.putc('(');
    bool first = true;
    for (int i = 0; i < 7; ++i) {
        if (ext & kExtDef[i].flag) {
            if (!first) o.putc(',');
            o.put(tok[i]);
            first = false;
        }
    }
    o.putc(')');
}

bool minorish(Quality q) { return static_cast<uint8_t>(q) < static_cast<uint8_t>(Quality::kCount) && kQInfo[static_cast<int>(q)].minor; }

} // namespace

uint8_t qualityStackStep(Quality q) { return static_cast<uint8_t>(q) < static_cast<uint8_t>(Quality::kCount) ? kQInfo[static_cast<int>(q)].stack : 0; }
bool qualityPlanes(Quality q) { return static_cast<uint8_t>(q) < static_cast<uint8_t>(Quality::kCount) && kQInfo[static_cast<int>(q)].plane; }

const char* qualityLongName(Quality q) {
    return static_cast<uint8_t>(q) < static_cast<uint8_t>(Quality::kCount) ? kQInfo[static_cast<int>(q)].name : "?";
}

const char* statusName(Status s) {
    switch (s) {
        case Status::Ok: return "Ok";
        case Status::InvalidKey: return "InvalidKey";
        case Status::InvalidLength: return "InvalidLength";
        case Status::InvalidParam: return "InvalidParam";
        case Status::InvalidChord: return "InvalidChord";
        case Status::ImpossiblePosition: return "ImpossiblePosition";
        case Status::WorkLimit: return "WorkLimit";
        case Status::InvalidAnchor: return "InvalidAnchor";
        case Status::NoAlternative: return "NoAlternative";
        default: return "?";
    }
}

const char* const kTermNames[kTermCount] = {"span", "gap", "clash", "mud", "reg", "pref", "dbl", "bass", "root", "var"};

CompactOutput Result::compact() const {
    CompactOutput c;
    if (status != Status::Ok) return c;
    c.usedMask = progression.usedMask;
    for (uint8_t p = 0; p < kMaxPositions; ++p) {
        if (!(progression.usedMask & (1u << p))) continue;
        for (uint8_t v = 0; v < kVoices; ++v) c.notes[p][v] = voicing[p].notes[v];
    }
    return c;
}

uint16_t scaleMask(const Key& key) {
    uint16_t m = 0;
    for (int i = 0; i < 7; ++i)
        m |= static_cast<uint16_t>(1u << ((key.tonic + kScaleIv[static_cast<int>(key.scale)][i]) % 12));
    return m;
}

uint8_t scaleDegreeOfPc(const Key& key, uint8_t pc) {
    uint8_t rel = static_cast<uint8_t>((pc + 12 - key.tonic) % 12);
    for (uint8_t i = 0; i < 7; ++i)
        if (kScaleIv[static_cast<int>(key.scale)][i] == rel) return i;
    return kNoDegree;
}

uint8_t scaleDegreeRoot(const Key& key, uint8_t degree) {
    return static_cast<uint8_t>((key.tonic + kScaleIv[static_cast<int>(key.scale)][degree % 7]) % 12);
}

Quality diatonicQuality(Scale scale, uint8_t degree, bool seventh) {
    const uint8_t* s = kScaleIv[static_cast<int>(scale) < kScaleCount ? static_cast<int>(scale) : 0];
    uint8_t d = degree % 7;
    int third = (s[(d + 2) % 7] - s[d] + 12) % 12;
    int fifth = (s[(d + 4) % 7] - s[d] + 12) % 12;
    int sev = (s[(d + 6) % 7] - s[d] + 12) % 12;
    if (!seventh) {
        if (third == 3 && fifth == 6) return Quality::Diminished;
        if (third == 4 && fifth == 8) return Quality::Augmented;
        return third == 3 ? Quality::Minor : Quality::Major;
    }
    if (third == 3 && fifth == 6) return sev == 9 ? Quality::Dim7 : Quality::HalfDim7;
    if (third == 3) return sev == 11 ? Quality::MinMaj7 : Quality::Min7;
    if (third == 4 && fifth == 8 && sev == 11) return Quality::Maj7Sharp5;
    return sev == 11 ? Quality::Maj7 : Quality::Dom7;
}

const char* scaleName(Scale scale) { return kScaleName[static_cast<int>(scale) < kScaleCount ? static_cast<int>(scale) : 0]; }
uint8_t scaleInterval(Scale scale, uint8_t degree) {
    return kScaleIv[static_cast<int>(scale) < kScaleCount ? static_cast<int>(scale) : 0][degree % 7];
}

Function functionOfDegree(uint8_t degree) {
    // Same for major and natural minor: I,iii,vi => T; ii,IV => PD; V,vii => D
    static const Function f[7] = {Function::Tonic, Function::Predominant, Function::Tonic,
                                  Function::Predominant, Function::Dominant, Function::Tonic,
                                  Function::Dominant};
    return f[degree % 7];
}

bool validateKey(const Key& key) {
    return key.tonic < 12 && static_cast<uint8_t>(key.scale) < static_cast<uint8_t>(Scale::kCount);
}

bool validateChord(const Chord& c) {
    if (!(c.rootPc < 12 && static_cast<uint8_t>(c.quality) < static_cast<uint8_t>(Quality::kCount) &&
          (c.ext & ~kExtAll) == 0 && static_cast<uint8_t>(c.function) < static_cast<uint8_t>(Function::kCount)))
        return false;
    // A slash bass must be a chord tone.
    return c.bassPc == kNoBass || (c.bassPc < 12 && (chordToneMask(c) & (1u << c.bassPc)) != 0);
}

Chord makeChord(const Key& key, uint8_t rootPc, Quality q, uint8_t ext, Function f) {
    Chord c;
    c.rootPc = static_cast<uint8_t>(rootPc % 12);
    c.quality = q;
    c.ext = ext;
    c.function = f;
    c.scaleDegree = scaleDegreeOfPc(key, c.rootPc);
    c.relRoot = static_cast<uint8_t>((c.rootPc + 12 - key.tonic) % 12);
    return c;
}

Chord makeDiatonic(const Key& key, uint8_t degree, bool seventh) {
    return makeChord(key, scaleDegreeRoot(key, degree), diatonicQuality(key.scale, degree, seventh), 0,
                     functionOfDegree(degree));
}

uint16_t chordToneMask(const Chord& c) {
    uint16_t m = 0;
    const QDef& d = kQDef[static_cast<int>(c.quality)];
    for (int i = 0; i < d.n; ++i) m |= static_cast<uint16_t>(1u << ((c.rootPc + d.iv[i]) % 12));
    for (int i = 0; i < 7; ++i)
        if (c.ext & kExtDef[i].flag) m |= static_cast<uint16_t>(1u << ((c.rootPc + kExtDef[i].iv) % 12));
    return m;
}

bool isDiatonic(const Chord& c, const Key& key) { return (chordToneMask(c) & ~scaleMask(key)) == 0; }

uint8_t chordFifthPc(const Chord& c) {
    return static_cast<uint8_t>((c.rootPc + kQInfo[static_cast<int>(c.quality)].fifth) % 12);
}

void chordRoles(const Chord& c, uint8_t roles[12]) {
    for (int i = 0; i < 12; ++i) roles[i] = 0;
    const QDef& d = kQDef[static_cast<int>(c.quality)];
    for (int i = 0; i < d.n; ++i) {
        uint8_t pc = static_cast<uint8_t>((c.rootPc + d.iv[i]) % 12);
        if (d.role[i] > roles[pc]) roles[pc] = d.role[i];
    }
    for (int i = 0; i < 7; ++i) {
        if (!(c.ext & kExtDef[i].flag)) continue;
        uint8_t pc = static_cast<uint8_t>((c.rootPc + kExtDef[i].iv) % 12);
        if (kExtDef[i].role > roles[pc]) roles[pc] = kExtDef[i].role;
    }
    // A coloured chord (any extension/alteration) lets the fifth be dropped.
    if (c.ext) {
        uint8_t f = chordFifthPc(c);
        if (f != c.rootPc && roles[f] == 2 && d.n == 4) roles[f] = 1;
    }
    // At most four Required pitch classes (four voices): demote alterations last-first.
    int req = 0;
    for (int i = 0; i < 12; ++i) if (roles[i] == 3) ++req;
    for (int i = 6; i >= 0 && req > 4; --i) {
        if (!(c.ext & kExtDef[i].flag)) continue;
        uint8_t pc = static_cast<uint8_t>((c.rootPc + kExtDef[i].iv) % 12);
        if (roles[pc] == 3) { roles[pc] = 2; --req; }
    }
}

size_t chordName(const Chord& c, const Key& key, char* buf, size_t cap) {
    Out o{buf, cap, 0};
    bool flats = c.scaleDegree == kNoDegree ? true : useFlats(key);   // chromatic roots spelled with flats
    o.put((flats ? kRootFlat : kRootSharp)[c.rootPc % 12]);
    o.put(qualitySuffix(c.quality));
    putExt(o, c.ext);
    if (c.bassPc != kNoBass) { o.putc('/'); o.put((flats ? kRootFlat : kRootSharp)[c.bassPc % 12]); }
    return o.done();
}

size_t romanName(const Chord& c, const Key& key, char* buf, size_t cap) {
    static const char* const maj[12] = {"I", "bII", "II", "bIII", "III", "IV", "bV", "V", "bVI", "VI", "bVII", "VII"};
    // Parallel-major reference for every scale: the numeral names the interval above the tonic as measured against
    // the major scale (Dorian: i ii bIII IV v vi-dim bVII; Lydian shows its raised fourth as #IV).
    const char* n = maj[c.relRoot % 12];
    if (c.relRoot == 6 && scaleDegreeOfPc(key, c.rootPc) != kNoDegree) n = "#IV";
    Out o{buf, cap, 0};
    bool lower = minorish(c.quality);
    for (const char* p = n; *p; ++p) {
        char ch = *p;
        if (lower && ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        o.putc(ch);
    }
    switch (c.quality) {
        case Quality::Major: case Quality::Minor: break;
        case Quality::Diminished: o.put("\xC2\xB0"); break;
        case Quality::Augmented: o.put("+"); break;
        case Quality::Sus4: o.put("sus4"); break;
        case Quality::Sus2: o.put("sus2"); break;
        case Quality::Dom7Sus4: o.put("7sus4"); break;
        case Quality::Quartal3: o.put("q3"); break;
        case Quality::Quartal4: o.put("q4"); break;
        case Quality::Maj7: o.put("maj7"); break;
        case Quality::Dom7: o.put("7"); break;
        case Quality::Min7: o.put("7"); break;
        case Quality::HalfDim7: o.put("\xC3\xB8" "7"); break;
        case Quality::Dim7: o.put("\xC2\xB0" "7"); break;
        case Quality::MinMaj7: o.put("(maj7)"); break;
        case Quality::Maj7Sharp5: o.put("maj7#5"); break;
        default: break;
    }
    putExt(o, c.ext);
    if (c.bassPc != kNoBass) {
        // Figured-bass style: /3 /5 /7 = which chord tone is in the bass.
        const int rel = (c.bassPc + 12 - c.rootPc) % 12;
        o.putc('/');
        o.putc(rel == 2 ? '2' : (rel == 3 || rel == 4 ? '3' : (rel == 5 ? '4' : (rel >= 6 && rel <= 8 ? '5' : (rel >= 9 ? '7' : '?')))));
    }
    return o.done();
}

void guideTones(const Chord& c, uint8_t& third, uint8_t& seventh) {
    third = seventh = 0xFF;
    const QDef& d = kQDef[static_cast<int>(c.quality)];
    for (int i = 0; i < d.n; ++i) {
        if (d.iv[i] == 3 || d.iv[i] == 4) third = static_cast<uint8_t>((c.rootPc + d.iv[i]) % 12);
        else if (i == 3 && d.iv[i] >= 9) seventh = static_cast<uint8_t>((c.rootPc + d.iv[i]) % 12);
    }
}

void chordRolesAudible(const Chord& c, uint8_t roles[12]) {
    chordRoles(c, roles);
    int req = 0;
    for (int i = 0; i < 12; ++i) if (roles[i] == 3) ++req;
    for (int i = 0; i < 3 && req < 4; ++i) {                    // natural 9 / 11 / 13, lowest first
        if (!(c.ext & kExtDef[i].flag)) continue;
        const uint8_t pc = static_cast<uint8_t>((c.rootPc + kExtDef[i].iv) % 12);
        if (roles[pc] == 2) { roles[pc] = 3; ++req; }
    }
}

const char* functionName(Function f) {
    switch (f) {
        case Function::Tonic: return "T";
        case Function::Predominant: return "PD";
        case Function::Dominant: return "D";
        case Function::SecondaryDominant: return "SecD";
        case Function::SecondaryPredominant: return "SecPD";
        case Function::Borrowed: return "Bor";
        case Function::TritoneSub: return "TTsub";
        case Function::Passing: return "Pass";
        case Function::Approach: return "Appr";
        case Function::Prolongation: return "Prol";
        case Function::Sustain: return "Sust";
        case Function::Planing: return "Plan";
        default: return "?";
    }
}

} // namespace harmonyEngine
