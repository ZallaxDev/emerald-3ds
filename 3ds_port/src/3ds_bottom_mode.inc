/* Part of 3ds_bottom_ui.c: which mode the game is in, and the hidden sessions that hold the top screen. */

/* ------------------------------------------------------------------------ */
/* Game state                                                               */
/* ------------------------------------------------------------------------ */


/* The player stands in the field with nothing else going on. */
static bool8 FieldIdle(void)
{
    return gMain.callback2 == CB2_Overworld && !ArePlayerFieldControlsLocked() && !ScriptContext_IsEnabled()
        && gPlayerAvatar.tileTransitionState == T_NOT_MOVING && !gPaletteFade.active && !CtrStartMenu_Busy();
}

/* A battle facility's own rooms, past its lobby: the party is the
 * challenge's there. */
static bool8 ChallengeRoom(void)
{
    u16 map = (u8)gSaveBlock1Ptr->location.mapGroup << 8 | (u8)gSaveBlock1Ptr->location.mapNum;

    switch (map)
    {
    case MAP_BATTLE_FRONTIER_BATTLE_TOWER_ELEVATOR:
    case MAP_BATTLE_FRONTIER_BATTLE_TOWER_CORRIDOR:
    case MAP_BATTLE_FRONTIER_BATTLE_TOWER_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_TOWER_MULTI_CORRIDOR:
    case MAP_BATTLE_FRONTIER_BATTLE_TOWER_MULTI_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_DOME_CORRIDOR:
    case MAP_BATTLE_FRONTIER_BATTLE_DOME_PRE_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_DOME_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_PALACE_CORRIDOR:
    case MAP_BATTLE_FRONTIER_BATTLE_PALACE_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_ARENA_CORRIDOR:
    case MAP_BATTLE_FRONTIER_BATTLE_ARENA_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_FACTORY_PRE_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_FACTORY_BATTLE_ROOM:
    case MAP_BATTLE_FRONTIER_BATTLE_PIKE_CORRIDOR:      /* its rooms: CtrStartMenu_Available */
    case MAP_BATTLE_FRONTIER_BATTLE_PIKE_ROOM_FINAL:
    case MAP_SLATEPORT_CITY_BATTLE_TENT_CORRIDOR:
    case MAP_SLATEPORT_CITY_BATTLE_TENT_BATTLE_ROOM:
    case MAP_FALLARBOR_TOWN_BATTLE_TENT_CORRIDOR:
    case MAP_FALLARBOR_TOWN_BATTLE_TENT_BATTLE_ROOM:
    case MAP_VERDANTURF_TOWN_BATTLE_TENT_CORRIDOR:
    case MAP_VERDANTURF_TOWN_BATTLE_TENT_BATTLE_ROOM:
        return TRUE;
    default:
        return InTrainerHillChallenge();
    }
}

/* These interiors commit the party to a challenge. Keep the normal lobbies
 * and Pokémon Centers available, including after a challenge has ended. */
static bool8 RemotePcChallengeMap(void)
{
    u16 map = (u8)gSaveBlock1Ptr->location.mapGroup << 8 | (u8)gSaveBlock1Ptr->location.mapNum;

    switch (map)
    {
    case MAP_EVER_GRANDE_CITY_SIDNEYS_ROOM:
    case MAP_EVER_GRANDE_CITY_PHOEBES_ROOM:
    case MAP_EVER_GRANDE_CITY_GLACIAS_ROOM:
    case MAP_EVER_GRANDE_CITY_DRAKES_ROOM:
    case MAP_EVER_GRANDE_CITY_CHAMPIONS_ROOM:
    case MAP_EVER_GRANDE_CITY_HALL1:
    case MAP_EVER_GRANDE_CITY_HALL2:
    case MAP_EVER_GRANDE_CITY_HALL3:
    case MAP_EVER_GRANDE_CITY_HALL4:
    case MAP_EVER_GRANDE_CITY_HALL5:
    case MAP_EVER_GRANDE_CITY_HALL_OF_FAME:
        return TRUE;
    default:
        return ChallengeRoom();
    }
}

static bool8 RemotePcAvailable(void)
{
    return CtrExtras_Get("remote_pc") && FlagGet(FLAG_SYS_POKEMON_GET)
        && FieldIdle() && CtrStartMenu_Available() && !RemotePcChallengeMap() && !GetSafariZoneFlag();
}

