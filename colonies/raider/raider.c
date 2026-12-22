/* Raider: a short economy, a look around, then soldiers.
 *
 * Nobody knows where the other nest is. Workers haul food as in the forager, and one that comes across a
 * strange Queen remembers the place and shouts it to our Queen when it gets home. From then on every other
 * egg is a soldier: fast, strong and expensive, with that place in its orders. A soldier begs the Queen for
 * a full crop, walks there and bites the enemy Queen until one of them is dead. A colony without a Queen
 * lays no more eggs, and its workers starve four times as fast. */
#include "ants.h"

enum { WORKER, SOLDIER };

typedef struct {
    uint32_t type_id;
    int16_t home_x, home_y;
    int16_t enemy_x, enemy_y;
    uint16_t serial;
    uint8_t role;
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

static ants_self me;
static ants_seen seen[32];
static ants_heard heard[16];

static void go(int x, int y) { ants_move(x - me.x, y - me.y); }

/* The nearest thing of a kind (and level, for ants) in sense range, or -1. */
static int find(int n, int kind, int level) {
    int i;
    for (i = 0; i < n; i++)
        if (seen[i].kind == kind && (!level || seen[i].level == level)) return i;
    return -1;
}

/* What we shout to our Queen. The first word is the type-ID, scrambled, so that a stranger who does not
 * know it can neither get fed nor send our soldiers somewhere else. */
typedef struct {
    uint32_t word;
    int16_t x, y;
} message;
#define BEG 0x5241u
#define FOUND 0x5143u
static uint32_t word(uint32_t what) { return ORDERS->type_id * 2654435761u ^ what; }

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static uint32_t serial, laid;
    static const ants_genome worker = {.brain = 2, .speed = 5, .strength = 3, .stamina = 1, .sense = 2};
    static const ants_genome soldier = {.brain = 1, .speed = 10, .strength = 9, .stamina = 7, .sense = 3};
    static int enemy_known, enemy_x, enemy_y;
    int n = ants_listen(heard, 16), seen_n, i, j;
    int is_soldier = enemy_known && serial >= 8 && serial % 2 == 0;

    for (i = 0; i < n; i++) {
        const message *m = (const message *)heard[i].data;
        if (heard[i].length != sizeof *m || m->word != word(FOUND)) continue;
        enemy_known = 1;
        enemy_x = m->x;
        enemy_y = m->y;
    }

    if (me.store > (is_soldier ? 2200u : 1500u) && me.tick >= laid + 12) {
        orders *o = (orders *)stamp;
        o->type_id = ORDERS->type_id;
        o->home_x = me.x;
        o->home_y = me.y;
        o->enemy_x = enemy_x;
        o->enemy_y = enemy_y;
        o->serial = ++serial;
        o->role = is_soldier ? SOLDIER : WORKER;
        ants_lay(is_soldier ? &soldier : &worker, stamp);
        laid = me.tick;
    }

    /* Feed whoever begs with the right word and stands where the shout came from. */
    for (i = 0; i < n; i++) {
        if (heard[i].length != sizeof(message) || ((message *)heard[i].data)->word != word(BEG)) continue;
        seen_n = ants_sense(seen, 32);
        for (j = 0; j < seen_n; j++) {
            if (seen[j].kind == ANTS_SEEN_ANT && seen[j].dx == heard[i].dx && seen[j].dy == heard[i].dy &&
                ants_near(seen[j].dx, seen[j].dy) && me.store > 900) {
                ants_feed(j, 500);
                return;
            }
        }
    }
}

