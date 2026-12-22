/* Flint: a pacifist colony that wins by fasting.
 *
 * An ant pays its upkeep from its crop, and one whose crop is smaller than the upkeep pays what it has and
 * loses nothing else. So a Queen who is handed exactly 1 calorie a tick lives on 1 calorie a tick, not 10,
 * and not 20, 30 or 40 in winter. Flint's Queen spends her store on workers and then keeps none: the
 * workers' crops are the bank, upkeep 1 each. Attendants stand on a secret spot next to her and feed her
 * one calorie each per tick; one that is getting low goes out, fills up and comes back. An old worker pays
 * for its own replacement. In winter only KEEP of them are replaced. */
#include "ants.h"

#ifndef FIRST
#define FIRST 8 /* eggs laid at the start */
#endif
#ifndef KEEP
#define KEEP 3 /* attendants wanted in winter */
#endif
#ifndef GROW
#define GROW 0 /* extra eggs each worker pays for */
#endif
#ifndef MEAL
#define MEAL 1 /* calories an attendant hands the Queen per tick; 1 is enough, see above */
#endif
#define EGG 580u
static const ants_genome worker = {.brain = 1, .speed = 5, .strength = 6, .stamina = 0, .sense = 2};

#define PATCHES 16
typedef struct {
    int16_t x, y;
    uint16_t amount;
    uint16_t rich; /* seen with more than a lean patch can hold */
    uint32_t tick;
} patch;

typedef struct {
    uint32_t type_id;
    int16_t home_x, home_y;
    uint32_t serial;
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

static ants_self me;
static ants_seen seen[32];

static int spot_x(void) { return (int)((ORDERS->type_id * 2654435761u) >> 25) - 64; }
static int spot_y(void) { return (int)((ORDERS->type_id * 2246822519u) >> 25) - 64; }

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static uint32_t serial;
    static int fasting, last_hp = 400;
    int n, i, hurt = (int)me.hp < last_hp - 1;
    orders *o = (orders *)stamp;

    last_hp = me.hp;
    o->type_id = ORDERS->type_id;
    o->home_x = me.x;
    o->home_y = me.y;
    o->serial = serial + 1;
    if (serial < FIRST) {
        ants_lay(&worker, stamp);
        serial++;
        return;
    }
    n = ants_sense(seen, 32);
    if (hurt) {
        for (i = 0; i < n; i++) {
            if (seen[i].kind == ANTS_SEEN_ANT && ants_near(seen[i].dx, seen[i].dy) &&
                (seen[i].dx != spot_x() || seen[i].dy != spot_y())) {
                ants_bite(i);
                break;
            }
        }
    }
    if (me.crop < 100) fasting = 1;
    if (fasting) {
        /* Does nothing until somebody hands over the price of an egg, which happens before this. */
        static uint32_t before;
        if (before >= EGG && me.crop < before - EGG + 20) serial++;
        before = me.crop;
        o->serial = serial + me.tick;
        ants_lay(&worker, stamp);
        return;
    }
    /* Hand the rest of the store to the attendants, a different one every tick. */
    {
        int k = 0, pick;
        for (i = 0; i < n; i++)
            if (seen[i].kind == ANTS_SEEN_ANT && seen[i].dx == spot_x() && seen[i].dy == spot_y()) k++;
        if (!k) return;
        pick = me.tick % k;
        for (i = 0; i < n; i++)
            if (seen[i].kind == ANTS_SEEN_ANT && seen[i].dx == spot_x() && seen[i].dy == spot_y() && !pick--) {
                ants_feed(i, me.crop > 300 ? 300 : me.crop);
                return;
            }
    }
}

static patch known[PATCHES];

static int winter(void) { return me.tick >= 4000; }

static void remember(int n) {
    int i, j;
    for (i = 0; i < n; i++) {
        int x, y, slot = -1;
        if (seen[i].kind != ANTS_SEEN_FOOD) continue;
        x = me.x + seen[i].dx;
        y = me.y + seen[i].dy;
        for (j = 0; j < PATCHES; j++) {
            if (known[j].tick && known[j].x == x && known[j].y == y) { slot = j; break; }
            if (slot < 0 || known[j].tick < known[slot].tick) slot = j;
        }
        known[slot].x = x;
        known[slot].y = y;
        known[slot].amount = seen[i].amount > 60000 ? 60000 : seen[i].amount;
        known[slot].rich = seen[i].amount > 1200;
        known[slot].tick = me.tick;
    }
}

