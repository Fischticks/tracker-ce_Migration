#include "PlatformServices.h"

namespace platform_services
{
namespace
{
Platform* gPlatform = nullptr;
}

void init(Platform* platform)
{
    gPlatform = platform;
}

Platform* platform()
{
    return gPlatform;
}

FileSystem* fileSystem()
{
    return gPlatform != nullptr ? gPlatform->getFileSystem() : nullptr;
}

Timer* timer()
{
    return gPlatform != nullptr ? gPlatform->getTimer() : nullptr;
}
} // namespace platform_services
