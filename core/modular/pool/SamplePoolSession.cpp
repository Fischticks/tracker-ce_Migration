#include "SamplePoolSession.h"

#ifdef MODULAR_INSTRUMENT

#include "../storage/PlatformFileIo.h"
#include "fileManager.h"
#include "fileManagerDefs.h"

namespace modular::pool
{

static State gState = State::kWaitingForCard;

State state()
{
    return gState;
}

void update()
{
    switch (gState)
    {
        case State::kWaitingForCard:
        {
            if (storage::cardInserted())
            {
                gState = State::kWaitingForManager;
            }
            break;
        }
        case State::kWaitingForManager:
        {
            if (newFileManager.getStatus() != fmIdle ||
                newFileManager.getCurrentOperation() != fmNoOperation)
            {
                break; // something else is still running
            }
            FileSystem* fs = newFileManager.getFileSystem();
            if (fs == nullptr)
            {
                break;
            }
            // Reopen the workspace the previous session left behind, else start an empty pool.
            if (fs->exists(cProjectFileNameInWorkspace))
            {
                if (newFileManager.openProjectFromWorkspace())
                {
                    gState = State::kLoading;
                    break;
                }
            }
            newFileManager.createNewProjectInWorkspace();
            if (newFileManager.openProjectFromWorkspace())
            {
                gState = State::kLoading;
            }
            else
            {
                gState = State::kFailed;
            }
            break;
        }
        case State::kLoading:
        {
            const uint8_t status = newFileManager.getStatus();
            if (status >= fmLoadEnd)
            {
                gState = (status == fmLoadEnd) ? State::kReady : State::kFailed;
                newFileManager.clearStatus();
            }
            break;
        }
        case State::kReady:
        case State::kFailed: break;
    }
}

} // namespace modular::pool

#endif
