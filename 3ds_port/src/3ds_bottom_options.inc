/*
 * OPTIONS (included by 3ds_bottom_ui.c, after 3ds_bottom_field.inc): the
 * game's options, the port's and the extras (3ds_extras.h) sorted into
 * categories (the tabs on top) and groups (the tabs under them), six rows a
 * group on a cream panel. A row is a toggle (OFF | ON, the live half an
 * emerald plate), a value between arrows, an action on a slate plate, or a
 * line of information.
 *
 * Rows name the extra they show by its settings key: one not in this build
 * (a feature compiled out) is left out, and a group or a category left with
 * nothing is too. The extras' own screens (GIVE ITEMS, the randomizer, the
 * Nuzlocke tracker's) are groups here, or the NUZLOCKE section; their
 * open/back cells are not shown.
 */

enum { ROW_GAME, ROW_EXTRA, ROW_INFO };
enum { KIND_TOGGLE, KIND_VALUE, KIND_ACTION, KIND_INFO };

typedef struct
{
    u8 type;            /* ROW_* */
    u8 game;            /* ROW_GAME: OPT_* */
    const char *key;    /* ROW_EXTRA: the extra's settings key */
    const char *label;  /* ROW_GAME, ROW_INFO: its label; an extra has its own name */
    bool8 confirm;      /* an action that asks first (it cannot be undone once saved) */
} OptRowDef;

typedef struct
{
    const char *name;
    const OptRowDef *rows;
    u8 count;
} OptGroupDef;

typedef struct
{
    const char *name;
    const OptGroupDef *groups;
    u8 count;
} OptCatDef;

#define GAME_ROW(opt, label) {ROW_GAME, opt, NULL, label, FALSE}
#define EXTRA_ROW(key) {ROW_EXTRA, 0, key, NULL, FALSE}
#define CONFIRM_ROW(key) {ROW_EXTRA, 0, key, NULL, TRUE}
#define GROUP(name, rows) {name, rows, ARRAY_COUNT(rows)}

/* The cartridge's six, together, in its order. */
static const OptRowDef sRowsBasics[] = {
    GAME_ROW(OPT_TEXT_SPEED, CTR_TEXT("TEXT SPEED", "VELOC. TEXTO", "VIT. TEXTE", "VEL. TESTO", "VELOC. TEXTO", "TEXT-TEMPO", "はなしの はやさ")),
    GAME_ROW(OPT_BATTLE_SCENE, CTR_TEXT("BATTLE SCENE", "ANIM. COMBATE", "ANIM. COMBAT", "ANIM. LOTTA", "ANIM. BATALHA", "KAMPFANIMAT.", "せんとうアニメ")),
    GAME_ROW(OPT_BATTLE_STYLE, CTR_TEXT("BATTLE STYLE", "ESTILO COMBATE", "STYLE COMBAT", "STILE LOTTA", "ESTILO BATALHA", "KAMPFSTIL", "しあいの ルール")),
    GAME_ROW(OPT_SOUND, CTR_TEXT("SOUND", "SONIDO", "SON", "AUDIO", "SOM", "TON", "サウンド")),
    GAME_ROW(OPT_BUTTON_MODE, CTR_TEXT("BUTTON MODE", "MODO BOTONES", "MODE TOUCHES", "MODO TASTI", "MODO BOTÕES", "TASTEN", "ボタンモード")),
    GAME_ROW(OPT_FRAME, CTR_TEXT("FRAME", "MARCO", "CADRE", "CORNICE", "MOLDURA", "RAHMEN", "ウインドウ")),
};
/* How this screen's menus look and work. */
static const OptRowDef sRowsMenus[] = {
    EXTRA_ROW("classic_menus"),
    EXTRA_ROW("live_party"),
    EXTRA_ROW("live_bag"),
    EXTRA_ROW("bag_sort"),
    EXTRA_ROW("more_registered"),
    EXTRA_ROW("rename_mon"),
};
/* The held items and the berries. */
static const OptRowDef sRowsHeld[] = {
    EXTRA_ROW("move_item"),
    EXTRA_ROW("release_item"),
    EXTRA_ROW("pickup_notice"),
    EXTRA_ROW("berry_list"),
};
static const OptRowDef sRowsSystem[] = {
    EXTRA_ROW("speed"),
    EXTRA_ROW("audio_clock"),
    EXTRA_ROW(CTR_BOOT_SEED_KEY),
#ifdef CTR_RA_PREVIEW
    EXTRA_ROW("ra_preview"), /* vault actions live in this popup */
#endif
    GAME_ROW(OPT_FPS, CTR_TEXT("SHOW FPS", "MOSTRAR FPS", "AFFICH. FPS", "MOSTRA FPS", "MOSTRAR FPS", "FPS ZEIGEN", "FPS ひょうじ")),
    EXTRA_ROW("field_zoom"),
};
/* 3D: everything the voxel world needs, its switch first. */
static const OptRowDef sRowsCamera[] = {
    GAME_ROW(OPT_VOXEL, "VOXEL 3D"),
    GAME_ROW(OPT_VOXEL_PITCH, CTR_TEXT("3D ANGLE", "ÁNGULO 3D", "ANGLE 3D", "ANGOLO 3D", "ÂNGULO 3D", "3D-WINKEL", "3D アングル")),
    GAME_ROW(OPT_VOXEL_ZOOM, CTR_TEXT("3D ZOOM", "ZOOM 3D", "ZOOM 3D", "ZOOM 3D", "ZOOM 3D", "3D-ZOOM", "3D ズーム")),
    GAME_ROW(OPT_VOXEL_BLUR, CTR_TEXT("3D BLUR", "DESENFOQUE 3D", "FLOU 3D", "SFOC. 3D", "DESFOQUE 3D", "3D-UNSCHÄRFE", "3D ぼかし")),
};
static const OptRowDef sRowsPicture[] = {
    EXTRA_ROW("voxel_stereo"),
    EXTRA_ROW("voxel_depth"),
    EXTRA_ROW("voxel_shadows"),
    EXTRA_ROW("voxel_sprite_filter"),
};
static const OptRowDef sRowsEffects[] = {
    GAME_ROW(OPT_VOXEL_BATTLE, CTR_TEXT("3D BATTLE", "COMBATE 3D", "COMBAT 3D", "BATTAGLIA 3D", "BATALHA 3D", "3D-KAMPF", "3D バトル")),
    EXTRA_ROW("battle_speed_fx"),
#ifdef CTR_BATTLE_TAUNT
    EXTRA_ROW("battle_taunt"),
    EXTRA_ROW("battle_slow_faint"),
#endif
    EXTRA_ROW("fly_enhanced"),
};
#ifdef CTR_STEREO_BATTLE
/* The battle's Pokémon in depth planes (3ds_stereo_battle.c), experimental:
 * the rows the panel leaves free say so, in red (DrawStereoNote). */