/* party_menu.c: whether a mon's menu offers the Move Relearner's list
 * (RELEARN MOVES). Not in a facility's challenge, whose party is given back
 * as it was or shared, nor where another player has been told of the party. */
static bool8 PartyIsPlayers(void)
{
    return !ChallengeRoom() && !InBattlePike()
        && CurrentBattlePyramidLocation() == PYRAMID_LOCATION_NONE && !InMultiPartnerRoom()
        && !InUnionRoom() && !gReceivedRemoteLinkPlayers;
}

bool8 CtrMoves_RelearnHere(void)
{
    return CtrExtras_Get("relearn_moves") && PartyIsPlayers();
}

/* The same for the nickname (RENAME). */
bool8 CtrParty_RenameHere(void)
{
    return CtrExtras_Get("rename_mon") && PartyIsPlayers();
}

const u8 *CtrParty_RenameLabel(void)
{
    static u8 label[16];

    CtrLocale_ToGame(label, sizeof(label), CTR_TEXT("RENAME", "MOTE", "SURNOM", "NOME", "APELIDO", "SPITZNAME", "ニックネーム"));
    return label;
}

/* MOVE HELD ITEMS' entry of the ITEM menu, whose window is six letters wide. */
const u8 *CtrParty_MoveItemLabel(void)
{
    static u8 label[16];

    CtrLocale_ToGame(label, sizeof(label), CTR_TEXT("MOVE", "MOVER", "BOUGER", "SPOSTA", "TROCAR", "TAUSCH", "うごかす"));
    return label;
}

/* A sentence of ours with names of the game's in it, already in its letters:
 * '1' and '2' stand for them, '\n' for a new line. */
static void TextWithNames(u8 *dst, size_t size, const char *from, const u8 *one, const u8 *two)
{
    char part[64];
    size_t n = 0;

    while (*from && n + 1 < size)
    {
        size_t length = strcspn(from, "12\n");

        if (length)
        {
            if (length >= sizeof(part))
                length = sizeof(part) - 1;
            memcpy(part, from, length);
            part[length] = '\0';
            n += CtrLocale_ToGame(dst + n, size - n, part);
            from += length;
            continue;
        }
        if (*from == '\n')
            dst[n++] = CHAR_NEWLINE;
        else
            for (const u8 *name = *from == '1' ? one : two; *name != EOS && n + 1 < size; ++name)
                dst[n++] = *name;
        ++from;
    }
    dst[n] = EOS;
}

/* 3ds_pickup_notice.c. */
void CtrPickup_Text(u8 *dst, size_t size, const u8 *name, const u8 *item)
{
    TextWithNames(dst, size, CTR_TEXT("1 found 2!", "¡1 encontró 2!", "1 a trouvé 2!", "1 ha trovato 2!",
                                      "1 achou 2!", "1: 2 gefunden!", "1は 2を ひろった!"), name, item);
}

/* pokemon_storage_system.c, KEEP FREED ITEM with the Bag full. */
const u8 *CtrRelease_ToPCText(const u8 *item)
{
    static u8 text[64];

    TextWithNames(text, sizeof(text), CTR_TEXT("1 went to the PC.", "1 va al PC.", "1 va dans le PC.", "1 va nel PC.",
                                               "1 foi para o PC.", "1 ist nun im PC.", "1を パソコンに おくった!"), item, item);
    return text;
}

/* battle_script_commands.c, SWAP ON CATCH: what the battle's message box
 * says; '\n' starts its second line. */
