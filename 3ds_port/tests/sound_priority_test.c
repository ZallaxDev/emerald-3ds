/* Which of two notes of the same priority gets the sound channel: the game's
 * own note event (src/music_player.c), with the players' tracks laid out in
 * memory in the ROM's order and in the reverse one, as a compiler may. The
 * answer must be the GBA's both times: the music's tracks before the effect
 * players 1, 2 and 3, and those before the cries; the earlier track has it. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gba/types.h"
#include "gba/m4a_internal.h"

/* The game's table is constant; this one is laid out again by each case. */
enum { BGM, SE1, SE2, SE3, PLAYERS };
static struct MusicPlayer sTable[PLAYERS];
#define gMPlayTable sTable
#include "music_player.c"

static const u8 sCounts[PLAYERS] = {10, 3, 9, 1};

unsigned char REG_BASE[0x400];
struct SoundInfo *SOUND_INFO_PTR;
static struct MusicPlayerTrack sTracks[10 + 3 + 9 + 1];
struct MusicPlayerTrack gPokemonCryTracks[MAX_POKEMON_CRIES * 2];
static struct SoundMixerState sMixer;
static struct MixerSource sCgb[4];

/* The two names of a track are one struct. */
_Static_assert(sizeof(struct MusicPlayerTrack) == sizeof(struct MP2KTrack), "track size");

/* What the rest of the engine gives music_player.c; not under test. */
void *const gMPlayJumpTableTemplate[36];
const u8 gScaleTable[180], gClockTable[49];
const u32 gFreqTable[12];
void CpuSet(const void *src, void *dest, u32 control) { (void)src; (void)dest; (void)control; }
void ClearChain(void *chan) { MP2KClearChain(chan); }
void ClearModM(struct MusicPlayerTrack *track) { (void)track; }
void FadeOutBody(struct MusicPlayerInfo *player) { (void)player; }
void TrkVolPitSet(struct MusicPlayerInfo *player, struct MusicPlayerTrack *track) { (void)player; (void)track; }
void Platform_QueueAudio(s32 *data, s32 size) { (void)data; (void)size; }
s32 *cgb_get_buffer(void) { return NULL; }
void Port_SetAudioDebugEx(u16 tag, u16 a, u16 b, u16 c, u16 d) { (void)tag; (void)a; (void)b; (void)c; (void)d; }
/* Declared static in music_player.c, and m4a.c's in the game. */
static u32 MidiKeyToFreq(struct WaveData2 *wav, u8 key, u8 pitch) { (void)wav; (void)key; (void)pitch; return 0; }
static u32 CgbFreq(u8 chan, u8 key, u8 fine) { (void)chan; (void)key; (void)fine; return 0; }

static int sFailures;
static void Check(bool ok, const char *what, bool reversed)
{
    if (ok) return;
    ++sFailures;
    printf("FAIL: %s (tracks %s in memory)\n", what, reversed ? "reversed" : "in the ROM's order");
}

static void Layout(bool reversed)
{
    unsigned at = 0;

    for (unsigned i = 0; i < PLAYERS; ++i)
    {
        unsigned player = reversed ? PLAYERS - 1 - i : i;

        sTable[player].track = sTracks + at;
        sTable[player].numTracks = sCounts[player];
        at += sCounts[player];
    }
}

static struct MP2KTrack *Track(unsigned player, unsigned i)
{
    return (struct MP2KTrack *)(player == PLAYERS ? gPokemonCryTracks : sTable[player].track) + i;
}

static void Reset(void)
{
    memset(sTracks, 0, sizeof(sTracks));
    memset(gPokemonCryTracks, 0, sizeof(gPokemonCryTracks));
    memset(&sMixer, 0, sizeof(sMixer));
    memset(sCgb, 0, sizeof(sCgb));
    sMixer.cgbChans = sCgb;
    sMixer.cgbCalcFreqFunc = (void *)CgbFreq;
    sMixer.numChans = 2;
    SOUND_INFO_PTR = (struct SoundInfo *)&sMixer;
}

/* One held note (TIE), of a square wave (cgb 1) or of a sample (cgb 0). */
static void Note(struct MP2KTrack *track, u8 cgb, u8 priority)
{
    static u8 sNote[] = {53, 112, 0x80};
    struct MP2KPlayerState player;

    memset(&player, 0, sizeof(player));
    player.priority = priority;
    track->status = MPT_FLG_EXIST;
    track->instrument.type = cgb;
    track->cmdPtr = sNote;
    MP2K_event_nxx(0, &player, track);
}

static void Cases(bool reversed)
{
    struct MP2KTrack *exp, *select;

    Layout(reversed);
    exp = Track(SE1, 0);
    select = Track(SE2, 0);

    /* The EXP bar's sound (player 1) after a button's (player 2). */
    Reset();
    Note(select, 1, 5);
    Note(exp, 1, 5);
    Check(sCgb[0].track == exp, "SE_EXP takes the channel from SE_SELECT", reversed);
    Note(select, 1, 5);
    Check(sCgb[0].track == exp, "a button leaves SE_EXP its channel", reversed);

    /* Every pair of players, the cries last. */
    for (unsigned a = 0; a <= PLAYERS; ++a)
        for (unsigned b = a + 1; b <= PLAYERS; ++b)
        {
            Reset();
            Note(Track(b, 0), 1, 5);
            Note(Track(a, 0), 1, 5);
            Check(sCgb[0].track == Track(a, 0), "the earlier player takes the channel", reversed);
            Note(Track(b, 0), 1, 5);
            Check(sCgb[0].track == Track(a, 0), "the later player leaves it", reversed);
            Note(Track(b, 0), 1, 6);
            Check(sCgb[0].track == Track(b, 0), "a higher priority takes it all the same", reversed);

            /* Sample channels, all busy: the latest track's is the one given up. */
            Reset();
            Note(Track(a, 0), 0, 5);
            Note(Track(b, 0), 0, 5);
            Note(Track(a, 0), 0, 5);
            Check(sMixer.chans[0].track == Track(a, 0) && sMixer.chans[1].track == Track(a, 0),
                  "a new note takes the later player's sample channel", reversed);
        }

    /* Within a player, the tracks' own order. */
    Reset();
    Note(Track(SE2, 1), 1, 5);
    Note(Track(SE2, 0), 1, 5);
    Check(sCgb[0].track == Track(SE2, 0), "the earlier track of a player takes the channel", reversed);
    Note(Track(SE2, 1), 1, 5);
    Check(sCgb[0].track == Track(SE2, 0), "the later track of a player leaves it", reversed);
}

int main(void)
{
    Cases(false);
    Cases(true);
    if (sFailures)
        return 1;
    puts("sound channel priority: ok");
    return 0;
}
