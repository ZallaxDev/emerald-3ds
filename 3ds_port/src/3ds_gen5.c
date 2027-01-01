/* Optional external battle pictures: four fixed GPU slots, one decoded
 * indexed frame at a time; the game remains the authority over OAM. */
#include "3ds_gen5_pack.h"
#include "3ds_gen5_render.h"
#include "3ds_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint16_t attrs[3], palette[16], national;
    uint32_t identity;
    uint8_t form, oam;
    bool back, shiny, frozen, valid;
} Mark;
typedef struct {
    C3D_Tex tex;
    uint16_t *staging;
    FILE *file;
    CtrGen5Pack pack;
    Mark key;
    unsigned frame, phase, cycle;
    uint16_t delays[CTR_GEN5_MAX_FRAMES];
    uint64_t last;
    bool loaded, active, upload;
    uint8_t oam;
} Slot;
static Slot sSlots[CTR_GEN5_SLOTS];
static Mark sMarks[CTR_GEN5_SLOTS];
static CtrGen5Frame *sDecode;
static bool sReserved, sReserveFailed;

void CtrGen5_ClearMarks(void) { memset(sMarks, 0, sizeof(sMarks)); }

void CtrGen5_Mark(unsigned battler, unsigned oam, unsigned national, unsigned form, uint32_t identity,
                  bool back, bool shiny, bool frozen, const uint16_t attrs[3], const uint16_t palette[16])
{
    if (battler >= CTR_GEN5_SLOTS || oam >= 128 || !national || national > 386 || form > 27) return;
    Mark *m = &sMarks[battler];
    memcpy(m->attrs, attrs, sizeof(m->attrs));
    memcpy(m->palette, palette, sizeof(m->palette));
    m->national = (uint16_t)national;
    m->identity = identity;
    m->form = (uint8_t)form;
    m->oam = (uint8_t)oam;
    m->back = back; m->shiny = shiny; m->frozen = frozen; m->valid = true;
}

static void Close(Slot *s)
{
    if (s->file) fclose(s->file);
    s->file = NULL;
    s->loaded = false;
    s->key.valid = false;
}

void CtrGen5_Shutdown(void)
{
    for (unsigned i = 0; i < CTR_GEN5_SLOTS; ++i)
    {
        Slot *s = &sSlots[i];
        Close(s);
        if (s->tex.data) C3D_TexDelete(&s->tex);
        if (s->staging) linearFree(s->staging);
    }
    free(sDecode);
    sDecode = NULL;
    memset(sSlots, 0, sizeof(sSlots));
    CtrGen5_ClearMarks();
    sReserved = sReserveFailed = false;
}