const u8 *CtrCatch_Text(u8 which)
{
    static const char *const texts[] = {
        CTR_TEXT("Swap a POKéMON of your party\nfor the one you caught?", "¿Cambiar un POKéMON del equipo\npor el capturado?",
                 "Échanger un POKéMON de l'équipe\ncontre le nouveau?", "Scambiare un POKéMON in squadra\ncon quello catturato?",
                 "Trocar um POKéMON da equipe\npelo que você capturou?", "Ein POKéMON des Teams gegen\ndas gefangene tauschen?",
                 "てもちの ポケモンと\nいれかえますか?"),
        CTR_TEXT("Which one goes to the PC?", "¿Cuál va al PC?", "Lequel va dans le PC?", "Quale va nel PC?",
                 "Qual deles vai para o PC?", "Welches kommt auf den PC?", "どの ポケモンを\nパソコンに おくりますか?"),
        CTR_TEXT("It is holding MAIL.\nChoose another one.", "Lleva una CARTA.\nElige otro.", "Il tient une LETTRE.\nChoisissez-en un autre.",
                 "Ha un MESSAGGIO.\nScegline un altro.", "Ele está segurando uma CARTA.\nEscolha outro.",
                 "Es trägt einen BRIEF.\nWähle ein anderes.", "メールを もっています.\nほかの ポケモンを えらんでください."),
        CTR_TEXT("No other knows SURF or DIVE.\nChoose another one.", "Solo él sabe SURF o BUCEO.\nElige otro.",
                 "Lui seul sait SURF ou PLONGÉE.\nChoisissez-en un autre.", "Solo lui sa SURF o SUB.\nScegline un altro.",
                 "Só ele sabe SURFAR ou MERGULHO.\nEscolha outro.", "Nur es kann SURFER oder TAUCHER.\nWähle ein anderes.",
                 "ほかに なみのりや ダイビングを\nおぼえた ポケモンが いません."),
        CTR_TEXT(" was sent\nto the PC.", " fue enviado\nal PC.", " est envoyé\ndans le PC.", " è andato\nnel PC.",
                 " foi enviado\npara o PC.", " wurde auf\nden PC übertragen.", "は\nパソコンに おくられた!"),
        CTR_TEXT(" Lv.", " Nv.", " N.", " L.", " Nv.", " Lv.", " Lv"),
    };
    static u8 text[96];
    char line[128];
    const char *from = texts[which], *bar = strchr(from, '\n');
    size_t n, first = bar ? (size_t)(bar - from) : strlen(from);

    memcpy(line, from, first);
    line[first] = '\0';
    n = CtrLocale_ToGame(text, sizeof(text), line);
    if (bar && n + 2 < sizeof(text))
    {
        text[n++] = CHAR_NEWLINE;
        CtrLocale_ToGame(text + n, sizeof(text) - n, bar + 1);
    }
    return text;
}

/* Where that list goes back to: the field when the party menu is in this
 * screen's window, with the top held. Held again after the list, the top
 * would keep the list's last frame, faded to black. */
bool8 CtrMoves_RelearnToField(void)
{
    return CtrVideo_TopHeld();
}

const u8 *CtrMoves_RelearnLabel(void)
{
    static u8 label[16];

    CtrLocale_ToGame(label, sizeof(label), CTR_TEXT("RELEARN", "RECORDAR", "RAPPELER", "RICORDA", "RELEMBRAR", "ERINNERN", "おもいだす"));
    return label;
}

/* A field message box is up (field_message_box.c), as when a person talks. */
static bool8 FieldMessageUp(void)
{
    return gMain.callback2 == CB2_Overworld && !IsFieldMessageBoxHidden() && !gPaletteFade.active;
}

/*
 * FLY on the map itself, as the party menu would let Fly be used: the
 * party's Pokemon that know it (not an egg), the Feather Badge, a map whose
 * type allows it (SetUpFieldMove_Fly), and the field free - no script, no
 * fade, nothing holding the player. A step under way is no bar: the flight
 * from the field ends it first (CtrFly_Start).
 */
static u8 MapFlyers(void)
{
    u8 flyers = 0;

    for (int i = 0; i < PARTY_SIZE && i < gPlayerPartyCount; ++i)
    {
        struct Pokemon *mon = &gPlayerParty[i];

        if (GetMonData(mon, MON_DATA_SPECIES) == SPECIES_NONE || GetMonData(mon, MON_DATA_IS_EGG))
            continue;
        for (int j = 0; j < MAX_MON_MOVES; ++j)
            if (GetMonData(mon, MON_DATA_MOVE1 + j) == MOVE_FLY)
            {
                flyers |= 1 << i;
                break;
            }
    }
    return flyers;
}

static bool8 MapFlyField(void)
{
    return !gMain.inBattle && gMain.callback2 == CB2_Overworld && !ArePlayerFieldControlsLocked()
        && !ScriptContext_IsEnabled() && !gPaletteFade.active && !CtrStartMenu_Busy()
        && Overworld_MapTypeAllowsTeleportAndFly(gMapHeader.mapType);
}

