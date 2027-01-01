#ifndef MODULAR_STORAGE_PLATFORMFILEIO_H_
#define MODULAR_STORAGE_PLATFORMFILEIO_H_
#ifdef MODULAR_INSTRUMENT

#include "ProjectStore.h"

namespace modular::storage
{
// FileIo on the platform file system (SD card). Paths are relative to the card root.
FileIo& platformFileIo();
bool cardInserted();
} // namespace modular::storage

#endif
#endif
