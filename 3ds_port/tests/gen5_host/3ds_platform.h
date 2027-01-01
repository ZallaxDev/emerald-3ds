#ifndef TEST_3DS_PLATFORM_H
#define TEST_3DS_PLATFORM_H
#include <stdio.h>
#include <stdint.h>
#define CTR_LOG_VIDEO 0
extern int setting;
extern unsigned opens;
static inline int CtrSettings_GetInt(const char *key, int fallback) { (void)key; (void)fallback; return setting; }
static inline void CtrLog_Write(int level, const char *format, ...) { (void)level; (void)format; }
static inline FILE *CtrFs_OpenData(const char *path, const char *mode) { ++opens; return fopen(path, mode); }
static inline void CtrVideo_TexelsWritten(void) {}
#endif