static const OptRowDef sRowsStereo[] = {
    EXTRA_ROW("battle_mon_3d"),
};
#endif
static const OptRowDef sRowsField[] = {
    EXTRA_ROW("visible_wild"),
    EXTRA_ROW("wild_chase"),
    EXTRA_ROW("follower"),
    EXTRA_ROW("run_indoors"),
    EXTRA_ROW("field_hms"),
#if GAME_LANGUAGE != LANGUAGE_JAPANESE
    EXTRA_ROW("npc_names"),
#endif
};
static const OptRowDef sRowsHelpers[] = {
    EXTRA_ROW("map_encounters"),
    EXTRA_ROW("repel_steps"),
    EXTRA_ROW("repel_prompt"),
    EXTRA_ROW("remote_pc"),
    EXTRA_ROW("stat_changes"),
    EXTRA_ROW("battle_turns"),
};
static const OptRowDef sRowsMoves[] = {
    EXTRA_ROW("relearn_moves"),
    EXTRA_ROW("relearn_more"),
    EXTRA_ROW("forget_hms"),
    EXTRA_ROW("move_effect"),
    EXTRA_ROW("status_immunity"),
};
static const OptRowDef sRowsClock[] = {
    EXTRA_ROW("day_night"),
    EXTRA_ROW("clock_speed"),
    EXTRA_ROW("show_clock"),
    EXTRA_ROW("timed_encounters"),
    EXTRA_ROW("clock_notice"),
    EXTRA_ROW("clock_sync"),
};
static const OptRowDef sRowsRules[] = {
    EXTRA_ROW("move_split"),
    EXTRA_ROW("ivs_evs"),
    EXTRA_ROW("infinite_tms"),
    EXTRA_ROW("no_field_poison"),
    EXTRA_ROW("catch_swap"),
    EXTRA_ROW("no_match_calls"),
};
static const OptRowDef sRowsExp[] = {
    EXTRA_ROW("exp_catch"),
    EXTRA_ROW("exp_share"),
    EXTRA_ROW("trade_evo"),
};
static const OptRowDef sRowsNuzlocke[] = {
    EXTRA_ROW(CTR_NUZLOCKE_KEY),
    {ROW_INFO, 0, NULL, CTR_TEXT("MENU IN THE BAR", "MENÚ EN LA BARRA", "MENU : LA BARRE", "MENU NELLA BARRA", "MENU NA BARRA", "MENÜ IN LEISTE", "バーに メニュー"), FALSE},
};
static const OptRowDef sRowsRandom[] = {
    EXTRA_ROW("rand_wild"),
    EXTRA_ROW("rand_starters"),
    EXTRA_ROW("rand_trainers"),
    EXTRA_ROW("rand_seed"),
    EXTRA_ROW("rand_new_seed"),
};
static const OptRowDef sRowsCatch[] = {
    EXTRA_ROW("encounter_rate"),
    EXTRA_ROW("shiny_odds"),
    EXTRA_ROW("always_catch"),
};
static const OptRowDef sRowsPerks[] = {
    EXTRA_ROW("instant_victory"),
    EXTRA_ROW("fast_eggs"),
    EXTRA_ROW("infinite_money"),
};
/* Each asks first: saved, it cannot be undone. */
static const OptRowDef sRowsDex[] = {
    CONFIRM_ROW("dex_hoenn"),
    CONFIRM_ROW("dex_national_on"),
    CONFIRM_ROW("dex_national"),
};
static const OptRowDef sRowsItems[] = {
    EXTRA_ROW("give_pocket"),
    EXTRA_ROW("give_item"),
    EXTRA_ROW("give_count"),
    EXTRA_ROW("give_now"),
};

static const OptGroupDef sGroupsGeneral[] = {
    GROUP(CTR_TEXT("BASICS", "BÁSICAS", "DE BASE", "BASE", "BÁSICAS", "BASIS", "きほん"), sRowsBasics),
    GROUP(CTR_TEXT("MENUS", "MENÚS", "MENUS", "MENU", "MENUS", "MENÜS", "メニュー"), sRowsMenus),
    GROUP(CTR_TEXT("ITEMS", "OBJETOS", "OBJETS", "OGGETTI", "ITENS", "ITEMS", "どうぐ"), sRowsHeld),
    GROUP(CTR_TEXT("SYSTEM", "SISTEMA", "SYSTÈME", "SISTEMA", "SISTEMA", "SYSTEM", "システム"), sRowsSystem),
};
static const OptGroupDef sGroups3d[] = {
    GROUP(CTR_TEXT("CAMERA", "CÁMARA", "CAMÉRA", "CAMERA", "CÂMERA", "KAMERA", "カメラ"), sRowsCamera),
    GROUP(CTR_TEXT("PICTURE", "IMAGEN", "IMAGE", "IMMAGINE", "IMAGEM", "BILD", "がしつ"), sRowsPicture),
    GROUP(CTR_TEXT("EFFECTS", "EFECTOS", "EFFETS", "EFFETTI", "EFEITOS", "EFFEKTE", "えんしゅつ"), sRowsEffects),
#ifdef CTR_STEREO_BATTLE
    GROUP(CTR_TEXT("POKéMON", "POKéMON", "POKéMON", "POKéMON", "POKéMON", "POKéMON", "ポケモン"), sRowsStereo),
#endif
};
static const OptGroupDef sGroupsWorld[] = {
    GROUP(CTR_TEXT("FIELD", "CAMPO", "TERRAIN", "CAMPO", "CAMPO", "FELD", "フィールド"), sRowsField),
    GROUP(CTR_TEXT("HELPERS", "AYUDAS", "AIDES", "AIUTI", "AJUDAS", "HILFEN", "べんり"), sRowsHelpers),
    GROUP(CTR_TEXT("MOVES", "MOVIM.", "CAPACITÉS", "MOSSE", "GOLPES", "ATTACKEN", "わざ"), sRowsMoves),
    GROUP(CTR_TEXT("CLOCK", "RELOJ", "HORLOGE", "OROLOGIO", "RELÓGIO", "UHR", "とけい"), sRowsClock),
};
static const OptGroupDef sGroupsGame[] = {
    GROUP(CTR_TEXT("RULES", "REGLAS", "RÈGLES", "REGOLE", "REGRAS", "REGELN", "ルール"), sRowsRules),
    GROUP(CTR_TEXT("EXP", "EXP", "EXP.", "ESP.", "EXP", "EP", "けいけんち"), sRowsExp),
    GROUP("NUZLOCKE", sRowsNuzlocke),
    GROUP(CTR_TEXT("RANDOMIZER", "ALEATORIO", "ALÉATOIRE", "CASUALE", "ALEATÓRIO", "ZUFALL", "ランダム"), sRowsRandom),
};
static const OptGroupDef sGroupsCheats[] = {
    GROUP(CTR_TEXT("CATCHING", "CAPTURA", "CAPTURE", "CATTURA", "CAPTURA", "FANGEN", "ほかく"), sRowsCatch),
    GROUP(CTR_TEXT("PERKS", "VENTAJAS", "BONUS", "VANTAGGI", "VANTAGENS", "BONI", "とくてん"), sRowsPerks),
    GROUP("POKéDEX", sRowsDex),
    GROUP(CTR_TEXT("ITEMS", "OBJETOS", "OBJETS", "OGGETTI", "ITENS", "ITEMS", "どうぐ"), sRowsItems),
};

/* CHEATS is hidden until found: seven taps on GENERAL while it is on show
 * (ActivateOption), and as many hide it again. */
enum { CAT_GENERAL, CAT_3D, CAT_WORLD, CAT_GAME, CAT_CHEATS, CAT_COUNT };
static const OptCatDef sCats[CAT_COUNT] = {
    {CTR_TEXT("GENERAL", "GENERAL", "GÉNÉRAL", "GENERALE", "GERAL", "ALLGEMEIN", "ぜんぱん"), sGroupsGeneral, ARRAY_COUNT(sGroupsGeneral)},
    {"3D", sGroups3d, ARRAY_COUNT(sGroups3d)},
    {CTR_TEXT("WORLD", "MUNDO", "MONDE", "MONDO", "MUNDO", "WELT", "せかい"), sGroupsWorld, ARRAY_COUNT(sGroupsWorld)},
    {CTR_TEXT("GAME", "PARTIDA", "PARTIE", "PARTITA", "PARTIDA", "SPIEL", "ゲーム"), sGroupsGame, ARRAY_COUNT(sGroupsGame)},
    {CTR_TEXT("CHEATS", "TRUCOS", "ASTUCES", "TRUCCHI", "TRAPAÇAS", "CHEATS", "チート"), sGroupsCheats, ARRAY_COUNT(sGroupsCheats)},
};

#define OPT_GROUPS_MAX 4
#define OPT_ROWS_MAX 6

#include "3ds_bottom_options_help.inc"

#define CHEATS_KEY "cheats_tab"

/* A row as it is in this build: its definition and, for an extra, its line. */
typedef struct
{
    const OptRowDef *def;
    const CtrExtra *extra;
} OptRow;

static const CtrExtra *ExtraByKey(const char *key)
{
    for (unsigned i = 0; i < gCtrExtraCount; ++i)
        if (gCtrExtras[i].key && strcmp(gCtrExtras[i].key, key) == 0)
            return &gCtrExtras[i];
    return NULL;
}

/* Whether a row exists in this build. */
static bool8 RowExists(const OptRowDef *def)
{
    if (def->type == ROW_GAME)
        return OptionExists(def->game);
    if (def->type == ROW_EXTRA)
    {
        const CtrExtra *extra = ExtraByKey(def->key);

        /* An extra may also be absent for want of its data (the depth packs). */
        return extra != NULL && CtrExtras_Available(extra);
    }
    return TRUE;
}

/* A group's rows in this build, up to OPT_ROWS_MAX. */
static int GroupRows(const OptGroupDef *g, OptRow *rows)
{
    int n = 0;

    for (int i = 0; i < g->count && n < OPT_ROWS_MAX; ++i)
        if (RowExists(&g->rows[i]))
        {
            rows[n].def = &g->rows[i];
            rows[n].extra = g->rows[i].type == ROW_EXTRA ? ExtraByKey(g->rows[i].key) : NULL;
            ++n;
        }
    return n;
}