/* Of the ones that know Fly, the one chosen or last flown with, else the first. */
static u8 MapFlyerSlot(u8 flyers)
{
    if (flyers == 0)
        return PARTY_SIZE;
    if (sFlyerKnown)
        for (int i = 0; i < PARTY_SIZE; ++i)
            if (((flyers >> i) & 1) && GetMonData(&gPlayerParty[i], MON_DATA_PERSONALITY) == sFlyerPersonality)
                return i;
    for (int i = 0; i < PARTY_SIZE; ++i)
        if ((flyers >> i) & 1)
            return i;
    return PARTY_SIZE;
}

static void RememberFlyer(u8 slot)
{
    if (slot >= PARTY_SIZE)
        return;
    sFlyerPersonality = GetMonData(&gPlayerParty[slot], MON_DATA_PERSONALITY);
    sFlyerKnown = TRUE;
}

static u16 EnabledScreens(void)
{
    u16 mask = (1 << SCR_MAP) | (1 << SCR_BAG) | (1 << SCR_CARD) | (1 << SCR_OPTION);

    if (FlagGet(FLAG_SYS_POKEMON_GET))
        mask |= 1 << SCR_POKEMON;
    if (FlagGet(FLAG_SYS_POKEDEX_GET))
        mask |= 1 << SCR_POKEDEX;
    /* The Safari Zone's menu has neither (BuildSafariZoneStartMenu). */
    if (FlagGet(FLAG_SYS_POKENAV_GET) && CtrStartMenu_Available() && !GetSafariZoneFlag())
        mask |= 1 << SCR_POKENAV;
    if (CtrStartMenu_Available() && !GetSafariZoneFlag())
        mask |= 1 << SCR_SAVE;
    if (CtrNuzlockeUi_Enabled())
        mask |= 1 << SCR_NUZLOCKE;
    return mask;
}

/*
 * What the battle controllers wait for. Their input handlers call in here
 * every frame they run (CtrBattleMenu_*Input); last frame's call is what the
 * bottom screen shows.
 */
enum { ASK_NONE, ASK_ACTION, ASK_MOVE, ASK_TARGET };

typedef struct
{
    u8 kind, battler;
} BattleAsk;

static BattleAsk sAsk, sAsked;
static u8 sBattleTap = 0xFF;   /* a tap for the controller to take */
static bool8 sMoveCancel;      /* the move menu's cursor is on CANCEL */
static bool8 sQuickBallTap;    /* the ball button was tapped */
static bool8 sQuickBallFocus;  /* the D-pad is on the ball button (A throws) */

/*
 * The quick ball (battle_controller_player.c, an optional patch in the
 * public tree): the ball X or the ball button would throw now, or
 * ITEM_NONE. Without that patch no battle offers one.
 */
u16 __attribute__((weak)) CtrBattle_QuickBallItem(void)
{
    return ITEM_NONE;
}

bool8 __attribute__((weak)) CtrBattle_QuickBallCycle(s8 direction)
{
    (void)direction;
    return FALSE;
}

/* Frames a screen of the game with none of its own here has been up before the field's map and dock give way
 * to the idle backdrop: a map being loaded goes by quicker than that. */
#define PAD_APPEARS_AFTER 45

/*
 * The game's screens drawn here over the idle backdrop (MODE_PAD), each from the first frame its own
 * callback runs to the last: the screen says so itself, nothing is waited for, so neither the field's map
 * nor the game's own picture of it is on show while it is being set up.
 */
static bool8 PadScreenActive(void)
{
    return CtrBlender_Active() || CtrContest_Active() || CtrEasyChat_Active() || CtrFactory_Active();
}

/* From the main menu to the field (main_menu.c): no black screen, the idle backdrop. */
static bool8 sPreField;

void CtrBottom_PreField(bool8 on)
{
    sPreField = on;
}

/*
 * OPTION chosen on the main menu (main_menu.c, CB2_CtrOptionMenu): the OPTIONS
 * page alone here, without the dock's sections or the field's header, while the
 * game waits for it to close. Its rows read and write the save's options, so
 * without the save blocks, or without the screen's graphics, there is no page
 * to show: the menu is told at once that it is closed.
 */
static bool8 sMenuOptions;

void CtrBottom_MenuOptions(bool8 on)
{
    sMenuOptions = on && sRes.ready && gSaveBlock2Ptr != NULL;
    if (on && !sMenuOptions)
        CtrLog_Write(CTR_LOG_ERROR, "bottom: no options page for the main menu");
    sOptPopup = OPT_POPUP_NONE;
    if (sMenuOptions)
        sOptFocus = 0;   /* the row the buttons are on, shown from the start here */
}

