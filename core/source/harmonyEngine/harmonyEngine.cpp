#include "harmonyEngine.h"

namespace harmonyEngine {

Status generate(const Request& req, Workspace& ws, Result& out) {
    Progression prog;
    uint8_t failedPos = 0xFF;
    Status s = generateProgression(req.generator, prog, &failedPos);
    if (s != Status::Ok) {
        out = Result();
        out.status = s;
        out.diag.failedPosition = failedPos;
        return s;
    }
    return voiceProgression(prog, req.voicing, ws, out);
}

Status generatePreset(uint8_t presetIndex, const Request& req, Workspace& ws, Result& out) {
    Progression prog;
    Status s = buildPreset(presetIndex, req.generator.key, prog);
    if (s != Status::Ok) {
        out = Result();
        out.status = s;
        return s;
    }
    return voiceProgression(prog, req.voicing, ws, out);
}

Status revoice(const Progression& prog, const VoicingParams& vp, Workspace& ws, Result& out) {
    const Status s = voiceProgression(prog, vp, ws, out);
    if (s != Status::Ok) {                    // no partial result: nothing but the status and the failing position
        const uint8_t fp = out.diag.failedPosition;
        out = Result();
        out.status = s;
        out.diag.failedPosition = fp;
        return s;
    }
    // The contract is that the harmony is untouched; verify it rather than assume it.
    bool same = out.progression.length == prog.length;
    for (uint8_t i = 0; same && i < prog.length; ++i) {
        const Chord& a = prog.chords[i];
        const Chord& b = out.progression.chords[i];
        same = a.rootPc == b.rootPc && a.quality == b.quality && a.ext == b.ext && a.bassPc == b.bassPc;
    }
    if (!same) { out = Result(); out.status = Status::InvalidParam; return Status::InvalidParam; }
    return s;
}

namespace {
bool sameIdentity(const Chord& a, const Chord& b) {
    return a.rootPc == b.rootPc && a.quality == b.quality && a.ext == b.ext && a.bassPc == b.bassPc;
}
Status failWith(Result& out, Status s, uint8_t pos = 0xFF) {
    out = Result();
    out.status = s;
    out.diag.failedPosition = pos;
    return s;
}
}

Status regenerate(const Result& cur, uint16_t freeMask, const GeneratorParams& gp, const VoicingParams& vp,
                  Workspace& ws, Result& out) {
    const Progression& cp = cur.progression;
    if (cur.status != Status::Ok || cp.length < 1 || cp.length > kMaxPositions ||
        cp.usedMask != static_cast<uint16_t>((1u << cp.length) - 1u) || freeMask == 0 ||
        (freeMask & ~cp.usedMask) != 0)
        return failWith(out, Status::InvalidParam);
    uint8_t nFree = 0;
    for (uint8_t i = 0; i < cp.length; ++i) nFree = static_cast<uint8_t>(nFree + ((freeMask >> i) & 1u));
    const uint8_t need = static_cast<uint8_t>((nFree + 1) / 2);

    GeneratorParams g = gp;
    g.key = cp.key;
    g.length = cp.length;
    const uint16_t structIn = gp.anchors.structMask;           // structural positions of the current progression (the caller knows them)
    g.anchors = Anchors();
    for (uint8_t i = 0; i < cp.length; ++i) {
        if ((freeMask >> i) & 1u) continue;
        g.anchors.mask = static_cast<uint16_t>(g.anchors.mask | (1u << i));
        g.anchors.chord[i] = cp.chords[i];
        if ((structIn >> i) & 1u) g.anchors.structMask = static_cast<uint16_t>(g.anchors.structMask | (1u << i));
    }
    VoicingParams v = vp;
    v.pinMask = static_cast<uint16_t>(cp.usedMask & ~freeMask);
    for (uint8_t i = 0; i < cp.length; ++i)
        for (uint8_t k = 0; k < kVoices; ++k) v.pinNotes[i][k] = cur.voicing[i].notes[k];

    Status last = Status::NoAlternative;
    uint8_t lastPos = 0xFF;
    for (uint8_t attempt = 0; attempt < 16; ++attempt) {
        g.seed = gp.seed + attempt * 7919u;
        Progression np;
        uint8_t fp = 0xFF;
        const Status gs = generateProgression(g, np, &fp);
        if (gs != Status::Ok) return failWith(out, gs, fp);        // an invalid argument: retrying cannot help
        uint8_t changed = 0;
        for (uint8_t i = 0; i < cp.length; ++i)
            if (((freeMask >> i) & 1u) && !sameIdentity(np.chords[i], cp.chords[i])) ++changed;
        if (changed < need) continue;
        const Status vs = voiceProgression(np, v, ws, out);
        if (vs == Status::Ok) {
            bool kept = true;                                      // verify, do not assume: held chords are unchanged
            for (uint8_t i = 0; i < cp.length; ++i)
                if (!((freeMask >> i) & 1u) && !sameIdentity(out.progression.chords[i], cp.chords[i])) kept = false;
            if (!kept) return failWith(out, Status::InvalidParam);
            return Status::Ok;
        }
        last = vs;
        lastPos = out.diag.failedPosition;
        if (vs == Status::WorkLimit) break;
    }
    return failWith(out, last, lastPos);
}

} // namespace harmonyEngine
