# Build API: sprite storage and sprite lists

Status: revision 1 (ApiWorld, dirty side, 2026-11-18). Part of the Build API
specification: `build-api.md` (inventory), `build-world.md` (tables),
`build-math.md`, `build-tiles.md`, `build-collision.md`, `build-render.md`.

Iteration order over these lists decides simulation results: the game
walks status lists to run actors, and the collision functions walk sector
lists and stop at, or prefer, the first sprite they meet. The order rules
below are therefore exact requirements, not implementation freedom.

## 0. Evidence

| Tag | What it is |
|---|---|
| `[oracle lists]` | A harness linked against the oracle's own objects (NBlood 497385d, engine and game, built without its modern extensions) that calls the real list functions with the sequence of section 7 and prints every list after every call. Vault: `notes/ApiWorld/hspr.cpp`, output `lists.txt` (sha256 `10c7145562230022...`). |
| `[oracle maps]` | The same harness loading all 55 maps of `BLOOD.RFF` through the game's own loader and dumping tables and lists; checked by `notes/ApiWorld/chkworld.py`. |
| `[oracle synth]` | Harness `hslope.cpp` on a synthetic three-sector map (section 6). |
| `[doc BUILD.H]`, `[doc BUILDINF.TXT]` | Ken Silverman's header for game programmers and his format/API notes, from his source release. |
| `[static]` | Read from source; not yet measured. |

## 1. Storage

Sprites live in the fixed table `sprite[]` (`build-world.md#sprite`). A
sprite is identified everywhere by its index in that table; indices are
stable for the life of the sprite and are stored in other records (owner
links, the game's extension records, collision return values). `[doc BUILD.H]`

Six `int16_t` arrays hold two families of linked lists, one family by
sector and one by status number: `[doc BUILD.H]`

| Array | Size | Meaning |
|---|---|---|
| `headspritesect[s]` | `MAXSECTORS+1` | first sprite of sector `s`, or -1 |
| `prevspritesect[i]`, `nextspritesect[i]` | `MAXSPRITES` | links of sprite `i` in its sector list |
| `headspritestat[t]` | `MAXSTATUS+1` | first sprite with status `t`, or -1 |
| `prevspritestat[i]`, `nextspritestat[i]` | `MAXSPRITES` | links of sprite `i` in its status list |

- `MAXSTATUS` is 1024. Status numbers 0..1023 are for the game; index 1024
  of `headspritestat` is the **free list**: every sprite that does not
  exist is on it, and its `statnum` is 1024. `[doc BUILD.H]` `[oracle lists]`
- Every existing sprite is on exactly one sector list (the one named by its
  `sectnum`) and exactly one status list (the one named by its `statnum`).
  `[doc BUILD.H]` `[oracle maps: 27,391 sprites, 7,514 sector lists, 337 status lists, no exception]`
- `Numsprites` (`int32_t`) is the number of existing sprites. `[oracle lists]`
- A forward walk is: start at the head, follow `next...[i]` until -1.
  `next` of the last element is always -1. This is the only traversal the
  engine's own functions may use (section 2 explains why `prev` cannot be
  trusted to be -1 at the head). `[doc BUILD.H]` `[oracle lists]`
- The game walks `headspritestat`/`nextspritestat` in 18 of its files and
  `headspritesect`/`nextspritesect` in 8; it reads the `prev` arrays only
  in its own list code and when saving. `[static: inventory script, build-api.md]`
- Callers that delete or move the current sprite inside a walk read
  `next...[i]` before they do so; the list functions do not make walks
  safe by themselves. `[doc BUILD.H]`

## 2. Two disciplines, one required

The Build engine's own list functions insert at the **head** of a list.
Blood does not use them. Blood's game code carries its own list functions,
which insert at the **tail**, and the open implementation installs them in
place of the engine's through function hooks, so that the engine's
internal callers use them too. `[static]` `[oracle lists]`

