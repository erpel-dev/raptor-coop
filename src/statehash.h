#pragma once

#include <stdint.h>

/* FNV-1a hash of everything the simulation carries from frame to frame, used
 * by LAN co-op to detect two PCs drifting apart. Drawing-only state (palette
 * cycling, screen shake) is left out on purpose. */
uint32_t RAP_StateHash(void);
