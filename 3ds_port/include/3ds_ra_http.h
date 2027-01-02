#ifndef CTR_RA_HTTP_H
#define CTR_RA_HTTP_H
#include "3ds_ra_async.h"
/* Retain the independently verified DER root or PEM CA bundle for the whole queue lifetime.
 * No CA or certificate-verification bypass is provided. */
typedef struct {
    const uint8_t *rootDer;
    uint32_t rootSize;
} CtrRaTls;
int CtrRaHttp_Post(const char *post, char **body, size_t *size,
                   const bool *cancel, void *userdata);
#endif

