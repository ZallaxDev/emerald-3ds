# The whole game tree for ARM11, with resources outside the executable.
#
# Graphics and map payloads leave the executable through link-time stubs and
# are resolved at runtime (3ds_assets.c, 3ds_map_loader.c); script bytecode and
# MP2K song data, whose pointers sit at unaligned offsets, are bundled into
# reserved regions and relocated at load (scripts/ctr_bundle.py). Map headers,
# the asset index and the sound bank stay resident.
#
# Game translation units are built in ARM state, like the native backend: GCC
# has no Thumb-1 hard-float VFP ABI on ARMv6K, and libctru is hard-float.

PREPROC := $(abspath $(ROOT)/tools/preproc/preproc$(EXESUFFIX))
MAPJSON := $(abspath $(ROOT)/tools/mapjson/mapjson$(EXESUFFIX))
WAV2AGB := $(abspath $(ROOT)/tools/wav2agb/wav2agb$(EXESUFFIX))
SCANINC := $(abspath $(ROOT)/tools/scaninc/scaninc$(EXESUFFIX))
GAME_ARCH := $(ARCH)
ASM_PSEUDO_OP_CONV := sed -e 's/\.4byte/\.int/g;s/\.2byte/\.short/g'
AS := $(DEVKITARM)/bin/arm-none-eabi-as
CPPTOOL := $(DEVKITARM)/bin/arm-none-eabi-cpp
ASFLAGS := -mcpu=mpcore --defsym MODERN=1 --defsym PORTABLE=1 --defsym UBFIX=1 -I$(ROOT)

# Game translation units see the port bridge (compat/port_platform.h): the
# hooks in the shared tree that route resources, scripts and saves to the
# ARM11 backend are compiled in with PORT_BRIDGE.
BRIDGE_FLAGS := -DPORT_BRIDGE

# The compile runs from the repository root (preproc resolves charmap and
# include paths there), so every search path is absolute.
FULL_INCLUDES := -iquote $(abspath compat) -iquote $(abspath include) -iquote $(abspath $(ROOT)/include)
FULL_INCLUDES += -iquote $(abspath $(ROOT)/include/constants) -iquote $(abspath $(ROOT))
FULLFLAGS := $(filter-out -iquote include -iquote ../include -iquote ../include/constants -iquote ..,$(GAMEFLAGS)) $(FULL_INCLUDES) $(BRIDGE_FLAGS)
FULLCFLAGS := $(GAME_ARCH) $(filter-out $(ARCH),$(GAMECFLAGS))

ROOT_C_SRCS := $(wildcard $(ROOT)/src/*.c $(ROOT)/src/*/*.c $(ROOT)/src/*/*/*.c)
# GBA-only link/multiboot programs; 3ds_compat.c provides their entry points.
# The Mystery Gift and Mystery Event menus are the game's own: they run over the
# emulated link like the rest of the link code.
ROOT_C_SRCS := $(filter-out $(ROOT)/src/berry_fix_program.c $(ROOT)/src/ereader_screen.c,$(ROOT_C_SRCS))

