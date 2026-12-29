#ifndef CTR_BATTLE_TAUNT_H
#define CTR_BATTLE_TAUNT_H

/* Once a frame while the player waits at the battle's action menu
 * (3ds_battle_taunt.c): every few seconds of no input a Pokémon moves, now
 * and then with its cry and the other side's answer. Nothing in a build made
 * with BATTLE_TAUNT=0. */
void CtrBattleTaunt_Waiting(void);

/* A move is chosen, or one begins: the idle animations still playing end at
 * once, their Pokémon back in place. The target's blinking and the moves'
 * animations use the same sprites: one left the foe up and to the left of its
 * place for the rest of the battle. Nothing for the game's own animations. */
void CtrBattleTaunt_Stop(void);

/* The game's fainting cry for a battler has started (the controllers'
 * CONTROLLER_FAINTINGCRY): its front picture winds down slowly before the
 * slide, unless settings.txt has battle_slow_faint=0. */
void CtrBattleTaunt_FaintCry(u8 battler);

#endif
