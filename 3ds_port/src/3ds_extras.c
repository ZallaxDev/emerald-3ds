/*
 * The optional settings of the ENHANCEMENTS and CHEATS pages of OPTIONS
 * (3ds_extras.h). Each feature adds its line to gCtrExtras and, for the game
 * code that reads it, a function below.
 */
#include <string.h>
#include "global.h"
#include "3ds_locale.h"
#include "3ds_locale_text.h"
#include "3ds_locale_chars.h"
#include "3ds_extras.h"
#include "3ds_status_immunity.h"
#ifdef CTR_STEREO_BATTLE
#include "3ds_stereo_mon.h"
#endif
#include "3ds_randomizer.h"
#include "3ds_nuzlocke_ui.h"
#include "3ds_platform.h"
#include "3ds_daynight.h"
#include "event_data.h"
#include "pokedex.h"
#include "3ds_textbox.h"
#include "pokemon.h"
#include "constants/pokedex.h"
#include "sound.h"
#include "characters.h"
#include "item.h"
#include "constants/item.h"
#include "constants/items.h"
#include "constants/songs.h"

const char *const gCtrExtrasOffOn[2] = {CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ"), CTR_TEXT("ON", "SÍ", "OUI", "SÌ", "SIM", "AN", "オン")};

static const char *const sDayNight[] = {CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ"), "AUTO"};
static const char *const sClockSpeeds[] = {"1X", "6X", "12X", "24X", "60X", "120X"};
/* SYNC CLOCK: the local clock and 1X again, bonus berry time kept; on disk
 * with the next in-game save, like any other progress. */
static const char *const sClockSync[] = {CTR_TEXT("SAVE TO KEEP", "GUARDA PARA FIJAR", "SAUVER P. GARDER", "SALVA PER TENERE", "SALVE P/ MANTER", "SPEICHERN NÖTIG", "セーブで ほぞん")};

static void SyncClock(void)
{
    PlaySE(CtrDayNight_SyncToConsole() ? SE_SUCCESS : SE_FAILURE);
}

static const char *const sTimedEncounters[] = {CTR_TEXT("ORIGINAL", "ORIGINAL", "ORIGINAL", "ORIGINALE", "ORIGINAL", "ORIGINAL", "オリジナル"),
                                               CTR_TEXT("TIMED", "POR HORARIO", "PAR HORAIRE", "PER ORARIO", "POR HORÁRIO", "NACH UHRZEIT", "じかんたい")};

static const char *const sExpShare[] = {CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ"), CTR_TEXT("GEN VI", "GEN. VI", "GÉN. VI", "GEN. VI", "GER. VI", "GEN. VI", "だい6せだい"), CTR_TEXT("BALANCED", "EQUILIBRADO", "ÉQUILIBRÉ", "BILANCIATO", "EQUILIBRADO", "AUSGEWOGEN", "バランス")};
static const char *const sVisibleWild[] = {CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ"), CTR_TEXT("FEW", "POCOS", "PEU", "POCHE", "POUCOS", "WENIGE", "すこし"), CTR_TEXT("SOME", "ALGUNOS", "MOYEN", "ALCUNE", "ALGUNS", "EINIGE", "ふつう"), CTR_TEXT("MANY", "MUCHOS", "BEAUCOUP", "MOLTE", "MUITOS", "VIELE", "たくさん")};
static const char *const sWildChase[] = {CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ"), CTR_TEXT("SOME", "ALGUNOS", "CERTAINS", "ALCUNI", "ALGUNS", "EINIGE", "ときどき"), CTR_TEXT("ALL", "TODOS", "TOUS", "TUTTI", "TODOS", "ALLE", "みんな")};
static const char *const sEncounterRate[] = {CTR_TEXT("NORMAL", "NORMAL", "NORMAL", "NORMALE", "NORMAL", "NORMAL", "ふつう"), CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ"), "1/4", "1/2", "2X"};
/* Fly in the voxel overworld (3ds_fly_sky.h): OFF is the GBA's Fly; CLOUDS
 * the camera's climb into the cloud and down out of it over the new map;
 * FULL that with the flight itself seen above the deck, the region's wild
 * flyers and weather, and the map's mark flying the route. */
static const char *const sFlyEnhanced[] = {CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ"), CTR_TEXT("CLOUDS", "NUBES", "NUAGES", "NUVOLE", "NUVENS", "WOLKEN", "くも"), CTR_TEXT("FULL", "COMPLETO", "COMPLET", "COMPLETO", "COMPLETO", "VOLL", "フル")};
static const char *const sShinyOdds[] = {"1/8192", "1/4096", "1/1024", "1/256", "1/64", CTR_TEXT("ALWAYS", "SIEMPRE", "TOUJOURS", "SEMPRE", "SEMPRE", "IMMER", "かならず")};
/* The voxel world per eye with the 3D slider (3ds_video.c): AUTO is on a
 * New 3DS only (the second pass costs an Old 3DS the frame), and how deep
 * the slider's full travel goes, in percent of the renderer's depth. Read
 * only with the voxel overworld on: a build without it has no cells for
 * them, and with it off they are greyed (CtrExtras_NeedsVoxel). */
#ifdef CTR_BATTLE_TAUNT
static const char *const sTauntModes[] = {
    CTR_TEXT("OFF", "NO", "NON", "NO", "NÃO", "AUS", "オフ"),
    CTR_TEXT("FOE", "RIVAL", "ADVERSE", "RIVALE", "RIVAL", "GEGNER", "あいて"),
    CTR_TEXT("YOURS", "TUYO", "ALLIÉ", "TUO", "SEU", "DEINS", "じぶん"),
    CTR_TEXT("BOTH", "AMBOS", "LES DEUX", "ENTRAMBI", "AMBOS", "BEIDE", "りょうほう")
};
#endif
static const char *const sVoxelSpriteFilter[] = {
    CTR_TEXT("PIXEL", "PÍXEL", "PIXEL", "PIXEL", "PIXEL", "PIXEL", "ピクセル"),
    CTR_TEXT("SMOOTH", "SUAVE", "LISSE", "MORBIDO", "SUAVE", "WEICH", "なめらか"),
    CTR_TEXT("SHARP", "NÍTIDO", "NET", "NITIDO", "NÍTIDO", "SCHARF", "くっきり")
};
static const char *const sVoxelStereo[] = {CTR_TEXT("AUTO", "AUTO", "AUTO", "AUTO", "AUTO", "AUTO", "オート"), CTR_TEXT("ON", "SÍ", "OUI", "SÌ", "SIM", "AN", "オン"), CTR_TEXT("OFF", "NO", "NON", "NO", "NENHUM", "AUS", "オフ")};
static const char *const sVoxelDepths[] = {"25%", "50%", "75%", "100%", "125%", "150%", "200%"};
static const char *const sFieldZooms[] = {"x1", "x2"};
/* By CTR_TEXTBOX_* (3ds_textbox.h). */
static const char *const sTextBoxes[] = {
    CTR_TEXT("CLASSIC", "CLÁSICO", "CLASSIQUE", "CLASSICO", "CLÁSSICO", "KLASSISCH", "クラシック"),
    CTR_TEXT("LIGHT", "CLARO", "CLAIR", "CHIARO", "CLARO", "HELL", "あかるい"),
    CTR_TEXT("DARK", "OSCURO", "SOMBRE", "SCURO", "ESCURO", "DUNKEL", "くらい"),
    CTR_TEXT("LIGHT GBA", "CLARO GBA", "CLAIR GBA", "CHIARO GBA", "CLARO GBA", "HELL GBA", "あかるい GBA"),
    CTR_TEXT("DARK GBA", "OSCURO GBA", "SOMBRE GBA", "SCURO GBA", "ESCURO GBA", "DUNKEL GBA", "くらい GBA"),
};
/*
 * SHADOW QUALITY: the voxel world's shadows as they always were (LOW), or cut
 * along the outline of what casts them (HIGH, voxel_lighting.c). Shown as
 * the console takes it - HIGH on a New 3DS until one is chosen, LOW on an
 * Old one (CtrSettings_VoxelShadowsHigh) - and kept as 1 (LOW) or 2 (HIGH).
 */
static const char *const sVoxelShadows[] = {CTR_TEXT("LOW", "BAJA", "BASSE", "BASSA", "BAIXA", "NIEDRIG", "ひくい"),
                                            CTR_TEXT("HIGH", "ALTA", "HAUTE", "ALTA", "ALTA", "HOCH", "たかい")};

static void VoxelShadowsStep(int direction)
{
    bool high = CtrSettings_VoxelShadowsHigh();

    (void)direction; /* two values: either way is the other */
    CtrSettings_VoxelShadowsHold(false);
    CtrSettings_SetInt("voxel_shadows", high ? 1 : 2);
}

static const u8 *VoxelShadowsText(void)
{
    static u8 text[24];

    CtrLocale_ToGame(text, sizeof(text), sVoxelShadows[CtrSettings_VoxelShadowsHigh() ? 1 : 0]);
    return text;
}
/*
 * Pokedex (CHEATS): the Hoenn Pokedex complete, the National Pokedex
 * unlocked, or complete (and unlocked): every Pokemon seen and caught. OPTIONS
 * is only open in the field; the player saves to keep it.
 */
static void SetDexSeenCaught(u16 national)
{
    GetSetPokedexFlag(national, FLAG_SET_SEEN);
    GetSetPokedexFlag(national, FLAG_SET_CAUGHT);
}

static void CompleteHoennDex(void)
{
    for (u16 hoenn = 1; hoenn <= HOENN_DEX_COUNT; hoenn++)
        SetDexSeenCaught(HoennToNationalOrder(hoenn));
    PlaySE(SE_SUCCESS);
}

static void UnlockNationalDex(void)
{
    EnableNationalPokedex();
    PlaySE(SE_SUCCESS);
}

static void CompleteNationalDex(void)
{
    EnableNationalPokedex();
    for (u16 national = 1; national <= NATIONAL_DEX_COUNT; national++)
        SetDexSeenCaught(national);
    PlaySE(SE_SUCCESS);
}

static const char *const sDexDone[] = {CTR_TEXT("TAP TO SET", "TOCA PARA ACTIVAR", "ACTIVER", "ATTIVA", "TOQUE P/ ATIVAR", "ANTIPPEN", "タッチで せってい")};
/*
 * Give items (CHEATS): a pocket, an item of it, a count, and GIVE puts them in
 * the bag (OPTIONS is only open in the field). The item steps through the
 * pocket's items in the game's order, skipping unused ids.
 */
static const char *const sGivePockets[] = {CTR_TEXT("ITEMS", "OBJETOS", "OBJETS", "OGGETTI", "ITENS", "ITEMS", "どうぐ"), CTR_TEXT("POKE BALLS", "POKé BALLS", "POKÉ BALLS", "POKé BALL", "POKé BOLAS", "POKé BÄLLE", "ボール"), CTR_TEXT("TMS & HMS", "MT Y MO", "CT ET CS", "MT E MN", "MTs E MOs", "TM & VM", "わざマシン"), CTR_TEXT("BERRIES", "BAYAS", "BAIES", "BACCHE", "FRUTAS", "BEEREN", "きのみ"), CTR_TEXT("KEY ITEMS", "OBJ. CLAVE", "OBJ. RARES", "STRUM. BASE", "ITENS CHAVE", "BASIS-ITEMS", "たいせつなもの")};
static const char *const sGiveCounts[] = {"1", "5", "10", "50", "99"};
static const u8 sGiveCountValues[] = {1, 5, 10, 50, 99};

static bool8 GiveItemUsable(u16 item, u8 pocket)
{
    u8 name[ITEM_NAME_LENGTH + 1];

    if (item == ITEM_NONE || item >= ITEMS_COUNT || GetPocketByItemId(item) != pocket)
        return FALSE;
    CopyItemName(item, name);
    return name[0] != CHAR_QUESTION_MARK && name[0] != EOS;
}

static u8 GivePocket(void)
{
    int pocket = CtrSettings_GetInt("give_pocket", 0);

    return POCKET_ITEMS + (pocket >= 0 && pocket < (int)ARRAY_COUNT(sGivePockets) ? pocket : 0);
}

/* The chosen item, or the pocket's first when that is not one of it. */
static u16 GiveItem(void)
{
    u16 item = CtrSettings_GetInt("give_item", ITEM_NONE);
    u8 pocket = GivePocket();

    if (GiveItemUsable(item, pocket))
        return item;
    for (item = 1; item < ITEMS_COUNT; item++)
        if (GiveItemUsable(item, pocket))
            return item;
    return ITEM_NONE;
}

static void GiveItemStep(int direction)
{
    u16 item = GiveItem();
    u8 pocket = GivePocket();

    if (item == ITEM_NONE)
        return;
    for (u16 tries = 0; tries < ITEMS_COUNT; tries++)
    {
        item = direction < 0 ? (item <= 1 ? ITEMS_COUNT - 1 : item - 1) : (item + 1 >= ITEMS_COUNT ? 1 : item + 1);
        if (GiveItemUsable(item, pocket))
            break;
    }
    CtrSettings_SetInt("give_item", item);
}

static const u8 *GiveItemText(void)
{
    static u8 name[ITEM_NAME_LENGTH + 1];
    u16 item = GiveItem();

    if (item == ITEM_NONE)
        name[0] = EOS;
    else
        CopyItemName(item, name);
    return name;
}

static void GiveItemsNow(void)
{
    u16 item = GiveItem();
    int count = CtrSettings_GetInt("give_count", 0);
    u16 quantity = sGiveCountValues[count >= 0 && count < (int)ARRAY_COUNT(sGiveCountValues) ? count : 0];

    /* Key items come one at a time. */
    if (GetPocketByItemId(item) == POCKET_KEY_ITEMS)
        quantity = 1;
    if (item != ITEM_NONE && CheckBagHasSpace(item, quantity) && AddBagItem(item, quantity))
        PlaySE(SE_SUCCESS);
    else
        PlaySE(SE_FAILURE);
}

static const char *const sGiveText[] = {CTR_TEXT("TAP TO GIVE", "TOCA PARA DAR", "DONNER", "DAI", "TOQUE P/ DAR", "GEBEN", "タッチで もらう")};
static const char *const sGiveOpenText[] = {CTR_TEXT("TAP TO OPEN", "TOCA PARA ABRIR", "OUVRIR", "APRI", "TOQUE P/ ABRIR", "ÖFFNEN", "タッチで ひらく")};
static const char *const sGiveBackText[] = {CTR_TEXT("BACK TO CHEATS", "VOLVER A TRUCOS", "RETOUR", "INDIETRO", "VOLTAR", "ZURÜCK", "チートに もどる")};

/* The cells have a screen of their own, opened from the first. */
static void GiveOpen(void)
{
    CtrExtras_ShowScreen(CTR_EXTRAS_CHEATS, 1);
}

static void GiveBack(void)
{
    CtrExtras_ShowScreen(CTR_EXTRAS_CHEATS, 0);
}

/*
 * Fast-forward's SPEED (1x, 1.5x, 2x, 3x, 4x; settings.txt speed=, ZR/ZL on a New 3DS):
 * with the tabs, a cell of ENHANCEMENTS rather than a seventh row of
 * SETTINGS.
 */
static void SpeedStep(int direction)
{
    CtrSettings_StepSpeed(direction, true);
}

static const u8 *SpeedText(void)
{
    static u8 text[6];
    int halves = CtrSettings_SpeedHalves();
    u8 *end = text;

    *end++ = CHAR_0 + halves / 2;
    if (halves & 1)
    {
        *end++ = CTR_CHAR_POINT;
        *end++ = CHAR_5;
    }
    *end++ = CHAR_x;
    *end = EOS;
    return text;
}

#ifdef CTR_STEREO_BATTLE
/* Original #68 battle planes are an opt-in enhancement, not a base-game
 * setting. Without a nonempty validated front or back pack, the whole tab
 * and its controls are hidden, not greyed or misleadingly enabled. */
static bool StereoPacksReady(void)
{
    return CtrStereoMon_Load() || CtrStereoMon_BacksHeader() != NULL;
}

static void StereoEnabledChanged(void)
{
    /* A player changing the option after boot can request the texture now.
     * If linear memory is insufficient, the original sprite path remains. */
    if (CtrStereoBattle_Enabled())
        CtrStereoBattle_Reserve();
}

#endif

/* Presence is tested when the bottom-screen OPTIONS list is assembled.
 * Keep all unrelated extras identical, including build configurations
 * without stereo support. */
bool CtrExtras_Available(const CtrExtra *extra)
{
#ifdef CTR_STEREO_BATTLE
    if (extra && extra->key
        && strcmp(extra->key, "battle_mon_3d") == 0)
        return StereoPacksReady();
#else
    (void)extra;
#endif
    return true;
}

const CtrExtra gCtrExtras[] =
{
    /* Features add their lines here. */
    /* The 2D field at twice its size (3ds_field_zoom.h). */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("2D ZOOM", "ZOOM 2D", "ZOOM 2D", "ZOOM 2D", "ZOOM 2D", "2D-ZOOM", "2D ズーム"), "field_zoom", 2, 0, sFieldZooms, NULL, NULL, NULL},
    /* The field's message box, larger (3ds_textbox.h). */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("TEXT BOX", "CUADRO DE TEXTO", "BOÎTE DE TEXTE", "RIQUADRO TESTO", "CAIXA DE TEXTO", "TEXTFELD", "メッセージ ウインドウ"), "text_box", CTR_TEXTBOX_STYLES, CTR_TEXTBOX_LIGHT, sTextBoxes, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("3D STEREO", "3D ESTÉREO", "3D STÉRÉO", "3D STEREO", "3D ESTÉREO", "3D-STEREO", "3D りったいし"), "voxel_stereo", 3, 0, sVoxelStereo, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("3D DEPTH", "PROFUNDIDAD 3D", "PROFONDEUR 3D", "PROFOND. 3D", "PROFUNDIDADE 3D", "3D-TIEFE", "3D おくゆき"), "voxel_depth", 7, 3, sVoxelDepths, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("SHADOW QUALITY", "CALIDAD DE SOMBRAS", "QUALITÉ OMBRES", "QUALITÀ OMBRE", "QUALID. SOMBRAS", "SCHATTENQUALITÄT", "かげの ひんしつ"), "voxel_shadows", 0, 0, sVoxelShadows, NULL, VoxelShadowsStep, VoxelShadowsText},
    /* The voxel world's sprites sampled smoothly (ctr_voxel.c, voxel_entities.c,
     * SPRITE FILTER): legacy nearest, smooth bilinear, or narrower sharp blending. */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("SPRITE FILTER", "FILTRO DE SPRITES", "FILTRE SPRITES", "FILTRO SPRITE", "FILTRO SPRITES", "SPRITE-FILTER", "スプライト フィルター"), "voxel_sprite_filter", 3, 0, sVoxelSpriteFilter, NULL, NULL, NULL},
#ifdef CTR_BATTLE_TAUNT
    {CTR_EXTRAS_OPTIONS, CTR_TEXT("IDLE TAUNTS", "PROVOCACIONES", "PROVOCATIONS", "PROVOCAZIONI", "PROVOCAÇÕES", "PROVOKATION", "ちょうはつ"), "battle_taunt", 4, 1, sTauntModes, NULL, NULL, NULL},
    /* A fainting Pokémon's picture winds down during its cry (3ds_battle_taunt.c). */
    {CTR_EXTRAS_OPTIONS, CTR_TEXT("SLOW FAINT", "DEBILIT. LENTO", "K.O. LENT", "K.O. LENTO", "DESMAIO LENTO", "LANGSAMES K.O.", "ゆっくり ひんし"), "battle_slow_faint", 2, 1, gCtrExtrasOffOn, NULL, NULL, NULL},
#endif
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("SPEED EFFECTS", "EFECTOS VELOC.", "EFFETS VITESSE", "EFFETTI VELOC.", "EFEITOS VELOC.", "TEMPO-EFFEKTE", "スピード こうか"), "battle_speed_fx", 2, 1, gCtrExtrasOffOn, NULL, NULL, NULL},
#ifdef CTR_STEREO_BATTLE
    /* Optional #68 stereoscopic Pokémon depth planes. These rows are present
     * only in a developer build with valid depth packs; OFF by default. */
    {CTR_EXTRAS_OPTIONS, CTR_TEXT("3D POKÉMON", "POKÉMON 3D", "POKÉMON 3D", "POKÉMON 3D", "POKÉMON 3D", "3D-POKÉMON", "3D ポケモン"), "battle_mon_3d", 2, 0, gCtrExtrasOffOn, StereoEnabledChanged, NULL, NULL},
#endif
    /* Keep console timing by default; OFF restores Emerald's zero boot seed. */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_OPTIONS, 1), CTR_TEXT("RANDOM BOOT SEED", "SEMILLA ALEATORIA", "GRAINE ALÉATOIRE", "SEME CASUALE", "SEMENTE ALEAT.", "ZUFALLSSTARTWERT", "きどうじの たね"), CTR_BOOT_SEED_KEY, 2, 1, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("SPEED", "VELOC. JUEGO", "VITESSE", "VELOCITÀ", "VELOCIDADE", "TEMPO", "スピード"), "speed", 0, 0, NULL, NULL, SpeedStep, SpeedText},
    /* The game and the music keep real time on a slow frame; the sound
     * engine mixes on the DSP's clock (3ds_platform.c, 3ds_audio.c). */
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("REAL-TIME PACING", "RITMO REAL", "RYTHME RÉEL", "RITMO REALE", "RITMO REAL", "ECHTZEIT-TAKT", "リアルタイム"), "audio_clock", 2, 1, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("EXP FOR CATCHING", "EXP AL CAPTURAR", "EXP. CAPTURE", "ESP. CATTURA", "EXP. POR CAPTURA", "EP BEIM FANGEN", "つかまえて けいけんち"), "exp_catch", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("PARTY EXP SHARE", "EXP TODO EQUIPO", "MULTI EXP.", "CONDIV. ESP.", "EXP. PARA EQUIPE", "EP FÜR TEAM", "みんなに けいけんち"), "exp_share", 3, 0, sExpShare, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("TRADE EVO LV. 40", "EVOL. INTERC. N40", "ÉVOL. NIV. 40", "SCAMBIO LIV. 40", "EVO. TROCA NV. 40", "TAUSCH-ENTW. LV.40", "つうしん しんか Lv40"), "trade_evo", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("HMS WITHOUT MOVE", "MO SIN APRENDER", "CS SANS CAP.", "MN SENZA MOSSA", "MOS SEM GOLPE", "VM OHNE ATTACKE", "ひでんわざ なしで"), "field_hms", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* Who is talking, on a tag over the message box (3ds_npc_names.c). */
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("NPC NAMES", "NOMBRES DE PNJ", "NOMS DES PNJ", "NOMI DEI PNG", "NOMES DOS NPCS", "NPC-NAMEN", "はなしての なまえ"), "npc_names", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("VISIBLE WILD", "SALVAJES VISIBLES", "SAUV. VISIBLES", "SELV. VISIBILI", "SELVAGEM VISÍVEL", "WILDE SICHTBAR", "やせいが みえる"), "visible_wild", 4, 0, sVisibleWild, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("WILD CHASE", "PERSECUCIÓN", "POURSUITE", "INSEGUIMENTO", "SELV. BRAVOS", "VERFOLGUNG", "おいかけてくる"), "wild_chase", 3, 1, sWildChase, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("IVS AND EVS", "IV Y EV", "IV ET EV", "IV ED EV", "IVS E EVS", "IS UND FP", "こたいち どりょくち"), "ivs_evs", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("REPEL PROMPT", "AVISO REPELENTE", "RAPPEL REPOUSSE", "AVVISO REPELL.", "AVISO REPELENTE", "SCHUTZ-HINWEIS", "むしよけ かくにん"), "repel_prompt", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("INFINITE TMS", "MT INFINITAS", "CT INFINIES", "MT INFINITE", "MTS INFINITAS", "ENDLOSE TMS", "わざマシン むげん"), "infinite_tms", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* The Move Relearner's list from a Pokémon's menu, and an HM's move given
     * up as any other (party_menu.c, move_relearner.c, pokemon.c). */
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("RELEARN MOVES", "RECORDAR MOVIM.", "RAPPEL CAPAC.", "RICORDA MOSSE", "RELEMBRAR GOLPES", "ATT. ERINNERN", "わざ おもいだし"), "relearn_moves", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("FORGET HMS", "OLVIDAR MO", "OUBLIER LES CS", "SCORDA MN", "ESQUECER MOS", "VM VERLERNEN", "ひでんわざ わすれ"), "forget_hms", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("RELEARN MORE", "RECORDAR MÁS", "RAPPEL ÉTENDU", "RICORDA DI PIÙ", "RELEMBRAR MAIS", "MEHR ERINNERN", "もっと おもいだす"), "relearn_more", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("RUN INDOORS", "CORRER DENTRO", "COURSE INTÉR.", "CORRI DENTRO", "CORRER DENTRO", "DRINNEN RENNEN", "へやでも はしる"), "run_indoors", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("REMOTE PC", "PC A DISTANCIA", "PC À DISTANCE", "PC REMOTO", "PC REMOTO", "FERN-PC", "どこでもPC"), "remote_pc", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* The game's own menus and rules, as later games have them (item_menu.c,
     * item.c, party_menu.c, field_control_avatar.c, battle_script_commands.c). */
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("SORT BAG", "ORDENAR BOLSA", "TRIER LE SAC", "ORDINA BORSA", "ORGANIZAR BOLSA", "BEUTEL SORTIEREN", "バッグ せいとん"), "bag_sort", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("MORE REGISTERED", "MÁS REGISTRADOS", "PLUS D'ENREG.", "PIÙ REGISTRATI", "MAIS REGISTRADOS", "MEHR REGISTR.", "とうろく 4つ"), "more_registered", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("RENAME POKÉMON", "MOTE EN EL MENÚ", "SURNOM AU MENU", "NOME DAL MENU", "APELIDO NO MENU", "SPITZNAME ÄNDERN", "ニックネーム へんこう"), "rename_mon", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("NO FIELD POISON", "MAPA SIN VENENO", "POISON: COMBAT", "NO VELENO MAPPA", "MAPA SEM VENENO", "GIFT NUR IM KAMPF", "どく せんとうだけ"), "no_field_poison", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("SWAP ON CATCH", "CAMBIO CAPTURA", "ÉCHANGE CAPT.", "SCAMBIO CATTURA", "TROCA NA CAPTURA", "TAUSCH B. FANG", "つかまえて いれかえ"), "catch_swap", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* Held items: moved between the party's, kept when a mon is released, told
     * when found (party_menu.c, pokemon_storage_system.c,
     * battle_script_commands.c); the berries planted, on the map
     * (3ds_bottom_snapshot.inc); the calls of the walk (match_call.c). */
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("MOVE HELD ITEMS", "MOVER OBJETOS", "ÉCHANGER OBJETS", "SPOSTA STRUMENTI", "TROCAR ITENS", "ITEMS TAUSCHEN", "どうぐの いれかえ"), "move_item", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("KEEP FREED ITEM", "OBJETO AL SOLTAR", "OBJET RELÂCHÉ", "STRUM. LIBERATO", "ITEM AO SOLTAR", "ITEM BEIM FREIL.", "にがすとき どうぐ"), "release_item", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("PICKUP NOTICE", "AVISO RECOGIDA", "AVIS RAMASSAGE", "AVVISO RACCOLTA", "AVISO DE PEGAR", "MITNAHME-INFO", "ものひろい つうち"), "pickup_notice", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("BERRY LIST", "LISTA DE BAYAS", "LISTE DES BAIES", "LISTA BACCHE", "LISTA DE FRUTAS", "BEERENLISTE", "きのみ リスト"), "berry_list", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("NO CHAT CALLS", "SIN LLAMADAS", "SANS APPELS", "NIENTE CHIAMATE", "SEM LIGAÇÕES", "KEINE ANRUFE", "でんわ なし"), "no_match_calls", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* What the battle menus tell on top of the game's (3ds_bottom_battleinfo.inc). */
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("MOVE EFFECT", "EFICACIA", "EFFICACITÉ", "EFFICACIA", "EFICÁCIA", "EFFEKTIVITÄT", "わざの こうか"), "move_effect", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("STAT CHANGES", "CAMBIOS CARACT.", "CHANG. STATS", "MODIF. STAT.", "MUDANÇAS ATRIB.", "STATUSÄNDER.", "のうりょく へんか"), "stat_changes", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("WEATHER, TURNS", "CLIMA Y TURNOS", "MÉTÉO, TOURS", "METEO E TURNI", "CLIMA E TURNOS", "WETTER, RUNDEN", "てんきと ターン"), "battle_turns", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* Moves physical or special by their own category, as from Gen IV on
     * (pokemon.c, MoveSplitEnabled). */
    {CTR_EXTRAS_ENHANCEMENTS, CTR_TEXT("PHYS/SPEC SPLIT", "FÍSICO / ESPECIAL", "PHYS./SPÉC.", "FIS./SPEC.", "FÍS./ESP.", "PHYS./SPEZ.", "ぶつり/とくしゅ"), "move_split", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("STATUS IMMUNITY", "INMUN. ESTADOS", "IMMUN. STATUTS", "IMMUN. STATI", "IMUN. STATUS", "STATUS-IMMUNITÄT", "じょうたい むこう"), CTR_STATUS_IMMUNITY_KEY, 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("WILD ENCOUNTERS", "ENC. SALVAJES", "RENCONTRES", "INCONTRI", "ENCONTROS SELV.", "WILDE BEGEGN.", "やせいの でかた"), "encounter_rate", 5, 0, sEncounterRate, NULL, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("SHINY ODDS", "PROB. VARIOCOLOR", "CHROMATIQUES", "PROB. SHINY", "CHANCE SHINY", "SHINY-CHANCE", "いろちがい"), "shiny_odds", 6, 0, sShinyOdds, NULL, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("ALWAYS CATCH", "CAPTURA SEGURA", "CAPTURE SÛRE", "CATTURA SICURA", "CAPTURA GARANTIDA", "IMMER FANGEN", "かならず つかまる"), "always_catch", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("INSTANT VICTORY", "VICTORIA INSTANT.", "VICTOIRE IMM.", "VITT. IMM.", "VITÓRIA IMEDIATA", "SOFORTSIEG", "すぐに かつ"), "instant_victory", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("FAST EGGS", "HUEVOS RÁPIDOS", "OEUFS RAPIDES", "UOVA VELOCI", "OVOS RÁPIDOS", "SCHNELLE EIER", "タマゴが はやい"), "fast_eggs", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("INFINITE MONEY", "DINERO INFINITO", "ARGENT INFINI", "SOLDI INFINITI", "DINHEIRO INFINITO", "ENDLOS GELD", "おかね むげん"), "infinite_money", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("HOENN DEX FULL", "DEX HOENN LLENA", "DEX HOENN PLEIN", "DEX HOENN PIENO", "DEX HOENN COMPL.", "HOENN-DEX VOLL", "ホウエンずかん かんせい"), "dex_hoenn", 0, 0, sDexDone, CompleteHoennDex, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("NATIONAL DEX ON", "DEX NACIONAL ACT.", "DEX NAT. ACTIF", "DEX NAZ. ATTIVO", "ATIVAR DEX NAC.", "NAT. DEX AN", "ぜんこくずかん オン"), "dex_national_on", 0, 0, sDexDone, UnlockNationalDex, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("NATIONAL DEX FULL", "DEX NACIONAL LLENA", "DEX NAT. PLEIN", "DEX NAZ. PIENO", "DEX NAC. COMPLETA", "NAT. DEX VOLL", "ぜんこくずかん かんせい"), "dex_national", 0, 0, sDexDone, CompleteNationalDex, NULL, NULL},
    {CTR_EXTRAS_CHEATS, CTR_TEXT("GIVE ITEMS", "DAR OBJETOS", "DONNER OBJETS", "DAI OGGETTI", "DAR ITENS", "ITEMS GEBEN", "どうぐを もらう"), "give_open", 0, 0, sGiveOpenText, GiveOpen, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_CHEATS, 1), CTR_TEXT("GIVE ITEMS", "DAR OBJETOS", "DONNER OBJETS", "DAI OGGETTI", "DAR ITENS", "ITEMS GEBEN", "どうぐを もらう"), "give_back", 0, 0, sGiveBackText, GiveBack, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_CHEATS, 1), CTR_TEXT("POCKET", "BOLSILLO", "POCHE", "TASCA", "BOLSO", "TASCHE", "ポケット"), "give_pocket", 5, 0, sGivePockets, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_CHEATS, 1), CTR_TEXT("ITEM", "OBJETO", "OBJET", "OGGETTO", "ITEM", "ITEM", "どうぐ"), "give_item", 0, 0, NULL, NULL, GiveItemStep, GiveItemText},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_CHEATS, 1), CTR_TEXT("HOW MANY", "CANTIDAD", "QUANTITÉ", "QUANTI", "QUANTIDADE", "ANZAHL", "いくつ"), "give_count", 5, 0, sGiveCounts, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_CHEATS, 1), CTR_TEXT("GIVE", "DAR", "DONNER", "DAI", "DAR", "GEBEN", "もらう"), "give_now", 0, 0, sGiveText, GiveItemsNow, NULL, NULL},
    /* The clock (3ds_daynight.c): outdoor light by the hour, its speed, the
     * wild Pokémon of the hour (3ds_encounters.c) and the bottom screen's
     * clock. ENHANCEMENTS is full, twelve cells a screen: its second. */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("DAY / NIGHT", "DÍA / NOCHE", "JOUR / NUIT", "GIORNO / NOTTE", "DIA / NOITE", "TAG / NACHT", "ひると よる"), "day_night", 2, 0, sDayNight, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("CLOCK SPEED", "VELOC. RELOJ", "VITESSE HORLOGE", "VELOC. OROLOGIO", "VELOC. RELÓGIO", "UHR-TEMPO", "とけいの はやさ"), "clock_speed", CTR_DAYNIGHT_SPEED_COUNT, 0, sClockSpeeds, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("SYNC CLOCK", "SINCR. RELOJ", "SYNCHRO HORLOGE", "SINCR. OROLOGIO", "SINCR. RELÓGIO", "UHR SYNCHR.", "とけいを あわせる"), "clock_sync", 0, 0, sClockSync, SyncClock, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("WILD POKEMON", "POKéMON SALV.", "POKÉMON SAUV.", "POKéMON SELV.", "POKéMON SELV.", "WILDE POKéMON", "やせいの ポケモン"), "timed_encounters", 2, 0, sTimedEncounters, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("SHOW CLOCK SPEED", "VER VELOC. RELOJ", "VOIR VIT. HORLOGE", "MOSTRA VEL. OROL.", "VER VELOC. RELÓGIO", "UHR-TEMPO ZEIGEN", "とけいの はやさ ひょうじ"), "show_clock", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* The lead Pokémon walking behind the player, on HGSS's sprites from the
     * data pack (src/follower_mon.c). */
    /* The party menu, the bag, the trainer card and the Pokédex as the game
     * draws them, in a window of the bottom screen, instead of the bottom
     * screen's own (3ds_bottom_game.inc). */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("CLASSIC MENUS", "MENÚS CLÁSICOS", "MENUS CLASSIQ.", "MENU CLASSICI", "MENUS CLÁSSICOS", "KLASS. MENÜS", "むかしの メニュー"), "classic_menus", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* #202: browse the party on the lower screen while the field keeps running.
     * Only ACTIONS hands off to the original party menu. Disabled by default. */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("LIVE PARTY", "EQUIPO EN VIVO", "ÉQUIPE DIRECT", "SQUADRA LIVE", "EQUIPE AO VIVO", "TEAM LIVE", "ライブてもち"), "live_party", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("LIVE BAG", "MOCHILA LIVE", "SAC EN DIRECT", "BORSA LIVE", "BOLSA AO VIVO", "BEUTEL LIVE", "ライブバッグ"), "live_bag", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("FOLLOWER", "ACOMPAÑANTE", "COMPAGNON", "COMPAGNO", "COMPANHEIRO", "BEGLEITER", "つれあるき"), "follower", 2, 0, gCtrExtrasOffOn, NULL, NULL, NULL},
    /* Fly soars across the open sky between the climb into the cloud and
     * the descent, with the region's flying Pokémon (3ds_fly_sky.c); off,
     * the flight stays inside the cloud. */
    {CTR_EXTRAS_SCREEN(CTR_EXTRAS_ENHANCEMENTS, 1), CTR_TEXT("ENHANCED FLYING", "VUELO MEJORADO", "VOL AMÉLIORÉ", "VOLO MIGLIORATO", "VOO MELHORADO", "ERWEITERT FLIEGEN", "ひこう えんしゅつ"), "fly_enhanced", 3, 0, sFlyEnhanced, NULL, NULL, NULL},

