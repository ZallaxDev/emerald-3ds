/* Checked hardware entropy for pinned TF-PSA-Crypto, with monotonic TLS time. */
#include <3ds.h>
#include <mbedtls/build_info.h>
#if MBEDTLS_VERSION_NUMBER != 0x04030000
#error "Pinned Mbed TLS 4.3.0 required"
#endif
#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>
#include <psa/crypto.h>
#include <stdint.h>
#include <stddef.h>

int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,
                                  size_t *estimate_bits,
                                  unsigned char *output, size_t len)
{
    if (estimate_bits) *estimate_bits=0;
    if (flags != PSA_DRIVER_GET_ENTROPY_FLAGS_NONE) return PSA_ERROR_NOT_SUPPORTED;
    if (!estimate_bits || !output || !len || len > SIZE_MAX/8 ||
        len > UINT32_MAX) return PSA_ERROR_INSUFFICIENT_ENTROPY;
    Result rc=psInit();
    if (R_SUCCEEDED(rc)) {
        rc=PS_GenerateRandomBytes(output,len);
        psExit();
    }
    if (R_FAILED(rc)) {
        volatile unsigned char *p=output;
        for (size_t i=0;i<len;i++) p[i]=0;
        return PSA_ERROR_INSUFFICIENT_ENTROPY;
    }
    *estimate_bits=len*8;
    return 0;
}

mbedtls_ms_time_t mbedtls_ms_time(void)
{
    const u64 ticks=svcGetSystemTick();
    return (mbedtls_ms_time_t)((ticks/SYSCLOCK_ARM11)*1000
                             +(ticks%SYSCLOCK_ARM11)*1000/SYSCLOCK_ARM11);
}
