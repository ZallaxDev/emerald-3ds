# Experimental live PokéNav (#299)

Enable **Options → General → Menus → Live PokéNav**. It is off by default,
and Classic Menus takes precedence. The original PokéNav remains available.

- Home: Hoenn map (the existing live dock map), Condition, Match Call, Ribbons.
- Condition: party order immediately, or search all party and PC Pokémon by
  any of the five contest attributes; select a row for all five values.
- Ribbons: Pokémon with ribbons, ranked by total, with contest ribbon ranks.
- Match Call: registered contacts, class/description, location and rematch
  readiness. Locked features stay unavailable.
- Actions: wait for the player to stop moving and for the field to be safe;
  open the original PokéNav and highlight the appropriate main-menu item.
  The player confirms the action themselves. The native functionality,
  graphics and animations are unchanged. Back returns to the live home.

The read-only adapter never creates a native PokéNav task or invokes its
input helpers while exploring. Storage and contacts scan at most six source
slots per game frame; ranking uses a stable bounded counting sort and is
cached. Only visible rows and the selected details enter the render snapshot.
The cache is discarded on tab changes, interruptions, resume and soft reset.
No new art assets or per-frame texture allocation are required.

## Validation still required before enabling by default

Host fixture exercises the actual controller and snapshot adapter, with
synthetic party/storage/contacts, egg filtering, bounded work, sorting, empty
lists, scroll bounds, cancel/timeout and safe idle handoff requests.

On an emulator and both Old and New 3DS:
- Compare default-off and Classic Menus with the original behavior.
- Walk/run, open each unlocked/unavailable view, filter, scroll and select.
  Check large/full storage (including eggs), long names and every language.
- Request Actions while walking; verify no menu until safely idle, correct
  original menu cursor, no injected confirmation and reliable return.
- Interrupt browsing/pending Actions with a wild battle, trainer/script,
  cutscene, door/map transition, fade, save, suspend/resume, soft reset and
  another dock tab. Confirm controls and menu state recover.
- Compare idle and moving frames and memory/texture-cache activity; check
  whether the new layout should be refined to match v4.2 more closely.
