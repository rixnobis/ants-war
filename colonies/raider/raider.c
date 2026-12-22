/* Raider: workers, scouts, then soldiers.
 *
 * Nobody knows where the other nest is, only that nests lie in the middle of the map and far from each
 * other. Three of the first eggs are scouts: fast ants with good eyes that walk a grid of the places where a
 * nest can be. The one that sees a strange Queen goes home and shouts where she is. From then on every
 * other egg is a soldier with that place in its orders. A soldier begs the Queen for a full crop, walks
 * there and bites the enemy Queen until one of them is dead. A colony without a Queen lays no more eggs,
 * and its workers starve four times as fast. */
#include "ants.h"

enum { WORKER, SCOUT, SOLDIER };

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
    static const ants_genome scout = {.brain = 1, .speed = 14, .strength = 1, .stamina = 2, .sense = 12};
    static const ants_genome soldier = {.brain = 1, .speed = 8, .strength = 15, .stamina = 5, .sense = 1};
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

    if (me.store > (is_soldier ? 3200u : 2500u) && me.tick >= laid + 12) {
        orders *o = (orders *)stamp;
        o->type_id = ORDERS->type_id;
        o->home_x = me.x;
        o->home_y = me.y;
        o->enemy_x = enemy_x;
        o->enemy_y = enemy_y;
        o->serial = ++serial;
        o->role = is_soldier ? SOLDIER : serial >= 3 && serial <= 5 ? SCOUT : WORKER;
        ants_lay(o->role == SOLDIER ? &soldier : o->role == SCOUT ? &scout : &worker, stamp);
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

/* Home, or wherever the Queen is close enough to hear. Returns 1 once she has been told: upkeep is paid
 * before the shout, so an ant that is nearly empty may not have been heard. */
static int report(int x, int y) {
    message m = {word(FOUND), (int16_t)x, (int16_t)y};
    int dx = ORDERS->home_x - me.x, dy = ORDERS->home_y - me.y;
    if (dx > -2048 && dx < 2048 && dy > -2048 && dy < 2048) {
        ants_shout(&m, sizeof m);
        return me.crop >= 16;
    }
    ants_move(dx, dy);
    return 0;
}

/* A strange Queen in sight? Then remember where. */
static int enemy_known, enemy_x, enemy_y;
static void look_for_enemy(int n) {
    int i = find(n, ANTS_SEEN_ANT, ANTS_LEVEL_QUEEN);
    if (i < 0 || ants_near(me.x + seen[i].dx - ORDERS->home_x, me.y + seen[i].dy - ORDERS->home_y)) return;
    enemy_known = 1;
    enemy_x = me.x + seen[i].dx;
    enemy_y = me.y + seen[i].dy;
}

/* Walk a grid of 7 by 7 points, 1.5 apart, over the area where nests can be (4.5 around the centre). Points
 * within 5.5 of home are left out, because no nest is that close to another. */
static void scout_turn(int n) {
    static int at = -1, told, left, eating;
    int i;

    look_for_enemy(n);
    if (me.crop < 210) eating = 1;
    if (me.crop > 400) eating = 0;
    if (eating) {
        for (i = 0; i < n && (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 100); i++) {}
        if (i < n) {
            if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
            ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }
    if (enemy_known && !told) {
        told = report(enemy_x, enemy_y);
        return;
    }
    if (at < 0) at = ORDERS->serial * 16 % 49; /* the scouts start on different parts of the grid */
    for (left = 49; left > 0; left--) {
        int row = at / 7, col = row & 1 ? 6 - at % 7 : at % 7;
        int x = (col - 3) * 6144, y = (row - 3) * 6144;
        int hx = (x - ORDERS->home_x) / 64, hy = (y - ORDERS->home_y) / 64;
        if (hx * hx + hy * hy >= 352 * 352 && !ants_near(x - me.x, y - me.y)) {
            go(x, y);
            return;
        }
        at = (at + 1) % 49;
    }
}

static void worker_turn(int n) {
    static int hauling, food_known, food_x, food_y, target_known, target_x, target_y;
    int i;

    look_for_enemy(n);
    if (me.crop + 50 >= me.crop_max) hauling = 1;
    if (me.crop <= 350) hauling = 0;
    if (hauling) {
        i = find(n, ANTS_SEEN_ANT, ANTS_LEVEL_QUEEN);
        if (i >= 0 && ants_near(seen[i].dx, seen[i].dy)) {
            if (me.crop > 350) ants_feed(i, me.crop - 350);
            if (enemy_known) report(enemy_x, enemy_y);
        } else {
            go(ORDERS->home_x, ORDERS->home_y);
        }
        return;
    }
    /* Skip patches that are all but empty; they grow back. */
    for (i = 0; i < n && (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 100); i++) {}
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
        } else if (ORDERS->role == SCOUT) {
            scout_turn(ants_sense(seen, 32));
        } else if (ORDERS->role == SOLDIER) {
            soldier_turn(ants_sense(seen, 32));
        } else {
            worker_turn(ants_sense(seen, 32));
        }
        ants_yield();
    }
}
