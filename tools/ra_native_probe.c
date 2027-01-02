/* Standalone ROM-free native ARM11 test. The optional private input contains
 * only reviewed runtime RAM test vectors, never a game, save or ROM image.
 * No network, graphics, music, credentials, or RA service calls. */
#include "3ds_ra_memory.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CASE_LIMIT 16
#define BYTES_LIMIT (128u * 1024u)
#define READ_LIMIT 2048

static bool Read32(FILE *f, uint32_t *value)
{
    uint8_t b[4];
    if (fread(b, 1, sizeof(b), f) != sizeof(b)) return false;
    *value = (uint32_t)b[0] | (uint32_t)b[1]<<8 | (uint32_t)b[2]<<16 | (uint32_t)b[3]<<24;
    return true;
}

static bool Read64(FILE *f, uint64_t *value)
{
    uint32_t low, high;
    if (!Read32(f,&low) || !Read32(f,&high)) return false;
    *value = (uint64_t)low | (uint64_t)high << 32;
    return true;
}

static bool RunCase(FILE *in, FILE *out, uint32_t index, uint32_t *reads)
{
    CtrRaMemory map;
    uint8_t *buffers[CTR_RA_MAX_REGIONS] = {0};
    uint32_t regions, count, shift, total=0, guest, length, addr, i;
    uint64_t expected, digest;
    uint8_t pointer[4], native[192], guard=0xa5;
    bool ok = false;
    CtrRaMemory_Init(&map);
    if (!Read32(in,&regions) || !Read32(in,&count) || !Read32(in,&shift)
        || regions == 0 || regions > CTR_RA_MAX_REGIONS-4
        || count == 0 || count > READ_LIMIT || shift > 128 || shift%4)
        goto done;
    /* Verify native uintptr_t translation at each independently chosen shift. */
    if (!CtrRaMemory_GuestPointer(0x02010000,64,(uintptr_t)native,
                                  (uintptr_t)(native+shift),sizeof(native),pointer)
        || pointer[0] != (uint8_t)shift || pointer[1] != 0
        || pointer[2] != 1 || pointer[3] != 2)
        goto done;
    for (i=0;i<regions;i++) {
        if (!Read32(in,&guest) || !Read32(in,&length)
            || !length || length > BYTES_LIMIT-total)
            goto done;
        total += length;
        buffers[i] = malloc(length);
        if (!buffers[i] || fread(buffers[i],1,length,in) != length
            || !CtrRaMemory_Add(&map,guest,buffers[i],length))
            goto done;
    }
    if (!CtrRaMemory_AddMinigames(&map,false,0,0,false,0,0))
        goto done;
    for (i=0;i<count;i++) {
        if (!Read32(in,&addr) || !Read32(in,&length) || !Read64(in,&expected)
            || !CtrRaMemory_Fingerprint(&map,addr,length,&digest)
            || digest != expected) {
            fprintf(out,"case %" PRIu32 ": comparison %" PRIu32 " failed\n",index,i);
            goto done;
        }
        (*reads)++;
    }
    if (CtrRaMemory_Read(&map,0xADE1,&guard,1) || guard != 0xa5
        || CtrRaMemory_PreviewNoticeAllowed(&map,537229)
        || CtrRaMemory_PreviewNoticeAllowed(&map,537231))
        goto done;
    ok = true;
done:
    for (i=0;i<CTR_RA_MAX_REGIONS;i++) free(buffers[i]);
    return ok;
}

int main(int argc, char **argv)
{
#ifdef __3DS__
    (void)argc; (void)argv;
    const char *input = "sdmc:/ra-probe-input.bin";
    const char *output = "sdmc:/ra-probe-result.txt";
#else
    if (argc!=3) return 2;
    const char *input=argv[1], *output=argv[2];
#endif
    FILE *out=fopen(output,"wb"), *in=NULL;
    if(!out) return 2;
    in=fopen(input,"rb");
    uint8_t magic[8];
    uint32_t cases=0, reads=0, done=0;
    bool ok=in && fread(magic,1,8,in)==8 && !memcmp(magic,"RAPROBE1",8)
        && Read32(in,&cases) && cases>0 && cases<=CASE_LIMIT;
    while (ok && done<cases) {
        ok=RunCase(in,out,done,&reads);
        if(ok) done++;
    }
    if(ok && (fgetc(in)!=EOF || ferror(in))) ok=false;
    fprintf(out,"%s cases=%" PRIu32 "/%" PRIu32 " reads=%" PRIu32 " pointer_bits=%u\n",
            ok?"PASS":"FAIL",done,cases,reads,(unsigned)(sizeof(uintptr_t)*8));
    if(in) fclose(in);
    if(fclose(out)) ok=false;
    return ok ? 0 : 1;
}