static bool8 GroupUsed(const OptGroupDef *g)
{
    OptRow rows[OPT_ROWS_MAX];

    return GroupRows(g, rows) > 0;
}

static bool8 CatUsed(int cat)
{
    if (cat == CAT_CHEATS && !CtrSettings_GetInt(CHEATS_KEY, 0))
        return FALSE;
    for (int i = 0; i < sCats[cat].count; ++i)
        if (GroupUsed(&sCats[cat].groups[i]))
            return TRUE;
    return FALSE;
}

/* The group on show, or the first one used. */
static const OptGroupDef *ShownGroup(int cat, int group)
{
    if (group < sCats[cat].count && GroupUsed(&sCats[cat].groups[group]))
        return &sCats[cat].groups[group];
    for (int i = 0; i < sCats[cat].count; ++i)
        if (GroupUsed(&sCats[cat].groups[i]))
            return &sCats[cat].groups[i];
    return &sCats[cat].groups[0];
}

static int ShownRows(OptRow *rows)
{
    return GroupRows(ShownGroup(sOptPage, sOptSub), rows);
}

static int RowKind(const OptRow *r)
{
    if (r->def->type == ROW_INFO)
        return KIND_INFO;
    if (r->def->type == ROW_GAME)
    {
        switch (r->def->game)
        {
        case OPT_BATTLE_SCENE:
        case OPT_FPS:
        case OPT_VOXEL:
        case OPT_VOXEL_BATTLE:
            return KIND_TOGGLE;
        }
        return KIND_VALUE;
    }
    if (r->extra->count == 0 && !r->extra->step)
        return KIND_ACTION;
    if (r->extra->count == 2 && r->extra->values == gCtrExtrasOffOn)
        return KIND_TOGGLE;
    return KIND_VALUE;
}

static bool8 RowLive(const OptRow *r, bool8 voxel)
{
    if (r->def->type == ROW_GAME)
        return OptionLive(r->def->game, voxel);
    if (r->def->type == ROW_EXTRA)
        return ExtraLive(r->extra, voxel);
    return FALSE;
}

/* A toggle's state: on or off. */
static bool8 RowOn(const OptRow *r, const u8 options[OPTION_ROWS])
{
    if (r->def->type == ROW_GAME)
        return r->def->game == OPT_BATTLE_SCENE ? !options[OPT_BATTLE_SCENE] : options[r->def->game] != 0;
    return CtrExtras_Value(r->extra) != 0;
}

/* What a row shows, for the redraw to notice a change. */
static u16 RowShownValue(const OptRow *r, const u8 options[OPTION_ROWS])
{
    if (r->def->type == ROW_GAME)
        return options[r->def->game];
    if (r->def->type == ROW_EXTRA)
        return ExtraShownValue(r->extra);
    return 0;
}

/* What the rows on show show, for the redraw to notice a change. */
static void SnapshotOptionRows(ViewState *s)
{
    OptRow rows[OPT_ROWS_MAX];
    int n = ShownRows(rows);

    for (int i = 0; i < n && i < OPT_ROWS_SHOWN; ++i)
        s->rows[i] = RowShownValue(&rows[i], s->options);
}

/* The game's option values, as their own strings. */
static const u8 *OptionValue(int row, u8 value)
{
    static u8 text[16];

    switch (row)
    {
    case OPT_TEXT_SPEED: return value == 0 ? gText_TextSpeedSlow : value == 1 ? gText_TextSpeedMid : gText_TextSpeedFast;
    case OPT_BATTLE_STYLE: return value ? gText_BattleStyleSet : gText_BattleStyleShift;
    case OPT_SOUND: return value ? gText_SoundStereo : gText_SoundMono;
    case OPT_BUTTON_MODE:
        return value == 0 ? gText_ButtonTypeNormal : value == 1 ? gText_ButtonTypeLR : gText_ButtonTypeLEqualsA;
    case OPT_VOXEL_PITCH: return Number(value, 2, STR_CONV_MODE_LEFT_ALIGN);
    case OPT_VOXEL_BLUR:
    case OPT_VOXEL_ZOOM:
        /* Percentages; the blur's strength is OFF at 0 (the zoom never is). */
        if (value == 0)
            return gText_BattleSceneOff;
        CtrChars_Percent(StringCopy(text, Number(value, 3, STR_CONV_MODE_LEFT_ALIGN)));
        return text;
    case OPT_FRAME:
        StringCopy(text, gText_FrameType);
        StringAppend(text, Number(value + 1, 2, STR_CONV_MODE_LEFT_ALIGN));
        return text;
    }
    return Ascii("");
}

/* An action's short label on its plate. */
static const u8 *ActionLabel2(const OptRow *r)
{
    static const struct { const char *key, *label; } labels[] = {
#ifdef CTR_RA_PREVIEW
        {"ra_preview", "OPEN"},
#endif
        {"clock_sync", CTR_TEXT("SYNC", "SINCR.", "SYNCHRO", "SINCR.", "SINCR.", "SYNCHR.", "あわせる")},
        {"rand_new_seed", CTR_TEXT("NEW", "NUEVA", "NOUVELLE", "NUOVO", "NOVA", "NEU", "あたらしく")},
        {"dex_hoenn", CTR_TEXT("SET", "ACTIVAR", "ACTIVER", "ATTIVA", "ATIVAR", "SETZEN", "せってい")},
        {"dex_national_on", CTR_TEXT("SET", "ACTIVAR", "ACTIVER", "ATTIVA", "ATIVAR", "SETZEN", "せってい")},
        {"dex_national", CTR_TEXT("SET", "ACTIVAR", "ACTIVER", "ATTIVA", "ATIVAR", "SETZEN", "せってい")},
        {"give_now", CTR_TEXT("GIVE", "DAR", "DONNER", "DAI", "DAR", "GEBEN", "もらう")},
    };

#ifdef CTR_RA_VAULT
    if (!strcmp(r->extra->key, "ra_vault"))
        return Ascii(CtrRaDevice_VaultAction());
#endif
    if (r->extra->text)
        return r->extra->text();
    for (unsigned i = 0; i < ARRAY_COUNT(labels); ++i)
        if (strcmp(labels[i].key, r->extra->key) == 0)
            return Ascii(labels[i].label);
    return Ascii(r->extra->values ? r->extra->values[0] : "");
}

/* A value row's text. */
static const u8 *RowValueText(const OptRow *r, const u8 options[OPTION_ROWS])
{
    if (r->def->type == ROW_GAME)
        return OptionValue(r->def->game, options[r->def->game]);
    if (r->extra->text)
        return r->extra->text();
    if (r->extra->values && r->extra->count)
        return Ascii(r->extra->values[CtrExtras_Value(r->extra) % r->extra->count]);
    return Ascii("");
}

static const u8 *RowLabel(const OptRow *r)
{
    return Ascii(r->def->type == ROW_EXTRA ? r->extra->name : r->def->label);
}

/* What a row does, for its ? (3ds_bottom_options_help.inc); NULL for the
 * game's own options and the lines of information. */
static const char *RowHelp(const OptRow *r)
{
#ifdef CTR_STEREO_BATTLE
    if (r->def->type == ROW_EXTRA)
        for (unsigned i = 0; i < ARRAY_COUNT(sOptHelpStereo); ++i)
            if (strcmp(sOptHelpStereo[i].key, r->def->key) == 0)
                return sOptHelpStereo[i].text;
#endif
    for (unsigned i = 0; i < ARRAY_COUNT(sOptHelp); ++i)
    {
        const OptHelp *h = &sOptHelp[i];

        if (r->def->type == ROW_EXTRA ? h->key != NULL && strcmp(h->key, r->def->key) == 0
                                      : r->def->type == ROW_GAME && h->key == NULL && h->game == r->def->game)
            return h->text;
    }
    return NULL;
}

/* ------------------------------------------------------------------------ */
/* Windows over the options                                                 */
/* ------------------------------------------------------------------------ */

/* An option's help, from its ? or Y (SELECT): row on show. */
static void OpenHelp(u8 row)
{
    OptRow rows[OPT_ROWS_MAX];

    if (row >= ShownRows(rows) || RowHelp(&rows[row]) == NULL)
        return;
    sOptPopup = OPT_POPUP_HELP;
    sOptPopupRow = row;
    PlaySE(SE_SELECT);
}

/* An action that cannot be undone once saved asks first, CANCEL marked. */
static void OpenConfirm(const OptRow *r)
{
    OptRow rows[OPT_ROWS_MAX];
    int n = ShownRows(rows);

    for (int i = 0; i < n; ++i)
        if (rows[i].def == r->def)
        {
            sOptPopup = OPT_POPUP_CONFIRM;
            sOptPopupRow = i;
            sOptPopupSel = 1;
            PlaySE(SE_SELECT);
            return;
        }
}

