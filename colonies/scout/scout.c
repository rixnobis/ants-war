/* Scout: a pheromone economy. A worker that finds food drops a trail of marks on the way home; other
 * workers with an empty crop climb the strongest scent to reach food they cannot see yet. Coordination
 * is through the map (stigmergy), not shouts, so it keeps working when the colony is spread thin. */
#include "ants.h"

static ants_self me;
static ants_seen seen[32];
static ants_scent scent[32];
static uint8_t stamp[1024] __attribute__((aligned(4)));
static uint32_t rng_state;

/* A mark's value says what it is: 'F' on the trail to food, 'H' on the trail home. */
#define MARK_FOOD 0x46  /* 'F' */
#define MARK_HOME 0x48  /* 'H' */

static int iabs(int v) { return v < 0 ? -v : v; }
static int d2(int dx, int dy) { return (int)((uint32_t)(dx * dx) + (uint32_t)(dy * dy)); }
static int in_contact(int dx, int dy) { return d2(dx, dy) <= ANTS_CONTACT * ANTS_CONTACT; }

static uint32_t rng(void) { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; }

static void walk(int dx, int dy) {
    int lim = 16 + 8 * me.speed;
    int m = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
    if (m > lim) { dx = dx * lim / m; dy = dy * lim / m; }
    ants_move(dx, dy);
}

static void wander(void) {
    static int hx, hy, ttl;
    if (ttl <= 0) {
        uint32_t r = rng();
        int lim = 16 + 8 * me.speed;
        hx = ((int)(r % 3) - 1) * lim;
        hy = ((int)((r >> 4) % 3) - 1) * lim;
        if (!hx && !hy) hx = lim;
        ttl = 6 + (int)((r >> 8) & 7);
    }
    ttl--;
    ants_move(hx, hy);
}

/* Move up the gradient of marks of a given kind: toward the nearest few, weighted by strength. */
static int follow(int kind, int away) {
    int n = ants_smell(scent, 32), i, ax = 0, ay = 0, found = 0;
    for (i = 0; i < n; i++) {
        if ((int)(scent[i].value & 0xff) != kind) continue;
        int w = scent[i].strength;
        ax += (away ? -scent[i].dx : scent[i].dx) * w / 64;
        ay += (away ? -scent[i].dy : scent[i].dy) * w / 64;
        found = 1;
    }
    if (found && (ax || ay)) { walk(ax, ay); return 1; }
    return 0;
}

static void queen_turn(void) {
    static uint32_t laid_tick;
    ants_genome g = {2, 3, 2, 1, 3, 0, 0, 0};  /* good sense, for sniffing out trails */
    ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);
    ants_mark(MARK_HOME);                        /* the nest is a permanent home-scent beacon */
    if (me.store > 700 && me.tick - laid_tick >= 5) {
        *(uint32_t *)stamp = *(uint32_t *)ANTS_SCRATCHPAD;
        *(int16_t *)(stamp + 4) = me.x;
        *(int16_t *)(stamp + 6) = me.y;
        if (ants_lay(&g, stamp) == 0) laid_tick = me.tick;
    }
}

static void worker_turn(void) {
    int hx = *(int16_t *)(ANTS_SCRATCHPAD + 4) - me.x;
    int hy = *(int16_t *)(ANTS_SCRATCHPAD + 6) - me.y;
    int n, i, food = -1, queen = -1;
    int full = me.crop * 4 >= me.crop_max * 3;

    ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);
    n = ants_sense(seen, 32);
    for (i = 0; i < n; i++) {
        if (seen[i].kind == ANTS_SEEN_FOOD && food < 0) food = i;
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN && in_contact(seen[i].dx, seen[i].dy)) queen = i;
    }

    if (full) {
        /* Hauling home: drop a food-trail so others can find the patch, and feed the Queen at the nest. */
        ants_mark(MARK_FOOD);
        if (queen >= 0) { ants_feed(queen, me.crop > 10 ? me.crop - 10 : me.crop); return; }
        if (!follow(MARK_HOME, 0)) walk(hx, hy);
        return;
    }

    if (food >= 0) {
        int dx = seen[food].dx, dy = seen[food].dy;
        if (me.crop < me.crop_max && in_contact(dx, dy)) ants_eat(food);
        else walk(dx, dy);
        return;
    }

    /* No food in sight: climb the food-scent toward a patch a sister found, else explore. */
    if (!follow(MARK_FOOD, 0)) wander();
}

int main(void) {
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        if (rng_state == 0) rng_state = (uint32_t)(me.x * 31 + me.y * 17) ^ 0x9e3779b9u;
        rng_state += me.tick;
        if (me.level == ANTS_LEVEL_QUEEN) queen_turn(); else worker_turn();
        ants_yield();
    }
}