/*
 * menu.c asks before putting a menu up: the modes whose screen draws the
 * game's menus as buttons (3ds_bottom_fieldmenu.inc), the screen being up.
 * The mode drawn is the one taken, not CurrentMode(), which is for the frame
 * (it tells the bottom screen the field has been reached) and runs once in
 * it; the game puts its menus up between two of those, when the mode drawn is
 * the one the player is looking at.
 */
bool8 CtrMenu_ShownBelow(void)
{
    return sRes.ready
        && (sShown.mode == MODE_OFF || sShown.mode == MODE_FIELD || sShown.mode == MODE_PAD);
}

/*
 * The CANCEL plate of a menu of the game's drawn as buttons has the focus: no
 * entry of the game's cursor stands on it, so the +Control Pad walks onto it
 * (3ds_bottom_focus.inc, FieldMenuCancelKeys) and the game sees no buttons
 * while it is there (CtrBottom_FilterKeys), its cursor left where it was.
 */
static bool8 sFmCancel;

bool8 CtrBottom_MenuOptionsOpen(void)
{
    return sMenuOptions;
}

/* MODE_PAD was the last of the game's screens: whatever follows it short of the field is one too. */
static bool8 sPadFollows;

static u8 CurrentMode(void)
{
    /* Before the field is reached too: the player's name is asked in the
     * professor's speech. */
    if (CtrNaming_IsOpen() || CtrChat_IsOpen())
        return MODE_NAMING;
    if (gMain.callback2 == CB2_Overworld)
    {
        sInGame = TRUE;
        sPreField = FALSE;
        sPadFollows = FALSE;
    }
    /* The title screen again (B on the main menu): its own bottom screen. */
    if (sPreField && CtrTitleScreen_RayquazaBg() >= 0)
        sPreField = FALSE;
    if (!sInGame || !gSaveBlock1Ptr || !gSaveBlock2Ptr)
        return MODE_OFF;
    /* Before the magnified stage: the contest is one, and its move choice is drawn here. */
    if (PadScreenActive())
    {
        sPadFollows = TRUE;
        return MODE_PAD;
    }
    /* The legendaries' cutscenes have the top screen to themselves, the
     * bottom one dark under them. */
    if (CtrVideo_StageZoomed())
        return MODE_OFF;
    /* The Pokédex page of a mon just caught, over the battle. */
    if (CtrPokedex_IsCaughtMonPage())
        return MODE_DEX_CAUGHT;
    if (CtrPokenav_IsOpen())
        return MODE_POKENAV;
    if (CtrPokedex_IsOpen())
        return MODE_POKEDEX;
    /* The game's card, or its Frontier Pass (PLAYER with the pass): the
     * classic menus' own screens, in the window. */
    if (CtrTrainerCard_FieldOpen() || CtrFrontierPass_FieldOpen())
        return MODE_CARD;
    /* The summary from the field's or a battle's party menu, or from the
     * boxes, drawn here; a classic one has the whole screen (from the boxes,
     * MODE_STORAGE). */
    if (!sClassicMenus && CtrSummary_InWindow())
        return MODE_SUMMARY;
    /* Before the boxes: the bag can be opened from them, whole screen too. */
    if (gMain.callback2 == CB2_BagMenuRun && gBagMenu)
        return MODE_BAG_MENU;
    if (CtrShop_IsOpen())
        return MODE_SHOP;
    /* A summary opened from the boxes is on the whole screen too. */
    if (CtrStorage_IsOpen() || CtrVideo_BottomWhole())
        return MODE_STORAGE;
    if (FuncIsActiveTask(Task_HandleChooseMonInput))
        sPartyMenuCallback = gMain.callback2;
    if ((sPartyMenuCallback && gMain.callback2 == sPartyMenuCallback) || CtrParty_Building())
        return MODE_PARTY_MENU;
    if (gMain.inBattle)
    {
        /* A YES/NO box of the battle's (CtrBattle_YesNoTouch): its buttons,
         * as a menu of the game's. The scene of an evolution after the battle
         * asks with the same box. */
        if (CtrBattle_YesNoOnBottom() && !gPaletteFade.active)
        {
            static struct CtrFieldMenuView menu;

            if (CtrFieldMenu_GetView(&menu))
                return MODE_PAD;
        }
        if (gMain.callback2 == BattleMainCB2 && !gPaletteFade.active)
        {
            if (sAsked.kind == ASK_ACTION) return MODE_BATTLE_ACTION;
            if (sAsked.kind == ASK_MOVE) return MODE_BATTLE_MOVE;
            if (sAsked.kind == ASK_TARGET) return MODE_BATTLE_TARGET;
        }
        return MODE_BATTLE_INFO;
    }
    /* A screen of the game the bottom one does not draw: the idle backdrop. At once after one of those
     * drawn here (the summary a Rental Pokemon is looked at in being set up, the way back to the field),
     * or with a menu of the game's to answer; else once it has been up a moment (not on the way between
     * two maps). */
    {
        static MainCallback last;
        static u16 up;

        /* Another screen starts the wait again: a map being loaded goes by quicker than it. */
        if (gMain.callback2 != last || gMain.callback2 == CB2_Overworld)
            up = 0;
        last = gMain.callback2;
        if (gMain.callback2 != CB2_Overworld)
        {
            static struct CtrFieldMenuView menu;
            static struct CtrFieldListView list;

            if (up < 0xFFFF)
                ++up;
            if (sPadFollows || up > PAD_APPEARS_AFTER || CtrFieldMenu_GetView(&menu) || CtrFieldList_GetView(&list))
            {
                sPadFollows = TRUE;
                return MODE_PAD;
            }
        }
    }
    return MODE_FIELD;
}

