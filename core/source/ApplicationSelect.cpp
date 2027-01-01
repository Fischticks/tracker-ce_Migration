// Application selection.
//
// The platform asks for its application through Tracker::getInstance(). The Tracker application
// (TrackerImpl, including its Interface shell with the Config screen) is always the application.
// A MODULAR_INSTRUMENT build changes which pages the Interface hosts (see Interface::modules[]
// and core/modular/pages), not which application runs.
#include "Tracker.h"
#include "TrackerImpl.h"

Tracker* Tracker::getInstance()
{
    return TrackerImpl::getInstance();
}

const char* Tracker::getVersion()
{
    return "1.0";
}
