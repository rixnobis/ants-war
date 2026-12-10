/* Forager: a peaceful food economy. The Queen lays workers; workers haul
 * food home and feed the Queen. */
#include "ants.h"

static ants_self me;
static ants_seen seen[32];
static ants_heard heard[16];
static uint8_t stamp[1024] __attribute__((aligned(4)));
static uint32_t rng_state;
static int heading_dx, heading_dy, heading_ttl;

static int iabs(int v) { return v < 0 ? -v : v; }

static uint32_t rng(void) {
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state >> 8;
}

static int in_contact(int dx, int dy) {
    return (uint32_t)(dx * dx) + (uint32_t)(dy * dy) <= (uint32_t)(ANTS_CONTACT * ANTS_CONTACT);
}

/* Move toward (dx, dy), limited to the ant's top speed. */
static void walk(int dx, int dy) {
    int lim = 16 + 8 * me.speed;
    int m = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
    if (m > lim) {
        dx = dx * lim / m;
        dy = dy * lim / m;
    }
    ants_move(dx, dy);
}

static void wander(void) {
    if (heading_ttl <= 0) {
        uint32_t r = rng();
        int lim = 16 + 8 * me.speed;
        heading_dx = (int)(r % 3) - 1;
        heading_dy = (int)((r >> 4) % 3) - 1;
        if (!heading_dx && !heading_dy) heading_dx = 1;
        heading_dx *= lim;
        heading_dy *= lim;
        heading_ttl = 8 + (int)((r >> 8) & 15);
    }
    heading_ttl--;
    ants_move(heading_dx, heading_dy);
}

static void queen_turn(void) {
    static uint32_t laid_tick;
    ants_genome g = {2, 3, 3, 1, 2, 0, 0, 0};
    /* The scrimmage engine writes the type-ID at scratchpad offset 0. */
    ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);
    if (me.store > 700 && me.tick - laid_tick >= 6) {
        *(uint32_t *)stamp = *(uint32_t *)ANTS_SCRATCHPAD;
        *(int16_t *)(stamp + 4) = me.x;
        *(int16_t *)(stamp + 6) = me.y;
        if (ants_lay(&g, stamp) == 0) laid_tick = me.tick;
    }
}

static void worker_turn(void) {
    uint32_t type_id = *(uint32_t *)ANTS_SCRATCHPAD;
    int qx = *(int16_t *)(ANTS_SCRATCHPAD + 4) - me.x;
    int qy = *(int16_t *)(ANTS_SCRATCHPAD + 6) - me.y;
    int n, i, nearest_food = -1, queen = -1;
    int full = me.crop * 4 >= me.crop_max * 3;
    int fdx = 0, fdy = 0, have_target = 0;

    ants_set_type(type_id);
    n = ants_sense(seen, 32);
    for (i = 0; i < n; i++) {
        if (seen[i].kind == ANTS_SEEN_FOOD && nearest_food < 0) nearest_food = i;
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN &&
            in_contact(seen[i].dx, seen[i].dy) && queen < 0)
            queen = i;
    }

    if (nearest_food >= 0) {
        int8_t msg[6];
        int dx = seen[nearest_food].dx, dy = seen[nearest_food].dy;
        msg[0] = 'F';
        msg[1] = 0;
        *(int16_t *)(msg + 2) = (int16_t)dx;
        *(int16_t *)(msg + 4) = (int16_t)dy;
        ants_shout(msg, 6);
        fdx = dx;
        fdy = dy;
        have_target = 1;
        if (!full && me.crop < me.crop_max && in_contact(dx, dy)) {
            ants_eat(nearest_food);
            return;
        }
    }

    if (full) {
        if (queen >= 0) {
            ants_feed(queen, me.crop > 10 ? me.crop - 10 : me.crop);
        } else {
            walk(qx, qy);
        }
        return;
    }

    if (have_target) {
        walk(fdx, fdy);
        return;
    }

    n = ants_listen(heard, 16);
    for (i = 0; i < n; i++) {
        if (heard[i].length >= 6 && heard[i].data[0] == 'F') {
            walk(heard[i].dx + *(int16_t *)(heard[i].data + 2), heard[i].dy + *(int16_t *)(heard[i].data + 4));
            return;
        }
    }

    if (me.crop > 0 && me.crop * 4 >= me.crop_max && (iabs(qx) + iabs(qy)) < 2 * ANTS_ONE) {
        /* Close to home with some load: drop it off rather than wander. */
        walk(qx, qy);
        if (queen >= 0) ants_feed(queen, me.crop);
        return;
    }
    wander();
}

int main(void) {
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        if (rng_state == 0) rng_state = (uint32_t)(me.x * 31 + me.y * 17) ^ 0x9e3779b9u;
        rng_state += me.tick;
        if (me.level == ANTS_LEVEL_QUEEN)
            queen_turn();
        else
            worker_turn();
        ants_yield();
    }
}
