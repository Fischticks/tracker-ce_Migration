#ifdef MOD_CHORD_PAD_HARMONY

#include "harmony/harmonyModel.h"

#include <stdio.h>
#include <string.h>

#ifdef PLATFORM_IMX
#include <cr_section_macros.h>
#include <new>
#endif

namespace harmonyModel
{
namespace
{
#ifdef PLATFORM_IMX
// The optimizer workspace is approximately 30 KB. Keep it in external SDRAM,
// not the small DTC/stack region. It is placement-constructed on first use.
__NOINIT(EXTERNAL_RAM) uint8_t workspaceRaw[sizeof(harmonyEngine::Workspace)]
  __attribute__((aligned(8)));
bool workspaceInitialized = false;

harmonyEngine::Workspace& workspace()
{
    return *reinterpret_cast<harmonyEngine::Workspace*>(workspaceRaw);
}
#else
// Host-test storage. Firmware Tracker Plus builds use the external-SDRAM block above.
harmonyEngine::Workspace hostWorkspace;
harmonyEngine::Workspace& workspace()
{
    return hostWorkspace;
}
#endif

harmonyEngine::Result currentResult;
harmonyPad::NoteGrid currentGrid;
char currentLabels[harmonyEngine::kMaxPositions][24] = {};
bool generated = false;
bool attempted = false;
harmonyEngine::Status generationStatus = harmonyEngine::Status::InvalidParam;
uint32_t nextSeed = 1;
uint32_t usedSeed = 0;

} // namespace

void initialize()
{
#ifdef PLATFORM_IMX
    if (!workspaceInitialized)
    {
        new (workspaceRaw) harmonyEngine::Workspace();
        workspaceInitialized = true;
    }
#endif
}

harmonyEngine::Status generate()
{
    initialize();

    harmonyEngine::Request request;
    request.generator.key = { 0, harmonyEngine::Scale::Major };
    request.generator.length = harmonyEngine::kMaxPositions;
    request.generator.adventurousness = 2;
    request.generator.seed = nextSeed++;
    request.voicing = harmonyEngine::VoicingParams();

    // Generate into a temporary result. A failed attempt must never replace a
    // previously valid progression with partial or empty output.
    harmonyEngine::Result candidate;
    const harmonyEngine::Status status =
      harmonyEngine::generate(request, workspace(), candidate);

    attempted = true;
    generationStatus = status;
    usedSeed = request.generator.seed;

    if (status != harmonyEngine::Status::Ok)
    {
        return status;
    }

    currentResult = candidate;
    currentGrid.valid = true;
    for (uint8_t column = 0; column < harmonyEngine::kMaxPositions; ++column)
    {
        for (uint8_t voice = 0; voice < harmonyEngine::kVoices; ++voice)
        {
            currentGrid.notes[column][voice] = currentResult.voicing[column].notes[voice];
        }
        harmonyEngine::romanName(currentResult.progression.chords[column],
                                 currentResult.progression.key,
                                 currentLabels[column],
                                 sizeof(currentLabels[column]));
    }

    generated = true;
    return status;
}

bool hasGenerated()
{
    return generated;
}

bool hasAttempted()
{
    return attempted;
}

harmonyEngine::Status lastStatus()
{
    return generationStatus;
}

uint32_t lastSeed()
{
    return usedSeed;
}

const harmonyPad::NoteGrid& noteGrid()
{
    return currentGrid;
}

uint8_t noteAt(uint8_t column, uint8_t voice)
{
    if (!generated || column >= harmonyEngine::kMaxPositions || voice >= harmonyEngine::kVoices)
    {
        return 0;
    }
    return currentGrid.notes[column][voice];
}

const char* chordLabel(uint8_t column)
{
    if (!generated || column >= harmonyEngine::kMaxPositions)
    {
        return "--";
    }
    return currentLabels[column];
}
} // namespace harmonyModel

#endif // MOD_CHORD_PAD_HARMONY
