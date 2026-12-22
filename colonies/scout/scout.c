/* Scout: cheap explorers and pheromone trails.
 *
 * Whoever carries food home leaves marks behind. A mark is a 32-bit number, enough for the position of
 * the patch plus a tag that proves the mark is ours. Any sister that crosses the trail learns where the
 * food is without having met anyone. A patch that turned out empty is remembered and ignored. */
#include "ants.h"

typedef struct {
    uint32_t type_id;
    int16_t home_x, home_y;
    uint32_t serial;
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

static ants_self me;
static ants_seen seen[32];
static ants_scent scent[32];

static void go(int x, int y) { ants_move(x - me.x, y - me.y); }

/* A mark: 16 bits of tag, then the patch position in steps of 1/16, a byte for each axis. */
static uint32_t tag(void) { return (ORDERS->type_id * 2654435761u) & 0xffff0000u; }
static uint32_t pack(int x, int y) { return tag() | ((uint32_t)(x >> 8) & 0xff) << 8 | ((uint32_t)(y >> 8) & 0xff); }
static int unpack_x(uint32_t v) { return (int8_t)(v >> 8) * 256 + 128; }
static int unpack_y(uint32_t v) { return (int8_t)v * 256 + 128; }

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static uint32_t serial, laid;
    static const ants_genome scout = {.brain = 2, .speed = 6, .strength = 2, .stamina = 0, .sense = 3};

    if (me.store > 2500 && me.tick >= laid + 8) {
        orders *o = (orders *)stamp;
        o->type_id = ORDERS->type_id;
        o->home_x = me.x;
        o->home_y = me.y;
        o->serial = ++serial;
        ants_lay(&scout, stamp);
        laid = me.tick;
    }
}

/* The last few patches that were empty when we got there. */
static uint32_t gone[8];
static int gone_next;

static int is_gone(uint32_t v) {
    int i;
    for (i = 0; i < 8; i++)
        if (gone[i] == v) return 1;
    return 0;
}

static uint32_t patch; /* the packed position of the patch we work, 0 for none */

static int read_trail(void) {
    int n = ants_smell(scent, 32), i;
    for (i = 0; i < n; i++) {
        uint32_t v = scent[i].value;
        if ((v & 0xffff0000u) == tag() && !is_gone(v)) {
            patch = v;
            return 1;
        }
    }
    return 0;
}

static void explore(void) {
    static int target_known, x, y;
    if (!target_known || ants_near(x - me.x, y - me.y)) {
        int r = 3 * ANTS_ONE + (int)ORDERS->serial * (ANTS_ONE / 16);
        x = ORDERS->home_x + ants_rand_range(-r, r);
        y = ORDERS->home_y + ants_rand_range(-r, r);
        if (x < -32000 || x > 32000 || y < -32000 || y > 32000) x = y = 0;
        target_known = 1;
    }
    go(x, y);
}

static void worker_turn(void) {
    static int hauling;
    int n = ants_sense(seen, 32), i;

    if (me.crop + 40 >= me.crop_max) hauling = 1;
    if (me.crop <= 350) hauling = 0;

    if (hauling) {
        if (patch && me.tick % 6 == 0) ants_mark(patch);
        for (i = 0; i < n; i++) {
            if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN && ants_near(seen[i].dx, seen[i].dy)) {
                if (me.crop > 350) ants_feed(i, me.crop - 350);
                return;
            }
        }
        go(ORDERS->home_x, ORDERS->home_y);
        return;
    }

    for (i = 0; i < n; i++) {
        if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 100) continue;
        patch = pack(me.x + seen[i].dx, me.y + seen[i].dy);
        if (ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
        } else {
            ants_move(seen[i].dx, seen[i].dy);
        }
        return;
    }

    if (patch) {
        int x = unpack_x(patch), y = unpack_y(patch);
        if (!ants_near(x - me.x, y - me.y)) {
            go(x, y);
            return;
        }
        gone[gone_next++ & 7] = patch;
        patch = 0;
        if (me.crop > 500) hauling = 1;
    }
    if (read_trail()) {
        go(unpack_x(patch), unpack_y(patch));
        return;
    }
    explore();
}

int main(void) {
    ants_srand(ORDERS->serial);
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(ORDERS->type_id);
        if (me.level == ANTS_LEVEL_QUEEN) {
            queen_turn();
        } else {
            worker_turn();
        }
        ants_yield();
    }
}
