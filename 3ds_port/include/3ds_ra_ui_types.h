#ifndef CTR_RA_UI_TYPES_H
#define CTR_RA_UI_TYPES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef enum {
    CTR_RA_OFF, CTR_RA_SIGN_IN, CTR_RA_LOADING, CTR_RA_VIEWING,
    CTR_RA_RECONNECT, CTR_RA_ERROR, CTR_RA_STOPPING
} CtrRaStatus;
typedef struct {
    uint32_t id, points;
    bool unsupported;
    uint8_t unlocked;
    char title[96], progress[24];
} CtrRaRow;
#endif
