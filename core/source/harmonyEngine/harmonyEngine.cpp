#include "harmonyEngine.h"

namespace harmonyEngine {

Status generate(const Request& req, Workspace& ws, Result& out) {
    Progression prog;
    Status s = generateProgression(req.generator, prog);
    if (s != Status::Ok) {
        out = Result();
        out.status = s;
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