static void ClosePopup(void)
{
    sOptPopup = OPT_POPUP_NONE;
    PlaySE(SE_SELECT);
}

/* The confirmation's ACCEPT: the action, which plays its own sound. */
static void AcceptPopup(void)
{
    OptRow rows[OPT_ROWS_MAX];
    int n = ShownRows(rows);
    u8 row = sOptPopupRow;

    sOptPopup = OPT_POPUP_NONE;
    if (row < n && rows[row].extra && RowLive(&rows[row], CtrSettings_Voxel()))
        CtrExtras_Step(rows[row].extra, 1);
}

/*
 * The hidden CHEATS tab: GENERAL tapped CHEAT_TAPS times while it is on show,
 * each within CHEAT_TAP_GAP frames of the last, shows it (kept in
 * settings.txt); as many again hide it. Its cheats keep working either way.
 * Tapping the tab on show does nothing else, so no one finds it by chance.
 */
#define CHEAT_TAPS 7
#define CHEAT_TAP_GAP 60

static u8 sCheatTaps;
static u32 sCheatTapFrame;

static void CountCheatTap(void)
{
    bool8 on;

    if (sOptPage != CAT_GENERAL || sFrames - sCheatTapFrame > CHEAT_TAP_GAP)
        sCheatTaps = 0;
    sCheatTapFrame = sFrames;
    if (sOptPage != CAT_GENERAL || ++sCheatTaps < CHEAT_TAPS)
        return;
    sCheatTaps = 0;
    on = !CtrSettings_GetInt(CHEATS_KEY, 0);
    CtrSettings_SetInt(CHEATS_KEY, on);
    sOptPopup = on ? OPT_POPUP_CHEATS_ON : OPT_POPUP_CHEATS_OFF;
    PlaySE(on ? SE_SUCCESS : SE_SELECT);
}

/* ------------------------------------------------------------------------ */
/* Changing a row                                                           */
/* ------------------------------------------------------------------------ */

/* The game's options and the port's, a step on (or back). */
static void StepGameOption(int row, bool8 back)
{
    static const u8 counts[OPTION_ROWS] = {3, 2, 2, 2, 3, WINDOW_FRAMES_COUNT, 2, 2, 0, 0, 2, 2};
    u8 value, step = back ? counts[row] - 1 : 1;

    if (!OptionLive(row, CtrSettings_Voxel()))
        return;
    switch (row)
    {
    case OPT_FPS: CtrSettings_SetShowFps(!CtrSettings_ShowFps()); break;
    case OPT_VOXEL: CtrSettings_SetVoxel(!CtrSettings_Voxel()); break;
    case OPT_VOXEL_BATTLE: CtrSettings_SetVoxelBattle(!CtrSettings_VoxelBattle()); break;
    case OPT_VOXEL_PITCH: CtrSettings_StepVoxelPitch(back ? -1 : 1); break;
    case OPT_VOXEL_ZOOM: CtrSettings_StepVoxelZoom(back ? -1 : 1); break;
    case OPT_VOXEL_BLUR: CtrSettings_StepVoxelBlur(back ? -1 : 1); break;
    default:
        switch (row)
        {
        case OPT_TEXT_SPEED: value = gSaveBlock2Ptr->optionsTextSpeed; break;
        case OPT_BATTLE_SCENE: value = gSaveBlock2Ptr->optionsBattleSceneOff; break;
        case OPT_BATTLE_STYLE: value = gSaveBlock2Ptr->optionsBattleStyle; break;
        case OPT_SOUND: value = gSaveBlock2Ptr->optionsSound; break;
        case OPT_BUTTON_MODE: value = gSaveBlock2Ptr->optionsButtonMode; break;
        default: value = gSaveBlock2Ptr->optionsWindowFrameType; break;
        }
        value = (value + step) % counts[row];
        switch (row)
        {
        case OPT_TEXT_SPEED: gSaveBlock2Ptr->optionsTextSpeed = value; break;
        case OPT_BATTLE_SCENE: gSaveBlock2Ptr->optionsBattleSceneOff = value; break;
        case OPT_BATTLE_STYLE: gSaveBlock2Ptr->optionsBattleStyle = value; break;
        case OPT_SOUND: gSaveBlock2Ptr->optionsSound = value; SetPokemonCryStereo(value); break;
        case OPT_BUTTON_MODE: gSaveBlock2Ptr->optionsButtonMode = value; break;
        default: gSaveBlock2Ptr->optionsWindowFrameType = value; break;
        }
        break;
    }
    PlaySE(SE_SELECT);
}

/* A row stepped on (or back); an action run (`back` never runs one). */
static void StepRow(const OptRow *r, bool8 back)
{
    if (!RowLive(r, CtrSettings_Voxel()))
        return;
    if (r->def->type == ROW_GAME)
    {
        StepGameOption(r->def->game, back);
        return;
    }
#ifdef CTR_RA_PREVIEW
#ifdef CTR_RA_VAULT
    if (r->def->type == ROW_EXTRA && !strcmp(r->extra->key, "ra_vault")) {
        if (!back) {
            CtrRaDevice_Vault();
            sRaPage = 0; sOptPopup = OPT_POPUP_RA; sForceRedraw = TRUE;
        }
        return;
    }
#endif
    if (r->def->type == ROW_EXTRA && !strcmp(r->extra->key, "ra_preview")) {
        if (!back) { sRaPage = 0; sOptPopup = OPT_POPUP_RA; sForceRedraw = TRUE; }
        return;
    }
#endif
    if (RowKind(r) == KIND_ACTION)
    {
        /* It plays its own sound (done, or not possible); one that cannot
         * be undone asks first. */
        if (!back && r->def->confirm)
            OpenConfirm(r);
        else if (!back)
            CtrExtras_Step(r->extra, 1);
        return;
    }
    if (r->extra->step)
        r->extra->step(back ? -1 : 1);
    else
        CtrExtras_Step(r->extra, back ? -1 : 1);
    PlaySE(SE_SELECT);
}

/* A toggle set to on or off; nothing if it already is. */
static void SetRow(const OptRow *r, bool8 on)
{
    u8 options[OPTION_ROWS];

    ReadOptionValues(options);
    if (RowOn(r, options) != on)
        StepRow(r, FALSE);
}

/* ------------------------------------------------------------------------ */
/* Drawing                                                                  */
/* ------------------------------------------------------------------------ */

#define OPT_TAB_H 18
/* The panel of rows under the category tabs, its group tabs under it. */
#define OPT_GROUP_H 15
#define OPT_GROUP_Y (AREA_Y + AREA_H - OPT_GROUP_H)
#define OPT_PANEL_Y (AREA_Y + 20)
#define OPT_PANEL_H (OPT_GROUP_Y - 3 - OPT_PANEL_Y)
#define OPT_ROW_H ((OPT_PANEL_H - 4) / OPT_ROWS_MAX)
#define OPT_ROW_Y(i) (OPT_PANEL_Y + 2 + (i) * OPT_ROW_H)
#define OPT_RIGHT (AREA_X + AREA_W - 8)
/* The ? before a row's label, and where the label starts. */
#define OPT_HELP_X (AREA_X + 7)
#define OPT_HELP_SIZE 13
#define OPT_LABEL_X (AREA_X + 16)

/* Hits: a category tab, a group tab, a row's back and on halves, a toggle's
 * halves (OFF on the back one). */
enum { HIT_CAT = HIT_PAGE, HIT_GROUP = HIT_PAGE + 8, HIT_HELP = HIT_PAGE + 16 /* + row: its ? */ };

/* The 4x7 arrow of a value, pointing left (dir < 0) or right. */
static void DrawArrow(int x, int y, int dir, u16 colour)
{
    for (int i = 0; i < 4; ++i)
        FillRect(dir < 0 ? x + i : x + 3 - i, y + 3 - i, 1, 2 * i + 1, colour);
}

/* The width of the OFF | ON halves: the wider word and some room. */
static int ToggleHalf(void)
{
    int a = StrWidth(&sSmall, Ascii(gCtrExtrasOffOn[0])), b = StrWidth(&sSmall, Ascii(gCtrExtrasOffOn[1]));

    return (a > b ? a : b) + 12;
}

