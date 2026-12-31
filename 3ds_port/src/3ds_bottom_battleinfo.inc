/* Part of 3ds_bottom_ui.c: what a battle's menus tell on top of the game's:
 * how a move does against the foe (MOVE EFFECT), the stats raised or lowered
 * (STAT CHANGES) and the turns the weather and the like have left (WEATHER,
 * TURNS). All are extras, off by default (3ds_extras.c).
 * Only read here: nothing of the battle's state is written. */

/* A move against a foe; EFF_NONE when there is nothing to tell. */
enum { EFF_NONE, EFF_IMMUNE, EFF_QUARTER, EFF_HALF, EFF_ONE, EFF_DOUBLE, EFF_QUAD };

static bool8 BattlerThere(u8 b)
{
    return b < gBattlersCount && !(gAbsentBattlerFlags & (1u << b)) && gBattleMons[b].species != SPECIES_NONE
        && gBattleMons[b].hp != 0;
}

/* The type a move will have when `user` attacks: Hidden Power's comes from
 * its IVs and Weather Ball's from the weather (Cmd_hiddenpowercalc,
 * Cmd_setweatherballtype). */
static u8 MoveTypeNow(u16 move, u8 user)
{
    const struct BattlePokemon *mon = &gBattleMons[user];

    if (gBattleMoves[move].effect == EFFECT_HIDDEN_POWER)
    {
        u8 bits = (mon->hpIV & 1) | (mon->attackIV & 1) << 1 | (mon->defenseIV & 1) << 2 | (mon->speedIV & 1) << 3
                | (mon->spAttackIV & 1) << 4 | (mon->spDefenseIV & 1) << 5;
        u8 type = (NUMBER_OF_MON_TYPES - 3) * bits / 63 + 1;

        return type >= TYPE_MYSTERY ? type + 1 : type;
    }
    if (gBattleMoves[move].effect == EFFECT_WEATHER_BALL)
    {
        for (int b = 0; b < gBattlersCount; ++b)
            if (BattlerThere(b)
             && (gBattleMons[b].ability == ABILITY_CLOUD_NINE || gBattleMons[b].ability == ABILITY_AIR_LOCK))
                return gBattleMoves[move].type;
        if (gBattleWeather & B_WEATHER_RAIN)
            return TYPE_WATER;
        if (gBattleWeather & B_WEATHER_SANDSTORM)
            return TYPE_ROCK;
        if (gBattleWeather & B_WEATHER_SUN)
            return TYPE_FIRE;
        if (gBattleWeather & B_WEATHER_HAIL)
            return TYPE_ICE;
    }
    return gBattleMoves[move].type;
}

/* Whether the player can know a foe's ability: its species has only the one,
 * or it has shown it in this battle. */
static bool8 FoeAbilityKnown(u8 foe)
{
    const struct BattlePokemon *mon = &gBattleMons[foe];
    const u8 *own = gSpeciesInfo[mon->species].abilities;

    if (own[0] == mon->ability && (own[1] == ABILITY_NONE || own[1] == own[0]))
        return TRUE;
    return gBattleResources && gBattleResources->battleHistory
        && gBattleResources->battleHistory->abilities[foe] == mon->ability;
}

/*
 * How a move does against a foe, by the game's own table and rules (TypeCalc,
 * battle_script_commands.c, and the abilities that absorb a type). A move of
 * a fixed damage, a one-hit KO or a counter is only ever stopped by the type.
 */
