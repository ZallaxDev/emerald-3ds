#ifndef CTR_RA_GAME_H
#define CTR_RA_GAME_H
#include "3ds_ra_memory.h"

/* Development only. Requires the verified English symbol map generated
 * from the matching original ELF. No network, account, or award code here. */
typedef struct {
    CtrRaMemory map;
    uint8_t save1Pointer[4];
    uint8_t save2Pointer[4];
    uint8_t storagePointer[4];
    uint8_t trainerId[4]; /* ephemeral identity, not a new readable span */
    uint8_t playTimeState;
    uint8_t cutSquareSide;
    uint8_t currentMapMusic[2];
} CtrRaGameMemory;

/* Caller owns a stable instance on the game thread; rebuild before each
 * frame evaluation and whenever original save-block pointers relocate. */
bool CtrRaGame_Build(CtrRaGameMemory *memory);
bool CtrRaGame_IsMinigameActive(void);
const char *CtrRaGame_Hash(void);
/* Device diagnostics report only coverage and validity, never player bytes. */
void CtrRaGame_Diagnostic(void);
#endif


