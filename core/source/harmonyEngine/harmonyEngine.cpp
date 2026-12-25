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

} // namespace harmonyEngine
