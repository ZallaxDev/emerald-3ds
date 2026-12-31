#ifndef CTR_GEN5_RENDER_H
#define CTR_GEN5_RENDER_H
#include <citro2d.h>
#include "3ds_gen5.h"

/* Fixed GPU buffers reserved outside battles; false/empty means untouched
 * original OAM rendering. Prepare only after the prior GPU frame is done. */
void CtrGen5_Reserve(void);
void CtrGen5_Shutdown(void);
bool CtrGen5_Frame(bool battle, const uint16_t *oam, const uint16_t *palette, uint64_t ticks);
void CtrGen5_InvalidateUploads(void);
C3D_Tex *CtrGen5_Texture(unsigned oam);
#endif
