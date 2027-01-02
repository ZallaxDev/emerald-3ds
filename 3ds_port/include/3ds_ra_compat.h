#ifndef CTR_RA_COMPAT_H
#define CTR_RA_COMPAT_H
/* Developer-only compatibility observations. These are not server policy,
 * save provenance or award permission. All actual awards stay disabled. */
#include <stdint.h>
enum {
    CTR_RA_COMPAT_NEUTRAL = 0,
    CTR_RA_COMPAT_REVIEW = 1u << 0,
    CTR_RA_COMPAT_MECHANICS = 1u << 1,
    CTR_RA_COMPAT_CHEAT = 1u << 2,
    CTR_RA_COMPAT_RANDOMIZER = 1u << 3,
    CTR_RA_COMPAT_UNREVIEWED = 1u << 4
};
uint32_t CtrRaCompat_Classify(const char *key);
void CtrRaCompat_Invalidate(void);
void CtrRaCompat_SettingChanged(const char *key, int value);
void CtrRaCompat_Action(const char *key);
void CtrRaCompat_Refresh(void);
uint32_t CtrRaCompat_Active(void);
uint32_t CtrRaCompat_Observed(void);
const char *CtrRaCompat_Label(void);
#endif
