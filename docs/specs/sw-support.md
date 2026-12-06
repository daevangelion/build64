# Shadow Warrior: support-library functions

Functions the Shadow Warrior game code calls that are in neither the game
reference (`ref/sw-game`) nor the Build API. Shadow Warrior was linked
against a separate support library whose source was never released. The
reference build (the oracle of `docs/specs/sw-oracle-fixtures.md`) uses a
reconstruction of it, and the fixtures were made with that reconstruction,
so a port matches the fixtures only if it computes exactly what this
document states. Written by Main; tags as in `docs/PROVENANCE.md` 6.

## 1. Approximate distances

Both functions take and return 32-bit signed integers and are pure. All
arithmetic is 32-bit two's complement and wraps. Every shift below is
applied to a non-negative value, so it rounds down [static].

**FindDistance2D(x, y)**

1. a = |x|, b = |y|. The absolute value of -2^31 stays -2^31 (wraps).
2. M = the larger of a and b, m = the smaller.
3. t = m + (m >> 1).
4. Result = M - (M >> 5) - (M >> 7) + (t >> 2) + (t >> 6).

FindDistance2D(0, 0) = 0. Against the true length, the result is between
0.961 and 1.041 times it, so it can fall either side of the exact length
(computed over large arguments by Main from the formula above).

**FindDistance3D(x, y, z)**

1. a = |x|, b = |y|, c = |z|, wrapping as above.
2. M = the largest of the three, and t = the sum of the other two (which of
   two equal values counts as the largest does not matter).
3. Result = M - (M >> 4) + (t >> 2) + (t >> 3).

Against the true length, the result is between 0.929 and 1.078 times it.

Game code often passes z already shifted (`dz >> 4`) because Build z units
are 16 times finer than x and y; that shift is the caller's, not part of the
function.

Check against the fixtures: `swbullet` tick 21, the player sprite's `xvel` =
FindDistance2D(player velocity x, player velocity y) >> 14 = 19 [oracle
swbullet trace record 21], where the exact length gives 20.
