/* Host harness ABI probe, never part of the native game. */
#include "3ds_ra_memory.h"
size_t RaHostBridge_Size(void) { return sizeof(CtrRaMemory); }
