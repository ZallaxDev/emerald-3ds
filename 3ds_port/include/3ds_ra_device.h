#ifndef CTR_RA_DEVICE_H
#define CTR_RA_DEVICE_H
#include "3ds_ra_ui_types.h"
/* Developer-only preview. This API is kept independent of rcheevos and
 * libctru so the game's GBA-facing UI files can include it. */
bool CtrRaDevice_Available(void);
void CtrRaDevice_Frame(bool gameplay);
void CtrRaDevice_GameReset(void);
void CtrRaDevice_Account(void);
/* When a saved vault exists, allow explicit session-only credential entry
 * without modifying that vault. */
bool CtrRaDevice_CanSessionLogin(void);
void CtrRaDevice_SessionLogin(void);
bool CtrRaDevice_Retry(void);
bool CtrRaDevice_VaultAvailable(void);
void CtrRaDevice_Vault(void);
const char *CtrRaDevice_VaultAction(void);
const char *CtrRaDevice_Status(void);
const char *CtrRaDevice_Compatibility(void);
const char *CtrRaDevice_Action(void);
const char *CtrRaDevice_Notice(void);
size_t CtrRaDevice_Rows(size_t offset, CtrRaRow *rows, size_t count);
#endif


