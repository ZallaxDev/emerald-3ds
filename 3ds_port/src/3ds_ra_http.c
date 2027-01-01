#include <3ds.h>
#include <stdlib.h>
#include <string.h>
#include "3ds_ra_http.h"

/* libctru's HTTP service validates the host certificate against the specified
 * root. On an old system that cannot negotiate TLS, fail closed. Never turn
 * certificate verification off or fall back to HTTP. */
#define TIMEOUT_NS UINT64_C(5000000000)
#define TOTAL_TICKS (UINT64_C(30) * SYSCLOCK_ARM11)
#define CHUNK 16384u
/* Do not ask the game cache to evict objects from this HTTP worker. */
extern void *__real_realloc(void *, size_t);

int CtrRaHttp_Post(const char *post, char **body, size_t *size,
                   const bool *cancel, void *userdata)
{
    const CtrRaTls *tls = userdata;
    httpcContext ctx;
    bool opened = false;
    u32 status = 0, start = 0, last = 0, total = 0;
    uint64_t started;
    Result result;
    int code = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    char *buffer = NULL;
    size_t capacity = 0, used = 0, postLen;
    *body = NULL;
    *size = 0;
    if (!tls || !tls->rootDer || !tls->rootSize || tls->rootSize > 16384 ||
        !post || !(postLen = strnlen(post, CTR_RA_POST_MAX + 1)) ||
        postLen > CTR_RA_POST_MAX || CtrRaAsync_Cancelled(cancel) ||
        !CtrRaProtocol_PostAllowed(post))
        return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    if (R_FAILED(httpcInit(CTR_RA_POST_MAX))) return code;
    if (R_FAILED(httpcOpenContext(&ctx, HTTPC_METHOD_POST, CTR_RA_URL, 0))) goto done;
    opened = true;
    /* Do not send secret-bearing requests if trust setup failed. */
    if (R_FAILED(httpcSetSSLClearOpt(&ctx, SSLCOPT_DisableVerify | SSLCOPT_TLSv10)) ||
        R_FAILED(httpcAddTrustedRootCA(&ctx, tls->rootDer, tls->rootSize))) {
        code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        goto done;
    }
    if (R_FAILED(httpcAddRequestHeaderField(&ctx, "User-Agent", CTR_RA_USER_AGENT)) ||
        R_FAILED(httpcAddRequestHeaderField(&ctx, "Content-Type", "application/x-www-form-urlencoded")) ||
        R_FAILED(httpcAddRequestHeaderField(&ctx, "Accept-Encoding", "identity")) ||
        R_FAILED(httpcAddPostDataRaw(&ctx, (const u32 *)post, (u32)postLen)) ||
        CtrRaAsync_Cancelled(cancel) || R_FAILED(httpcBeginRequest(&ctx))) goto done;
    started = svcGetSystemTick();
    if (R_FAILED(httpcGetResponseStatusCodeTimeout(&ctx, &status, TIMEOUT_NS))) goto done;
    /* Never follow a redirect containing credentials. An HTTP error status
     * remains distinguishable from an interrupted download. */
    if (status < 200 || status > 599 || (status >= 300 && status < 400)) {
        code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        goto done;
    }
    if (R_FAILED(httpcGetDownloadSizeState(&ctx, &start, &total))) goto done;
    if (total > CTR_RA_RESPONSE_MAX) {
        code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        goto done;
    }
    last = start;
    do {
        u32 now, reported;
        size_t chunk = CHUNK;
        if (CtrRaAsync_Cancelled(cancel) || svcGetSystemTick() - started >= TOTAL_TICKS) goto done;
        if (used == CTR_RA_RESPONSE_MAX) {
            code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
            goto done;
        }
        if (chunk > CTR_RA_RESPONSE_MAX - used) chunk = CTR_RA_RESPONSE_MAX - used;
        if (capacity < used + chunk + 1) {
            size_t next = capacity ? capacity * 2 : CHUNK + 1;
            char *grown;
            if (next < used + chunk + 1) next = used + chunk + 1;
            if (next > CTR_RA_RESPONSE_MAX + 1u) next = CTR_RA_RESPONSE_MAX + 1u;
            grown = __real_realloc(buffer, next);
            if (!grown) { code = RC_API_SERVER_RESPONSE_CLIENT_ERROR; goto done; }
            buffer = grown;
            capacity = next;
        }
        result = httpcReceiveDataTimeout(&ctx, (u8 *)buffer + used, (u32)chunk, TIMEOUT_NS);
        if (R_FAILED(httpcGetDownloadSizeState(&ctx, &now, &reported)) ||
            now < last || now - last > chunk) goto done;
        if (reported > CTR_RA_RESPONSE_MAX || (total && reported && total != reported)) {
            code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
            goto done;
        }
        used += now - last;
        last = now;
        if (R_FAILED(result) && (u32)result != HTTPC_RESULTCODE_DOWNLOADPENDING) goto done;
        if (reported) total = reported;
        if (total && used > total) {
            code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
            goto done;
        }
    } while ((u32)result == HTTPC_RESULTCODE_DOWNLOADPENDING);
    /* Cancellation or deadline may occur during the final receive. Never
     * deliver a stale response to the session after cancellation. */
    if (CtrRaAsync_Cancelled(cancel) ||
        svcGetSystemTick() - started >= TOTAL_TICKS ||
        (total && used != total)) goto done;
    buffer[used] = 0;
    *body = buffer;
    *size = used;
    buffer = NULL;
    code = (int)status;
done:
    if (buffer) {
        CtrRa_Wipe(buffer, capacity);
        free(buffer);
    }
    if (opened) {
        if (code < 0) httpcCancelConnection(&ctx);
        httpcCloseContext(&ctx);
    }
    httpcExit();
    return code;
}
