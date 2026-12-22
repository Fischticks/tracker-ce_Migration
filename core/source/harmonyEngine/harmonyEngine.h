// Harmony Engine core -- top-level API (isolated, standalone).
//
// STATUS: engine only. NOT wired into the Harmony screen, Config screen, pad
// dispatch or persistence.
#pragma once
#include "harmonyProgression.h"
#include "harmonyTheory.h"
#include "harmonyTypes.h"
#include "harmonyVoicing.h"

namespace harmonyEngine {

// generate harmony, then voice it. `ws` is caller-owned scratch (~30 KB).
Status generate(const Request& req, Workspace& ws, Result& out);

} // namespace harmonyEngine
