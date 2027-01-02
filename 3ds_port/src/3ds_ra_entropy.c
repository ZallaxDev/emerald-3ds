/* Override the locked devkitPro mbedTLS hardware entropy source. The
 * upstream 3DS port in the pinned SDK discards its RNG service result.
 * The build weakens that one archive symbol and links this checked one. */
#include <3ds.h>
#include <mbedtls/entropy.h>
#include <stddef.h>
#include <stdint.h>
#include "3ds_ra_async.h"
int mbedtls_hardware_poll(void *data,unsigned char *output,size_t len,size_t *olen)
{
    (void)data;
    if(olen)*olen=0;
    if(!olen||!output||!len||len>UINT32_MAX)return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    if(R_FAILED(psInit()))return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    Result result=PS_GenerateRandomBytes(output,len);
    psExit();
    if(R_FAILED(result)){
        CtrRa_Wipe(output,len);
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    }
    *olen=len;return 0;
}
