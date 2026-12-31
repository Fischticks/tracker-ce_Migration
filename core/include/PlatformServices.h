#ifndef PLATFORMSERVICES_H_
#define PLATFORMSERVICES_H_

#include "Platform.h"

// Access to the platform services (file system, timer, power) for code that is not handed a
// Platform pointer. Independent of any application: it does not include or depend on Tracker,
// TrackerImpl or ModularApp.
//
// Initialisation and lifetime:
//  - The running application calls platform_services::init(platform) once, from its own init(),
//    before it starts any code that uses these accessors.
//  - The Platform object is owned by the platform's main() and lives for the whole run, so the
//    stored pointer never dangles. There is no shutdown or re-initialisation.
//  - Before init() every accessor returns nullptr. Callers must tolerate that exactly as they
//    did the previous TrackerImpl-based access.
//  - Not thread-aware: the platform is driven from a single main loop.
//
// Transitional: this exists so that existing call sites can stop reaching through the Tracker
// application. New code should prefer being handed the services it needs.
namespace platform_services
{
void init(Platform* platform);
Platform* platform();
FileSystem* fileSystem();
Timer* timer();
} // namespace platform_services

#endif /* PLATFORMSERVICES_H_ */
