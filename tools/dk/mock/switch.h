/* host stand-in for libnx's <switch.h>: only what the deko3d GL layer and the replayer use off the console */
#pragma once
#include <stdint.h>
typedef struct NWindow NWindow;
static inline NWindow *nwindowGetDefault(void) { static char w; return (NWindow *)&w; }
static inline int appletMainLoop(void) { return 1; }
