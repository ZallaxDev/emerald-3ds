#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "3ds_gen5_pack.h"
#include "3ds_gen5_render.h"

unsigned allocations, uploads, opens;
int setting;
static uint16_t oam[128*4], palette[512];
static void Mark(unsigned b, unsigned entry, unsigned species, bool freeze)
{
    CtrGen5_Mark(b, entry, species, 0, b + 1, false, false, freeze,
                 oam + entry*4, palette+256);
}

int main(void)
{
    CtrGen5Pack pack;
    static CtrGen5Frame frame;
    static uint16_t pixels[CTR_GEN5_PIXELS], delays[CTR_GEN5_MAX_FRAMES];
    unsigned cycle;
    FILE *f = fopen("gen5/001-front-normal-0.g5s", "rb");
    assert(f && CtrGen5Pack_Open(f, &pack) && pack.frames == 2);
    assert(CtrGen5Pack_Delays(f, &pack, delays, &cycle));
    assert(delays[0] == 6 && delays[1] == 12 && cycle == 18);
    assert(CtrGen5Pack_Read(f, &pack, 0, &frame));
    CtrGen5Pack_Decode(&frame, pixels);
    assert(pixels[0] == 0xf801); /* red fixture, packed in Morton order */
    assert(CtrGen5Pack_Read(f, &pack, 1, &frame));
    CtrGen5Pack_Decode(&frame, pixels);
    assert(pixels[0] == 0x07c1); /* green fixture */
    assert(!CtrGen5Pack_Read(f, &pack, 2, &frame));
    fclose(f);
    f = fopen("bad-truncated.g5s", "rb");
    assert(f && !CtrGen5Pack_Open(f, &pack)); fclose(f);
    f = fopen("bad-delay.g5s", "rb");
    assert(f && CtrGen5Pack_Open(f, &pack));
    assert(!CtrGen5Pack_Delays(f, &pack, delays, &cycle)); fclose(f);
    f = fopen("bad-palette.g5s", "rb");
    assert(f && CtrGen5Pack_Open(f, &pack));
    assert(!CtrGen5Pack_Read(f, &pack, 0, &frame)); fclose(f);

    f = fopen("bad-crc.g5s", "rb");
    assert(f && CtrGen5Pack_Open(f, &pack));
    assert(!CtrGen5Pack_Read(f, &pack, 0, &frame)); fclose(f);

    CtrGen5_Reserve();
    assert(allocations == 0);
    Mark(0, 5, 1, false);
    assert(!CtrGen5_Frame(true, oam, palette, 0) && opens == 0);
    setting = 1;
    CtrGen5_Reserve();
    assert(allocations == 4);
    CtrGen5_Reserve();
    assert(allocations == 4);
    assert(CtrGen5_Frame(true, oam, palette, 0));
    C3D_Tex *tex = CtrGen5_Texture(5);
    assert(tex && ((uint16_t*)tex->data)[0] == 0xf801 && uploads == 1);
    assert(!CtrGen5_Texture(6));
    assert(!CtrGen5_Frame(true, oam, palette, 5));
    assert(CtrGen5_Frame(true, oam, palette, 6));
    assert(((uint16_t*)tex->data)[0] == 0x07c1 && uploads == 2);
    /* Sleep and Freeze pause frame phase, rather than advancing in the
     * unshown time. Changed native palette/attributes fall back immediately. */
    Mark(0, 5, 1, true);
    assert(!CtrGen5_Frame(true, oam, palette, 100));
    assert(((uint16_t*)tex->data)[0] == 0x07c1);
    Mark(0, 5, 1, false);
    assert(CtrGen5_Frame(true, oam, palette, 112));
    assert(((uint16_t*)tex->data)[0] == 0xf801);
    oam[5*4+1] = 123;
    assert(CtrGen5_Frame(true, oam, palette, 113));
    assert(!CtrGen5_Texture(5));
    Mark(0, 5, 1, false);
    assert(CtrGen5_Frame(true, oam, palette, 114));
    palette[257] = 42;
    assert(CtrGen5_Frame(true, oam, palette, 115));
    assert(!CtrGen5_Texture(5));
    palette[257] = 0;
    Mark(0, 5, 1, false);
    /* Four battlers can render simultaneously from independent fixed slots. */
    Mark(1, 6, 1, false); Mark(2, 7, 1, false); Mark(3, 8, 1, false);
    assert(CtrGen5_Frame(true, oam, palette, 116));
    for (unsigned i=5; i<=8; ++i) assert(CtrGen5_Texture(i));
    assert(allocations == 4);
    /* Missing shiny/species files are attempted once, never hide native art. */
    Mark(1, 6, 2, false);
    assert(CtrGen5_Frame(true, oam, palette, 117));
    assert(!CtrGen5_Texture(6));
    unsigned attempts = opens;
    CtrGen5_Frame(true, oam, palette, 118);
    assert(opens == attempts);
    CtrGen5_ClearMarks();
    CtrGen5_Frame(true, oam, palette, 119);
    for (unsigned i=5; i<=8; ++i) assert(!CtrGen5_Texture(i));
    setting = 0;
    CtrGen5_Frame(false, oam, palette, 120);
    CtrGen5_Shutdown();
    puts("Gen5 pack and four-slot rendering lifecycle passed");
}