/* Where a row's control starts: its label has the room left of it. */
static int RowControlLeft(const OptRow *r, const u8 options[OPTION_ROWS])
{
    switch (RowKind(r))
    {
    case KIND_TOGGLE: return OPT_RIGHT - 2 * ToggleHalf() - 2;
    case KIND_VALUE: return OPT_RIGHT - (StrWidth(&sSmall, RowValueText(r, options)) + 22);
    case KIND_ACTION: return OPT_RIGHT - (StrWidth(&sSmall, ActionLabel2(r)) + 14);
    }
    return OPT_RIGHT;
}

/* Equal tabs, as long as every label fits; else each its label's width and
 * what is left shared out (the mockups' tabs4). */
static void TabWidths(const u8 *const *labels, int n, int w, int *widths)
{
    int eq = (w - 2 * (n - 1)) / n, need = 0, most = 0;

    for (int i = 0; i < n; ++i)
    {
        widths[i] = StrWidth(&sSmall, labels[i]) + 10;
        need += widths[i];
        if (widths[i] > most)
            most = widths[i];
    }
    for (int i = 0; i < n; ++i)
        widths[i] = most <= eq ? eq : widths[i] + (w - 2 * (n - 1) - need) / n;
}

static void DrawOptionTabs(const ViewState *s)
{
    u8 labels[CAT_COUNT][24];
    const u8 *names[CAT_COUNT];
    int cats[CAT_COUNT], n = 0, widths[CAT_COUNT], x = AREA_X;

    for (int c = 0; c < CAT_COUNT; ++c)
        if (CatUsed(c))
        {
            StringCopy(labels[n], Ascii(sCats[c].name));
            names[n] = labels[n];
            cats[n++] = c;
        }
    TabWidths(names, n, AREA_W, widths);
    for (int i = 0; i < n; x += widths[i] + 2, ++i)
    {
        bool8 live = s->optPage == cats[i], pressed = s->pressed == HIT_CAT + cats[i];
        int oy = PlateEx(x, AREA_Y, widths[i], OPT_TAB_H, live || pressed ? sEmerald : sLight,
                         pressed ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL, 0, 30, 3, 0);

        TextIn(names[i], x, oy, widths[i], OPT_TAB_H, &sSmall, 'c', live || pressed ? STYLE_WHITE : STYLE_INK, 3);
        AddHit(x, AREA_Y, widths[i], OPT_TAB_H + 1, HIT_CAT + cats[i]);
    }
}

static void DrawGroupTabs(const ViewState *s)
{
    const OptCatDef *cat = &sCats[s->optPage];
    const OptGroupDef *shown = ShownGroup(s->optPage, s->optSub);
    int groups[OPT_GROUPS_MAX], n = 0, gw;

    for (int g = 0; g < cat->count; ++g)
        if (GroupUsed(&cat->groups[g]))
            groups[n++] = g;
    if (n == 0)
        return;
    gw = (AREA_W - 2 * (n - 1)) / n;
    for (int i = 0; i < n; ++i)
    {
        int gx = AREA_X + i * (gw + 2);
        bool8 live = &cat->groups[groups[i]] == shown, pressed = s->pressed == HIT_GROUP + groups[i];
        int oy = PlateEx(gx, OPT_GROUP_Y, gw, OPT_GROUP_H, live || pressed ? sWildOff : sGroupOff,
                         pressed ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL, 0, 30, 3, 0);

        TextIn(Ascii(cat->groups[groups[i]].name), gx, oy, gw, OPT_GROUP_H, &sSmall, 'c',
               live || pressed ? STYLE_WHITE : STYLE_INK, 3);
        AddHit(gx, OPT_GROUP_Y - 1, gw, OPT_GROUP_H + 2, HIT_GROUP + groups[i]);
    }
}

/* The keyboard focus on a row: an orange line round it. */
static void FocusBox(int x, int y, int w, int h)
{
    u16 c = PackRgb(sPlateRing.r, sPlateRing.g, sPlateRing.b);

    FillRect(x + 1, y, w - 2, 1, c);
    FillRect(x + 1, y + h - 1, w - 2, 1, c);
    FillRect(x, y + 1, 1, h - 2, c);
    FillRect(x + w - 1, y + 1, 1, h - 2, c);
}

/*
 * Where the ? goes for its ink to sit in the middle of its plate (plate's
 * top at oy). StyledCentre and TextY measure the font's shadow and its
 * capitals, which white outlined text does not draw: placed so, the ? sits a
 * pixel left and low. Here the ink alone counts, its outline being the same
 * all round.
 */
static void HelpMarkAt(const Font *font, int oy, int *x, int *y)
{
    const u8 *str = Ascii("?");
    u16 g = NextGlyph(&str);
    int width = GlyphWidth(font, g) > 16 ? 16 : GlyphWidth(font, g);
    int left = 16, right = -1, top = 16, bottom = -1;

    for (int row = 0; row < font->height && row < 16; ++row)
        for (int px = 0; px < width; ++px)
        {
            u16 bits = GlyphBits(font, g, row, px / 8);
            u8 byte = (px & 7) < 4 ? bits >> 8 : bits & 0xFF;

            if (((byte >> (6 - 2 * (px & 3))) & 3) == 1)
            {
                if (px < left) left = px;
                if (px > right) right = px;
                if (row < top) top = row;
                if (row > bottom) bottom = row;
            }
        }
    if (right < left)
    {
        *x = OPT_HELP_X + OPT_HELP_SIZE / 2 - width / 2;
        *y = TextY(oy, OPT_HELP_SIZE, font);
        return;
    }
    /* In half pixels: the plate's middle is its start + (size - 1) / 2. */
    *x = (2 * OPT_HELP_X + OPT_HELP_SIZE - 1 - left - right + 1) / 2;
    *y = (2 * oy + OPT_HELP_SIZE - 1 - top - bottom + 1) / 2;
}

/*
 * FRAME's preview: a window FRAME_PREVIEW_W x 16 drawn with the frame's own
 * tiles and palette (text_window.c: 0-2 its top, 6-8 its bottom), its inside
 * the frame palette's colour 1, as the game's windows fill theirs.
 */
#define FRAME_PREVIEW_TILES 6
#define FRAME_PREVIEW_W (FRAME_PREVIEW_TILES * 8)
#define FRAME_PREVIEW_H 16

static void DrawFramePreview(u8 frame, int x, int y)
{
    const struct TilesPal *tp = GetWindowFrameTilesPal(frame);
    const u8 *tiles;
    const u16 *colours;
    Pal pal;

    /* Both are asset stubs in the port: read them through their RomFS data. */
    if (tp == NULL || tp->tiles == NULL || tp->pal == NULL)
        return;
    tiles = Port_ResolveAssetPointer(tp->tiles);
    colours = Port_ResolveAssetPointer(tp->pal);
    if (tiles == NULL || colours == NULL)
        return;
    ToPals(&pal, colours, 1);
    FillRect(x + 4, y + 4, FRAME_PREVIEW_W - 8, FRAME_PREVIEW_H - 8, pal.c[1]);
    for (int i = 0; i < FRAME_PREVIEW_TILES; ++i)
    {
        int column = i == 0 ? 0 : i == FRAME_PREVIEW_TILES - 1 ? 2 : 1;

        DrawTile(tiles + column * 32, x + i * 8, y, pal.c, FALSE, FALSE);
        DrawTile(tiles + (6 + column) * 32, x + i * 8, y + 8, pal.c, FALSE, FALSE);
    }
}

