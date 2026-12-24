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

} // namespace harmonyEngine
