/* What src/fieldmap.c and src/3ds_daynight.c link against and the baker
 * never reaches: one called is a mistake, and says so. (No header: only the
 * names matter.) */
#include <stdio.h>
#include <stdlib.h>

int g_PortLogActive;
const int gDirectionToVectors[64];
void Port_Log_Printf(void) {}
void Port_ProfileMark(void) {}
/* No battle is fought here. */
void VoxelBattle_MarkRoom(void) {}

#define NEVER(name) void name(void) { fprintf(stderr, "voxel_bake: " #name " called\n"); abort(); }
NEVER(ClearMirageTowerPulseBlendEffect)
NEVER(CpuFastSet)
NEVER(CpuSet)
NEVER(CtrGame_IsOutdoor)
NEVER(CtrGame_LocalTimeSeconds)
NEVER(CtrGame_SetLocalTimeToConsole)
NEVER(CtrPlatform_Milliseconds)
NEVER(CtrPlatform_WallSeconds)
NEVER(CtrSettings_GetInt)
NEVER(CtrSettings_SetInt)
NEVER(DecompressAndCopyTileDataToVram)
NEVER(DecompressAndLoadBgGfxUsingHeap)
NEVER(FixLongGrassMetatilesWindowBottom)
NEVER(FixLongGrassMetatilesWindowTop)
NEVER(FreeTempTileDataBuffersIfPossible)
NEVER(GenerateBattlePyramidFloorLayout)
NEVER(GenerateTrainerHillFloorLayout)
NEVER(InitSecretBaseAppearance)
NEVER(IsLargeBreakableDecoration)
NEVER(LoadBgTiles)
NEVER(LoadCompressedPalette)
NEVER(LoadMapFromCameraTransition)
NEVER(LoadPalette)
NEVER(Port_LoadAssetRangeToBuffer)
NEVER(RunOnLoadMapScript)
NEVER(SetOccupiedSecretBaseEntranceMetatiles)
NEVER(UpdateTVScreensOnMap)