static void DrawOptionRow(const ViewState *s, int i, const OptRow *r, const u8 options[OPTION_ROWS], bool8 voxel)
{
    int ry = OPT_ROW_Y(i), rh = OPT_ROW_H, left = RowControlLeft(r, options), kind = RowKind(r);
    bool8 live = RowLive(r, voxel);
    bool8 pressed = live && (s->pressed == HIT_OPTION + i || s->pressed == HIT_OPTION + HIT_OPTION_BACK + i);
    u16 green = sStyle[STYLE_GREEN].fg;

    if (i)
        FillRgb(AREA_X + 8, ry, AREA_W - 16, 1, sRule);
    if (pressed)
        FillRgb(AREA_X + 4, ry + 1, AREA_W - 8, rh - 1, sGroupOff);
    switch (kind)
    {
    case KIND_TOGGLE:
    {
        int hw = ToggleHalf();
        bool8 on = RowOn(r, options);

        for (int j = 0; j < 2; ++j)
        {
            int bx = left + j * (hw + 2);
            const u8 *word = Ascii(gCtrExtrasOffOn[j]);

            if ((j == 1) == on)
            {
                int oy = PlateEx(bx, ry + 2, hw, rh - 4, live ? sEmerald : sOffGrey, PLATE_STATE_NORMAL, 0, 30, 3, 0);

                StyledCentre(&sSmall, word, bx + hw / 2, TextY(oy, rh - 4, &sSmall), STYLE_WHITE);
            }
            else
                StyledCentre(&sSmall, word, bx + hw / 2, TextY(ry + 2, rh - 4, &sSmall), STYLE_GRAY);
        }
        if (live)
        {
            AddHit(AREA_X, ry, left - AREA_X, rh, HIT_OPTION + i);
            AddHit(left, ry, hw + 1, rh, HIT_OPTION + HIT_OPTION_BACK + i);
            AddHit(left + hw + 1, ry, AREA_X + AREA_W - left - hw - 1, rh, HIT_OPTION + i);
        }
        break;
    }
    case KIND_VALUE:
    {
        int wv = OPT_RIGHT - left;

        StyledCentre(&sSmall, RowValueText(r, options), left + wv / 2, TextY(ry, rh, &sSmall),
                     live ? STYLE_GREEN : STYLE_GRAY);
        DrawArrow(left + 1, ry + rh / 2 - 3, -1, live ? green : sStyle[STYLE_GRAY].fg);
        DrawArrow(left + wv - 5, ry + rh / 2 - 3, 1, live ? green : sStyle[STYLE_GRAY].fg);
        if (live)
        {
            AddHit(AREA_X, ry, left + wv / 2 - AREA_X, rh, HIT_OPTION + HIT_OPTION_BACK + i);
            AddHit(left + wv / 2, ry, AREA_X + AREA_W - left - wv / 2, rh, HIT_OPTION + i);
        }
        break;
    }
    case KIND_ACTION:
    {
        int wv = OPT_RIGHT - left;
        int oy = PlateEx(left, ry + 2, wv, rh - 4, !live ? sOffGrey : pressed ? sEmerald : sSlate,
                         pressed ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL, 0, 30, 3, 0);

        StyledCentre(&sSmall, ActionLabel2(r), left + wv / 2, TextY(oy, rh - 4, &sSmall), STYLE_WHITE);
        if (live)
            AddHit(AREA_X, ry, AREA_W, rh, HIT_OPTION + i);
        break;
    }
    }
    /* FRAME: the chosen frame round a small window, left of its value. */
    if (r->def->type == ROW_GAME && r->def->game == OPT_FRAME)
    {
        /* Placed by the widest value, so it stays put as the value changes. */
        int widest = OPT_RIGHT - (StrWidth(&sSmall, OptionValue(OPT_FRAME, WINDOW_FRAMES_COUNT - 1)) + 22);

        left = (widest < left ? widest : left) - FRAME_PREVIEW_W - 8;
        DrawFramePreview(options[OPT_FRAME], left + 2, ry + (rh - FRAME_PREVIEW_H) / 2);
    }
    TextIn(RowLabel(r), OPT_LABEL_X, ry, left - OPT_LABEL_X - 2, rh, &sSmall, 'l',
           kind == KIND_INFO || !live ? STYLE_GRAY : STYLE_INK, 6);
    /* Its ?, greyed rows too: the help says what they need. The hit goes
     * on top of the row's, and is a little wider than the plate. */
    if (RowHelp(r))
    {
        bool8 held = s->pressed == HIT_HELP + i;
        int hy = ry + (rh - OPT_HELP_SIZE) / 2, mx, my;
        int oy = PlateEx(OPT_HELP_X, hy, OPT_HELP_SIZE, OPT_HELP_SIZE, held ? sEmerald : sSlate,
                         held ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL, 0, 30, 4, 0);

        HelpMarkAt(&sSmall, oy, &mx, &my);
        StyledStr(&sSmall, Ascii("?"), mx, my, STYLE_WHITE);
        AddHit(AREA_X + 2, ry, OPT_HELP_X + OPT_HELP_SIZE + 3 - (AREA_X + 2), rh, HIT_HELP + i);
    }
    if (s->optFocus == i)
        FocusBox(AREA_X + 4, ry + 1, AREA_W - 8, rh - 1);
}

/* A window over the options: an option's help, a confirmation, or the
 * CHEATS tab found or hidden. Its buttons are its only hits. */
#define POP_X (AREA_X + 6)
#define POP_Y (AREA_Y + 4)
#define POP_W (AREA_W - 12)
#define POP_H (AREA_H - 8)
#define POP_TITLE_H 20
#define POP_BUTTON_H 22
#define POP_BUTTON_Y (POP_Y + POP_H - POP_BUTTON_H - 8)
#define POP_LINE_H 13

static void PopupButton(int x, int w, Rgb colour, const char *label, u8 hit, bool8 marked, const ViewState *s)
{
    bool8 held = s->pressed == hit;
    int oy = PlateEx(x, POP_BUTTON_Y, w, POP_BUTTON_H, held ? sEmerald : colour,
                     held ? PLATE_STATE_PRESSED : marked ? PLATE_STATE_FOCUS : PLATE_STATE_NORMAL, 0, 30, 3, 0);

    TextIn(Ascii(label), x, oy, w, POP_BUTTON_H, &sSmall, 'c', STYLE_WHITE, 3);
    AddHit(x, POP_BUTTON_Y, w, POP_BUTTON_H + 2, hit);
}

