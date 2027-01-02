#ifndef CTR_RA_HTTP_TEST_3DS_H
#define CTR_RA_HTTP_TEST_3DS_H
/* Host-only declarations for the libctru HTTP calls used by production
 * transport. No network implementation, certificates or credentials. */
#include <stdint.h>
#include <stdbool.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t Result;
typedef struct { int unused; } httpcContext;
#define R_FAILED(x) ((x) < 0)
#define HTTPC_METHOD_POST 2
#define SSLCOPT_DisableVerify 1u
#define SSLCOPT_TLSv10 2u
#define HTTPC_RESULTCODE_DOWNLOADPENDING UINT32_C(0xd840a02b)
#define SYSCLOCK_ARM11 UINT64_C(268123480)
uint64_t svcGetSystemTick(void);
uint64_t osGetTime(void);
Result httpcInit(u32 size);
Result httpcOpenContext(httpcContext *, int, const char *, u32);
Result httpcSetSSLClearOpt(httpcContext *, u32);
Result httpcAddTrustedRootCA(httpcContext *, const u8 *, u32);
Result httpcAddRequestHeaderField(httpcContext *, const char *, const char *);
Result httpcAddPostDataRaw(httpcContext *, const u32 *, u32);
Result httpcBeginRequest(httpcContext *);
Result httpcGetResponseStatusCodeTimeout(httpcContext *, u32 *, uint64_t);
Result httpcGetDownloadSizeState(httpcContext *, u32 *, u32 *);
Result httpcReceiveDataTimeout(httpcContext *, u8 *, u32, uint64_t);
Result httpcCancelConnection(httpcContext *);
Result httpcCloseContext(httpcContext *);
void httpcExit(void);
#endif