ROOT_DATA_SRCS := $(wildcard $(ROOT)/data/*.s)
ROOT_DATA_SRCS := $(filter-out $(ROOT)/data/multiboot_berry_glitch_fix.s $(ROOT)/data/multiboot_ereader.s \
	$(ROOT)/data/multiboot_pokemon_colosseum.s $(ROOT)/data/mystery_gift.s,$(ROOT_DATA_SRCS))
# maps.s is regenerated with externalised layout payloads.
ROOT_DATA_SRCS := $(filter-out $(ROOT)/data/maps.s,$(ROOT_DATA_SRCS))
# Script sections are assembled but not linked: their pointers are unaligned,
# so they move to RomFS and land in a reserved region (gen_script_bundle.py).
SCRIPT_DATA_SRCS := battle_ai_scripts battle_anim_scripts battle_scripts_1 battle_scripts_2 	contest_ai_scripts event_scripts field_effect_scripts
SCRIPT_DATA_OBJS := $(patsubst %,build/root/data/%.o,$(SCRIPT_DATA_SRCS))
ROOT_DATA_SRCS := $(filter-out $(patsubst %,$(ROOT)/data/%.s,$(SCRIPT_DATA_SRCS)),$(ROOT_DATA_SRCS))

# Voice groups, the song table and the samples come from data/sound_data.s; the
# song headers themselves are one object per tune, referenced from that table.
ROOT_MID_SRCS := $(patsubst %.mid,%.s,$(wildcard $(ROOT)/sound/songs/midi/*.mid))
ROOT_SONG_SRCS := $(wildcard $(ROOT)/sound/songs/*.s) $(ROOT_MID_SRCS)
ROOT_SONG_OBJS := $(patsubst $(ROOT)/%.s,build/root/%.o,$(ROOT_SONG_SRCS))
ROOT_SOUND_WAV_SRCS := $(wildcard $(ROOT)/sound/direct_sound_samples/*.wav $(ROOT)/sound/direct_sound_samples/*/*.wav)
ROOT_SOUND_BIN_SRCS := $(patsubst %.wav,%.bin,$(ROOT_SOUND_WAV_SRCS))
# Optional: a directory of replacement sample .bin files (same names as
# sound/direct_sound_samples/*.bin). Each file found there is assembled in place
# of the original sample. Empty by default: the build uses the original samples.
SAMPLE_OVERLAY_DIR ?=
SAMPLE_OVERLAY := $(if $(SAMPLE_OVERLAY_DIR),$(wildcard $(abspath $(SAMPLE_OVERLAY_DIR))/*.bin))

FULL_C_OBJS := $(patsubst $(ROOT)/%.c,build/root/%.o,$(ROOT_C_SRCS))
FULL_DATA_OBJS := $(patsubst $(ROOT)/%.s,build/root/%.o,$(ROOT_DATA_SRCS)) build/root/data/maps.o
FULL_DATA_OBJS += build/root/3ds_script_blob.o build/root/3ds_script_keep.o
# The song objects are assembled but not linked, for the same reason the script
# sections are not: a PATT command puts a 32-bit pointer at whatever offset the
# preceding bytes leave it on, and 3dsxtool rejects unaligned relocations.
FULL_DATA_OBJS += build/root/3ds_song_blob.o
BACKEND_SRCS := src/3ds_assets.c src/3ds_map_loader.c src/3ds_compat.c
BACKEND_SRCS += src/3ds_game_full.c src/3ds_game_bridge.c src/3ds_script_loader.c
# RetroAchievements memory feasibility work, no accounts/network in this build.
# A developer must explicitly provide the header produced from a verified
# matching English original ELF/ROM. Never use a synthetic test map on hardware.
BACKEND_SRCS += src/3ds_ra_memory.c src/3ds_ra_game.c
ifneq ($(strip $(CTR_RA_DIAGNOSTIC_MAP)),)
build/bridge/3ds_ra_game.o: FULLCFLAGS += -DCTR_RA_MAP_HEADER='"$(abspath $(CTR_RA_DIAGNOSTIC_MAP))"'
build/bridge/3ds_ra_game.o: $(abspath $(CTR_RA_DIAGNOSTIC_MAP))
endif
# Check the optional mapped code against the real ARM game declarations
# without linking it or adding an unverified map to the release artifact.
.PHONY: verify-ra-layout
verify-ra-layout:
	@test -n "$(CTR_RA_MAP)" && test -f "$(CTR_RA_MAP)"
	"$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -DCTR_RA_DIAGNOSTIC=1 -DCTR_RA_COMPILE_ONLY=1 -DCTR_RA_MAP_HEADER='"$(abspath $(CTR_RA_MAP))"' \
	  -fsyntax-only src/3ds_ra_game.c
# Check the developer-only client against the pinned SDK and real game UI.
# Synthetic metadata and CA are compile-only; no executable is produced.
.PHONY: verify-ra-preview
verify-ra-preview:
	@test -f "$(CTR_RA_TEST_RC)/include/rc_client.h"
	@mkdir -p build
	@printf '%s\n' 'static const uint8_t sRaRootDer[] = {0};' > build/ra-test-root.h
	"$(CC)" $(CPPFLAGS) $(CFLAGS) -DCTR_RA_PROFILE=1 -I"$(CTR_RA_TEST_RC)/include" -DCTR_RA_ROOT_HEADER='"$(abspath build/ra-test-root.h)"' \
	  -fsyntax-only src/3ds_ra_async.c src/3ds_ra_preview.c src/3ds_ra_session.c src/3ds_ra_device.c src/3ds_ra_offline.c
	"$(CC)" $(CPPFLAGS) $(CFLAGS) -DCTR_RA_PREVIEW=1 -I"$(CTR_RA_TEST_RC)/include" -I"$(DEVKITPRO)/portlibs/3ds/include" \
	  -fsyntax-only src/3ds_ra_http.c src/3ds_platform.c
	"$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -DCTR_RA_PREVIEW=1 -DCTR_APP_VERSION='"$(APP_VERSION)"' \
	  -fsyntax-only src/3ds_bottom_ui.c src/3ds_extras.c src/3ds_game_full.c
	"$(CC)" $(ARCH) -std=gnu99 -DRC_NO_THREADS -D__3DS__ -I"$(CTR_RA_TEST_RC)/include" -I"$(CTR_RA_TEST_RC)/src/rcheevos" \
	  -fsyntax-only "$(CTR_RA_TEST_RC)"/src/rc_client.c "$(CTR_RA_TEST_RC)"/src/rc_compat.c "$(CTR_RA_TEST_RC)"/src/rc_util.c \
	  "$(CTR_RA_TEST_RC)"/src/rc_version.c "$(CTR_RA_TEST_RC)"/src/rhash/md5.c $(filter-out $(CTR_RA_TEST_RC)/src/rcheevos/rc_validate.c,$(wildcard $(CTR_RA_TEST_RC)/src/rcheevos/*.c)) "$(CTR_RA_TEST_RC)"/src/rapi/*.c
	@test -f "$(CTR_RA_TEST_MONO)/src/monocypher.h"
	"$(CC)" $(CPPFLAGS) $(CFLAGS) -DCTR_RA_VAULT=1 -I"$(CTR_RA_TEST_MONO)/src" -I"$(CTR_RA_TEST_RC)/include" \
	  -DCTR_RA_ROOT_HEADER='"$(abspath build/ra-test-root.h)"' -fsyntax-only src/3ds_ra_vault.c src/3ds_ra_device.c
	"$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -DCTR_RA_PREVIEW=1 -DCTR_RA_VAULT=1 -DCTR_APP_VERSION='"$(APP_VERSION)"' \
	  -fsyntax-only src/3ds_bottom_ui.c src/3ds_extras.c
	"$(CC)" $(ARCH) -std=gnu99 -fsyntax-only "$(CTR_RA_TEST_MONO)/src/monocypher.c"
	"$(CC)" $(CPPFLAGS) $(CFLAGS) -I"$(CTR_RA_TEST_RC)/include" -DRA_BENCH_ENTRY=RaBenchOptimized \
	  -fsyntax-only "$(ROOT)/tools/ra_hardware_benchmark.c" "$(ROOT)/tools/ra_hardware_benchmark_variant.c"
	"$(CC)" -I"$(ROOT)/tools/ra_hardware_vault_stub" $(CPPFLAGS) $(CFLAGS) -DRA_BENCH_VAULT=1 \
	  -I"$(CTR_RA_TEST_MONO)/src" -I"$(ROOT)/tools" -fsyntax-only \
	  "$(ROOT)/tools/ra_hardware_benchmark.c" "$(ROOT)/tools/ra_hardware_vault.c" src/3ds_save_io.c
	"$(CC)" $(CPPFLAGS) $(CFLAGS) -I"$(CTR_RA_TEST_RC)/include" -I"$(ROOT)/3ds_port/tests" \
	  -fsyntax-only "$(ROOT)/tools/ra_native_session_probe.c"
	"$(CC)" $(CPPFLAGS) $(CFLAGS) -DCTR_RA_PREVIEW=1 -fsyntax-only src/3ds_ra_compat.c src/3ds_settings.c
	@rm -f build/ra-test-root.h
# The Fly sky scene's supply from the game (include/3ds_fly_sky.h).
BACKEND_SRCS += src/3ds_fly_sky.c
BACKEND_SRCS += src/3ds_bottom_ui.c
# The Pokédex on the top screen: which Pokémon, its picture and terrain.
BACKEND_SRCS += src/3ds_dex_top_game.c
# The battle's info boxes at the screen's resolution (3ds_battle_hud.h).
BACKEND_SRCS += src/3ds_battle_hud.c
build/bridge/3ds_bottom_ui.o: FULLCFLAGS += -DCTR_APP_VERSION='"$(APP_VERSION)"'
# The follower's messages in the Portuguese build (include/3ds_follower_text.h).
BACKEND_SRCS += src/3ds_follower_ptbr.c
# The ENHANCEMENTS and CHEATS pages of OPTIONS (include/3ds_extras.h).
BACKEND_SRCS += src/3ds_extras.c
# Original author's #68 battler identification, compile-only during
# compatibility port. Not called by the game's frame yet.
ifeq ($(STEREO_BATTLE),1)
BACKEND_SRCS += src/3ds_stereo_mon_game.c
endif
# The optional Nuzlocke tracker's game side: save hooks and its OPTIONS cells
# (include/3ds_nuzlocke.h, include/3ds_nuzlocke_ui.h).
BACKEND_SRCS += src/3ds_nuzlocke_game.c
# Local wireless play: the emulated Wireless Adapter the game's link code
# talks to (its radio is src/3ds_local.c).
BACKEND_SRCS += src/3ds_rfu_adapter.c
BACKEND_SRCS += src/3ds_encounter_tables.c
# The seeded species randomizer, off by default (include/3ds_randomizer.h).
BACKEND_SRCS += src/3ds_randomizer.c src/3ds_randomizer_core.c
# The frame profiler times the engine's own routines through linker wrappers.
BACKEND_SRCS += src/3ds_prof_wrap.c
PROF_WRAPPED := RunTasks AnimateSprites BuildOamBuffer ProcessDma3Requests \
	LZ77UnCompWram LZ77UnCompVram RLUnCompWram RLUnCompVram CpuSet CpuFastSet DmaSet UpdatePaletteFade
# The sound engine runs on a worker core; its entry points take the worker's
# lock (src/3ds_sound.c).
BACKEND_SRCS += src/3ds_sound.c
SOUND_WRAPPED := m4aSoundVSync m4aSoundMain m4aSoundInit m4aSoundMode m4aSoundVSyncOn m4aSoundVSyncOff \
	m4aSongNumStart m4aSongNumStartOrChange m4aSongNumStartOrContinue m4aSongNumStop m4aSongNumContinue \
	m4aMPlayAllStop m4aMPlayAllContinue m4aMPlayStop m4aMPlayContinue m4aMPlayFadeOut \
	m4aMPlayFadeOutTemporarily m4aMPlayFadeIn m4aMPlayImmInit m4aMPlayTempoControl \
	m4aMPlayVolumeControl m4aMPlayPitchControl m4aMPlayPanpotControl m4aMPlayModDepthSet \
	m4aMPlayLFOSpeedSet MPlayStart MPlayContinue MPlayFadeOut SetPokemonCryVolume \
	SetPokemonCryPanpot SetPokemonCryPitch SetPokemonCryLength SetPokemonCryRelease \
	SetPokemonCryProgress SetPokemonCryChorus SetPokemonCryStereo SetPokemonCryPriority \
	SetPokemonCryTone IsPokemonCryPlaying ClearPokemonCrySongs
# The field map's changes, announced to the voxel world (src/3ds_map_events.c).
BACKEND_SRCS += src/3ds_map_events.c
# Who is talking, on a tag over the field's message box (src/3ds_npc_names.c).
BACKEND_SRCS += src/3ds_npc_names.c
# Who found an item with Pickup, on the same tag (src/3ds_pickup_notice.c).
BACKEND_SRCS += src/3ds_pickup_notice.c
TALK_WRAPPED := ShowFieldMessage ShowFieldMessageFromBuffer ShowFieldAutoScrollMessage AddTextPrinterForMessage \
	HideFieldMessageBox
# The Pokémon's idle animations and taunts at an untouched action menu, and
# the slow faint (BATTLE_TAUNT=0 in the Makefile leaves them empty functions).
BACKEND_SRCS += src/3ds_battle_taunt.c
# Sprites' identities, numbered by sprite.c and completed here.
BACKEND_SRCS += src/3ds_sprite_ids.c
# The scene cycling test of phase F2 (empty unless built with CTR_CYCLE_TEST).
BACKEND_SRCS += src/3ds_cycle_test.c
# Its flags, e.g. TEST_FLAGS=-DCTR_BATTLE_TEST=SPECIES_SHUCKLE (touch the source to rebuild it).
build/bridge/3ds_cycle_test.o: FULLCFLAGS += $(TEST_FLAGS)
MAP_WRAPPED := MapGridSetMetatileIdAt MapGridSetMetatileEntryAt MapGridSetMetatileImpassabilityAt \
	InitMap InitMapFromSavedGame SetCurrentMapLayout GenerateBattlePyramidFloorLayout \
	GenerateTrainerHillFloorLayout CameraMove
# A menu the bottom screen shows, kept off the top one (include/3ds_menu_view.inc).
MENU_WRAPPED := DoScheduledBgTilemapCopiesToVram
LDFLAGS += $(foreach f,$(PROF_WRAPPED) $(SOUND_WRAPPED) $(MAP_WRAPPED) $(TALK_WRAPPED) $(MENU_WRAPPED),-Wl,--wrap=$(f))
BACKEND_OBJS := $(patsubst src/%.c,build/bridge/%.o,$(BACKEND_SRCS))

# The voxel overworld is split along the same SDK boundary as the rest of the
# port: the map, camera, atlas and geometry modules are game translation units
# (they read gMapHeader and resolve RomFS payloads, and never see libctru),
# while ctr_voxel.c is native and owns the Citro3D objects.
VOXEL_GAME_SRCS := src/voxel/voxel_world.c src/voxel/voxel_camera.c \
	src/voxel/voxel_atlas.c src/voxel/voxel_mesh_builder.c src/voxel/voxel_entities.c \
	src/voxel/voxel_regions.c src/voxel/voxel_tree.c src/voxel/voxel_sign.c \
	src/voxel/voxel_building.c src/voxel/voxel_relief.c src/voxel/voxel_baked.c \
	src/voxel/voxel_arena.c src/voxel/voxel_grade.c src/voxel/voxel_battle.c \
	src/voxel/voxel_sprite_slots.c src/voxel/voxel_swoop.c src/voxel/voxel_fly.c
ifeq ($(VOXEL_LIGHTING),1)
VOXEL_GAME_SRCS += src/voxel/voxel_lighting.c
endif
VOXEL_GAME_OBJS := $(patsubst src/voxel/%.c,build/voxel/%.o,$(VOXEL_GAME_SRCS))
BACKEND_OBJS += $(VOXEL_GAME_OBJS) build/ctr_voxel.o
ROMFS_SHADER_OUTS := romfs/shaders/voxel.shbin romfs/voxel/regions.bin
ROMFS_SHADER_OUTS += romfs/voxel/trees.rgba5551
ROMFS_SHADER_OUTS += romfs/voxel/signposts.bin
ROMFS_SHADER_OUTS += romfs/voxel/buildings.bin
ROMFS_SHADER_OUTS += romfs/voxel/windowlights.bin
ROMFS_SHADER_OUTS += romfs/voxel/relief.bin
# The outdoor maps' chunks built ahead of time (scripts/gen_voxel_baked.py): the
# console reads them instead of building them. VOXEL_BAKE=0 leaves the file
# out - half a minute less after a change to the relief or the models - and
# the console builds every chunk itself.
VOXEL_BAKE ?= 1
ifeq ($(VOXEL_LIGHTING)$(VOXEL_BAKE),11)
ROMFS_SHADER_OUTS += romfs/voxel/baked.bin
else
$(shell rm -f romfs/voxel/baked.bin)
endif
# Maps modelled by hand in Blender (assets/voxel/meshes/README.md).
ROMFS_SHADER_OUTS += romfs/voxel/meshes.bin
# New art around the intro's leaves scene (scripts/gen_intro_margins.py).
ROMFS_SHADER_OUTS += romfs/stage/leaves.bin
# The bottom screen's battle menus: the port's own art (scripts/gen_battle_art.py).
ROMFS_SHADER_OUTS += romfs/bottom/battle.bin
# The bottom screen's menu backdrop: the port's own art (scripts/gen_menu_art.py).
ROMFS_SHADER_OUTS += romfs/bottom/menu.bin
# Its 400-wide twin for the panel drawn on the top screen (the Rental Pokemon's).
ROMFS_SHADER_OUTS += romfs/bottom/menu_top.bin
# The battle's info boxes and text box: the port's own art (scripts/gen_battle_hud.py).
ROMFS_SHADER_OUTS += romfs/battle/hud.bin
# The original #68 depth-plane packs, bundled with the author's permission
# (assets/stereo/README.md). They hold plane numbers only, no sprite art: the
# picture is decoded from the player's ROM. An empty path stages a valid empty
# pack (the options then stay hidden).
ifeq ($(STEREO_BATTLE),1)
STEREO_MONS_PACK ?= assets/stereo/mons.bin
STEREO_BACKS_PACK ?= assets/stereo/backs.bin
ROMFS_SHADER_OUTS += romfs/stereo/mons.bin romfs/stereo/backs.bin
endif

FULL_OBJECTS := $(FULL_C_OBJS) $(FULL_DATA_OBJS) $(BACKEND_OBJS)
# The keep table is only referenced from the payload, which is not linked,
# so it has to be a garbage-collection root or it takes the handlers with it.
LDFLAGS += -Wl,--undefined=__ctr_script_keep

ROMFS_ASSET_OUTS := romfs/assets/asset_index.bin romfs/assets/asset_map.txt \
	romfs/assets/asset_ptr_index.bin romfs/assets/asset_ptr_map.txt
ROMFS_MAP_OUT := romfs/maps/layouts.bin
ROMFS_SCRIPT_OUTS := romfs/scripts/scripts.bin romfs/scripts/scripts.rel
ROMFS_SOUND_OUTS := romfs/sound/songs.bin romfs/sound/songs.rel
ROMFS_GAMEDATA_OUTS := romfs/gamedata/gamedata.bin romfs/gamedata/gamedata.rel

$(FULL_OBJECTS): build/config

# Headers are tracked from the preprocessing stage. It runs from the repository
# root, so the headers found beside the source come out relative to it (src/):
# they are made absolute, and only once the compile succeeded, so a failed one
# never leaves a .d naming paths make cannot find.
build/root/%.o: $(ROOT)/%.c Makefile full.mk
	@mkdir -p $(dir $@)
	cd $(ROOT) && "$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -MMD -MP -MT $@ -MF $(CURDIR)/$(@:.o=.d.tmp) -E -x c $(patsubst $(ROOT)/%,%,$<) \
		| "$(PREPROC)" -i $(patsubst $(ROOT)/%,%,$<) charmap.txt \
		| "$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -x c -c -o $(CURDIR)/$@ -
	@sed -e 's# src/# $(abspath $(ROOT))/src/#g' -e 's#^src/#$(abspath $(ROOT))/src/#' $(@:.o=.d.tmp) > $(@:.o=.d)
	@rm -f $(@:.o=.d.tmp)

# Screens staged as one whole GBA picture: GBA geometry, and their VBlank
# callbacks reported to the bridge (compat/ctr_gba_stage.h). The cable car too:
# built wide, its scene sat in a corner of the screen with black around it.
CTR_GBA_STAGE_SRCS := intro title_screen credits intro_credits_graphics cable_car rayquaza_scene contest contest_util
CTR_GBA_STAGE_OBJS := $(patsubst %,build/root/src/%.o,$(CTR_GBA_STAGE_SRCS))
# Its scenery scrolls and its art ends at the GBA screen's edges: it is scaled
# up until it covers the top screen (the rows that do not fit are cut), not
# mirrored and faded into the margins as it was (CTR_STAGE_FADED).
build/root/src/cable_car.o: FULLCFLAGS += -DCTR_STAGE_COVERED
# The legendaries' cutscenes (Groudon and Kyogre's fight, Rayquaza's arrival):
# built wide, they were drawn off in a corner of the screen. Staged and shown
# as large as the screen holds them, centred.
build/root/src/rayquaza_scene.o: FULLCFLAGS += -DCTR_STAGE_ZOOMED
# The contest hall: its stage doubled on the top screen, its contestants' boxes
# and curtain on the bottom one (ctr_contest_layout.h).
build/root/src/contest.o: FULLCFLAGS += -DCTR_STAGE_CONTEST
# The contest's results: one GBA picture, magnified to fill the top screen.
build/root/src/contest_util.o: FULLCFLAGS += -DCTR_STAGE_ZOOMED
$(CTR_GBA_STAGE_OBJS): FULLCFLAGS += -DCTR_GBA_STAGE -include $(abspath compat/ctr_gba_stage.h)
$(CTR_GBA_STAGE_OBJS): compat/ctr_gba_stage.h $(ROOT)/include/gba/defines.h
# GBA screens shown centred, margins only from layers that wrap on the GBA
# (compat/ctr_gba_centred.h).
CTR_GBA_CENTRED_SRCS := region_map field_region_map main_menu option_menu naming_screen wallclock \
	pokemon_summary_screen starter_choose shop link berry_blender pokemon_jump dodrio_berry_picking \
	slot_machine roulette hall_of_fame battle_dome battle_factory_screen 	battle_pyramid_bag battle_records berry_crush berry_tag_screen clear_save_data_screen contest_painting 	diploma easy_chat mail move_relearner pokeblock pokeblock_feed reset_rtc_screen 	save_failed_screen union_room_chat use_pokeblock wireless_communication_status_screen \
	mystery_gift_menu mystery_event_menu
CTR_GBA_CENTRED_OBJS := $(patsubst %,build/root/src/%.o,$(CTR_GBA_CENTRED_SRCS))
$(CTR_GBA_CENTRED_OBJS): FULLCFLAGS += -DCTR_GBA_STAGE -include $(abspath compat/ctr_gba_centred.h)
$(CTR_GBA_CENTRED_OBJS): compat/ctr_gba_centred.h $(ROOT)/include/gba/defines.h
# option_menu.c: the game's OPTION screen, from the title menu (and from the
# start menu where the bottom screen does not replace it). Built wide it was
# drawn in the top-left corner, between two centred title menus.
# link.c: the communication error screen, whose text windows are as wide as
# the screen (wider than its layer at 400 pixels: they wrapped and overlapped).
# berry_blender.c: the Berry Blender, its bowl turned about the middle of the
# screen (DISPLAY_WIDTH / 2), which at 400 pixels sent it round in circles.
# pokemon_jump.c, dodrio_berry_picking.c: the wireless minigames, GBA screens
# drawn in the top left corner of the wide one.
# contest.c, contest_util.c: a contest and its results, the same; the
# contest also slid its panels off by DISPLAY_WIDTH and DISPLAY_HEIGHT.
# slot_machine.c: the Game Corner's slot machine, the same: its four 32x32
# maps and its sprites placed for 240x160 were drawn in the top left corner,
# the rows under the machine showing below it, and its ReelTime machine
# started at x=368 (off the GBA screen, on the wide one) and slid to
# DISPLAY_WIDTH - 32; the digital display's window closed from DISPLAY_WIDTH
# and stopped at 348 instead of 208.
# roulette.c: the Game Corner's roulette, the same: its wheel, grid and
# sprites placed for 240x160 were drawn in the top left corner, over the
# table's colour (the backdrop) on the whole screen.
# hall_of_fame.c: the Hall of Fame and the PC's record of it, the same: the
# team, the champion's card and the confetti (spawned across DISPLAY_WIDTH)
# were drawn in the top left corner, black and confetti beside them.
# The other screens laid out for the GBA screen, all drawn in its top left
# corner, some with their layers wrapping into the rest: the Battle Dome's
# tourney tree, the Battle Factory's rental and swap screens, the Battle
# Pyramid's bag, Trainer Hill's records (battle_records.c), Berry Crush, a
# berry's tag, the clear-save and reset-clock screens, the museum's
# paintings, the diploma, Easy Chat, mail, the move
# relearner, the PokéBlock case, feeding a PokéBlock and the condition screen
# (use_pokeblock.c), the save error screen, the Union Room chat and the
# wireless status screen.
# mystery_gift_menu.c, mystery_event_menu.c: the title menu's MYSTERY GIFT
# and MYSTERY EVENTS, the same.
# The Wonder Card and Wonder News the Mystery Gift menu shows: laid out for
# the GBA screen (its tilemap buffers are 30 tiles wide, copied whole by
# DISPLAY_TILE_WIDTH), inside the menu's centred screen.
build/root/src/mystery_gift_view.o: FULLCFLAGS += -DCTR_GBA_STAGE
build/root/src/mystery_gift_view.o: $(ROOT)/include/gba/defines.h
# Which centred screen each of those is, for how its margins are filled.
build/root/src/main_menu.o: FULLCFLAGS += -DCTR_CENTRED_MAIN_MENU
build/root/src/naming_screen.o: FULLCFLAGS += -DCTR_CENTRED_NAMING
build/root/src/wallclock.o: FULLCFLAGS += -DCTR_CENTRED_CLOCK
build/root/src/starter_choose.o: FULLCFLAGS += -DCTR_CENTRED_STARTER
build/root/src/shop.o: FULLCFLAGS += -DCTR_CENTRED_SHOP
build/root/src/berry_blender.o: FULLCFLAGS += -DCTR_CENTRED_BLENDER
build/root/src/roulette.o: FULLCFLAGS += -DCTR_CENTRED_ROULETTE
build/root/src/slot_machine.o: FULLCFLAGS += -DCTR_CENTRED_SLOTS
build/root/src/hall_of_fame.o: FULLCFLAGS += -DCTR_CENTRED_HALL_OF_FAME
build/root/src/battle_factory_screen.o: FULLCFLAGS += -DCTR_CENTRED_FACTORY
# On the bottom screen, as the PC's boxes it is mostly opened from.
build/root/src/pokemon_summary_screen.o: FULLCFLAGS += -DCTR_CENTRED_SUMMARY
# The PokéNav: every screen of it laid out for the GBA screen, shown whole on
# the bottom screen. pokenav.c installs all of its VBlank callbacks.
CTR_GBA_POKENAV_SRCS := $(patsubst $(ROOT)/src/%.c,%,$(wildcard $(ROOT)/src/pokenav*.c))
CTR_GBA_POKENAV_OBJS := $(patsubst %,build/root/src/%.o,$(CTR_GBA_POKENAV_SRCS))
$(CTR_GBA_POKENAV_OBJS): FULLCFLAGS += -DCTR_GBA_STAGE
$(CTR_GBA_POKENAV_OBJS): $(ROOT)/include/gba/defines.h
build/root/src/pokenav.o: FULLCFLAGS += -DCTR_CENTRED_POKENAV -include $(abspath compat/ctr_gba_centred.h)
build/root/src/pokenav.o: compat/ctr_gba_centred.h
# The PC's boxes: laid out for the GBA screen, shown on the bottom screen too.
build/root/src/pokemon_storage_system.o: FULLCFLAGS += -DCTR_GBA_STAGE -DCTR_CENTRED_STORAGE \
	-include $(abspath compat/ctr_gba_centred.h)
build/root/src/pokemon_storage_system.o: compat/ctr_gba_centred.h $(ROOT)/include/gba/defines.h
# The bag as the game draws it, on the bottom screen: left of the column when
# opened from the field, over the whole screen from a battle, a shop, the PC.
build/root/src/item_menu.o: FULLCFLAGS += -DCTR_GBA_STAGE -DCTR_CENTRED_BAG \
	-include $(abspath compat/ctr_gba_centred.h)
build/root/src/item_menu.o: compat/ctr_gba_centred.h $(ROOT)/include/gba/defines.h
# A trade, its menu and the trade itself, laid out for the GBA screen and
# shown over the whole bottom screen.
build/root/src/trade.o: FULLCFLAGS += -DCTR_GBA_STAGE -DCTR_CENTRED_TRADE \
	-include $(abspath compat/ctr_gba_centred.h)
build/root/src/trade.o: compat/ctr_gba_centred.h $(ROOT)/include/gba/defines.h
# The party menu as the game draws it, on the bottom screen: left of the
# column from the field, over the whole screen from a battle, a contest or a
# facility.
build/root/src/party_menu.o: FULLCFLAGS += -DCTR_GBA_STAGE -DCTR_CENTRED_PARTY \
	-include $(abspath compat/ctr_gba_centred.h)
build/root/src/party_menu.o: compat/ctr_gba_centred.h $(ROOT)/include/gba/defines.h
# The trainer card, laid out for the GBA screen: with the classic menus the
# field's is in the bottom screen's window, a link partner's centred on top.
build/root/src/trainer_card.o: FULLCFLAGS += -DCTR_GBA_STAGE -DCTR_CENTRED_CARD \
	-include $(abspath compat/ctr_gba_centred.h)
build/root/src/trainer_card.o: compat/ctr_gba_centred.h $(ROOT)/include/gba/defines.h
# The Frontier Pass, its map and the card it opens: with the classic menus
# PLAYER opens it in the bottom screen's window, as the card.
build/root/src/frontier_pass.o: FULLCFLAGS += -DCTR_GBA_STAGE -DCTR_CENTRED_PASS 	-include $(abspath compat/ctr_gba_centred.h)
build/root/src/frontier_pass.o: compat/ctr_gba_centred.h $(ROOT)/include/gba/defines.h
# The Pokédex as the game draws it, left of the column: its list, search,
# entries, area, cry and size screens. pokedex.c installs their VBlank
# callbacks.
CTR_GBA_DEX_OBJS := $(patsubst %,build/root/src/%.o,pokedex pokedex_area_screen pokedex_area_region_map \
	pokedex_cry_screen)
$(CTR_GBA_DEX_OBJS): FULLCFLAGS += -DCTR_GBA_STAGE
$(CTR_GBA_DEX_OBJS): $(ROOT)/include/gba/defines.h
build/root/src/pokedex.o: FULLCFLAGS += -DCTR_CENTRED_POKEDEX -include $(abspath compat/ctr_gba_centred.h)
build/root/src/pokedex.o: compat/ctr_gba_centred.h
# The battle scene: one 240x160 composition whose sprites, windows, scanline
# tables and BG pages are all laid out for the GBA screen, shown 1:1 and filled
# out to the whole top screen by the compositor (compat/ctr_gba_battle.h).
# The evolution scene is the battle's: its text box, its backgrounds and the
# mon at the middle of a 240x160 screen. Built as a wide screen it was drawn
# off the left of the top screen, half of the mon on a black screen. The egg
# hatching is laid out the same way, and built wide it was drawn the same:
# its text box and backgrounds repeated across a black screen.
CTR_GBA_BATTLE_SRCS := battle_main battle_bg battle_intro battle_interface battle_gfx_sfx_util \
	battle_controllers battle_controller_player battle_controller_opponent \
	battle_controller_link_opponent battle_controller_link_partner battle_controller_player_partner \
	battle_controller_recorded_opponent battle_controller_recorded_player battle_controller_safari \
	battle_controller_wally battle_message battle_script_commands battle_util battle_util2 \
	battle_tv battle_arena battle_palace battle_ai_script_commands battle_ai_switch_items \
	pokeball reshow_battle_screen evolution_scene evolution_graphics egg_hatch \
	$(patsubst $(ROOT)/src/%.c,%,$(wildcard $(ROOT)/src/battle_anim*.c))
CTR_GBA_BATTLE_OBJS := $(patsubst %,build/root/src/%.o,$(CTR_GBA_BATTLE_SRCS))
$(CTR_GBA_BATTLE_OBJS): FULLCFLAGS += -DCTR_GBA_STAGE -include $(abspath compat/ctr_gba_battle.h)
$(CTR_GBA_BATTLE_OBJS): compat/ctr_gba_battle.h $(ROOT)/include/gba/defines.h
# The battle transitions: GBA windows and scanline tables, shown over the field
# at the battle scene's scale (compat/ctr_gba_transition.h).
CTR_GBA_TRANSITION_SRCS := battle_transition battle_transition_frontier
CTR_GBA_TRANSITION_OBJS := $(patsubst %,build/root/src/%.o,$(CTR_GBA_TRANSITION_SRCS))
$(CTR_GBA_TRANSITION_OBJS): FULLCFLAGS += -DCTR_GBA_STAGE -include $(abspath compat/ctr_gba_transition.h)
$(CTR_GBA_TRANSITION_OBJS): compat/ctr_gba_transition.h $(ROOT)/include/gba/defines.h
# preproc truncates this translation unit to zero bytes (a known tool bug also
# hit by the DS build). It has no charmap string literals, so it is safe to skip.
build/root/src/field_camera.o: $(ROOT)/src/field_camera.c Makefile full.mk
	@mkdir -p $(dir $@)
	"$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -MMD -MP -c $< -o $@

# Asm data units go through cpp with PORT_BRIDGE, like the C units (FULLFLAGS).
# sound_data.s includes direct_sound_data.inc: Japanese patch 0062 drops the
# English bard phonemes only when PORT_BRIDGE is set. With no sample overlay,
# sound_data.o uses the generic data/%.o rule below.
build/root/data/maps.o: build/maps.s build/map_layouts.inc $(ROOT)/data/layouts/layouts_table.inc \
		$(ROOT)/data/maps/headers.inc $(ROOT)/data/maps/groups.inc $(ROOT)/data/maps/connections.inc
	@mkdir -p $(dir $@)
	@$(call scan_data_deps,3ds_port/build/maps.s)
	cd $(ROOT) && "$(PREPROC)" 3ds_port/build/maps.s charmap.txt | "$(CPPTOOL)" -Iinclude -I. $(BRIDGE_FLAGS) - \
		| "$(PREPROC)" -ie 3ds_port/build/maps.s charmap.txt | $(ASM_PSEUDO_OP_CONV) \
		| "$(AS)" $(ASFLAGS) -o $(CURDIR)/$@

# What a data file .includes and #includes, listed by scaninc as the root
# Makefile does (preproc expands .include itself, so as --MD sees nothing):
# absolute paths, each with an empty rule like -MP's (a Windows scaninc ends
# its lines with CR). Listed before assembling, so a scaninc that cannot run
# stops the build before the object exists.
scan_data_deps = cd $(ROOT) && "$(SCANINC)" -I include -I "" $(1) \
	| awk '{ sub(/\r$$/, "") } NF { print "$@: $(abspath $(ROOT))/" $$0; print "$(abspath $(ROOT))/" $$0 ":" }' > $(CURDIR)/$(@:.o=.d)

build/root/data/%.o: $(ROOT)/data/%.s Makefile full.mk
	@mkdir -p $(dir $@)
	@$(call scan_data_deps,data/$*.s)
	cd $(ROOT) && "$(PREPROC)" data/$*.s charmap.txt | "$(CPPTOOL)" -Iinclude -I. $(BRIDGE_FLAGS) - \
		| "$(PREPROC)" -ie data/$*.s charmap.txt | $(ASM_PSEUDO_OP_CONV) \
		| "$(AS)" $(ASFLAGS) -o $(CURDIR)/$@

# The samples are .incbin'd from paths relative to the repository root, and the
# generic data rule already assembles from there. Only the dependency is new,
# unless a sample overlay redirects some of the .incbin paths.
ifeq ($(SAMPLE_OVERLAY),)
build/root/data/sound_data.o: $(ROOT_SOUND_BIN_SRCS)
else
SAMPLE_OVERLAY_SED := $(foreach f,$(SAMPLE_OVERLAY),-e 's\#"sound/direct_sound_samples/\(cries/\)\{0,1\}$(notdir $(f))"\#"$(f)"\#')
build/root/data/sound_data.o: $(ROOT)/data/sound_data.s $(ROOT_SOUND_BIN_SRCS) $(SAMPLE_OVERLAY) Makefile full.mk
	@mkdir -p $(dir $@)
	@$(call scan_data_deps,data/sound_data.s)
	cd $(ROOT) && "$(PREPROC)" data/sound_data.s charmap.txt | "$(CPPTOOL)" -Iinclude -I. $(BRIDGE_FLAGS) - 		| "$(PREPROC)" -ie data/sound_data.s charmap.txt | $(ASM_PSEUDO_OP_CONV) 		| sed $(SAMPLE_OVERLAY_SED) | "$(AS)" $(ASFLAGS) -o $(CURDIR)/$@
endif

build/root/sound/songs/%.o: $(ROOT)/sound/songs/%.s
	@mkdir -p $(dir $@)
	$(ASM_PSEUDO_OP_CONV) $< | "$(AS)" $(ASFLAGS) -I$(ROOT)/sound --MD $(@:.o=.d) -o $@

# mid2agb takes per-song options from sound/songs/midi/midi.cfg, which the root
# Makefile already parses. Duplicating that parsing here would be a second place
# for the options to drift, so the conversion is delegated to it - in one call
# for every song, because each recursive make parses the whole root Makefile.
ROOT_MID_DEPS := $(wildcard $(ROOT)/sound/songs/midi/*.mid) $(ROOT)/sound/songs/midi/midi.cfg
build/midi.stamp: $(ROOT_MID_DEPS)
	+$(MAKE) -C $(ROOT) $(patsubst $(ROOT)/%,%,$(ROOT_MID_SRCS))
	@mkdir -p build
	@touch $@
# Order-only: the root make leaves an up-to-date .s untouched, so the stamp is
# always newer than the songs it made, and a normal prerequisite would remake
# all 420 song objects on every run - in a fresh release tree while the sound
# bundle read them, which left two song headers without relocations.
$(ROOT_MID_SRCS): | build/midi.stamp ;
.SECONDARY: $(ROOT_MID_SRCS)

# Per-map header/events/connections includes, generated by mapjson for any map
# that does not have them yet (a fresh upstream tree has none).
build/map_includes.stamp: $(wildcard $(ROOT)/data/maps/*/map.json) $(ROOT)/data/layouts/layouts.json
	"$(PYTHON)" $(SCRIPTS)/gen_missing_map_includes.py
	@mkdir -p build
	@touch $@
build/root/data/map_events.o build/root/data/maps.o: build/map_includes.stamp

# Sample conversion, with the flags the root audio_rules.mk uses.
$(WAV2AGB): $(wildcard $(ROOT)/tools/wav2agb/*.cpp $(ROOT)/tools/wav2agb/*.h)
	$(MAKE) -C $(ROOT)/tools/wav2agb

$(ROOT)/sound/direct_sound_samples/cries/%.bin: $(ROOT)/sound/direct_sound_samples/cries/%.wav | $(WAV2AGB)
	"$(WAV2AGB)" -b -c -l 1 --no-pad $< $@

$(ROOT)/sound/direct_sound_samples/%.bin: $(ROOT)/sound/direct_sound_samples/%.wav | $(WAV2AGB)
	"$(WAV2AGB)" -b $< $@

build/root/data/map_events.o: $(ROOT)/data/map_events.s $(ROOT)/data/maps/events.inc
build/root/data/event_scripts.o: $(ROOT)/data/script_cmd_table.inc $(ROOT)/data/specials.inc
build/root/data/battle_anim_scripts.o: $(ROOT)/asm/macros/battle_anim_script.inc $(ROOT)/include/constants/battle_anim.h

build/bridge/%.o: src/%.c Makefile full.mk include/3ds_assets.h compat/port_platform.h
	@mkdir -p $(dir $@)
	"$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -MMD -MP -c $< -o $@

build/voxel/%.o: src/voxel/%.c Makefile full.mk
	@mkdir -p $(dir $@)
	"$(CC)" $(FULLFLAGS) $(FULLCFLAGS) -iquote $(abspath src/voxel) -MMD -MP -c $< -o $@

# Native translation unit: libctru headers, no game headers, -Werror like the
# rest of the platform code.
build/ctr_voxel.o: src/voxel/ctr_voxel.c Makefile full.mk
	@mkdir -p $(dir $@)
	"$(CC)" $(CPPFLAGS) $(CFLAGS) -Isrc/voxel -MMD -MP -c $< -o $@

# The world's program first, the weather particles' second, the world's without
# the shadow map third (DVLE 0, 1 and 2).
romfs/shaders/voxel.shbin: src/voxel/voxel.v.pica src/voxel/voxel_weather.v.pica 		src/voxel/voxel_plain.v.pica
	@mkdir -p $(dir $@)
	$(DEVKITPRO)/tools/bin/picasso -o $@ $^

build/maps.s build/map_layouts.inc $(ROMFS_MAP_OUT) &: $(SCRIPTS)/gen_map_data.py \
		$(ROOT)/data/maps.s $(ROOT)/data/layouts/layouts.inc
	@mkdir -p build romfs/maps
	"$(PYTHON)" $(SCRIPTS)/gen_map_data.py --port-dir . --fs-dir romfs

# The asset index maps the linker's INCBIN stub addresses to RomFS files, so it
# is generated from the finished ELF and does not feed back into the link.
$(ROMFS_ASSET_OUTS) &: $(TARGET).elf $(SCRIPTS)/gen_asset_table.py
	@mkdir -p romfs/assets
	"$(PYTHON)" $(SCRIPTS)/gen_asset_table.py --port-dir . --map build/$(TARGET).map \
		--fs-dir romfs --uri-prefix ""
	"$(PYTHON)" scripts/verify_assets.py --fs-dir romfs

# The reserved region must exist before the link; the payload needs the link.
build/3ds_script_blob.s build/3ds_script_keep.s &: $(SCRIPT_DATA_OBJS) scripts/gen_script_bundle.py 		scripts/ctr_bundle.py
	"$(PYTHON)" scripts/gen_script_bundle.py --port-dir . --blob

build/3ds_song_blob.s: $(ROOT_SONG_OBJS) scripts/gen_sound_bundle.py scripts/ctr_bundle.py
	"$(PYTHON)" scripts/gen_sound_bundle.py --port-dir . --blob

build/root/3ds_script_%.o: build/3ds_script_%.s
	@mkdir -p $(dir $@)
	"$(AS)" $(ASFLAGS) -o $@ $<

build/root/3ds_song_blob.o: build/3ds_song_blob.s
	@mkdir -p $(dir $@)
	"$(AS)" $(ASFLAGS) -o $@ $<

$(ROMFS_SCRIPT_OUTS) &: $(TARGET).elf $(SCRIPT_DATA_OBJS) scripts/gen_script_bundle.py
	@mkdir -p romfs/scripts
	"$(PYTHON)" scripts/gen_script_bundle.py --port-dir . --bundle --out-dir romfs/scripts
	"$(PYTHON)" scripts/verify_scripts.py --elf $(TARGET).elf --out-dir romfs/scripts

$(ROMFS_SOUND_OUTS) &: $(TARGET).elf $(ROOT_SONG_OBJS) scripts/gen_sound_bundle.py
	@mkdir -p romfs/sound
	"$(PYTHON)" scripts/gen_sound_bundle.py --port-dir . --bundle --out-dir romfs/sound
	"$(PYTHON)" scripts/verify_scripts.py --elf $(TARGET).elf --out-dir romfs/sound 		--tag verify_songs --magic C3AB --payload songs.bin --reloc songs.rel 		--blob-symbol __ctr_song_blob --require mus_dummy --require mus_littleroot --song-headers

# The game's linked read-only data: identical layout in both links, contents
# from the image, reserved NOLOAD in the executable.
$(ROMFS_GAMEDATA_OUTS) &: build/gamedata_image.elf $(TARGET).elf scripts/gen_gamedata_bundle.py scripts/ctr_bundle.py
	"$(PYTHON)" scripts/gen_gamedata_bundle.py --image build/gamedata_image.elf --elf $(TARGET).elf \
		--out-dir romfs/gamedata

# Host world/atlas fixtures include global.h's generated map constants.
$(MAPJSON): $(wildcard $(ROOT)/tools/mapjson/*.cpp $(ROOT)/tools/mapjson/*.h)
	$(MAKE) -C $(ROOT)/tools/mapjson

HOST_MAP_JSONS := $(wildcard $(ROOT)/data/maps/*/map.json)

$(ROOT)/include/constants/map_groups.h: $(ROOT)/data/maps/map_groups.json $(HOST_MAP_JSONS) | $(MAPJSON)
	"$(MAPJSON)" groups emerald $< $(ROOT)/data/maps $(ROOT)/include/constants

$(ROOT)/include/constants/layouts.h: $(ROOT)/data/layouts/layouts.json | $(MAPJSON)
	"$(MAPJSON)" layouts emerald $< $(ROOT)/data/layouts $(ROOT)/include/constants

$(ROOT)/include/constants/map_event_ids.h: $(HOST_MAP_JSONS) | $(MAPJSON)
	@"$(MAPJSON)" event_constants emerald $^ $@

HOST_MAP_HEADERS := $(ROOT)/include/constants/map_groups.h $(ROOT)/include/constants/layouts.h \
                    $(ROOT)/include/constants/map_event_ids.h

.PHONY: map-includes
map-includes:
	"$(PYTHON)" $(SCRIPTS)/gen_missing_map_includes.py

-include $(BACKEND_OBJS:.o=.d)
# The Makefile's $(OBJECTS:.o=.d) already covers FULL_OBJECTS.
-include $(SCRIPT_DATA_OBJS:.o=.d) $(ROOT_SONG_OBJS:.o=.d)

# Voxel generators read converted tiles/palettes directly. On a fresh checkout
# those files do not exist until the asset stage, which runs after the link.
# Build the shared inputs before any generator (one recursive make, not one
# process per palette). Include the intro image for the same reason.
VOXEL_GFX_SOURCES := $(wildcard $(ROOT)/data/tilesets/primary/*/tiles.png $(ROOT)/data/tilesets/secondary/*/tiles.png)
VOXEL_GFX_SOURCES += $(wildcard $(ROOT)/data/tilesets/primary/*/palettes/*.pal $(ROOT)/data/tilesets/secondary/*/palettes/*.pal)
VOXEL_GFX_SOURCES += $(wildcard $(ROOT)/graphics/intro/scene_1/bg.png)
# The tileset animations a model's texels follow (voxel_building_specs.py
# FOUNTAIN_ANIM: Rustboro's fountain; MAUVILLE_GYM_GATES: the gym's barriers).
VOXEL_GFX_SOURCES += $(wildcard $(ROOT)/data/tilesets/secondary/rustboro/anim/fountain/*.png)
VOXEL_GFX_SOURCES += $(wildcard $(ROOT)/data/tilesets/secondary/mauville_gym/anim/electric_gates/*.png)
VOXEL_GFX_OUTPUTS := $(patsubst %.png,%.4bpp,$(filter %.png,$(VOXEL_GFX_SOURCES)))
VOXEL_GFX_OUTPUTS += $(patsubst %.pal,%.gbapal,$(filter %.pal,$(VOXEL_GFX_SOURCES)))
ifneq ($(strip $(VOXEL_GFX_OUTPUTS)),)
$(VOXEL_GFX_OUTPUTS) &: $(VOXEL_GFX_SOURCES)
	+$(MAKE) -C $(ROOT) $(patsubst $(ROOT)/%,%,$(VOXEL_GFX_OUTPUTS))
romfs/voxel/regions.bin romfs/voxel/signposts.bin build/voxel_relief_base.bin romfs/stage/leaves.bin: $(VOXEL_GFX_OUTPUTS)
endif

# Map and tileset inputs read by the voxel generators.
VOXEL_MAP_INPUTS := $(ROOT)/data/layouts/layouts.json $(HOST_MAP_JSONS) \
	$(ROOT)/src/data/tilesets/metatiles.h $(ROOT)/include/constants/metatile_behaviors.h \
	$(wildcard $(ROOT)/data/layouts/*/map.bin $(ROOT)/data/tilesets/*/*/metatiles.bin \
		$(ROOT)/data/tilesets/*/*/metatile_attributes.bin)

# What every cell of every layout IS (the console reads its signposts).
# Solved on the host because it needs the map's warps, its neighbours and a
# look at every metatile's own pixels, and none of that fits in a frame.
# Depends on the header because the generator parses the role names out of it
# rather than keeping a copy that could drift.
romfs/voxel/regions.bin: scripts/gen_voxel_regions.py scripts/voxel_cells.py scripts/voxel_art.py \
		src/voxel/voxel_regions.h $(VOXEL_MAP_INPUTS)
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_regions.py

romfs/voxel/signposts.bin: scripts/gen_voxel_sign_masks.py scripts/voxel_sign_mask.py \
		scripts/voxel_cells.py scripts/voxel_art.py romfs/voxel/regions.bin
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_sign_masks.py

romfs/voxel/trees.rgba5551: scripts/gen_voxel_trees.py \
		assets/voxel/trees/tree_crown.png assets/voxel/trees/tree_trunk.png \
		assets/voxel/trees/tree_small_crown.png assets/voxel/trees/tree_small_trunk.png 		assets/voxel/trees/tree_2_small_crown.png assets/voxel/trees/tree_2_small_trunk.png 		assets/voxel/trees/tree_small_trunk_jungle.png assets/voxel/trees/tree_small_trunk_grass_road.png 		assets/voxel/trees/tree_small_trunk_volcan.png assets/voxel/trees/tree_crown_base_floor.png 		assets/voxel/trees/tree_crown_base.png assets/voxel/trees/tree_crown_base_open.png \
		assets/voxel/trees/tree_crown_mossdeep.png assets/voxel/trees/tree_base_mossdeep.png \
		assets/voxel/trees/tree_base_water_mossdeep.png assets/voxel/trees/tree_north_crown.png \
		assets/voxel/trees/tree_north_base_rock.png assets/voxel/trees/tree_north_base_ash.png \
		assets/voxel/trees/tall_grass.png assets/voxel/trees/tall_grass_floor.png \
		assets/voxel/trees/tree_small_trunk_access.png \
		assets/voxel/trees/tree_crown_ash.png assets/voxel/trees/tree_trunk_ash.png \
		assets/voxel/trees/tree_trunk_soil.png assets/voxel/trees/tree_small_crown_ash.png \
		assets/voxel/trees/tree_small_trunk_ash.png \
		assets/voxel/trees/tree_small_trunk_evergrande.png \
		assets/voxel/trees/tree_crown_mossdeep_large.png assets/voxel/trees/tree_base_mossdeep_large.png \
		assets/voxel/trees/tree_base_sand_mossdeep.png assets/voxel/trees/shrub_crown.png \
		assets/voxel/trees/shrub_crown_open.png assets/voxel/trees/shrub_floor.png \
		assets/voxel/trees/tree_crown_birth_large.png \
		assets/voxel/trees/tree_base_birth_large.png
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_trees.py --output $@

# Buildings modelled from their own drawing. The generator renders every model
# in the GBA's projection and refuses to write one that differs from its art
# by a single pixel, so a spec that stops matching fails the build here
# (--verify: the release builder only exports, checked by the CRC of this
# file). So does a room's interior lint (scripts/voxel_defect_scan.py on its
# pieces): a fault the allowlist (assets/voxel/interior_lint_allow.toml) does
# not accept with its reason, or an entry in it that finds no fault any more,
# in any room - see build/buildings/interior_lint.txt.
# verify-voxel-buildings runs the proofs alone, even when the file is
# up to date: the release build asks for it.
VOXEL_BUILDING_JOBS ?= 1
VOXEL_MODEL_JOBS ?= 1
romfs/voxel/buildings.bin romfs/voxel/windowlights.bin &: scripts/gen_voxel_buildings.py scripts/voxel_building.py scripts/voxel_night.py scripts/voxel_windows.py scripts/voxel_profile.py \
		scripts/voxel_floor.py scripts/voxel_cache.py scripts/voxel_image.py \
		scripts/voxel_building_specs.py scripts/voxel_bridge.py scripts/voxel_fence.py scripts/voxel_fortree.py scripts/dump_region_art.py scripts/voxel_props.py \
		scripts/voxel_relief_fixes.py assets/voxel/relief_fixes.json \
		scripts/gen_voxel_relief.py \
		scripts/voxel_defect_scan.py assets/voxel/interior_lint_allow.toml \
		scripts/voxel_cells.py scripts/voxel_art.py scripts/gen_voxel_sign_masks.py \
		scripts/voxel_sign_mask.py $(VOXEL_MAP_INPUTS) $(VOXEL_GFX_OUTPUTS)
	@mkdir -p $(@D)
	@set -e; work=$$(mktemp -d "$(@D)/.buildings.XXXXXX"); trap 'rm -rf "$$work"' EXIT; \
		"$(PYTHON)" scripts/gen_voxel_buildings.py --verify --diagnostics failures --jobs "$(VOXEL_BUILDING_JOBS)" --model-jobs "$(VOXEL_MODEL_JOBS)" --output "$$work/buildings.bin"; \
		test -f "$$work/buildings.bin"; test -f "$$work/windowlights.bin"; \
		mv -f "$$work/windowlights.bin" "$(@D)/windowlights.bin"; \
		mv -f "$$work/buildings.bin" "$(@D)/buildings.bin"

.PHONY: verify-voxel-buildings
verify-voxel-buildings:
	"$(PYTHON)" scripts/gen_voxel_buildings.py --verify --jobs "$(VOXEL_BUILDING_JOBS)" --model-jobs "$(VOXEL_MODEL_JOBS)"

# Solve the terrain from the map art while the buildings are being verified.
# The terrace pass reads the building footprints, so the finished relief
# still waits for the verified buildings.
VOXEL_BASE_JOBS ?= 1
build/voxel_relief_base.bin: scripts/gen_voxel_relief.py scripts/voxel_cells.py scripts/voxel_image.py scripts/voxel_props.py scripts/voxel_profile.py \
		scripts/voxel_art.py scripts/voxel_building.py scripts/dump_region_art.py \
		scripts/voxel_relief_fixes.py scripts/voxel_cache.py $(VOXEL_MAP_INPUTS)
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_relief.py --base-output $@.tmp --base-jobs "$(VOXEL_BASE_JOBS)" && mv -f $@.tmp $@

VOXEL_TERRACE_JOBS ?= 1
romfs/voxel/relief.bin: build/voxel_relief_base.bin romfs/voxel/buildings.bin \
		scripts/voxel_terraces.py scripts/voxel_image.py scripts/voxel_engine_view.py assets/voxel/relief_fixes.json
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_relief.py --base-input $< --output $@.tmp --terrace-jobs "$(VOXEL_TERRACE_JOBS)" && mv -f $@.tmp $@

# The baker is the console's own builder on this machine (src/voxel/bake).
# Every sun of the day over every outdoor map: about two minutes of
# processor, shared among all but one of them (VOXEL_BAKE_JOBS=N: among N).
VOXEL_BAKE_JOBS ?= 0
VOXEL_BAKE_GAME_SRCS := src/voxel/bake/voxel_bake_game.c src/voxel/bake/voxel_bake_stubs.c \
	src/voxel/voxel_world.c src/voxel/voxel_mesh_builder.c src/voxel/voxel_lighting.c src/voxel/voxel_tree.c \
	src/voxel/voxel_sign.c src/voxel/voxel_building.c src/voxel/voxel_relief.c src/voxel/voxel_regions.c \
	src/voxel/voxel_baked.c src/3ds_daynight.c $(ROOT)/src/fieldmap.c $(ROOT)/src/metatile_behavior.c
VOXEL_BAKE_HEADERS := $(wildcard src/voxel/*.h src/voxel/bake/*.h src/voxel/bake/*.inc) $(HOST_MAP_HEADERS)
VOXEL_BAKE_FLAGS := -std=gnu99 -O2 -ffp-contract=off -DPORTABLE -DMODERN=1 -D__INTELLISENSE__ -DPORT_BRIDGE \
	-DVOXEL_HOST_FILES -DVOXEL_WORLD_BUILDINGS -DCTR_VOXEL_LIGHTING=1 \
	-DVOXEL_BUILDINGS_PATH=\"romfs/voxel/buildings.bin\" -DVOXEL_RELIEF_PATH=\"romfs/voxel/relief.bin\" \
	-DVOXEL_REGIONS_PATH=\"romfs/voxel/regions.bin\" -DSIGN_MASK_PATH=\"romfs/voxel/signposts.bin\" \
	-iquote compat -iquote ../include -Iinclude -Isrc/voxel

build/voxel_bake.exe: src/voxel/bake/voxel_bake.c $(VOXEL_BAKE_GAME_SRCS) $(VOXEL_BAKE_HEADERS)
	@mkdir -p $(@D)
	$(HOSTCC) $(VOXEL_BAKE_FLAGS) -DVOXEL_BAKE src/voxel/bake/voxel_bake.c $(VOXEL_BAKE_GAME_SRCS) -lm -o $@

VOXEL_BAKE_INPUTS := scripts/gen_voxel_baked.py scripts/voxel_cells.py $(VOXEL_MAP_INPUTS) \
	$(ROOT)/data/maps/map_groups.json $(ROOT)/include/constants/map_types.h \
	$(wildcard $(ROOT)/data/layouts/*/border.bin)

romfs/voxel/baked.bin: build/voxel_bake.exe $(VOXEL_BAKE_INPUTS) romfs/voxel/relief.bin romfs/voxel/buildings.bin \
		romfs/voxel/regions.bin romfs/voxel/signposts.bin romfs/voxel/meshes.bin
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_baked.py --baker $< --jobs "$(VOXEL_BAKE_JOBS)" --output $@

# Maps modelled by hand (Blender, exported to assets/voxel/meshes/*.obj):
# cut along their metatiles and checked at the GBA's 45 degrees against
# their 2D map - any pixel off fails the build (build/meshes/*_gba.png).
romfs/voxel/meshes.bin: scripts/gen_voxel_meshes.py scripts/voxel_relief_fixes.py \
		$(wildcard assets/voxel/meshes/LAYOUT_*.obj) $(VOXEL_MAP_INPUTS) $(VOXEL_GFX_OUTPUTS)
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_meshes.py --check build/meshes --output $@

romfs/bottom/battle.bin: scripts/gen_battle_art.py
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_battle_art.py --output $@

romfs/bottom/menu.bin: scripts/gen_menu_art.py scripts/gen_battle_art.py
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_menu_art.py --output $@

romfs/bottom/menu_top.bin: scripts/gen_menu_art.py scripts/gen_battle_art.py
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_menu_art.py --top --output $@

romfs/battle/hud.bin: scripts/gen_battle_hud.py
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_battle_hud.py --output $@

# Optional #68 plane packs: no network calls and no source art copied.
# The author distributes ready-to-use outline-free depth files separately.
ifeq ($(STEREO_BATTLE),1)
.PHONY: FORCE_STEREO
# Rebuild the staged asset if its *input selection* changes between calls.
# The usual build/config would needlessly recompile every object for this.
build/stereo_pack_config: FORCE_STEREO
	@mkdir -p $(@D)
	@printf '%s\n' '$(STEREO_MONS_PACK)' '$(STEREO_BACKS_PACK)' > $@.new
	@cmp -s $@.new $@ || cp $@.new $@
	@rm -f $@.new
ifneq ($(strip $(STEREO_MONS_PACK)),)
romfs/stereo/mons.bin: $(STEREO_MONS_PACK) scripts/collapse_stereo_planes.py build/stereo_pack_config
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/collapse_stereo_planes.py --fill-only --input "$(STEREO_MONS_PACK)" --output $@
else
romfs/stereo/mons.bin: scripts/gen_stereo_mons.py build/stereo_pack_config
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_stereo_mons.py --output $@
endif

ifneq ($(strip $(STEREO_BACKS_PACK)),)
romfs/stereo/backs.bin: $(STEREO_BACKS_PACK) scripts/collapse_stereo_planes.py build/stereo_pack_config
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/collapse_stereo_planes.py --fill-only --input "$(STEREO_BACKS_PACK)" --output $@
else
romfs/stereo/backs.bin: scripts/gen_stereo_backs.py build/stereo_pack_config
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_stereo_backs.py --output $@
endif
endif

romfs/stage/leaves.bin: scripts/gen_intro_margins.py $(ROOT)/graphics/intro/scene_1/bg.4bpp \
		$(wildcard $(ROOT)/graphics/intro/scene_1/bg?_map.bin)
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_intro_margins.py --output $@

HOST_VOXEL_DEFS := -D'PORT_LOG(...)=((void)0)' -DVOXEL_HOST_FILES

# The baked chunks against the console's builder, every map in three parts
# (VOXEL_BAKED_STEP=23: some maps of each kind), what must send one back to it,
# and a file that is missing, cut short or damaged.
ifeq ($(VOXEL_LIGHTING)$(VOXEL_BAKE),11)
VERIFY_HOST_CHECKS += verify-voxel-baked verify-voxel-baked-file
endif
VOXEL_BAKED_STEP ?= 1
.PHONY: verify-voxel-baked verify-voxel-baked-file
verify-voxel-baked: build/voxel_baked_test.exe build/voxel_bake_maps.bin romfs/voxel/baked.bin
	@for part in 0 1 2; do \
		./build/voxel_baked_test.exe build/voxel_bake_maps.bin $(VOXEL_BAKED_STEP) $$part 3 || exit 1; done

verify-voxel-baked-file: build/voxel_baked_file_test.exe romfs/voxel/baked.bin
	./build/voxel_baked_file_test.exe

build/voxel_baked_file_test.exe: tests/voxel_baked_file_test.c src/voxel/voxel_baked.c $(VOXEL_BAKE_HEADERS)
	@mkdir -p $(@D)
	$(HOSTCC) $(VOXEL_BAKE_FLAGS) -O1 -g -fsanitize=address,undefined \
		-DVOXEL_BAKED_PATH=\"build/voxel_baked_hurt.bin\" tests/voxel_baked_file_test.c src/voxel/voxel_baked.c -lm -o $@

build/voxel_bake_maps.bin: $(VOXEL_BAKE_INPUTS)
	@mkdir -p $(@D)
	"$(PYTHON)" scripts/gen_voxel_baked.py --world $@

build/voxel_baked_test.exe: tests/voxel_baked_test.c $(VOXEL_BAKE_GAME_SRCS) $(VOXEL_BAKE_HEADERS) \
		src/voxel/voxel_atlas.c src/voxel/voxel_grade.c src/3ds_video_decode.c
	@mkdir -p $(@D)
	$(HOSTCC) $(VOXEL_BAKE_FLAGS) tests/voxel_baked_test.c $(VOXEL_BAKE_GAME_SRCS) \
		src/voxel/voxel_atlas.c src/voxel/voxel_grade.c src/3ds_video_decode.c -lm -o $@

VERIFY_HOST_CHECKS += verify-voxel-building-reach
.PHONY: verify-voxel-building-reach
verify-voxel-building-reach: build/voxel_building_reach_test.exe build/voxel_bake_maps.bin romfs/voxel/buildings.bin \
		romfs/voxel/relief.bin romfs/voxel/regions.bin
	./build/voxel_building_reach_test.exe build/voxel_bake_maps.bin

build/voxel_building_reach_test.exe: tests/voxel_building_reach_test.c $(VOXEL_BAKE_GAME_SRCS) $(VOXEL_BAKE_HEADERS) \
		src/voxel/voxel_atlas.c src/voxel/voxel_grade.c src/3ds_video_decode.c
	@mkdir -p $(@D)
	$(HOSTCC) $(VOXEL_BAKE_FLAGS) tests/voxel_building_reach_test.c $(VOXEL_BAKE_GAME_SRCS) \
		src/voxel/voxel_atlas.c src/voxel/voxel_grade.c src/3ds_video_decode.c -lm -o $@

.PHONY: verify-voxel-trees
VERIFY_HOST_CHECKS += verify-voxel-world
.PHONY: verify-voxel-world
verify-voxel-world: build/voxel_world_hash_test.exe
	./build/voxel_world_hash_test.exe

build/voxel_world_hash_test.exe: tests/voxel_world_hash_test.c src/voxel/voxel_world.c src/voxel/voxel_world.h include/3ds_field_view.h $(HOST_MAP_HEADERS)
	@mkdir -p $(@D)
	$(HOSTCC) -std=gnu99 -O2 -DPORTABLE -DMODERN=1 -D__INTELLISENSE__ \
		-iquote compat -iquote ../include -Iinclude -Isrc/voxel tests/voxel_world_hash_test.c -o $@

# A script's shake of the 2D field on the voxel camera (VoxelCamera_Pan):
# the same pixels on the picture.
VERIFY_HOST_CHECKS += verify-voxel-camera-pan
.PHONY: verify-voxel-camera-pan
verify-voxel-camera-pan: build/voxel_camera_pan_test.exe
	./build/voxel_camera_pan_test.exe

build/voxel_camera_pan_test.exe: tests/voxel_camera_pan_test.c src/voxel/voxel_camera.c src/voxel/voxel_camera.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel tests/voxel_camera_pan_test.c -lm -o $@

# The field's banks of other tilesets in 2D (3ds_tile_banks.h).
VERIFY_HOST_CHECKS += verify-tile-banks
.PHONY: verify-tile-banks
verify-tile-banks: build/tile_banks_test.exe
	./build/tile_banks_test.exe

build/tile_banks_test.exe: tests/tile_banks_test.c include/3ds_tile_banks.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude tests/tile_banks_test.c -o $@

# What stands on the current map follows the live grid (voxel_building.h,
# VoxelBuildings_SetDrawings), on a fixture of its own.
VERIFY_HOST_CHECKS += verify-voxel-building-live
.PHONY: verify-voxel-building-live
verify-voxel-building-live: build/voxel_building_live_test.exe
	./build/voxel_building_live_test.exe

build/voxel_building_live_test.exe: tests/voxel_building_live_test.c src/voxel/voxel_building.c \
		src/voxel/voxel_building.h src/voxel/voxel_world.h src/voxel/voxel_mesh_builder.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel -iquote ../include \
		$(HOST_VOXEL_DEFS) -DVOXEL_BUILDINGS_PATH=\"build/voxel_building_live.bin\" \
		tests/voxel_building_live_test.c src/voxel/voxel_building.c -lm -o $@

VERIFY_HOST_CHECKS += verify-voxel-arena
.PHONY: verify-voxel-arena
verify-voxel-arena: build/voxel_arena_test.exe
	./build/voxel_arena_test.exe

build/voxel_arena_test.exe: tests/voxel_arena_test.c src/voxel/voxel_arena.c src/voxel/voxel_arena.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror tests/voxel_arena_test.c -o $@

VERIFY_HOST_CHECKS += verify-voxel-atlas
.PHONY: verify-voxel-atlas
verify-voxel-atlas: build/voxel_atlas_test.exe
	./build/voxel_atlas_test.exe

build/voxel_atlas_test.exe: tests/voxel_atlas_test.c src/voxel/voxel_atlas.c src/voxel/voxel_atlas.h \
        src/3ds_video_decode.c src/voxel/voxel_grade.c src/voxel/voxel_grade.h $(HOST_MAP_HEADERS)
	@mkdir -p $(@D)
	$(HOSTCC) -std=gnu99 -O2 -DPORTABLE -DMODERN=1 -D__INTELLISENSE__ \
		-iquote compat -iquote ../include -Iinclude -Isrc/voxel tests/voxel_atlas_test.c src/voxel/voxel_grade.c -o $@

VERIFY_HOST_CHECKS += verify-voxel-trees
verify-voxel-trees: build/voxel_tree_test.exe
	./build/voxel_tree_test.exe

build/voxel_tree_test.exe: tests/voxel_tree_test.c src/voxel/voxel_tree.c \
		tests/voxel_tileset_fixture.h \
		src/voxel/voxel_mesh_builder.c src/voxel/voxel_sign.c \
		src/voxel/voxel_tree.h src/voxel/voxel_mesh_builder.h \
		src/voxel/voxel_world.h src/voxel/voxel_atlas.h src/voxel/voxel_regions.h \
		src/voxel/voxel_building.c src/voxel/voxel_relief.c src/voxel/voxel_grade.c src/3ds_video_decode.c
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel \
		-iquote ../include \
		tests/voxel_tree_test.c src/voxel/voxel_tree.c \
		src/voxel/voxel_mesh_builder.c src/voxel/voxel_sign.c \
		src/voxel/voxel_building.c src/voxel/voxel_relief.c src/voxel/voxel_grade.c src/3ds_video_decode.c $(HOST_VOXEL_DEFS) -lm -o $@

.PHONY: verify-voxel-lighting
VERIFY_HOST_CHECKS += verify-voxel-lighting
verify-voxel-lighting: build/voxel_lighting_on_test.exe build/voxel_lighting_off_test.exe
	./build/voxel_lighting_on_test.exe
	./build/voxel_lighting_off_test.exe

LIGHTING_TEST_SRCS := tests/voxel_lighting_test.c src/voxel/voxel_lighting.c src/voxel/voxel_sign.c \
	src/voxel/voxel_mesh_builder.c src/voxel/voxel_tree.c src/voxel/voxel_relief.c
LIGHTING_TEST_HEADERS := src/voxel/voxel_lighting.h src/voxel/voxel_mesh_builder.h \
	tests/voxel_tileset_fixture.h \
	src/voxel/voxel_world.h src/voxel/voxel_regions.h src/voxel/voxel_atlas.h src/voxel/voxel_tree.h \
	src/voxel/voxel_building.h
build/voxel_lighting_on_test.exe: $(LIGHTING_TEST_SRCS) $(LIGHTING_TEST_HEADERS)
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -DCTR_VOXEL_LIGHTING=1 -DVOXEL_LIGHTING_TESTS -Isrc/voxel \
		-iquote ../include $(HOST_VOXEL_DEFS) $(LIGHTING_TEST_SRCS) -lm -o $@
build/voxel_lighting_off_test.exe: $(LIGHTING_TEST_SRCS) $(LIGHTING_TEST_HEADERS)
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -DCTR_VOXEL_LIGHTING=0 -Isrc/voxel \
		-iquote ../include $(HOST_VOXEL_DEFS) $(LIGHTING_TEST_SRCS) -lm -o $@

.PHONY: verify-voxel-structures
VERIFY_HOST_CHECKS += verify-voxel-structures
verify-voxel-structures: build/voxel_ground_mesh_test.exe build/voxel_sign_test.exe \
		romfs/voxel/regions.bin romfs/voxel/signposts.bin
	./build/voxel_ground_mesh_test.exe
	./build/voxel_sign_test.exe romfs/voxel/signposts.bin
	"$(PYTHON)" -B tests/voxel_signpost_test.py

GROUND_TEST_SRCS := tests/voxel_ground_mesh_test.c \
	src/voxel/voxel_mesh_builder.c src/voxel/voxel_tree.c src/voxel/voxel_sign.c \
	src/voxel/voxel_building.c src/voxel/voxel_relief.c src/voxel/voxel_grade.c src/3ds_video_decode.c
build/voxel_ground_mesh_test.exe: $(GROUND_TEST_SRCS) $(LIGHTING_TEST_HEADERS) src/voxel/voxel_sign.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel $(HOST_VOXEL_DEFS) \
		-iquote ../include \
		-DVOXEL_BUILDINGS_PATH=\"romfs/voxel/buildings.bin\" $(GROUND_TEST_SRCS) -lm -o $@

build/voxel_sign_test.exe: tests/voxel_sign_test.c src/voxel/voxel_sign.c src/voxel/voxel_sign.h src/voxel/voxel_relief.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel \
		-DVOXEL_HOST_FILES -DSIGN_MASK_PATH='"romfs/voxel/signposts.bin"' \
		tests/voxel_sign_test.c src/voxel/voxel_sign.c -lm -o $@

# The mountains' geometry against what the projection allows, every drawn
# group (scripts/voxel_relief_check.py), compared with the run before.
.PHONY: check-voxel-relief
check-voxel-relief:
	"$(PYTHON)" scripts/voxel_relief_check.py --images build/relief_check \
		--against build/relief_check.pkl --save build/relief_check.pkl

.PHONY: verify-voxel-relief
VERIFY_HOST_CHECKS += verify-voxel-relief
verify-voxel-relief: build/voxel_relief_test.exe romfs/voxel/relief.bin
	./build/voxel_relief_test.exe $$("$(PYTHON)" -c "import json; l = json.load(open('$(ROOT)/data/layouts/layouts.json'))['layouts']; ids = [e['id'] for e in l]; print(ids.index('LAYOUT_ROUTE101') + 1, ids.index('LAYOUT_ROUTE116') + 1, ids.index('LAYOUT_RUSTURF_TUNNEL') + 1, ids.index('LAYOUT_ROUTE108') + 1, ids.index('LAYOUT_LILYCOVE_CITY') + 1, ids.index('LAYOUT_ROUTE124') + 1, ids.index('LAYOUT_ROUTE126') + 1, ids.index('LAYOUT_NAVEL_ROCK_TOP') + 1, ids.index('LAYOUT_ABANDONED_SHIP_DECK') + 1)")

build/voxel_relief_test.exe: tests/voxel_relief_test.c src/voxel/voxel_relief.c src/voxel/voxel_relief.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel $(HOST_VOXEL_DEFS) \
		-DVOXEL_RELIEF_PATH='"romfs/voxel/relief.bin"' \
		tests/voxel_relief_test.c src/voxel/voxel_relief.c -lm -o $@

.PHONY: verify-settings
VERIFY_HOST_CHECKS += verify-settings
verify-settings: build/settings_shutdown_test.exe
	./build/settings_shutdown_test.exe
	./build/settings_shutdown_test.exe 1
	./build/settings_shutdown_test.exe 2

build/settings_shutdown_test.exe: tests/settings_shutdown_test.c tests/settings_host/3ds.h src/3ds_settings.c src/3ds_save_io.c include/3ds_save_io.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=gnu99 -O2 -Wall -Wextra -Werror -Itests/settings_host -Iinclude $< -pthread -o $@

.PHONY: verify-flash-write
VERIFY_HOST_CHECKS += verify-flash-write
verify-flash-write: build/flash_write_test$(EXESUFFIX)
	./build/flash_write_test$(EXESUFFIX) build/flash_write_test.sav

build/flash_write_test$(EXESUFFIX): tests/flash_write_test.c src/3ds_save_io.c include/3ds_save_io.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Dfwrite=CtrTestWrite -Iinclude $(filter %.c,$^) -o $@

.PHONY: verify-voxel-runtime
VERIFY_HOST_CHECKS += verify-voxel-runtime
verify-voxel-runtime:
	"$(PYTHON)" tests/voxel_runtime_test.py --cc "$(HOSTCC)"
	"$(PYTHON)" tests/frame_pace_test.py --cc "$(HOSTCC)"
	"$(PYTHON)" tests/voxel_atlas_turn_test.py --cc "$(HOSTCC)"

.PHONY: verify-wide-windows
VERIFY_HOST_CHECKS += verify-wide-windows
verify-wide-windows: $(HOST_MAP_HEADERS)
	"$(PYTHON)" tests/wide_window_test.py --cc "$(HOSTCC)"

.PHONY: verify-slot-pack
VERIFY_HOST_CHECKS += verify-slot-pack
verify-slot-pack:
	"$(PYTHON)" tests/slot_pack_test.py --cc "$(HOSTCC)"

.PHONY: verify-voxel-draft
VERIFY_HOST_CHECKS += verify-voxel-draft
verify-voxel-draft:
	"$(PYTHON)" -B tests/voxel_draft_test.py --cc "$(HOSTCC)"

.PHONY: verify-voxel-index
VERIFY_HOST_CHECKS += verify-voxel-index
verify-voxel-index: build/voxel_index_test$(EXESUFFIX)
	./build/voxel_index_test$(EXESUFFIX)

build/voxel_index_test$(EXESUFFIX): tests/voxel_index_test.c src/voxel/voxel_chunk_index.h src/voxel/voxel_vertex_pack.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Isrc/voxel tests/voxel_index_test.c -lm -o $@

.PHONY: verify-draw-indexed
VERIFY_HOST_CHECKS += verify-draw-indexed
verify-draw-indexed: build/draw_indexed_test$(EXESUFFIX)
	./build/draw_indexed_test$(EXESUFFIX)

build/draw_indexed_test$(EXESUFFIX): tests/draw_indexed_test.c src/video/draw_indexed.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Isrc/video tests/draw_indexed_test.c -o $@

.PHONY: verify-voxel-rows
VERIFY_HOST_CHECKS += verify-voxel-rows
verify-voxel-rows:
	$(PYTHON) tests/voxel_rows_test.py --cc $(HOSTCC)

.PHONY: verify-voxel-pages-gap
VERIFY_HOST_CHECKS += verify-voxel-pages-gap
verify-voxel-pages-gap:
	"$(PYTHON)" -B tests/voxel_pages_gap_test.py --cc "$(HOSTCC)"

.PHONY: verify-bottom-map
VERIFY_HOST_CHECKS += verify-bottom-map
verify-bottom-map:
	"$(PYTHON)" -B tests/bottom_map_test.py --cc "$(HOSTCC)"

.PHONY: verify-voxel-regions
VERIFY_HOST_CHECKS += verify-voxel-regions
verify-voxel-regions: romfs/voxel/regions.bin
	"$(PYTHON)" -B tests/voxel_regions_test.py --cc "$(HOSTCC)"

# The buildings' animated texels (Rustboro's fountain plays its jet), composed
# by voxel_building.c from BG VRAM at each frame of the game's animation.
.PHONY: verify-voxel-building-anim
VERIFY_HOST_CHECKS += verify-voxel-building-anim
verify-voxel-building-anim: romfs/voxel/buildings.bin
	"$(PYTHON)" -B tests/voxel_building_anim_test.py --cc "$(HOSTCC)"

# The placements a script switches (VXB9's conditions: Mauville's beams),
# loaded by voxel_building.c: each stands only while its cell holds its
# metatile; a VXB8 file still loads, every placement standing always.
.PHONY: verify-voxel-building-when
VERIFY_HOST_CHECKS += verify-voxel-building-when
verify-voxel-building-when:
	"$(PYTHON)" -B tests/voxel_building_when_test.py --cc "$(HOSTCC)"

# A room's pieces judged by what the 45-degree proof cannot see
# (scripts/voxel_defect_scan.py on gen_voxel_buildings' room facts): every
# fault found in Littleroot's rooms, made on purpose on synthetic pieces, is
# reported by its own kind, and the same piece made right by none; the
# allowlist of faults accepted (assets/voxel/interior_lint_allow.toml) read
# with a reason for each, and the verdict that fails the build on the rest,
# and on an entry in it that finds no fault; and the parts that make them right (casings,
# tables on legs, tops flat against a wall, pieces cut by their outlines,
# frames seen through, domes) still exact at 45 degrees. And what of a
# model's texture the export puts on its page: every texel its faces read,
# clear ones too, so that none reads the next image packed beside it (the
# laboratory's desk tops in a strip on its floor); a floor decal's quads
# only over its marks.
.PHONY: verify-voxel-interior-lint
VERIFY_HOST_CHECKS += verify-voxel-interior-lint
verify-voxel-interior-lint:
	"$(PYTHON)" -B tests/voxel_interior_lint_test.py
	"$(PYTHON)" -B tests/voxel_interior_parts_test.py
	"$(PYTHON)" -B tests/voxel_building_crop_test.py

# The fences built post by post (scripts/voxel_fence.py): every metatile a
# map draws a fence post's cap or a log's cut face with is a posts spec's,
# the posts and logs stand as tall as their drawing, every block of every
# run is exact at 45 degrees, and the Battle Pyramid and Dome leave their
# fences to them.
.PHONY: verify-voxel-fences
VERIFY_HOST_CHECKS += verify-voxel-fences
verify-voxel-fences:
	"$(PYTHON)" -B tests/voxel_fence_test.py

# The Battle Frontier's outside (voxel_building_specs.py, voxel_props.py):
# every flag a card whose cloth plays the game's animation, the East's houses,
# the halls, arches and flowerbeds, the Pike's tail apart, all exact at 45
# degrees.
.PHONY: verify-voxel-frontier
VERIFY_HOST_CHECKS += verify-voxel-frontier
verify-voxel-frontier:
	"$(PYTHON)" -B tests/voxel_frontier_test.py

# The hand marks over the terraces (voxel_terraces.py "7. hand marks", the
# editor's mountain page): the piece a level gives, the runs, the ledges.
.PHONY: verify-voxel-terrace-marks
VERIFY_HOST_CHECKS += verify-voxel-terrace-marks
verify-voxel-terrace-marks:
	"$(PYTHON)" -B tests/voxel_terrace_marks_test.py

.PHONY: verify-pokedex-capture verify-voxel-dewford
VERIFY_HOST_CHECKS += verify-pokedex-capture verify-voxel-dewford
verify-pokedex-capture:
	"$(PYTHON)" -B tests/pokedex_capture_test.py --tree "$(ROOT)" --cc "$(HOSTCC)" --sanitize

verify-voxel-dewford:
	"$(PYTHON)" -B tests/voxel_dewford_test.py --tree "$(ROOT)"

# The game's own tables and berry clock, from the tree's sources.
.PHONY: verify-encounter-tables verify-berry-clock
VERIFY_HOST_CHECKS += verify-encounter-tables verify-berry-clock
verify-encounter-tables:
	"$(PYTHON)" -B tests/encounter_tables_test.py --tree "$(ROOT)"

verify-berry-clock:
	"$(PYTHON)" -B tests/berry_clock_test.py --tree "$(ROOT)" --cc "$(HOSTCC)"

# What the console builds of every map, checked by the engine's own code over
# the shipped data (scripts/voxel_engine_view.py check, tests/voxel_scene_dump.c):
# chunks that would refuse triangles, static models over their memory. A
# warning for now - the report is build/voxel_check.report.
VOXEL_SCENE_JOBS ?= 1
all: build/voxel_check.report
build/voxel_check.report: romfs/voxel/buildings.bin romfs/voxel/relief.bin romfs/voxel/regions.bin 		romfs/voxel/signposts.bin scripts/voxel_engine_view.py tests/voxel_scene_dump.c 		$(wildcard src/voxel/voxel_*.c) $(wildcard src/voxel/voxel_*.h)
	@mkdir -p $(@D)
	@"$(PYTHON)" scripts/voxel_engine_view.py check --jobs "$(VOXEL_SCENE_JOBS)" > $@ 2>&1 		&& echo "voxel check: ok" 		|| { echo "voxel check: WARNING, see $@"; grep -E "DROPS|OVER|failed" $@ || true; }

VERIFY_HOST_CHECKS += verify-largest-fit
.PHONY: verify-largest-fit
verify-largest-fit: build/largest_fit_test.exe
	./build/largest_fit_test.exe

build/largest_fit_test.exe: tests/largest_fit_test.c include/3ds_largest_fit.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude tests/largest_fit_test.c -o $@

VERIFY_HOST_CHECKS += verify-voxel-swoop
.PHONY: verify-voxel-swoop
verify-voxel-swoop: build/voxel_swoop_test.exe
	./build/voxel_swoop_test.exe

build/voxel_swoop_test.exe: tests/voxel_swoop_test.c src/voxel/voxel_swoop.c src/voxel/voxel_swoop.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Isrc/voxel tests/voxel_swoop_test.c src/voxel/voxel_swoop.c -o $@

VERIFY_HOST_CHECKS += verify-field-zoom
.PHONY: verify-field-zoom
verify-field-zoom: build/field_zoom_test.exe
	./build/field_zoom_test.exe

build/field_zoom_test.exe: tests/field_zoom_test.c src/3ds_field_zoom.c include/3ds_field_zoom.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude tests/field_zoom_test.c src/3ds_field_zoom.c -o $@ -lm

# This verifies the English pinned source data before the optional localization
# stage, as in the native CI verification jobs.
.PHONY: verify-split-trainer-moves
VERIFY_HOST_CHECKS += verify-split-trainer-moves
verify-split-trainer-moves:
	"$(PYTHON)" -B tests/split_trainer_moves_test.py --tree "$(ROOT)" --cc "$(HOSTCC)"

# The CI's runtime regressions, on this tree.
.PHONY: verify-runtime-regressions
VERIFY_HOST_CHECKS += verify-runtime-regressions
verify-runtime-regressions:
	"$(PYTHON)" -B tests/audio_regression_test.py --cc "$(HOSTCC)"
	"$(PYTHON)" -B tests/settings_matrix_test.py --cc "$(HOSTCC)" --tree "$(ROOT)"
	"$(PYTHON)" -B tests/video_transition_regression_test.py --cc "$(HOSTCC)"
	"$(PYTHON)" -B tests/resource_budget_test.py --cc "$(HOSTCC)"

.PHONY: verify-voxel-sprite-slots
VERIFY_HOST_CHECKS += verify-voxel-sprite-slots
verify-voxel-sprite-slots: build/voxel_sprite_slots_test.exe
	./build/voxel_sprite_slots_test.exe
	"$(PYTHON)" -B tests/voxel_sprite_filter_test.py --cc "$(HOSTCC)"

build/voxel_sprite_slots_test.exe: tests/voxel_sprite_slots_test.c src/voxel/voxel_sprite_slots.c src/voxel/voxel_sprite_slots.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Isrc/voxel tests/voxel_sprite_slots_test.c src/voxel/voxel_sprite_slots.c -o $@

.PHONY: verify-voxel-vertex-pack
VERIFY_HOST_CHECKS += verify-voxel-vertex-pack
verify-voxel-vertex-pack: build/voxel_vertex_pack_test$(EXESUFFIX)
	./build/voxel_vertex_pack_test$(EXESUFFIX)

build/voxel_vertex_pack_test$(EXESUFFIX): tests/voxel_vertex_pack_test.c src/voxel/voxel_vertex_pack.h src/voxel/voxel_mesh_builder.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel $< -lm -o $@

.PHONY: verify-voxel-stage
VERIFY_HOST_CHECKS += verify-voxel-stage
verify-voxel-stage: build/voxel_stage_test$(EXESUFFIX)
	./build/voxel_stage_test$(EXESUFFIX)

build/voxel_stage_test$(EXESUFFIX): tests/voxel_stage_test.c src/voxel/voxel_stage.inc \
		src/voxel/voxel_battle.h include/3ds_video.h include/ctr_battle_layout.h
	@mkdir -p $(@D)
	$(HOSTCC) -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/voxel $< -lm -o $@