/* ------------------------------------------------------------------------ */
/* Hidden sessions: the game's menus running under the world              */
/* ------------------------------------------------------------------------ */

static struct
{
    bool8 active, entered, battle;
    /* Opened by CtrBottom_KeepWorld: a game screen is on its way. */
    bool8 awaitMenu;
    u16 frames, away;
} sSession;

static void BeginSession(bool8 battle)
{
    if (!sSession.active)
        CtrLog_Write(CTR_LOG_VIDEO, "bottom screen: hidden menu session (%s)", battle ? "battle" : "field");
    sSession.active = TRUE;
    sSession.entered = FALSE;
    sSession.awaitMenu = FALSE;
    sSession.battle = battle;
    sSession.frames = sSession.away = 0;
}

/*
 * Whether the top screen holds its frame. A session holds from the first
 * press that leads to the menu (the fade out is not shown) through the menu
 * and back until the fade in is over. A screen the session did not expect -
 * an evolution, the move to forget, the fly map - is shown after a moment.
 */
static bool8 UpdateSession(u8 mode, bool8 planRunning)
{
    bool8 inMenu = mode == MODE_PARTY_MENU || mode == MODE_BAG_MENU || mode == MODE_POKENAV
                || mode == MODE_STORAGE || mode == MODE_POKEDEX || mode == MODE_SUMMARY || mode == MODE_CARD
                || mode == MODE_NAMING || mode == MODE_DEX_CAUGHT || mode == MODE_SHOP;
    bool8 home = gMain.callback2 == CB2_Overworld || gMain.callback2 == BattleMainCB2;

    if (inMenu && !sSession.active)
        BeginSession(gMain.inBattle);
    if (!sSession.active)
        return FALSE;
    ++sSession.frames;
    if (inMenu)
    {
        sSession.entered = TRUE;
        sSession.away = 0;
        return TRUE;
    }
    if (home)
    {
        sSession.away = 0;
        /* A screen asked for by the game (the shop's BUY, the bag to sell
         * from) starts a frame after the fade out: not the session's end. */
        if (sSession.awaitMenu && !sSession.entered && sSession.frames < 180)
            return TRUE;
        if ((sSession.entered || (!planRunning && sSession.frames > 30)) && !gPaletteFade.active)
        {
            sSession.active = FALSE;
            CtrLog_Write(CTR_LOG_VIDEO, "bottom screen: hidden menu session over");
            return FALSE;
        }
        return TRUE;
    }
    /* A menu's setup and the map reload pass through here too: brief. */
    return ++sSession.away < 40;
}

/* Hidden menus need not wait on their fades and slow text. */
static void FastForward(void)
{
    for (int i = 0; i < 6; ++i)
    {
        if (gPaletteFade.active)
            UpdatePaletteFade();
        RunTextPrinters();
    }
}
