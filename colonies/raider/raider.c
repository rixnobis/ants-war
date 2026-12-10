/* Raider: the same food economy, but workers bite any ant that did not shout
 * the colony token. The Queen lays workers; workers haul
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

/* Shouts carry the colony token, so friends can tell each other apart from
 * strangers: u32 token, s16 food dx, s16 food dy, u8 food flag. */
typedef struct {
    uint32_t token;
    int16_t fdx, fdy;
    uint8_t has_food;
} __attribute__((packed)) raider_msg;

static int is_friend(const ants_seen *s, int n_heard, uint32_t token) {
    int i;
    for (i = 0; i < n_heard; i++) {
        const raider_msg *m = (const raider_msg *)heard[i].data;
        int dx = heard[i].dx - s->dx, dy = heard[i].dy - s->dy;
        if (heard[i].length < sizeof(raider_msg)) continue;
        if (m->token != token) continue;
        if (iabs(dx) <= 2 * ANTS_CONTACT && iabs(dy) <= 2 * ANTS_CONTACT) return 1;
    }
    return 0;
}

static void worker_turn(void) {
    uint32_t type_id = *(uint32_t *)ANTS_SCRATCHPAD;
    uint32_t token = (type_id * 2654435761u) ^ 0xa5a5a5a5u;
    int qx = *(int16_t *)(ANTS_SCRATCHPAD + 4) - me.x;
    int qy = *(int16_t *)(ANTS_SCRATCHPAD + 6) - me.y;
    int n, nh, i, nearest_food = -1, queen = -1;
    int full = me.crop * 4 >= me.crop_max * 3;
    int fdx = 0, fdy = 0, have_target = 0;
    raider_msg msg;

    ants_set_type(type_id);
    n = ants_sense(seen, 32);
    nh = ants_listen(heard, 16);

    for (i = 0; i < n; i++) {
        if (seen[i].kind == ANTS_SEEN_FOOD && nearest_food < 0) nearest_food = i;
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN &&
            in_contact(seen[i].dx, seen[i].dy) && queen < 0 && is_friend(&seen[i], nh, token))
            queen = i;
    }

    /* Bite one stranger in contact. */
    for (i = 0; i < n; i++) {
        if (seen[i].kind == ANTS_SEEN_ANT && in_contact(seen[i].dx, seen[i].dy) &&
            !is_friend(&seen[i], nh, token)) {
            ants_bite(i);
            break;
        }
    }

    msg.token = token;
    msg.fdx = msg.fdy = 0;
    msg.has_food = 0;
    if (nearest_food >= 0) {
        fdx = seen[nearest_food].dx;
        fdy = seen[nearest_food].dy;
        msg.fdx = (int16_t)fdx;
        msg.fdy = (int16_t)fdy;
        msg.has_food = 1;
        have_target = 1;
    }
    ants_shout(&msg, sizeof msg);

    if (have_target && !full && me.crop < me.crop_max && in_contact(fdx, fdy)) {
        ants_eat(nearest_food);
        return;
    }

    if (full) {
        if (queen >= 0)
            ants_feed(queen, me.crop > 10 ? me.crop - 10 : me.crop);
        else
            walk(qx, qy);
        return;
    }

    if (have_target) {
        walk(fdx, fdy);
        return;
    }

    for (i = 0; i < nh; i++) {
        const raider_msg *m = (const raider_msg *)heard[i].data;
        if (heard[i].length >= sizeof(raider_msg) && m->token == token && m->has_food) {
            walk(heard[i].dx + m->fdx, heard[i].dy + m->fdy);
            return;
        }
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
            { raider_msg q; q.token = (*(uint32_t *)ANTS_SCRATCHPAD * 2654435761u) ^ 0xa5a5a5a5u; q.fdx = q.fdy = 0; q.has_food = 0; queen_turn(); ants_shout(&q, sizeof q); }
        else
            worker_turn();
        ants_yield();
    }
}
