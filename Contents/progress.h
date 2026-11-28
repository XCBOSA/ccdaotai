#ifndef CCD_AOTAI_PROGRESS_H
#define CCD_AOTAI_PROGRESS_H

#include "valley.h"

// A private file inside the running project's filesystem, not a build artifact.
#define AOTAI_PROGRESS_FILE ".aotai-progress"

// 1 restored, 0 no checkpoint, -1 unreadable or incompatible checkpoint.
int progress_read(const char *path,const Valley *world,Walker *walker);
int progress_write(const char *path,const Walker *walker);

#endif
