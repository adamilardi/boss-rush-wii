/* The boss table. Order here = boss-select order = BOSS RUSH order.
 * To add a boss: write boss_<name>.c exporting a BossDef, declare it below,
 * and put it in BOSS_TABLE. See README "Adding a boss". */
#include "game.h"

extern const BossDef BOSS_KRAKEN;
extern const BossDef BOSS_MEGAJAW;
extern const BossDef BOSS_GRINDZ;

/* Not built yet: shown on boss-select as COMING SOON. */
static const BossDef BOSS_MEGA_ROBOT = {
    .name = "MEGA ROBOT",
    .tagline = "Giant mechanical menace",
    .implemented = 0,
};
static const BossDef BOSS_DRAGON_KING = {
    .name = "DRAGON KING",
    .tagline = "Fantasy fire-breathing finale",
    .implemented = 0,
};

const BossDef *const BOSS_TABLE[] = {
    &BOSS_KRAKEN,
    &BOSS_MEGAJAW,
    &BOSS_GRINDZ,
    &BOSS_MEGA_ROBOT,
    &BOSS_DRAGON_KING,
};
const int BOSS_COUNT = sizeof(BOSS_TABLE) / sizeof(BOSS_TABLE[0]);
