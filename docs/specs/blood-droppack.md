# Blood drop packs: a dead player's kit as one pickup

Scope: a match option, designed with and approved by the user on
2026-12-04. Written by Main. This is the contract for the engine side (menu,
server option, match record) and the game side (the rule), plus the
acceptance checks. Game internals are left out.

## 1. Rule

- **Option.** DROP PACKS is off by default in every multiplayer mode (co-op,
  BloodBath, teams). Off is stock Blood: nothing drops.
- **On death** with the option on, one pack spawns at the body. It holds:
  - every weapon the player carried;
  - all their ammo;
  - their inventory items with their charges (medkit, crystal ball, beast
    vision, jump boots, diving suit and the rest).

  It never holds armour, active power-ups or keys. Keys keep the match's
  existing `keys` option (lost, kept or shared). A player with only the
  pitchfork, no ammo and no items drops nothing.
- **Picture.** The pickup sprite of the dead player's current weapon. If that
  is the pitchfork, the pack uses the sprite of the best weapon it holds, by
  the game's weapon order.
- **Pickup.**
  - Anyone may take it, the dead player too after respawning.
  - The taker gets the weapons they lack, ammo up to their limits, and items
    up to their limits. What does not fit is lost, and the pack is removed.
  - One pickup sound, and the message `Picked up a pack`.
- **Lifetime.** 30 s, 900 ticks, then it vanishes. Packs are removed on map
  change.
- **Authority.** The rule runs where the game simulates: local play and
  split-screen, and the server online. Online clients see the pack as an
  ordinary sprite; the protocol does not change.
- **Saves.** A pack is a world object and is saved and loaded with the world,
  remaining ticks included.

## 2. Interface

- **`game_match_t`** (`include/b64/game.h`) gains `int32_t drop_packs;`
  (0 off, 1 on), added at the end of the struct. The game ignores it in
  single player.
- **Front end:** a DROP PACKS item, OFF/ON, in the match setup for co-op,
  BloodBath and teams. Stored with the other match settings in the settings
  record.
- **Server:** `b64-server --drop-packs` sets it for the match; clients do not
  choose it.
- **Bots** (`docs/specs/blood-bots.md`): `game_bot_items` lists live packs
  with `cls = GAME_BOT_ITEM_PACK` (a new class) and `amount` = the game's value
  of the contents, and the game's goal and action tables gain "get pack".

## 3. Acceptance

1. **Host test:**
   - a player with a known kit dies with the option on;
   - the pack's contents equal the kit minus armour, power-ups and keys;
   - another player picks it up and gets exactly what fits; a second test has
     the respawned owner pick it up;
   - an untaken pack vanishes at tick 900;
   - a pack saved and loaded mid-life keeps its contents and remaining ticks.
2. **Off by default** changes nothing: the oracle sessions and the game's host
   gates (`blood-trace blood-long blood-units blood-camp blood-mp`) pass
   unchanged, with equal state hashes.
3. **Local split-screen:** a 4-player BloodBath scene with the option on, in
   which packs drop and are taken.
4. **Online:** the online suite with `--drop-packs` on BB1. Packs appear on
   every client, hashes are equal, and the duplicate-sound check passes.
5. **Hardware:** one online match on the user's M64 with drop packs on.

## 4. Delivery

After the bots' phase 3 (`docs/specs/blood-bots.md` 9). A clean agent adds
the match field, the menu item and the server option. A game agent then
implements the rule and the bots' pack entries.
