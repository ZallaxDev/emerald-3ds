#!/usr/bin/env python3
"""Exercise the real voxel sprite slot decoder and geometry layout on the host."""
from pathlib import Path
import argparse
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src" / "voxel"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    source = (SRC / "voxel_entities.c").read_text()
    # Compile the renderer's actual cell layout, texture writes, edge clamps
    # and setting-change invalidation, independent of libctru or game assets.
    struct = source[source.index("typedef struct\n{\n    bool valid;"):source.index("static VoxelSpriteSlot sSlots")]
    decoder = source[source.index("static uint16_t *AtlasBlock"):source.index("/*\n * Empty rows under the feet")]
    edges = source[source.index("static unsigned SlotX"):source.index("/*\n * How far a card standing")]
    apply = source[source.index("static void ApplySpriteFilter"):source.index("void VoxelEntities_Emit(")]
    harness = r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "voxel_sprite_slots.h"
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#define VOXEL_SPRITE_SLOT_DIM 64u
#define VOXEL_SPRITE_ATLAS_W 512u
#define VOXEL_SPRITE_ATLAS_H 256u
#define VOXEL_SPRITE_COLUMNS 8u
#define VOXEL_SPRITE_SLOTS 32u
#define VOXEL_SPRITE_MAX_BYTES 4096u
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%d: %s\n",__LINE__,#x); exit(1); } } while (0)
static VoxelSpriteFilter sSmooth, sSmoothWanted;
static bool sOwedClear, sDoorStale;
static unsigned sDoorGutter;
static uint32_t sOwed;
static uint16_t VoxelGrade_RGBA5551(uint16_t color) { return color; }
static unsigned CtrVideo_Texel(unsigned x, unsigned y, unsigned width)
{
    unsigned m = 0;
    for (unsigned i = 0; i < 3; ++i)
        m |= ((x >> i) & 1u) << (2*i) | ((y >> i) & 1u) << (2*i+1);
    return ((y/8) * (width/8) + x/8)*64 + m;
}
''' + struct + 'static VoxelSpriteSlot sSlots[VOXEL_SPRITE_SLOTS];\n' + decoder + edges + apply + r'''
static uint16_t atlas[VOXEL_SPRITE_ATLAS_W * VOXEL_SPRITE_ATLAS_H];
static unsigned pattern(unsigned x, unsigned y, bool color256)
{
    return ((x * 7u) ^ (y * 3u)) & (color256 ? 255u : 15u);
}
static void fill(VoxelSpriteSlot *slot, unsigned w, unsigned h, bool color256)
{
    slot->width = w; slot->height = h;
    slot->atlasWidth = VoxelSlots_AtlasWidth(w, 64);
    slot->color256 = color256;
    memset(slot->source, 0, sizeof(slot->source));
    for(unsigned y=0; y<h; ++y)
        for(unsigned x=0; x<w; ++x)
        {
            unsigned tile = (y/8)*(w/8)+x/8, pixel=(y%8)*8+x%8;
            unsigned value=pattern(x,y,color256);
            if(color256) slot->source[tile*64+pixel]=value;
            else slot->source[tile*32+pixel/2] |= value << ((pixel%2)*4);
        }
    for(unsigned i=0; i<256; ++i) slot->palette[i]=(uint16_t)(0x2001+2*i);
}
static uint16_t texel(unsigned x,unsigned y)
{
    return atlas[CtrVideo_Texel(x,y,512)];
}
static void checkSlot(VoxelSpriteSlot *slot, unsigned index)
{
    unsigned scale=SlotTexelScale(slot);
    unsigned x0=SlotX(slot,index), y0=SlotY(slot,index);
    unsigned cellX=(index%8)*64, cellY=(index/8)*64;
    SlotEdges e=SlotEdgesOf(slot,slot->height);
    CHECK(x0>=cellX && y0>=cellY);
    CHECK(x0+slot->atlasWidth*scale<=cellX+64);
    CHECK(y0+slot->height*scale<=cellY+64);
    if (sSmooth) {
        CHECK(x0+e.left>=cellX+0.5f);
        CHECK(y0+e.top>=cellY+0.5f);
        CHECK(x0+slot->atlasWidth*scale-e.right<=cellX+63.5f);
        CHECK(y0+slot->height*scale-e.bottom<=cellY+63.5f);
    }
    for(unsigned y=0; y<(unsigned)slot->height; ++y)
        for(unsigned x=0; x<(unsigned)slot->atlasWidth; ++x)
        {
            unsigned sx=VoxelSlots_SourceColumn(x,slot->atlasWidth,slot->width,slot->flipX);
            unsigned sy=slot->flipY ? slot->height-1u-y : y;
            unsigned c=pattern(sx,sy,slot->color256);
            for(unsigned dy=0;dy<scale;++dy)
                for(unsigned dx=0;dx<scale;++dx)
                {
                    uint16_t v=texel(x0+x*scale+dx,y0+y*scale+dy);
                    CHECK(c ? v==slot->palette[c] : !(v&1u));
                    if(!sSmooth && !c) CHECK(v==0);
                }
        }
    /* The next cells never receive any texels, even at a full-size edge. */
    CHECK(texel(cellX-1,cellY)==0xFFFF && texel(cellX+64,cellY)==0xFFFF);
    CHECK(texel(cellX,cellY-1)==0xFFFF && texel(cellX,cellY+64)==0xFFFF);
}
int main(void)
{
    VoxelSpriteSlot slot = {0};
    const unsigned index=9;
    const unsigned sizes[][2]={{8,8},{16,32},{32,32},{32,64},{64,64},{96,40}};
    CHECK(VoxelSlots_FilterMode(-1)==0 && VoxelSlots_FilterMode(3)==0);
    CHECK(VoxelSlots_FilterMode(0)==0 && VoxelSlots_FilterMode(1)==1 && VoxelSlots_FilterMode(2)==2);
    for(int mode=0;mode<3;++mode)
        for(unsigned i=0;i<sizeof(sizes)/sizeof(sizes[0]);++i)
            for(unsigned flip=0;flip<4;++flip)
                for(unsigned depth=0;depth<2;++depth)
                {
                    if(depth && sizes[i][0]*sizes[i][1]>4096) continue;
                    memset(atlas, 0xFF, sizeof(atlas));
                    memset(&slot,0,sizeof(slot));
                    fill(&slot,sizes[i][0],sizes[i][1],depth);
                    slot.flipX=flip&1; slot.flipY=flip&2; sSmooth=mode;
                    SlotOwed(&slot,index);
                    CHECK(SlotTexelScale(&slot)==(mode==2 && i<3 ? 2 : 1));
                    DecodeSlot(&slot,index,atlas);
                    checkSlot(&slot,index);
                }
    /* Shrinking a previously full doubled cell must clear stale texels.
     * Changing mode keeps saved 0/1 behaviour and the physical image size. */
    memset(atlas,0,sizeof(atlas));
    memset(&slot,0,sizeof(slot));
    sSmooth=VOXEL_SPRITE_FILTER_SHARP;
    fill(&slot,32,32,false); SlotOwed(&slot,index);
    DecodeSlot(&slot,index,atlas);
    CHECK(slot.drawnWidth==64 && slot.drawnHeight==64);
    fill(&slot,8,8,false); SlotOwed(&slot,index);
    DecodeSlot(&slot,index,atlas);
    CHECK(slot.drawnWidth==18 && slot.drawnHeight==18);
    CHECK(texel(64+63,64+63)==0);
    /* Interior of each repeated original texel is unmodified; edges have
     * transparent bled RGB, not stray opaque pixels or adjacent colours. */
    CHECK(!(texel(64,65)&1u));
    CHECK(texel(67,65)==slot.palette[pattern(1,0,false)]);
    for (int mode=0;mode<3;++mode) {
        memset(atlas,0,sizeof(atlas)); sSmooth=mode;
        fill(&slot,16,32,false); SlotOwed(&slot,index);
        DecodeSlot(&slot,index,atlas);
        CHECK(slot.height==32 && slot.width==16);
        SlotEdges cropped=SlotEdgesOf(&slot,24);
        CHECK(cropped.bottom==0);
        if(mode==2) CHECK(SlotEdgesOf(&slot,32).bottom==0.5f);
    }
    /* Switching between two bilinear modes still invalidates all cached
     * texels/UVs and the door, but a redundant request does not. */
    sSmooth=VOXEL_SPRITE_FILTER_SMOOTH; sSmoothWanted=VOXEL_SPRITE_FILTER_SHARP;
    sSlots[0].valid=true; sSlots[0].drawnWidth=16; sSlots[0].texelScale=1;
    sOwed=1; sOwedClear=false; sDoorStale=false; sDoorGutter=1;
    ApplySpriteFilter();
    CHECK(sSmooth==VOXEL_SPRITE_FILTER_SHARP && sOwed==0 && sOwedClear);
    CHECK(!sSlots[0].valid && !sSlots[0].drawnWidth && sDoorStale && !sDoorGutter);
    sOwedClear=false; sSlots[0].valid=true;
    ApplySpriteFilter();
    CHECK(!sOwedClear && sSlots[0].valid);
    puts("voxel sprite filtering: decoder, layout, flips, alpha and cell isolation OK");
    return 0;
}
'''
    with tempfile.TemporaryDirectory() as tmp:
        c = Path(tmp) / "filter.c"
        exe = Path(tmp) / "filter"
        c.write_text(harness)
        flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"] if args.sanitize else []
        subprocess.run([args.cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", *flags,
                        "-I", str(SRC), str(c), str(SRC / "voxel_sprite_slots.c"), "-o", str(exe)],
                       check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