#ifdef CTR_RA_PREVIEW
#define RA_ROWS 3
static void DrawRaPopupButtons(const ViewState *s, size_t total)
{
    int buttons = 3;
#ifdef CTR_RA_VAULT
    ++buttons;
#endif
    int bw = (POP_W - 6 * (buttons + 1)) / buttons;
    int x = POP_X + 6;
    PopupButton(x, bw, sSlate, CtrRaDevice_Action(), HIT_YES, FALSE, s);
    x += bw + 6;
    PopupButton(x, bw, sSlate,
                total ? "NEXT" : CtrRaDevice_CanSessionLogin() ? "SIGN IN" : "RETRY", HIT_NO, FALSE, s);
    x += bw + 6;
#ifdef CTR_RA_VAULT
    /* Reuse an otherwise unused hit on this modal. Keep the two account
     * actions together without overflowing the six-row System group. */
    const char *vaultAction = CtrRaDevice_VaultAction();
    PopupButton(x, bw, sSlate, !strcmp(vaultAction, "SAVE") ? "SAVE TOKEN" : vaultAction,
                HIT_CANCEL, FALSE, s);
    x += bw + 6;
#endif
    PopupButton(x, bw, sCancelGrey, "CLOSE", HIT_OK, FALSE, s);
}
static void DrawRaPopup(const ViewState *s)
{
    CtrRaRow rows[RA_ROWS] = {0};
    char line[160];
    size_t total = CtrRaDevice_Rows(sRaPage * RA_ROWS, rows, RA_ROWS);
    int top = POP_Y + 28;
    if (sRaPage && sRaPage * RA_ROWS >= total) {
        sRaPage = 0;
        total = CtrRaDevice_Rows(0, rows, RA_ROWS);
    }
    Plate(POP_X, POP_Y, POP_W, POP_H, sCreamPlate, PLATE_STATE_NORMAL);
    TextIn(Ascii("RETROACHIEVEMENTS PREVIEW"), POP_X, POP_Y + 5,
           POP_W, 18, &sSmall, 'c', STYLE_INK, 6);
    TextIn(Ascii(CtrRaDevice_Status()), POP_X + 5, top - 4,
           POP_W - 10, 16, &sSmall, 'c', STYLE_RED, 6);
    for (size_t i = 0; i < RA_ROWS && sRaPage * RA_ROWS + i < total; ++i) {
        snprintf(line, sizeof(line), "%s%s  %s", rows[i].unsupported ? "[?] " : "", rows[i].title, rows[i].progress);
        TextIn(Ascii(line), POP_X + 8, top + 14 + (int)i * 13,
               POP_W - 16, 13, &sSmall, 'l', STYLE_INK, 6);
    }
    if (total) {
        snprintf(line, sizeof(line), "%lu-%lu of %lu | %s",
                 (unsigned long)(sRaPage * RA_ROWS + 1),
                 (unsigned long)(sRaPage * RA_ROWS + RA_ROWS < total ? sRaPage * RA_ROWS + RA_ROWS : total),
                 (unsigned long)total, CtrRaDevice_Compatibility());
        TextIn(Ascii(line), POP_X + 5, POP_BUTTON_Y - 14, POP_W - 10, 13, &sSmall, 'c', STYLE_GRAY, 6);
    } else {
        TextIn(Ascii("Read only - no points or leaderboard submissions."),
               POP_X + 5, top + 17, POP_W - 10, 18, &sSmall, 'c', STYLE_GRAY, 6);
#ifdef CTR_RA_VAULT
        TextIn(Ascii(CtrRaDevice_CanSessionLogin()
                   ? "Unlock vault or sign in for this session only."
                   : "Optional passphrase-protected token vault."),
#else
        TextIn(Ascii("Account stays signed in only until exit."),
#endif
               POP_X + 5, top + 35, POP_W - 10, 18, &sSmall, 'c', STYLE_GRAY, 6);
        TextIn(Ascii(CtrRaDevice_Compatibility()), POP_X + 5, POP_BUTTON_Y - 14,
               POP_W - 10, 13, &sSmall, 'c', STYLE_GRAY, 6);
    }
    DrawRaPopupButtons(s, total);
}
static void RaPage(int direction)
{
    size_t total = CtrRaDevice_Rows(0, NULL, 0);
    if (!total) { CtrRaDevice_Retry(); return; }
    if (direction < 0) sRaPage = sRaPage ? sRaPage - 1 : (total - 1) / RA_ROWS;
    else sRaPage = (sRaPage + 1) % ((total + RA_ROWS - 1) / RA_ROWS);
    sForceRedraw = TRUE;
}
#endif

static void DrawOptionPopup(const ViewState *s)
{
    static u8 body[512];
    OptRow rows[OPT_ROWS_MAX];
    int n = ShownRows(rows);
    u8 title[48];
    const char *text = NULL;
    int top = POP_Y + 6 + POP_TITLE_H + 6, room = POP_BUTTON_Y - 4 - top, lines, oy;
    bool8 confirm = s->optPopup == OPT_POPUP_CONFIRM;

    switch (s->optPopup)
    {
#ifdef CTR_RA_PREVIEW
    case OPT_POPUP_RA: DrawRaPopup(s); return;
#endif
    case OPT_POPUP_HELP:
        if (s->optPopupRow >= n)
            return;
        StringCopy(title, RowLabel(&rows[s->optPopupRow]));
        text = RowHelp(&rows[s->optPopupRow]);
        break;
    case OPT_POPUP_CONFIRM:
        if (s->optPopupRow >= n)
            return;
        StringCopy(title, Ascii(sHelpConfirmTitle));
        text = sHelpConfirm;
        break;
    default:
        StringCopy(title, Ascii(sCats[CAT_CHEATS].name));
        text = s->optPopup == OPT_POPUP_CHEATS_ON ? sHelpCheatsOn : sHelpCheatsOff;
        break;
    }
    Plate(POP_X, POP_Y, POP_W, POP_H, sCreamPlate, PLATE_STATE_NORMAL);
    oy = PlateEx(POP_X + 6, POP_Y + 6, POP_W - 12, POP_TITLE_H, confirm ? sRedPlate : sSlate, PLATE_STATE_NORMAL,
                 0, 30, 3, 0);
    TextIn(title, POP_X + 6, oy, POP_W - 12, POP_TITLE_H, FitFont(&sSmall, title, POP_W - 24), 'c', STYLE_WHITE, 6);
    CtrLocale_ToGame(body, sizeof(body), text ? text : "");
    lines = TextLines(body, 0, 0, POP_W - 24, POP_LINE_H, room / POP_LINE_H, &sSmall, STYLE_INK, FALSE);
    TextLines(body, POP_X + 12, top + (room - lines * POP_LINE_H) / 2, POP_W - 24, POP_LINE_H, room / POP_LINE_H,
              &sSmall, STYLE_INK, TRUE);
    if (confirm)
    {
        int bw = (POP_W - 12 - 6) / 2;

        PopupButton(POP_X + 6, bw, sRedPlate, sHelpAccept, HIT_YES, s->optPopupSel == 0, s);
        PopupButton(POP_X + POP_W - 6 - bw, bw, sCancelGrey, sHelpCancel, HIT_NO, s->optPopupSel == 1, s);
    }
    else
        PopupButton(POP_X + (POP_W - 120) / 2, 120, sSlate, sHelpClose, HIT_OK, FALSE, s);
}

#ifdef CTR_STEREO_BATTLE
/*
 * Under the 3D Pokémon's rows, in the room the panel leaves: EXPERIMENTAL in
 * red and why (the community's depth packs are not complete, an Old 3DS may
 * slow down); or, when the planes' texture found no memory, that warning
 * instead. No window interrupts a battle or writes a save.
 */
static void DrawStereoNote(int n)
{
    static u8 text[256];
    int top = OPT_ROW_Y(n), room = OPT_PANEL_Y + OPT_PANEL_H - 4 - top;

    FillRgb(AREA_X + 8, top, AREA_W - 16, 1, sRule);
    if (CtrStereoBattle_TextureFailed())
    {
        TextIn(Ascii(CTR_TEXT("3D POKéMON: NOT ENOUGH MEMORY", "POKéMON 3D: MEMORIA INSUFICIENTE",
                              "POKéMON 3D: MÉMOIRE INSUFFISANTE", "POKéMON 3D: MEMORIA INSUFFICIENTE",
                              "POKéMON 3D: MEMÓRIA INSUFICIENTE", "3D-POKéMON: ZU WENIG SPEICHER",
                              "3D ポケモン: メモリが たりません")),
               AREA_X, top, AREA_W, OPT_ROW_H, &sSmall, 'c', STYLE_RED, 6);
        TextIn(Ascii(CTR_TEXT("USING 2D SPRITES - RESTART TO RETRY", "SPRITES 2D - REINICIA PARA REINTENTAR",
                              "SPRITES 2D - REDÉMARRER POUR RÉESSAYER", "SPRITE 2D - RIAVVIA PER RIPROVARE",
                              "SPRITES 2D - REINICIE PARA TENTAR", "2D-SPRITES - NEUSTART ZUM VERSUCHEN",
                              "2Dで ひょうじ - さいきどうで リトライ")),
               AREA_X, top + OPT_ROW_H, AREA_W, OPT_ROW_H, &sSmall, 'c', STYLE_INK, 6);
        return;
    }
    TextIn(Ascii(sStereoExperimental), AREA_X, top, AREA_W, OPT_ROW_H, &sSmall, 'c', STYLE_RED, 6);
    CtrLocale_ToGame(text, sizeof(text), sStereoNote);
    TextLines(text, AREA_X + 12, top + OPT_ROW_H, AREA_W - 24, 13, (room - OPT_ROW_H) / 13, &sSmall, STYLE_RED,
              TRUE);
}
#endif

static void DrawOptions(const ViewState *s)
{
    OptRow rows[OPT_ROWS_MAX];
    u8 options[OPTION_ROWS];
    int n = ShownRows(rows);
    bool8 voxel = OPTION_SHOWN > OPT_VOXEL && s->options[OPT_VOXEL];

    if (s->optPopup != OPT_POPUP_NONE)
    {
        DrawOptionPopup(s);
        return;
    }
    memcpy(options, s->options, sizeof(options));
    DrawOptionTabs(s);
    DrawGroupTabs(s);
    Plate(AREA_X, OPT_PANEL_Y, AREA_W, OPT_PANEL_H, sCreamPlate, PLATE_STATE_NORMAL);
    for (int i = 0; i < n; ++i)
        DrawOptionRow(s, i, &rows[i], options, voxel);
#ifdef CTR_STEREO_BATTLE
    if (n > 0 && rows[0].extra && strcmp(rows[0].extra->key, "battle_mon_3d") == 0)
        DrawStereoNote(n);
#endif
}

/*
 * The page opened from the main menu has no dock to leave it by: a plate in
 * the room the dock would take closes it, as B does (CtrBottom_MenuOptions).
 */
#define OPT_CLOSE_Y (AREA_Y + AREA_H + 2)
#define OPT_CLOSE_H 18

static void DrawOptionsClose(const ViewState *s)
{
    bool8 pressed = s->pressed == HIT_CANCEL;
    int oy = PlateEx(AREA_X, OPT_CLOSE_Y, AREA_W, OPT_CLOSE_H, pressed ? sEmerald : sCancelGrey,
                     pressed ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL, 0, 30, 3, 0);

    TextIn(Ascii(CTR_TEXT("CLOSE", "CERRAR", "FERMER", "CHIUDI", "FECHAR", "SCHLIESSEN", "とじる")), AREA_X, oy,
           AREA_W, OPT_CLOSE_H, &sSmall, 'c', STYLE_WHITE, 3);
    /* A window over the page is closed first, by its own button. */
    if (s->optPopup == OPT_POPUP_NONE)
        AddHit(AREA_X, OPT_CLOSE_Y, AREA_W, OPT_CLOSE_H, HIT_CANCEL);
}

/* The options' panel on screen, for a redraw of it alone. */
static void OptionsPanelRect(int *x0, int *y0, int *x1, int *y1)
{
    PlateBounds(AREA_X, OPT_PANEL_Y, AREA_W, OPT_PANEL_H, x0, y0, x1, y1);
}

/* ------------------------------------------------------------------------ */
/* Input                                                                    */
/* ------------------------------------------------------------------------ */

static void ShowOptionGroup(u8 cat, u8 group)
{
    if (cat >= CAT_COUNT || !CatUsed(cat))
        return;
    if (group >= sCats[cat].count || !GroupUsed(&sCats[cat].groups[group]))
        group = (u8)(ShownGroup(cat, 0) - sCats[cat].groups);
    if (cat == sOptPage && group == sOptSub)
        return;
    sOptPage = cat;
    sOptSub = group;
    sOptFocus = 0;
    sOptPopup = OPT_POPUP_NONE;
    PlaySE(SE_SELECT);
}

/* The extras' own screens (an action that opens one: 3ds_extras.h), on the
 * group that holds those rows now. */
void CtrExtras_ShowScreen(unsigned page, unsigned screen)
{
    if (page == CTR_EXTRAS_CHEATS && screen == 1)
        ShowOptionGroup(CAT_CHEATS, 3);
    else if (page == CTR_EXTRAS_CHEATS && screen == 2)
        ShowOptionGroup(CAT_GAME, 3);
    else if (page == CTR_EXTRAS_ENHANCEMENTS && screen == 2 && (EnabledScreens() >> SCR_NUZLOCKE & 1))
        sScreen = SCR_NUZLOCKE;
}

static void ActivateOption(u8 id)
{
    OptRow rows[OPT_ROWS_MAX];
    int n = ShownRows(rows);

    if (sOptPopup != OPT_POPUP_NONE)
    {
#ifdef CTR_RA_PREVIEW
        if (sOptPopup == OPT_POPUP_RA) {
            if (id == HIT_YES) { CtrRaDevice_Account(); sRaPage = 0; }
            else if (id == HIT_NO) {
                if (CtrRaDevice_CanSessionLogin()) { CtrRaDevice_SessionLogin(); sRaPage = 0; }
                else RaPage(1);
            }
#ifdef CTR_RA_VAULT
            else if (id == HIT_CANCEL) CtrRaDevice_Vault();
#endif
            else if (id == HIT_OK) ClosePopup();
            sForceRedraw = TRUE;
            return;
        }
#endif
        if (id == HIT_YES && sOptPopup == OPT_POPUP_CONFIRM)
            AcceptPopup();
        else if (id == HIT_OK || id == HIT_NO)
            ClosePopup();
        return;
    }
    if (id >= HIT_HELP && id < HIT_HELP + OPT_ROWS_MAX)
    {
        OpenHelp(id - HIT_HELP);
        return;
    }
    if (id >= HIT_CAT && id < HIT_CAT + CAT_COUNT)
    {
        if (id == HIT_CAT + CAT_GENERAL)
            CountCheatTap();
        if (sOptPopup == OPT_POPUP_NONE)
            ShowOptionGroup(id - HIT_CAT, 0);
        return;
    }
    if (id >= HIT_GROUP && id < HIT_GROUP + OPT_GROUPS_MAX)
    {
        ShowOptionGroup(sOptPage, id - HIT_GROUP);
        return;
    }
    if (id >= HIT_OPTION && id < HIT_OPTION + 2 * HIT_OPTION_BACK)
    {
        bool8 back = id >= HIT_OPTION + HIT_OPTION_BACK;
        int row = (id - HIT_OPTION) % HIT_OPTION_BACK;

        if (row >= n)
            return;
        if (RowKind(&rows[row]) == KIND_TOGGLE && back)
            SetRow(&rows[row], FALSE);
        else if (RowKind(&rows[row]) == KIND_TOGGLE && id != HIT_OPTION + row)
            SetRow(&rows[row], TRUE);
        else
            StepRow(&rows[row], back);
    }
}

/* The next live row up or down, or `from`. */
static u8 OptionStep(u8 from, int dir)
{
    OptRow rows[OPT_ROWS_MAX];
    int n = ShownRows(rows);
    bool8 voxel = CtrSettings_Voxel();

    for (int i = from + dir; i >= 0 && i < n; i += dir)
        if (RowLive(&rows[i], voxel))
            return i;
    return from;
}

/* The next category (L, R) with groups in this build. */
static void StepCategory(int dir)
{
    for (int c = sOptPage + dir; c >= 0 && c < CAT_COUNT; c += dir)
        if (CatUsed(c))
        {
            ShowOptionGroup(c, 0);
            return;
        }
}

/* The next group, on to the next category past the last. */
static void StepGroup(int dir)
{
    const OptCatDef *cat = &sCats[sOptPage];
    int shown = (int)(ShownGroup(sOptPage, sOptSub) - cat->groups);

    for (int g = shown + dir; g >= 0 && g < cat->count; g += dir)
        if (GroupUsed(&cat->groups[g]))
        {
            ShowOptionGroup(sOptPage, g);
            return;
        }
    StepCategory(dir);
}

static void MoveFocus(u8 *focus, u8 to);

/* A window over the options has the buttons: LEFT and RIGHT mark ACCEPT or
 * CANCEL, A presses the marked one or CLOSE, B cancels or closes. */
static void PopupKeys(u16 down)
{
#ifdef CTR_RA_PREVIEW
    if (sOptPopup == OPT_POPUP_RA) {
        if (down & (DPAD_LEFT | L_BUTTON)) RaPage(-1);
        else if (down & (DPAD_RIGHT | R_BUTTON)) RaPage(1);
#ifdef CTR_RA_VAULT
        else if (down & SELECT_BUTTON) ActivateOption(HIT_CANCEL);
#endif
        else if (down & A_BUTTON) ActivateOption(HIT_YES);
        else if (down & B_BUTTON) ActivateOption(HIT_OK);
        return;
    }
#endif
    if (sOptPopup == OPT_POPUP_CONFIRM)
    {
        if (down & (DPAD_LEFT | DPAD_RIGHT))
            MoveFocus(&sOptPopupSel, !sOptPopupSel);
        else if (down & A_BUTTON)
            ActivateOption(sOptPopupSel ? HIT_NO : HIT_YES);
        else if (down & B_BUTTON)
            ActivateOption(HIT_NO);
    }
    else if (down & (A_BUTTON | B_BUTTON))
        ActivateOption(HIT_OK);
}

static void OptionKeys(u16 down)
{
    OptRow rows[OPT_ROWS_MAX];
    int n = ShownRows(rows);

    if (sOptPopup != OPT_POPUP_NONE)
    {
        PopupKeys(down);
        return;
    }
    if (down & B_BUTTON)
    {
        /* B leaves the page: the map is the section again, as a tap on the
         * dock's MAP button leaves it, with the focus on that button. The
         * page the main menu opens is closed by the game side instead
         * (main_menu.c, CB2_CtrOptionMenu), which keeps B from here. */
        sInside = INSIDE_NONE;
        sScreen = sFocus = SCR_MAP;
        PlaySE(SE_SELECT);
        return;
    }
    if (down & (L_BUTTON | R_BUTTON))
    {
        StepGroup((down & R_BUTTON) ? 1 : -1);
        return;
    }
    if (sOptFocus >= n)
        sOptFocus = OptionStep(0xFF, 1) == 0xFF ? 0 : OptionStep(0xFF, 1);
    /* Y (or SELECT): the marked row's help. */
    if ((down & SELECT_BUTTON) || (CtrInput_Get()->physicalDown & CTR_KEY_Y))
        OpenHelp(sOptFocus);
    else if (down & DPAD_UP)
        MoveFocus(&sOptFocus, OptionStep(sOptFocus, -1));
    else if (down & DPAD_DOWN)
        MoveFocus(&sOptFocus, OptionStep(sOptFocus, 1));
    else if (sOptFocus < n && (down & DPAD_LEFT))
    {
        if (RowKind(&rows[sOptFocus]) != KIND_ACTION)
            StepRow(&rows[sOptFocus], TRUE);
    }
    else if (sOptFocus < n && (down & DPAD_RIGHT))
    {
        /* RIGHT steps a value. An action (HOENN DEX FULL, GIVE...) has no
         * value to step and cannot be undone: A alone runs it, as a tap. */
        if (RowKind(&rows[sOptFocus]) != KIND_ACTION)
            StepRow(&rows[sOptFocus], FALSE);
    }
    else if (sOptFocus < n && (down & A_BUTTON))
        StepRow(&rows[sOptFocus], FALSE);
}


