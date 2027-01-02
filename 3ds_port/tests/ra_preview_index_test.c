/* Include the production implementation to exercise its private page index
 * without adding a test-only symbol to the game or modifying rcheevos. */
#include "../src/3ds_ra_preview.c"
#include <assert.h>
#include <stdio.h>

static unsigned long checks, directHits;
static uint8_t memory[CTR_RA_MEMORY_SIZE], relocated[CTR_RA_MEMORY_SIZE];

static void Check(CtrRaPreview *p, uint32_t address, uint32_t size)
{
    uint8_t expected[4]={0xCC,0xCC,0xCC,0xCC};
    uint8_t actual[4]={0xCC,0xCC,0xCC,0xCC};
    uint32_t n=CtrRaMemory_Read(p->map,address,expected,size);
    const uint8_t *direct=FramePointer(p,address,size);
    if(direct){
        assert(n==size && !memcmp(direct,expected,size));
        ++directHits;
    }
    uint32_t got=CachedRead(p,address,actual,size);
    assert(got==n && !memcmp(actual,expected,sizeof(actual)));
    RuleRead rule={p,false};
    uint32_t value=RulePeek(address,size,&rule), wanted=0;
    assert(rule.denied==(n!=size));
    if(n==size){for(unsigned i=0;i<size;++i)wanted|=(uint32_t)expected[i]<<(8*i);}
    assert(value==wanted);
    ++checks;
}

static void Add(CtrRaMemory *map, unsigned address, unsigned size, uint8_t *source)
{
    uint32_t gba=address<CTR_RA_IWRAM_SIZE
        ? CTR_RA_IWRAM_BASE+address
        : CTR_RA_EWRAM_BASE+address-CTR_RA_IWRAM_SIZE;
    assert(CtrRaMemory_Add(map,gba,source+address,size));
}
static void TestMap(CtrRaPreview *p)
{
    ++p->generation;
    BuildPageIndex(p);
    p->cacheActive=true;
    for(uint32_t address=0;address<CTR_RA_MEMORY_SIZE;++address)
        for(uint32_t size=1;size<=4;++size)Check(p,address,size);
    for(uint32_t size=1;size<=4;++size){
        Check(p,CTR_RA_MEMORY_SIZE,size);
        Check(p,UINT32_MAX,size);
    }
    p->cacheActive=false;
    assert(!FramePointer(p,0,1));
}

int main(void)
{
    CtrRaMemory map;
    CtrRaPreview *p=calloc(1,sizeof(*p));assert(p);
    p->map=&map;
    for(unsigned i=0;i<sizeof(memory);++i){
        memory[i]=(uint8_t)((i*37u)^(i>>7));
        relocated[i]=(uint8_t)~memory[i];
    }
    /* Large fully covered pages, crossing an indexed page inside a region,
     * disjoint/adjacent spans in the same page, a gap and a RAM-bank end. */
    CtrRaMemory_Init(&map);
    Add(&map,0x0013,0x430,memory);
    Add(&map,0x0600,0x60,memory);Add(&map,0x0660,0x10,relocated);
    Add(&map,0x0680,0x80,memory);
    Add(&map,0x7F00,0x100,memory);Add(&map,0x8000,0x100,relocated);
    Add(&map,0x9000,0x10000,memory);
    Add(&map,CTR_RA_MEMORY_SIZE-5,5,relocated);
    TestMap(p);
    /* Map is rebuilt at the same guest addresses with different pointers.
     * Neither a previous index nor cached bytes may survive the next frame. */
    CtrRaMemory_Init(&map);
    Add(&map,0x0013,0x430,relocated);
    Add(&map,0x0600,0x100,relocated);
    Add(&map,0x9000,0x10000,relocated);
    TestMap(p);
    /* Even dense fragmentation in one page cannot expose a hole. */
    CtrRaMemory_Init(&map);
    for(unsigned i=0;i<CTR_RA_MAX_REGIONS;++i)
        Add(&map,0x400+2*i,1,(i&1)?relocated:memory);
    TestMap(p);
    assert(directHits>100000 && checks==3ul*(CTR_RA_MEMORY_SIZE*4ul+8ul));
    printf("Page-index equivalence: %lu reads, %lu direct hits\n",checks,directHits);
    free(p);
}