static u8 MoveEffectOn(u16 move, u8 user, u8 foe)
{
    const struct BattlePokemon *mon = &gBattleMons[foe];
    bool8 fixed = FALSE, known = FoeAbilityKnown(foe);
    u32 mult = 4;   /* quarters */
    u8 type;

    if (move == MOVE_NONE || move >= MOVES_COUNT || move == MOVE_STRUGGLE || gBattleMoves[move].power == 0)
        return EFF_NONE;
    switch (gBattleMoves[move].effect)
    {
    case EFFECT_BIDE:
    case EFFECT_FUTURE_SIGHT:
    case EFFECT_BEAT_UP:
        return EFF_NONE;    /* no type to their damage */
    case EFFECT_OHKO:
    case EFFECT_SUPER_FANG:
    case EFFECT_DRAGON_RAGE:
    case EFFECT_LEVEL_DAMAGE:
    case EFFECT_PSYWAVE:
    case EFFECT_SONICBOOM:
    case EFFECT_COUNTER:
    case EFFECT_MIRROR_COAT:
    case EFFECT_ENDEAVOR:
        fixed = TRUE;
        break;
    }
    type = MoveTypeNow(move, user);
    for (int i = 0; TYPE_EFFECT_ATK_TYPE(i) != TYPE_ENDTABLE; i += 3)
    {
        if (TYPE_EFFECT_ATK_TYPE(i) == TYPE_FORESIGHT)
        {
            if (mon->status2 & STATUS2_FORESIGHT)
                break;
            continue;
        }
        if (TYPE_EFFECT_ATK_TYPE(i) != type)
            continue;
        if (TYPE_EFFECT_DEF_TYPE(i) == mon->types[0])
            mult = mult * TYPE_EFFECT_MULTIPLIER(i) / 10;
        if (TYPE_EFFECT_DEF_TYPE(i) == mon->types[1] && mon->types[0] != mon->types[1])
            mult = mult * TYPE_EFFECT_MULTIPLIER(i) / 10;
    }
    if (known
     && ((mon->ability == ABILITY_LEVITATE && type == TYPE_GROUND)
      || (mon->ability == ABILITY_VOLT_ABSORB && type == TYPE_ELECTRIC)
      || (mon->ability == ABILITY_WATER_ABSORB && type == TYPE_WATER)
      || (mon->ability == ABILITY_FLASH_FIRE && type == TYPE_FIRE && !(mon->status1 & STATUS1_FREEZE))
      || (mon->ability == ABILITY_WONDER_GUARD && mult <= 4)))
        mult = 0;
    if (mult == 0)
        return EFF_IMMUNE;
    if (fixed)
        return EFF_NONE;
    return mult == 1 ? EFF_QUARTER : mult == 2 ? EFF_HALF : mult == 4 ? EFF_ONE : mult == 8 ? EFF_DOUBLE : EFF_QUAD;
}

/* The species seen before the battle being fought. The game marks a foe seen
 * as it comes in, so its own flags would tell of one never met before. */
static u8 sSeenBefore[NUM_DEX_FLAG_BYTES];

/* Every frame (CtrBottom_Frame): kept up to date out of battle only. */
static void NoteSeenSpecies(void)
{
    if (!gMain.inBattle && gSaveBlock2Ptr && CtrExtras_Get("move_effect"))
        memcpy(sSeenBefore, gSaveBlock2Ptr->pokedex.seen, sizeof(sSeenBefore));
}

/* The same, told only of a species met before this battle (or caught): the
 * types of a new one stay for the player to find out. */
static u8 MoveEffectTold(u16 move, u8 user, u8 foe)
{
    u16 number = SpeciesToNationalPokedexNum(gBattleMons[foe].species);

    if (number == 0 || number > NATIONAL_DEX_COUNT)
        return EFF_NONE;
    if (!(sSeenBefore[(number - 1) / 8] & (1 << ((number - 1) % 8))) && !GetSetPokedexFlag(number, FLAG_GET_CAUGHT))
        return EFF_NONE;
    return MoveEffectOn(move, user, foe);
}

/* Whether the move and target plates have room for how a move does. Not in a
 * link battle: only the leader's console has all of gBattleMons there. Held to
 * for the whole battle, whatever is known of the foes, so that the plates keep
 * their size and WarmBattleMenus makes the right ones. */
static bool8 MoveEffectRoom(void)
{
    return !(gBattleTypeFlags & BATTLE_TYPE_LINK) && CtrExtras_Get("move_effect") && MakeTallPlates();
}

/* The four moves of the menu: against the one foe there or, with two, against
 * each, the one at the left of the screen first, as the target choice has them.
 * The game names the places from the foes' side: OPPONENT_RIGHT is drawn at the
 * left (sBattlerCoords). */
static void SnapshotMoveEffects(ViewState *s, u8 user)
{
    u8 left = GetBattlerAtPosition(B_POSITION_OPPONENT_RIGHT), right = GetBattlerAtPosition(B_POSITION_OPPONENT_LEFT);
    bool8 leftThere = gBattlersCount > 2 && BattlerThere(left), rightThere = BattlerThere(right);

    s->effectRoom = MoveEffectRoom();
    if (!s->effectRoom)
        return;
    s->twoFoes = leftThere && rightThere;
    for (int i = 0; i < MAX_MON_MOVES; ++i)
    {
        if (leftThere)
            s->moveEffect[i][0] = MoveEffectTold(s->moves4.moves[i], user, left);
        if (rightThere)
            s->moveEffect[i][s->twoFoes ? 1 : 0] = MoveEffectTold(s->moves4.moves[i], user, right);
    }
}

