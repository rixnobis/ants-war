/* Raider: a short economy, then soldiers.
 *
 * The first broods are workers, as in the forager. After that every third egg is a soldier: fast, strong
 * and expensive. A soldier begs the Queen for a full crop, walks to where the other Queen started (the
 * start positions are evenly spaced around the centre, so with two colonies hers is the mirror image of
 * ours) and bites her until one of them is dead. A colony without a Queen lays no more eggs. */
#include "ants.h"

enum { WORKER, SOLDIER };

typedef struct {
    uint32_t type_id;
    int16_t home_x, home_y;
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

/* A hungry soldier's shout. It carries the type-ID, scrambled, so that nobody else is fed by mistake. */
static uint32_t password(void) { return ORDERS->type_id * 2654435761u ^ 0x5241u; }

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static uint32_t serial, laid;
    static const ants_genome worker = {.brain = 2, .speed = 5, .strength = 3, .stamina = 1, .sense = 2};
    static const ants_genome soldier = {.brain = 1, .speed = 10, .strength = 9, .stamina = 7, .sense = 3};
    int is_soldier = serial >= 12 && serial % 3 == 0;
    int n = ants_listen(heard, 16), seen_n, i, j;

    if (me.store > (is_soldier ? 2200u : 1500u) && me.tick >= laid + 12) {
        orders *o = (orders *)stamp;
        o->type_id = ORDERS->type_id;
        o->home_x = me.x;
        o->home_y = me.y;
        o->serial = ++serial;
        o->role = is_soldier ? SOLDIER : WORKER;
        ants_lay(is_soldier ? &soldier : &worker, stamp);
        laid = me.tick;
    }

    /* Feed whoever begs with the right password and stands where the shout came from. */
    for (i = 0; i < n; i++) {
        if (heard[i].length != 4 || *(uint32_t *)heard[i].data != password()) continue;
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
    int i;

    if (me.crop + 50 >= me.crop_max) hauling = 1;
    if (me.crop <= 150) hauling = 0;
    if (hauling) {
        i = find(n, ANTS_SEEN_ANT, ANTS_LEVEL_QUEEN);
        if (i >= 0 && ants_near(seen[i].dx, seen[i].dy)) {
            if (me.crop > 150) ants_feed(i, me.crop - 150);
        } else {
            go(ORDERS->home_x, ORDERS->home_y);
        }
        return;
    }
    i = find(n, ANTS_SEEN_FOOD, 0);
    if (i >= 0 && seen[i].amount >= 20) {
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
    static int marching, search_x, search_y, searching;
    int goal_x = -ORDERS->home_x, goal_y = -ORDERS->home_y;
    int near_home = ants_near(ORDERS->home_x - me.x, ORDERS->home_y - me.y);
    int i;

    if (!marching) {
        /* Beg until the crop holds enough for the trip, but do not wait for ever. */
        static int waited;
        uint32_t beg = password();
        if (me.crop >= 800 || ++waited > 60 || !near_home) {
            marching = 1;
        } else {
            ants_shout(&beg, sizeof beg);
            return;
        }
    }

    i = find(n, ANTS_SEEN_ANT, ANTS_LEVEL_QUEEN);
    if (i >= 0) {
        int hx = me.x + seen[i].dx - ORDERS->home_x, hy = me.y + seen[i].dy - ORDERS->home_y;
        if (!ants_near(hx, hy)) {
            if (ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
            ants_move(seen[i].dx, seen[i].dy); /* stay on her if she walks */
            return;
        }
    }
    i = find(n, ANTS_SEEN_EGG, 0);
    if (i >= 0 && !near_home && ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
    i = find(n, ANTS_SEEN_FOOD, 0);
    if (i >= 0 && me.crop < 400) {
        if (ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
        } else {
            ants_move(seen[i].dx, seen[i].dy);
        }
        return;
    }
    if (!searching) {
        if (!ants_near(goal_x - me.x, goal_y - me.y)) {
            go(goal_x, goal_y);
            return;
        }
        searching = 1; /* she moved away, or somebody was here before us */
        search_x = goal_x;
        search_y = goal_y;
    }
    if (ants_near(search_x - me.x, search_y - me.y)) {
        search_x = goal_x + ants_rand_range(-2 * ANTS_ONE, 2 * ANTS_ONE);
        search_y = goal_y + ants_rand_range(-2 * ANTS_ONE, 2 * ANTS_ONE);
        if (search_x < -32000 || search_x > 32000 || search_y < -32000 || search_y > 32000) search_x = search_y = 0;
    }
    go(search_x, search_y);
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
