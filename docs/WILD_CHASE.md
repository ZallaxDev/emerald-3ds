# Wild Pokémon that run at the player

OPTIONS > FIELD > **WILD CHASE** (SOME by default), with VISIBLE WILD on:
OFF, SOME (one in three) or ALL of the visible wild Pokémon notice the player
within four tiles where they live and run at them at the player's walking
pace. Once, as one notices the player, it hops with the trainers' "!" over it
and their alarm sound, then its cry; it does not start a battle before that hop
is over. Touching the player starts the battle, as before. One gives up after
ten seconds or eight tiles and strolls on.

The setting only decides how many may chase. One that chases behaves the same
in every setting: same notice range, speed and give-up rules. The setting is
read every frame: raising it lets more of those already about chase; lowering
it (OFF above all) makes those that may no longer chase vanish, as the extra
ones do when VISIBLE WILD is lowered, so none keeps running at the player.
VISIBLE WILD OFF still removes every one of them, as before.

- `patches/pokeemerald/0102-visible-wild-chase.patch` (`src/wild_encounter.c`):
  each one rolls `chaseRoll` when it appears; `VisibleMayChase` reads the
  setting and that roll; `VisibleNotice` watches the player's tile; a chasing
  one steps towards the player at speed 2 and gives up after 600 frames or
  8 tiles.
  The "!" is `CreateExclamationMarkOverSprite` (`src/trainer_see.c`), the
  trainers' icon and hop over any sprite.
- `3ds_port/src/3ds_extras.c`: the `wild_chase` option (OFF / SOME / ALL).

No art and no new text. The idea comes from Twin Embers' aggressive visible
wild Pokémon; no code was taken from it.