/* The chosen move against each foe of the target choice. */
static void SnapshotTargetEffects(ViewState *s, u8 user)
{
    u16 move = gBattleMons[user].moves[gMoveSelectionCursor[user] & 3];

    s->effectRoom = MoveEffectRoom();
    if (!s->effectRoom)
        return;
    for (int i = 0; i < MAX_BATTLERS_COUNT; ++i)
    {
        u8 b = GetBattlerAtPosition(sTargetPlatePos[i]);

        if (s->targets[i].species && s->targets[i].live && BattlerThere(b) && GetBattlerSide(b) != B_SIDE_PLAYER)
            s->targets[i].effect = MoveEffectTold(move, user, b);
    }
}

/* In the order the summary lists them. */
static const u8 sStageStats[STAGE_STATS] = {STAT_ATK, STAT_DEF, STAT_SPATK, STAT_SPDEF, STAT_SPEED, STAT_ACC, STAT_EVASION};

static void SnapshotStageLine(StageLine *line, u8 b)
{
    const struct BattlePokemon *mon = &gBattleMons[b];
    bool8 any = FALSE;
    int k = 0;

    for (int i = 0; i < STAGE_STATS; ++i)
        any |= (line->stage[i] = mon->statStages[sStageStats[i]] - DEFAULT_STAT_STAGE) != 0;
    line->shown = any;
    for (; any && k < POKEMON_NAME_LENGTH && mon->nickname[k] != EOS; ++k)
        line->nick[k] = mon->nickname[k];
    line->nick[k] = EOS;
}

/* The action menu's: the foes', one line each, and the one choosing's. Not
 * in a link battle, as the moves' effects. */
static void SnapshotStages(ViewState *s, u8 user)
{
    int n = 0;

    if (s->safari || (gBattleTypeFlags & BATTLE_TYPE_LINK) || !CtrExtras_Get("stat_changes"))
        return;
    for (int i = 0; i < 2; ++i)
    {
        u8 b = GetBattlerAtPosition(i ? B_POSITION_OPPONENT_RIGHT : B_POSITION_OPPONENT_LEFT);

        if (!BattlerThere(b))
            continue;
        SnapshotStageLine(&s->stages[n], b);
        n += s->stages[n].shown;
    }
    if (BattlerThere(user))
        SnapshotStageLine(&s->stages[STAGE_OWN], user);
}

/* The action menu's: the weather and each side's REFLECT and the like. The
 * game counts them down at a turn's end. Only the leader of a link battle
 * keeps the counts, so no player there is told them. */
static void SnapshotTurns(ViewState *s)
{
    TurnsView *t = &s->turns;
    u16 lasting = B_WEATHER_RAIN_PERMANENT | B_WEATHER_SANDSTORM_PERMANENT | B_WEATHER_SUN_PERMANENT;

    if (s->safari || (gBattleTypeFlags & BATTLE_TYPE_LINK) || !CtrExtras_Get("battle_turns"))
        return;
    t->sky = gBattleWeather & B_WEATHER_RAIN ? SKY_RAIN : gBattleWeather & B_WEATHER_SANDSTORM ? SKY_SANDSTORM
           : gBattleWeather & B_WEATHER_SUN ? SKY_SUN : gBattleWeather & B_WEATHER_HAIL ? SKY_HAIL : SKY_NONE;
    if (t->sky != SKY_NONE && !(gBattleWeather & lasting))
        t->skyTurns = gWishFutureKnock.weatherDuration;
    for (int side = 0; side < 2; ++side)
    {
        const struct SideTimer *timer = &gSideTimers[side];

        t->side[side][SIDE_REFLECT] = timer->reflectTimer;
        t->side[side][SIDE_LIGHT_SCREEN] = timer->lightscreenTimer;
        t->side[side][SIDE_SAFEGUARD] = timer->safeguardTimer;
        t->side[side][SIDE_SPIKES] = timer->spikesAmount;
        t->side[side][SIDE_MIST] = timer->mistTimer;
    }
}