/* The best patch by food per walk, from what was seen of it last. */
static int choose(void) {
    int j, best = -1;
    uint32_t score = 0;
    uint32_t room = me.crop_max - me.crop;
    for (j = 0; j < PATCHES; j++) {
        uint32_t amount = known[j].amount, d, s;
        int dx, dy;
        if (!known[j].tick) continue;
        if (!winter() && !known[j].rich && amount) amount += 2 * (me.tick - known[j].tick);
        if (amount < 400) continue;
        if (amount > room) amount = room;
        dx = (known[j].x - me.x) >> 4;
        dy = (known[j].y - me.y) >> 4;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        d = dx > dy ? dx + dy / 2 : dy + dx / 2;
        s = (amount << 12) / (d + 200);
        if (s > score) { score = s; best = j; }
    }
    return best;
}

static int target_known, target_x, target_y;
static void explore(void) {
    if (!target_known || ants_near(target_x - me.x, target_y - me.y)) {
        int r = 3 * ANTS_ONE + (int)me.tick * 2;
        do {
            target_x = ORDERS->home_x + ants_rand_range(-r, r);
            target_y = ORDERS->home_y + ants_rand_range(-r, r);
        } while (target_x < -32000 || target_x > 32000 || target_y < -32000 || target_y > 32000);
        target_known = 1;
    }
    ants_move(target_x - me.x, target_y - me.y);
}

static void worker_turn(void) {
    static int out, plan = -1, eggs_paid, queen_hp, alarm;
    static uint32_t left_at;
    int sx = ORDERS->home_x + spot_x() - me.x, sy = ORDERS->home_y + spot_y() - me.y;
    int n = ants_sense(seen, 32), i, queen = -1, mates = 0, stranger = -1;

    if (!out && !sx && !sy) {
        for (i = 0; i < n; i++) {
            if (seen[i].kind != ANTS_SEEN_ANT || !ants_near(seen[i].dx, seen[i].dy)) continue;
            if (seen[i].dx == -spot_x() && seen[i].dy == -spot_y() && seen[i].level == ANTS_LEVEL_QUEEN) queen = i;
            else if (!seen[i].dx && !seen[i].dy) mates++;
            else if (stranger < 0) stranger = i;
        }
        if (queen >= 0) {
            int hp = seen[queen].amount;
            if (hp < queen_hp - 1) alarm = 8;
            queen_hp = hp;
            if (alarm) {
                alarm--;
                if (stranger >= 0) ants_bite(stranger);
                ants_feed(queen, 14);
                return;
            }
            {
                int wanted = me.age > 1500 ? 1 + GROW : me.age > 300 ? GROW : 0;
                if (me.tick > 3000 && mates >= KEEP) wanted = 0;
                if (eggs_paid < wanted && me.crop > EGG + 150) {
                    eggs_paid++;
                    ants_feed(queen, EGG);
                    return;
                }
            }
            ants_feed(queen, MEAL);
        }
        for (i = 0; i < n; i++)
            if (seen[i].kind == ANTS_SEEN_FOOD && ants_near(seen[i].dx, seen[i].dy)) { ants_eat(i); break; }
        /* Go and fill up, but do not leave her alone if it can be helped. */
        if (me.age > 1850) return;
        if (me.crop * 2 < me.crop_max && (mates || me.crop < 250) && ants_rand() % 8 == 0) {
            out = 1;
            left_at = me.tick;
            plan = -1;
        }
        return;
    }

    if (!out) {
        ants_move(sx, sy);
        return;
    }

    remember(n);
    if (me.crop + 60 >= me.crop_max || (me.tick - left_at > 500 && me.crop > 600)) {
        out = 0;
        ants_move(sx, sy);
        return;
    }
    for (i = 0; i < n; i++)
        if (seen[i].kind == ANTS_SEEN_FOOD && ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
            plan = -1;
            /* Never wait for a bare patch to grow: several who do so starve together. */
            if (seen[i].amount >= 160) return;
            break;
        }
    if (plan < 0 || (me.tick & 15) == 0 || ants_near(known[plan].x - me.x, known[plan].y - me.y)) plan = choose();
    if (plan >= 0) ants_move(known[plan].x - me.x, known[plan].y - me.y);
    else explore();
}

int main(void) {
    ants_srand(ORDERS->serial * 7919 + 1);
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(ORDERS->type_id);
        if (me.level == ANTS_LEVEL_QUEEN) queen_turn();
        else worker_turn();
        ants_yield();
    }
}