| | Discipline A: tail (Blood) | Discipline B: head (stock Build) |
|---|---|---|
| used by | Blood: game code and, through the hooks, every engine call | other Build games |
| new element lands | at the end of the list | at the front of the list |
| `prev` of the head | index of the **last** element | -1 |
| moving to the list it is already on | moves it to the end | does nothing |
| free list reuse | first in, first out | last in, first out (in the mode Blood's port selects) |
| sector of a free sprite | -1 | `MAXSECTORS` |

**build64 requires discipline A.** Discipline B is specified in section 5
so that a second game can select it; the selection is one value given to
the engine at start-up, never a compile-time fork of the callers.

Disposition proposal (for Main and the header owner): `engine/world`
implements sections 3 and 4 as `initspritelists`, `insertsprite`,
`deletesprite`, `changespritesect`, `changespritestat`. The game's own
`InsertSprite`, `DeleteSprite`, `ChangeSpriteSect`, `ChangeSpriteStat`
(ported with the game) keep their names and call them; the per-status
counter and the default field values of section 4.2 are game data and stay
in the game tree. The alternative, in which the game tree keeps its own
list code and the engine only owns the arrays, gives the same results as
long as the engine never writes the arrays itself.

## 3. Discipline A: list representation

For a list with elements e1, e2, ..., en (n >= 1) in walk order:
`[oracle lists: the "prev of head" column]` `[static]`

| Array entry | Value |
|---|---|
| head | e1 |
| `next[ek]`, k < n | e(k+1) |
| `next[en]` | -1 |
| `prev[ek]`, k > 1 | e(k-1) |
| `prev[e1]` | **en** (the last element; for n = 1 this is e1 itself) |

An empty list has head -1. The head's `prev` doubles as the tail pointer;
that is how appending is constant time. Code that walks backwards until
-1 never terminates on these lists.

**Append x to a list** (x is on no list of that family):

- list empty: head = x, `prev[x]` = x, `next[x]` = -1;
- otherwise, with head h and old last element t = `prev[h]`: `next[t]` = x,
  `prev[x]` = t, `next[x]` = -1, `prev[h]` = x; the head does not change.
- Then the sprite's `sectnum` (sector family) or `statnum` (status family)
  is set to the list's number. `[static]` `[oracle lists]`

**Remove x from its list** (the list is found from x's `sectnum` or
`statnum`), with p = `prev[x]` and n = `next[x]` read before any write:

| Position of x | Effect |
|---|---|
| only element | head = -1 |
| head, more elements follow | head = n; `prev[n]` = p (p is the last element, so the new head again points at the tail) |
| last, not head | `next[p]` = -1; `prev[head]` = p |
| in the middle | `next[p]` = n; `prev[n]` = p |

`prev[x]` and `next[x]` are left as they were. The sprite's `sectnum`
(sector family) or `statnum` (status family) is then set to -1. `[static]`
`[oracle lists]`

## 4. Discipline A: the functions

Range checks in this section are assertions in the original (fatal in a
checked build, absent otherwise). build64 treats a violated precondition
as a fatal error in test builds. `[static]`

### 4.1 initspritelists <a id="initspritelists"></a>

`void initspritelists(void);`

- Every `headspritesect[0..MAXSECTORS]` and `headspritestat[0..MAXSTATUS]`
  is set to -1.
- Then, for i = 0, 1, ..., P-1 in ascending order: `sprite[i].sectnum` =
  -1, the `xvel` field of sprite i (which Blood uses as a copy of the
  sprite's own index) = -1, and i is appended to the free list (so
  `statnum` = 1024).
- `Numsprites` = 0.
- Result: the free list is 0, 1, 2, ..., P-1 in that order. `[oracle lists]`
- P, the pool size, is 4096 in the original game and in the port's
  compatibility ("vanilla") mode, and the table size `MAXSPRITES` (16384)
  otherwise. Sprites at index P and above are on no list and are never
  handed out. `[static]` `[oracle lists: both pool sizes run]` In build64 P
  comes from the map pack (`architecture.md` 4.1) and must not exceed 4096
  if results are to match the original at pool exhaustion.
- `prevspritesect`/`nextspritesect` are not written. Their values for
  sprites that are not on a sector list are meaningless and must be
  excluded from state comparison. `[static]`

### 4.2 insertsprite <a id="insertsprite"></a>

`int32_t insertsprite(int16_t sectnum, int16_t statnum);`

Preconditions: 0 <= `sectnum` < `MAXSECTORS`; 0 <= `statnum` <= `MAXSTATUS`.

1. The new sprite is **the head of the free list**. If the free list is
   empty the function returns -1 and changes nothing. `[oracle lists: step 16]`
2. It is removed from the free list, and its whole record is set to zero
   bytes.
3. It is appended to status list `statnum`, then to sector list `sectnum`.
4. `Numsprites` is incremented; the index is returned.

Blood's own wrapper then gives every new sprite these field values, which
the game relies on: `cstat` = 128, `clipdist` = 32, `xrepeat` = `yrepeat` =
64, `owner` = -1, `extra` = -1, and the `xvel` field = the sprite's own
index; all other fields 0. It also clears the game's own per-sprite
arrays. `[static]` (The 16-bit `xvel`/`yvel`/`zvel` record fields are not
velocities in Blood; see `build-world.md#sprite`.)

Which index a new sprite gets: indices are handed out in free-list order.
After `initspritelists` that is 0, 1, 2, ...; after a map load with n
sprites it is n, n+1, ... (section 4.6). A deleted index goes to the
**end** of the free list, so it is reused only after every index that was
free before it has been used: with a pool of 4096, after deleting sprites
1, 2 and 0 in that order the next inserts return 6, 7, ..., 4095 and only
then 1, 2, 0. `[oracle lists: steps 12-16]`

### 4.3 deletesprite <a id="deletesprite"></a>

`int32_t deletesprite(int16_t spritenum);`

Preconditions: the sprite exists (0 <= `statnum` < `MAXSTATUS`, 0 <=
`sectnum` < `MAXSECTORS`).

1. (Game side: if `extra` > 0 the game's extension record is released
   first.)
2. The sprite is removed from its status list, then from its sector list.
3. It is appended to the **end** of the free list: `statnum` = 1024,
   `sectnum` = -1.
4. `Numsprites` is decremented.
5. Returns **the sprite index** (not 0). `[oracle lists: steps 6, 12, 13]`

The rest of the record is not cleared: `x`, `y`, `z`, `picnum`, `owner`,
`extra` and so on keep their last values until the index is handed out
again. `[static]`

### 4.4 changespritesect <a id="changespritesect"></a>

`int32_t changespritesect(int16_t spritenum, int16_t newsectnum);`

Preconditions: the sprite exists; 0 <= `newsectnum` < `MAXSECTORS`.

The sprite is removed from its sector list and appended to the list of
`newsectnum`. There is **no test for "already there"**: when `newsectnum`
equals the current sector the sprite moves to the end of that list.
Returns 0. `[oracle lists: steps 8 and 10]`

### 4.5 changespritestat <a id="changespritestat"></a>

`int32_t changespritestat(int16_t spritenum, int16_t newstatnum);`

Preconditions: the sprite exists; 0 <= `newstatnum` < `MAXSTATUS`.

The sprite is removed from its status list and appended to the list of
`newstatnum`; when the status is unchanged it moves to the end of the same
list. Returns 0. `[oracle lists: steps 9 and 11]`

After any of 4.2 to 4.5 the affected sprite is the last element of the
list it joined, so its `next` is -1. A walk that moves or deletes the
current sprite and then follows the sprite's `next` link ends at once.

### 4.6 State after a map load

The game's loader calls `initspritelists`, then for each sprite record of
the map in file order i = 0, 1, ..., n-1: removes i from the free list,
reads the record into `sprite[i]`, appends i to the sector list of its
stored `sectnum` and to the status list of its stored `statnum`, and sets
the `xvel` field to i. `[static]` Consequences, checked on every map:
`[oracle maps: 55 maps]`

- existing sprites are exactly indices 0..n-1 and `Numsprites` = n;
- every sector list and every status list is in ascending index order;
- `prev` of every list head is the list's last element;
- the free list starts at n.

The cook must reproduce this: sprites keep their file order as their
indices, and lists are built by appending in index order.

The status numbers stored in the maps are 0, 3, 4, 6, 10, 11 and 12 only
(9,594 / 4,984 / 4,136 / 4,373 / 1,200 / 1,204 / 1,900 sprites). `[oracle maps]`

## 5. Discipline B: stock Build

For a second game; not used by Blood. `[oracle lists: third and fourth sequence]` `[static]`

- Representation: `prev` of the head is -1; otherwise as section 1.
- `initspritelists`: all sector and status heads -1; the free list
  (status `MAXSTATUS`) is 0, 1, ..., `MAXSPRITES`-1; every sprite has
  `statnum` = `MAXSTATUS` and `sectnum` = `MAXSECTORS`, and the sprites
  are also chained in index order as "sector `MAXSECTORS`".
- `insertsprite(sectnum, statnum)`: returns -1 if `statnum` >=
  `MAXSTATUS` or the free list is empty. Otherwise takes the head of the
  free list and inserts it at the **front** of the status list and of the
  sector list. The record is not initialised. Returns the index.
- `deletesprite(spritenum)`: returns -1 if the sprite is already free.
  Otherwise unlinks it from both lists, sets `sectnum` = `MAXSECTORS`, and
  puts it on the free list: at the **front** in the 1996 compatibility
  mode (so the next insert returns the index just deleted), at the end in
  the port's default mode. Returns 0.
- `changespritesect(spritenum, newsectnum)`: returns -1 if `newsectnum`
  is outside 0..`MAXSECTORS` or the sprite is free; returns 0 without
  touching the lists if the sprite is already in that sector; otherwise
  unlinks and inserts at the front of the new list, returns 0.
- `changespritestat(spritenum, newstatnum)`: the same with status
  numbers and 0..`MAXSTATUS`.

The second columns of section 7 show the resulting orders.

## 6. setsprite <a id="setsprite"></a>

`int32_t setsprite(int16_t spritenum, const vec3_t *newpos);`

Used by one simulation file. `[static: inventory script]`

1. Unless `newpos` is the address of the sprite's own position, the
   sprite's `x`, `y`, `z` are set from `newpos`.
2. The sector containing (`newpos->x`, `newpos->y`) is searched with
   `updatesector` (`build-collision.md`), starting from the sprite's
   current sector.
3. If no sector is found the function returns -1. The position written in
   step 1 stays; the lists are unchanged.
4. If the sector found differs from the sprite's `sectnum`,
   `changespritesect` is called. If it is the same sector nothing is
   moved, so in discipline A the sprite does **not** go to the end of its
   list. Returns 0.

`z` is stored but plays no part in the sector search. `[oracle synth]`
`[static]`

Measured on the synthetic map of `build-world.md` section 12 (sector 0: a
4096-unit square with a square hole; sector 1: fills the hole; sector 2: a
triangle elsewhere), engine default lists: `[oracle synth]`

| Call | Returns | Sprite's sector after | Position after |
|---|---:|---:|---|
| sprite in sector 0 moved to (2048, 2048, 0) | 0 | 1 | (2048, 2048, 0) |
| the same sprite moved to (8300, 100, -5) | 0 | 2 | (8300, 100, -5) |
| a sprite in sector 0 moved to (50000, 50000, 7), outside every sector | -1 | 0 (unchanged) | (50000, 50000, 7) |
| a sprite in sector 1 moved to (100, 100, 9) | 0 | 0 | (100, 100, 9) |
| a sprite in sector 1 moved to (3072, 2048, 3), a point on the shared wall | 0 | 1 (unchanged) | (3072, 2048, 3) |
| a sprite in sector 0 moved to (4096, 4096, 4), a corner of sector 0 | 0 | 0 | (4096, 4096, 4) |

## 7. Worked example

Start from `initspritelists` with a pool of 4096 and no map. Sectors 3 and
5 and status numbers 1 and 6 are arbitrary. Lists are written in walk
order. Column A is required; column B is stock Build in the 1996
compatibility mode, for comparison. `[oracle lists]`

| # | Call | A returns | A: sector 3 | A: sector 5 | A: status 1 | A: status 6 | A: free list | B returns | B: sector 3 | B: sector 5 | B: status 1 | B: status 6 |
|---:|---|---:|---|---|---|---|---|---:|---|---|---|---|
| 0 | `initspritelists()` | | | | | | 0 1 2 ... 4095 | | | | | |
| 1 | `insertsprite(3,1)` | 0 | 0 | | 0 | | 1 2 ... 4095 | 0 | 0 | | 0 | |
| 2 | `insertsprite(3,1)` | 1 | 0 1 | | 0 1 | | 2 3 ... 4095 | 1 | 1 0 | | 1 0 | |
| 3 | `insertsprite(3,6)` | 2 | 0 1 2 | | 0 1 | 2 | 3 4 ... 4095 | 2 | 2 1 0 | | 1 0 | 2 |
| 4 | `insertsprite(5,1)` | 3 | 0 1 2 | 3 | 0 1 3 | 2 | 4 5 ... 4095 | 3 | 2 1 0 | 3 | 3 1 0 | 2 |
| 5 | `insertsprite(3,1)` | 4 | 0 1 2 4 | 3 | 0 1 3 4 | 2 | 5 6 ... 4095 | 4 | 4 2 1 0 | 3 | 4 3 1 0 | 2 |
| 6 | `deletesprite(1)` | 1 | 0 2 4 | 3 | 0 3 4 | 2 | 5 6 ... 4095 1 | 0 | 4 2 0 | 3 | 4 3 0 | 2 |
| 7 | `insertsprite(5,6)` | 5 | 0 2 4 | 3 5 | 0 3 4 | 2 5 | 6 7 ... 4095 1 | 1 | 4 2 0 | 1 3 | 4 3 0 | 1 2 |
| 8 | `changespritesect(0,5)` | 0 | 2 4 | 3 5 0 | 0 3 4 | 2 5 | unchanged | 0 | 4 2 | 0 1 3 | 4 3 0 | 1 2 |
| 9 | `changespritestat(4,6)` | 0 | 2 4 | 3 5 0 | 0 3 | 2 5 4 | unchanged | 0 | 4 2 | 0 1 3 | 3 0 | 4 1 2 |
| 10 | `changespritesect(3,5)` (same sector) | 0 | 2 4 | 5 0 3 | 0 3 | 2 5 4 | unchanged | 0 | 4 2 | 0 1 3 | 3 0 | 4 1 2 |
| 11 | `changespritestat(2,6)` (same status) | 0 | 2 4 | 5 0 3 | 0 3 | 5 4 2 | unchanged | 0 | 4 2 | 0 1 3 | 3 0 | 4 1 2 |
| 12 | `deletesprite(2)` | 2 | 4 | 5 0 3 | 0 3 | 5 4 | 6 ... 4095 1 2 | 0 | 4 | 0 1 3 | 3 0 | 4 1 |
| 13 | `deletesprite(0)` | 0 | 4 | 5 3 | 3 | 5 4 | 6 ... 4095 1 2 0 | 0 | 4 | 1 3 | 3 | 4 1 |
| 14 | `insertsprite(3,1)` | 6 | 4 6 | 5 3 | 3 6 | 5 4 | 7 ... 4095 1 2 0 | 0 | 0 4 | 1 3 | 0 3 | 4 1 |

After step 14, in A: `prev` of each head is that list's last element
(sector 3: 6; sector 5: 3; status 1: 6; status 6: 4); `Numsprites` = 4;
the free list has 4092 entries. In B every head's `prev` is -1 and the
free list is 2, 5, 6, 7, ... `[oracle lists]`

Continuing in A: `[oracle lists: steps 15-17]`

| # | Call | Returns | Afterwards |
|---:|---|---|---|
| 15 | `insertsprite(5,1)` 4089 times | 7, 8, ..., 4095 | free list is 1 2 0 |
| 16 | `insertsprite(3,6)` five times | 1, 2, 0, -1, -1 | free list empty; `Numsprites` = 4096 |
| 17 | | | sector 3: 4 6 1 2 0; status 6: 5 4 1 2 0 |

Continuing in B from step 14 instead: five `insertsprite(3,6)` return 2, 5,
6, 7, 8, after which sector 3 is 8 7 6 5 2 0 4 and status 6 is 8 7 6 5 2 4
1. `[oracle lists]`

With the larger pool (16384) every row of A is identical except that 4095
becomes 16383 and step 15 takes 16377 inserts. `[oracle lists: second sequence]`

## 8. What a clean implementation must not assume

- That `prev...[head]` is -1 (section 3).
- That moving a sprite to its own sector or status is a no-op (4.4, 4.5).
- That the lowest free index is used first, or that the most recently
  freed index is reused first (4.2).
- That `deletesprite` returns 0 (4.3), or that a deleted sprite's record is
  cleared, or that its `sectnum` is `MAXSECTORS`.
- That the sector links of a free sprite hold anything (4.1).
- That sprite positions agree with `sectnum`: 1,166 of the 27,391 map
  sprites lie outside their sector's outline by an even-odd point test,
  and the lists follow `sectnum`, not geometry. `[oracle maps]`

## 9. Not verified

- The original 1997 executable was not run; all behaviour above is that
  of the open implementation, which is the project's oracle (D1).
- Pool exhaustion in a real game (insert returning -1 during play) was
  exercised only in the harness.
- The interaction of the game's save code with stale `prev`/`next`
  entries was not exercised; section 4.1 states what is meaningless.
