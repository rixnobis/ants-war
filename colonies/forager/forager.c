/* Forager: a peaceful economy, and the colony to read first.
 *
 * The Queen turns her store into workers. A worker explores around the nest, fills its crop at the first
 * food it finds, hauls it to the Queen, and goes back to the same place until that patch is empty. While
 * it hauls it shouts where the food is, so workers that found nothing can go there too. */
#include "ants.h"

/* What the Queen writes in every egg. The hatchling finds it in its scratchpad. In a scrimmage the
 * Queen's own scratchpad starts with the type-ID too, so the first field means the same to everyone. */
typedef struct {
    uint32_t type_id;
    int16_t home_x, home_y;
    uint32_t serial;
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

typedef struct {
    uint8_t tag; /* 'F' */
    uint8_t zero;
    int16_t x, y; /* on the map */
} food_shout;

static ants_self me;
static ants_seen seen[32];

static void go(int x, int y) { ants_move(x - me.x, y - me.y); }

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static uint32_t serial, laid;
    static const ants_genome worker = {.brain = 2, .speed = 5, .strength = 3, .stamina = 1, .sense = 2};

    /* Keep a reserve: she eats too, and starves without it. */
    if (me.store > 2500 && me.tick >= laid + 12) {
        orders *o = (orders *)stamp;
        o->type_id = ORDERS->type_id;
        o->home_x = me.x;
        o->home_y = me.y;
        o->serial = ++serial;
        ants_lay(&worker, stamp);
        laid = me.tick;
    }
}

static int food_known, food_x, food_y;
static int target_known, target_x, target_y;

static void explore(void) {
    if (!target_known || ants_near(target_x - me.x, target_y - me.y)) {
        /* Later broods look further out, because the patches near the nest are gone by then. */
        int r = 3 * ANTS_ONE + (int)ORDERS->serial * (ANTS_ONE / 16);
        target_x = ORDERS->home_x + ants_rand_range(-r, r);
        target_y = ORDERS->home_y + ants_rand_range(-r, r);
        /* Off the map we would push against the edge for ever. */
        if (target_x < -32000 || target_x > 32000 || target_y < -32000 || target_y > 32000) {
            target_x = target_y = 0;
        }
        target_known = 1;
    }
    go(target_x, target_y);
}

static void haul(int n) {
    int i;
    if (food_known && (me.tick & 7) == 0) {
        food_shout s = {'F', 0, (int16_t)food_x, (int16_t)food_y};
        ants_shout(&s, sizeof s);
    }
    for (i = 0; i < n; i++) {
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN && ants_near(seen[i].dx, seen[i].dy)) {
            /* Keep enough for the way back out. Calories fed to a Queen lose nothing. */
            if (me.crop > 350) ants_feed(i, me.crop - 350);
            return;
        }
    }
    go(ORDERS->home_x, ORDERS->home_y);
}

static void worker_turn(void) {
    static ants_heard heard[16];
    static int hauling;
    int n = ants_sense(seen, 32), i;

    if (me.crop + 50 >= me.crop_max) hauling = 1;
    if (me.crop <= 350) hauling = 0;
    if (hauling) {
        haul(n);
        return;
    }

    for (i = 0; i < n; i++) {
        if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 100) continue;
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

    if (food_known) {
        /* Nothing in sight. Go back to the last patch; if this is where it was, it is gone. */
        if (!ants_near(food_x - me.x, food_y - me.y)) {
            go(food_x, food_y);
            return;
        }
        food_known = 0;
        if (me.crop > 500) hauling = 1;
    }

    n = ants_listen(heard, 16);
    for (i = 0; i < n; i++) {
        const food_shout *s = (const food_shout *)heard[i].data;
        if (heard[i].length != sizeof *s || s->tag != 'F') continue;
        food_known = 1;
        food_x = s->x;
        food_y = s->y;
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