static void worker_turn(int n) {
    static int hauling, food_known, food_x, food_y, target_known, target_x, target_y;
    static int enemy_known, enemy_x, enemy_y;
    int i = find(n, ANTS_SEEN_ANT, ANTS_LEVEL_QUEEN);

    if (i >= 0 && !ants_near(me.x + seen[i].dx - ORDERS->home_x, me.y + seen[i].dy - ORDERS->home_y)) {
        enemy_known = 1;
        enemy_x = me.x + seen[i].dx;
        enemy_y = me.y + seen[i].dy;
    }

    if (me.crop + 50 >= me.crop_max) hauling = 1;
    if (me.crop <= 150) hauling = 0;
    if (hauling) {
        i = find(n, ANTS_SEEN_ANT, ANTS_LEVEL_QUEEN);
        if (i >= 0 && ants_near(seen[i].dx, seen[i].dy)) {
            if (me.crop > 150) ants_feed(i, me.crop - 150);
            if (enemy_known) {
                message m = {word(FOUND), (int16_t)enemy_x, (int16_t)enemy_y};
                ants_shout(&m, sizeof m);
            }
        } else {
            go(ORDERS->home_x, ORDERS->home_y);
        }
        return;
    }
    /* Skip patches that are all but empty; they grow back. */
    for (i = 0; i < n && (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 20); i++) {}
    if (i < n) {
        food_known = 1;
        food_x = me.x + seen[i].dx;
        food_y = me.y + seen[i].dy;
        if (ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
        } else {
            go(food_x, food_y);
        }
        return;
    }
    if (food_known && !ants_near(food_x - me.x, food_y - me.y)) {
        go(food_x, food_y);
        return;
    }
    food_known = 0;
    if (!target_known || ants_near(target_x - me.x, target_y - me.y)) {
        int r = 3 * ANTS_ONE + ORDERS->serial * (ANTS_ONE / 16);
        target_x = ORDERS->home_x + ants_rand_range(-r, r);
        target_y = ORDERS->home_y + ants_rand_range(-r, r);
        if (target_x < -32000 || target_x > 32000 || target_y < -32000 || target_y > 32000) target_x = target_y = 0;
        target_known = 1;
    }
    go(target_x, target_y);
}

static void soldier_turn(int n) {
    static int marching, waited, x, y;
    int near_home = ants_near(ORDERS->home_x - me.x, ORDERS->home_y - me.y);
    int i;

    if (!marching) {
        /* Beg until the crop holds enough for the trip, but do not wait for ever. */
        if (me.crop >= 800 || ++waited > 60 || !near_home) {
            marching = 1;
            x = ORDERS->enemy_x;
            y = ORDERS->enemy_y;
        } else {
            message m = {word(BEG), 0, 0};
            ants_shout(&m, sizeof m);
            return;
        }
    }

    i = find(n, ANTS_SEEN_ANT, ANTS_LEVEL_QUEEN);
    if (i >= 0 && !ants_near(me.x + seen[i].dx - ORDERS->home_x, me.y + seen[i].dy - ORDERS->home_y)) {
        if (ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
        ants_move(seen[i].dx, seen[i].dy); /* stay on her if she walks */
        return;
    }
    i = find(n, ANTS_SEEN_FOOD, 0);
    if (i >= 0 && me.crop < 400) {
        if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
        ants_move(seen[i].dx, seen[i].dy);
        return;
    }
    if (ants_near(x - me.x, y - me.y)) {
        /* She moved away, or is dead and there is a third colony. Look around, wider every time. */
        static int r = ANTS_ONE;
        x = ORDERS->enemy_x + ants_rand_range(-r, r);
        y = ORDERS->enemy_y + ants_rand_range(-r, r);
        if (x < -32000 || x > 32000 || y < -32000 || y > 32000) x = y = 0;
        r += ANTS_ONE / 4;
    }
    go(x, y);
}

int main(void) {
    ants_srand(ORDERS->serial);
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(ORDERS->type_id);
        if (me.level == ANTS_LEVEL_QUEEN) {
            queen_turn();
        } else if (ORDERS->role == SOLDIER) {
            soldier_turn(ants_sense(seen, 32));
        } else {
            worker_turn(ants_sense(seen, 32));
        }
        ants_yield();
    }
}
