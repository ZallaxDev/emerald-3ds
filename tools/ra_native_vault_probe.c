/* ROM-free, fake-credential vault smoke test for native emulator CI.
 * The worker, RNG and SD helper are the same ones used by the combined
 * developer hardware test, without the longer performance workloads. */
#include <3ds.h>
#include <stdio.h>
#include "ra_hardware_vault.h"

int main(void)
{
    gfxInitDefault();
    consoleInit(GFX_TOP,NULL);
    const char *temp="sdmc:/ra-native-vault-probe.tmp";
    const char *final="sdmc:/ra-native-vault-probe.txt";
    FILE *report=fopen(temp,"wb");
    if(!report){gfxExit();return 1;}
    fprintf(report,"RA native synthetic vault probe v1\n");
    fflush(report);
    bool ok=RaHardwareVault_Run(report);
    bool written=fprintf(report,"END %s\n",ok?"PASS":"FAIL")>0 && fflush(report)==0 && !ferror(report);
    if(fclose(report)!=0)written=false;
    if(written)written=rename(temp,final)==0;
    if(!written)remove(temp);
    printf("Native vault probe: %s\n",ok&&written?"PASS":"FAIL");
    while(aptMainLoop()){
        hidScanInput();
        if(hidKeysDown()&KEY_START)break;
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    gfxExit();
    return ok&&written?0:1;
}