#include "3ds_nuzlocke_extras.inc"
#include "3ds_randomizer_extras.inc"
    #include "3ds_field_qol_extras.inc"
    {0},
};

/* The last line only keeps the array from being empty. */
const unsigned gCtrExtraCount = ARRAY_COUNT(gCtrExtras) - 1;

int CtrExtras_Value(const CtrExtra *extra)
{
#ifdef CTR_STEREO_BATTLE
    /* Keep the saved preference for the next launch, but report the actual
     * flat fallback instead of a misleading ON after an allocation failure. */
    if (strcmp(extra->key, "battle_mon_3d") == 0 && CtrStereoBattle_TextureFailed())
        return 0;
#endif
    int value = CtrSettings_GetInt(extra->key, extra->fallback);

    return value >= 0 && value < extra->count ? value : extra->fallback;
}

/* One step either way, wrapping round like the game's options; an action
 * runs instead. */
void CtrExtras_Step(const CtrExtra *extra, int direction)
{
    if (extra->count == 0)
    {
        if (extra->act)
            extra->act();
        return;
    }
    CtrSettings_SetInt(extra->key, (CtrExtras_Value(extra) + (direction < 0 ? extra->count - 1 : 1)) % extra->count);
    if (extra->act)
        extra->act();
}

int CtrExtras_Get(const char *key)
{
    for (unsigned i = 0; i < gCtrExtraCount; ++i)
        if (strcmp(gCtrExtras[i].key, key) == 0)
            return CtrExtras_Value(&gCtrExtras[i]);
    return 0;
}

bool CtrExtras_NeedsVoxel(const CtrExtra *extra)
{
    /* SPEED EFFECTS: the voxel battle's entrance (video/bworld.inc). */
    return extra->values == sVoxelStereo || extra->values == sVoxelDepths || extra->values == sVoxelShadows
        || strcmp(extra->key, "voxel_sprite_filter") == 0 || strcmp(extra->key, "battle_speed_fx") == 0;
}