void CtrGen5_Reserve(void)
{
    if (sReserved || sReserveFailed || CtrSettings_GetInt(CTR_GEN5_KEY, 0) != 1) return;
    sDecode = malloc(sizeof(*sDecode));
    if (!sDecode)
    {
        sReserveFailed = true;
        return;
    }
    for (unsigned i = 0; i < CTR_GEN5_SLOTS; ++i)
    {
        Slot *s = &sSlots[i];
        s->staging = linearAlloc(CTR_GEN5_PIXELS * sizeof(uint16_t));
        if (!s->staging || !C3D_TexInitVRAM(&s->tex, CTR_GEN5_DIM, CTR_GEN5_DIM, GPU_RGBA5551))
        {
            CtrGen5_Shutdown();
            sReserveFailed = true;
            CtrLog_Write(CTR_LOG_VIDEO, "GEN5 sprites: no fixed texture budget; using original sprites");
            return;
        }
        C3D_TexSetFilter(&s->tex, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&s->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    }
    sReserved = true;
}

static bool SameKey(const Mark *a, const Mark *b)
{
    return a->valid && a->identity == b->identity && a->national == b->national && a->form == b->form
        && a->back == b->back && a->shiny == b->shiny;
}

static bool ReadFrame(Slot *s, unsigned index)
{
    if (!CtrGen5Pack_Read(s->file, &s->pack, index, sDecode)) return false;
    CtrGen5Pack_Decode(sDecode, s->staging);
    s->frame = index;
    s->upload = true;
    return true;
}

static void Load(Slot *s, const Mark *m, uint64_t ticks)
{
    char path[80];
    Close(s);
    s->key = *m; /* Remember misses until the battler changes or battle ends. */
    s->last = ticks;
    s->phase = 0;
    snprintf(path, sizeof(path), "gen5/%03u-%s-%s-%u.g5s", (unsigned)m->national,
             m->back ? "back" : "front", m->shiny ? "shiny" : "normal", (unsigned)m->form);
    s->file = CtrFs_OpenData(path, "rb");
    if (s->file && CtrGen5Pack_Open(s->file, &s->pack)
        && CtrGen5Pack_Delays(s->file, &s->pack, s->delays, &s->cycle) && ReadFrame(s, 0))
        s->loaded = true;
    else if (s->file)
    {
        fclose(s->file);
        s->file = NULL;
    }
}

bool CtrGen5_Frame(bool battle, const uint16_t *oam, const uint16_t *palette, uint64_t ticks)
{
    bool changed = false;
    bool enabled = battle && oam && palette && sReserved && CtrSettings_GetInt(CTR_GEN5_KEY, 0) == 1;
    for (unsigned i = 0; i < CTR_GEN5_SLOTS; ++i)
    {
        Slot *s = &sSlots[i];
        const Mark *m = &sMarks[i];
        bool was = s->active;
        uint8_t oldOam = s->oam;
        s->active = false;
        if (!enabled)
        {
            Close(s);
            if (was) changed = true;
            continue;
        }
        /* A stale mark, an invisible sprite, or reused OAM entry cannot be
         * replaced. Keep its file so temporary battle effects don't thrash SD. */
        if (!m->valid || memcmp(m->attrs, oam + m->oam * 4, sizeof(m->attrs))
            || memcmp(m->palette + 1, palette + 256 + ((m->attrs[2] >> 12) * 16) + 1,
                      15 * sizeof(uint16_t)))
        {
            s->last = ticks;
            if (was) changed = true;
            continue;
        }
        if (!SameKey(&s->key, m)) Load(s, m, ticks);
        if (s->loaded)
        {
            uint64_t delta = ticks >= s->last ? ticks - s->last : 0;
            /* At most one frame read/upload per battler per presentation.
             * Freeze animation while asleep/frozen or not reliably visible. */
            if (!m->frozen && delta)
            {
                s->phase = (unsigned)((s->phase + delta % s->cycle) % s->cycle);
                unsigned next = 0, phase = s->phase;
                while (next + 1 < s->pack.frames && phase >= s->delays[next])
                    phase -= s->delays[next++];
                if (next != s->frame && !ReadFrame(s, next))
                {
                    fclose(s->file); s->file = NULL; s->loaded = false;
                }
            }
            if (s->loaded && s->upload)
            {
                if (R_FAILED(GSPGPU_FlushDataCache(s->staging, CTR_GEN5_PIXELS * sizeof(uint16_t))))
                    s->loaded = false;
                else
                {
                    C3D_SyncTextureCopy((u32 *)s->staging, 0, (u32 *)s->tex.data, 0,
                                       CTR_GEN5_PIXELS * sizeof(uint16_t), 8);
                    CtrVideo_TexelsWritten();
                    s->upload = false;
                    changed = true;
                }
            }
            s->active = s->loaded;
            s->oam = m->oam;
        }
        s->last = ticks;
        changed |= was != s->active || (s->active && oldOam != s->oam);
    }
    return changed;
}

void CtrGen5_InvalidateUploads(void)
{
    for (unsigned i = 0; i < CTR_GEN5_SLOTS; ++i)
        if (sSlots[i].loaded) sSlots[i].upload = true;
}

C3D_Tex *CtrGen5_Texture(unsigned oam)
{
    for (unsigned i = 0; i < CTR_GEN5_SLOTS; ++i)
        if (sSlots[i].active && sSlots[i].oam == oam) return &sSlots[i].tex;
    return NULL;
}
