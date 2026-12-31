// Application selection (compile-time).
//
// The platform asks for its application through Tracker::getInstance(). Exactly one application is
// compiled in: the modular instrument when MODULAR_INSTRUMENT is defined, the Tracker application
// otherwise. This file deliberately contains nothing else, so that selecting the modular
// application does not link the Tracker application.
#include "Tracker.h"

#ifdef MODULAR_INSTRUMENT
#include "../modular/ModularApp.h"
#else
#include "TrackerImpl.h"
#endif

Tracker* Tracker::getInstance()
{
#ifdef MODULAR_INSTRUMENT
    return ModularApp::getInstance();
#else
    return TrackerImpl::getInstance();
#endif
}

const char* Tracker::getVersion()
{
    return "1.0";
}
