/* Drift, season two: graze, breed, find the other Queen, then send one pack that is big enough.
 *
 * Our Queen walks to the food and eats it herself, which also makes her hard to find. Workers haul, two
 * long-sighted scouts comb the middle of the map, and whoever sees a silent Queen goes home and says where.
 * Ours then lays a whole wave at once, feeds it, and it marches together. Friends are told by a shout that
 * hashes the type-ID with the tick, so a copied one is stale by the time it can be heard. */
#include "ants.h"

#ifndef WAVE
#define WAVE 5
#endif
#ifndef NWORK
#define NWORK 12
#endif
#ifndef NSCOUT
#define NSCOUT 2
#endif
#ifndef FEED
#define FEED 250
#endif
#ifndef RESERVE
#define RESERVE 2500
#endif
#ifndef EARLY
#define EARLY 5
#endif

enum { WORKER, SCOUT, SOLDIER };

typedef struct {
    uint32_t type_id;
    int16_t home_x, home_y;
    uint16_t serial;
    uint8_t role, zero;
    int16_t enemy_x, enemy_y;
    uint32_t enemy_tick, march_tick;
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

/* A shout is a password, 4 bytes, plus 4 more once we know where their Queen is. It costs 1 or 2. */
typedef struct {
    uint32_t pw;
    int8_t ex, ey;  /* their Queen, in 1/128ths of the map half-width */
    uint16_t etick; /* when she was seen there, in 4 ticks */
} word_t;

static const ants_genome g_worker = {.brain = 1, .speed = 7, .strength = 3, .stamina = 0, .sense = 3};
static const ants_genome g_scout = {.brain = 1, .speed = 16, .strength = 2, .stamina = 0, .sense = 10};
static const ants_genome g_soldier = {.brain = 1, .speed = 13, .strength = 11, .stamina = 2, .sense = 4};
#define COST(g) (300 + 20 * ((g).brain + (g).speed + (g).strength + (g).stamina + (g).sense))

static ants_self me;
static ants_seen seen[20];
static ants_heard heard[16];
static int nseen, nheard;

static int queen_x, queen_y; /* where ours was last seen */
static uint32_t queen_tick;
static int food_x = 0x7fff, food_y; /* a worker's patch */
static int enemy_x, enemy_y;
static uint32_t enemy_tick;

static int iabs(int v) { return v < 0 ? -v : v; }
static int dist(int dx, int dy) {
    int a = iabs(dx), b = iabs(dy);
    return a > b ? a + b / 2 : b + a / 2;
}
static void go(int x, int y) { ants_move(x - me.x, y - me.y); }
static int clampc(int v) { return v < -31500 ? -31500 : v > 31500 ? 31500 : v; }

static uint32_t password(uint32_t tick) {
    uint32_t h = (ORDERS->type_id ^ (tick * 0x9e3779b1u)) * 2654435761u;
    return h ^ (h >> 15);
}

static void speak(void) {
    static word_t w;
    w.pw = password(me.tick);
    w.ex = enemy_x >> 8;
    w.ey = enemy_y >> 8;
    w.etick = enemy_tick >> 2;
    ants_shout(&w, enemy_tick ? 8 : 4);
}

/* Look, say who we are if anyone is there, and take in what friends know about their Queen. */
static void look(void) {
    int i, k;
    nseen = ants_sense(seen, 20);
    nheard = -1;
    for (i = 0; i < nseen; i++)
        if (seen[i].kind == ANTS_SEEN_ANT &&
            (me.level == ANTS_LEVEL_QUEEN || ORDERS->role != WORKER || seen[i].level == ANTS_LEVEL_QUEEN))
            break;
    if (i == nseen) return;
    speak();
    nheard = ants_listen(heard, 16);
    uint32_t pw = password(me.tick - 1);
    for (k = 0; k < nheard; k++) {
        const word_t *m = (const word_t *)heard[k].data;
        if (heard[k].length != 8 || m->pw != pw) continue;
        if ((uint32_t)m->etick * 4 > enemy_tick + 4)
            enemy_tick = m->etick * 4, enemy_x = m->ex * 256 + 128, enemy_y = m->ey * 256 + 128;
    }
}

static int isfriend(int i) {
    int k;
    uint32_t pw = password(me.tick - 1);
    if (nheard < 0) return 0;
    for (k = 0; k < nheard; k++)
        if (heard[k].dx == seen[i].dx && heard[k].dy == seen[i].dy && heard[k].length >= 4 &&
            *(uint32_t *)heard[k].data == pw)
            return 1;
    return 0;
}

/* ---- Queen ---- */

#define NPATCH 16
static int16_t patch_x[NPATCH], patch_y[NPATCH];
static uint16_t patch_set;

static void remember(int x, int y) {
    int i;
    for (i = 0; i < NPATCH; i++)
        if ((patch_set & (1 << i)) && dist(patch_x[i] - x, patch_y[i] - y) < ANTS_ONE / 4) return;
    for (i = 0; i < NPATCH; i++)
        if (!(patch_set & (1 << i))) {
            patch_x[i] = x;
            patch_y[i] = y;
            patch_set |= 1 << i;
            return;
        }
}

static void forget(int x, int y) {
    int i;
    for (i = 0; i < NPATCH; i++)
        if ((patch_set & (1 << i)) && dist(patch_x[i] - x, patch_y[i] - y) < ANTS_ONE / 4) patch_set &= ~(1 << i);
}

/* The Queen eats 70 a tick with no hauling: she walks to the food. */
static void graze(int start_x, int start_y) {
    static int wx, wy, walking;
    int i;
    const int LEASH = 5 * ANTS_ONE / 2;
    for (i = 0; i < nseen; i++) {
        if (seen[i].kind != ANTS_SEEN_FOOD) continue;
        int px = me.x + seen[i].dx, py = me.y + seen[i].dy;
        if (seen[i].amount >= 100 && dist(px - start_x, py - start_y) <= LEASH) remember(px, py);
        else forget(px, py);
    }
    for (i = 0; i < nseen; i++) {
        if (seen[i].kind != ANTS_SEEN_FOOD || !seen[i].amount) continue;
        int px = me.x + seen[i].dx, py = me.y + seen[i].dy;
        if (ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
            if (seen[i].amount >= 100) return;
        } else if (seen[i].amount >= 100 && dist(px - start_x, py - start_y) <= LEASH) {
            ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }
    {
        int best = 1 << 30, bx = 0, by = 0, at = -1;
        for (i = 0; i < NPATCH; i++) {
            if (!(patch_set & (1 << i))) continue;
            int d = dist(patch_x[i] - me.x, patch_y[i] - me.y);
            if (d < best) best = d, bx = patch_x[i], by = patch_y[i], at = i;
        }
        if (at >= 0) {
            if (ants_near(bx - me.x, by - me.y)) patch_set &= ~(1 << at); /* gone */
            go(bx, by);
            return;
        }
    }
    if (!walking || ants_near(wx - me.x, wy - me.y)) {
        wx = clampc(start_x + ants_rand_range(-2 * ANTS_ONE, 2 * ANTS_ONE));
        wy = clampc(start_y + ants_rand_range(-2 * ANTS_ONE, 2 * ANTS_ONE));
        walking = 1;
    }
    go(wx, wy);
}

static struct {
    uint32_t tick;
    int16_t x, y;
    uint8_t role, fed;
} eggs[64];

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static uint32_t serial, laid, wave_left, march_tick, wave_tick, waves;
    static uint32_t born[2][NWORK];
    static int start_x, start_y, inited;
    int i, e, fed = 0, bit = -1, bit_hp = 0;

    if (!inited) {
        inited = 1;
        start_x = me.x;
        start_y = me.y;
        ants_srand(ORDERS->type_id);
    }
    look();

    for (i = 0; i < nseen; i++) {
        if (seen[i].kind != ANTS_SEEN_ANT || !ants_near(seen[i].dx, seen[i].dy)) continue;
        int x = me.x + seen[i].dx, y = me.y + seen[i].dy, young = 0;
        for (e = 0; e < 64; e++) {
            if (!eggs[e].tick || eggs[e].x != x || eggs[e].y != y) continue;
            if (me.tick >= eggs[e].tick && me.tick <= eggs[e].tick + 8) young = 1;
        }
        if (young || isfriend(i)) continue;
        if (seen[i].level == ANTS_LEVEL_QUEEN) {
            bit = i;
            break;
        }
        /* finish off the weakest first */
        if (bit < 0 || (int)seen[i].amount < bit_hp) bit = i, bit_hp = seen[i].amount;
    }
    if (bit >= 0) ants_bite(bit);

    /* One meal for each soldier: the youngest standing where an egg of ours has just hatched. */
    for (e = 0; e < 64 && !fed; e++) {
        if (eggs[e].role != SOLDIER || eggs[e].fed || !eggs[e].tick || me.tick <= eggs[e].tick) continue;
        for (i = nseen - 1; i >= 0; i--)
            if (seen[i].kind == ANTS_SEEN_ANT && me.x + seen[i].dx == eggs[e].x && me.y + seen[i].dy == eggs[e].y) {
                ants_feed(i, FEED);
                eggs[e].fed = 1;
                fed = 1;
                break;
            }
        if (me.tick > eggs[e].tick + 8) eggs[e].fed = 1;
    }

    /* A wave, once we know where she is and can pay for all of it at once. */
    if (!wave_left && enemy_tick && me.tick > march_tick + 300u && me.tick < enemy_tick + 2500 &&
        me.store > (WAVE + 3 * waves) * (COST(g_soldier) + FEED) + RESERVE) {
        wave_left = WAVE + 3 * waves++;
        wave_tick = me.tick;
        march_tick = me.tick + 50 + COST(g_soldier) / 10 + wave_left + 6;
    }

    int role = -1, slot = -1;
    if (wave_left) {
        role = SOLDIER;
    } else {
        for (i = 0; i < NSCOUT; i++)
            if (!born[SCOUT][i] || me.tick > born[SCOUT][i] + 1950) slot = i, role = SCOUT;
        if (role == SCOUT && (me.store < 2000)) role = -1;
        if (role < 0 && me.tick >= laid + 15)
            for (i = 0; i < (waves ? NWORK : EARLY); i++)
                if (!born[WORKER][i] || me.tick > born[WORKER][i] + 1950) {
                    slot = i, role = WORKER;
                    break;
                }
        if (role >= 0 && me.store < RESERVE + (uint32_t)COST(g_worker)) role = -1;
    }
    if (role >= 0) {
        const ants_genome *g = role == SOLDIER ? &g_soldier : role == SCOUT ? &g_scout : &g_worker;
        if (me.store > (uint32_t)COST(*g) + 500) {
            orders *o = (orders *)stamp;
            o->type_id = ORDERS->type_id;
            o->home_x = me.x;
            o->home_y = me.y;
            o->serial = ++serial;
            o->role = role;
            o->enemy_x = enemy_x;
            o->enemy_y = enemy_y;
            o->enemy_tick = enemy_tick;
            o->march_tick = march_tick;
            ants_lay(g, stamp);
            laid = me.tick;
            if (role == SOLDIER) wave_left--;
            else born[role][slot] = me.tick;
            e = serial & 63;
            eggs[e].tick = me.tick + 50 + COST(*g) / 10;
            eggs[e].x = me.x;
            eggs[e].y = me.y;
            eggs[e].role = role;
            eggs[e].fed = 0;
        }
    }
    /* Stand still while a wave hatches, so that it can be fed. */
    if (wave_tick && me.tick < march_tick) return;
    graze(start_x, start_y);
}

/* ---- Workers, scouts, soldiers ---- */

static int find_queens(int *theirs) {
    int i, q = -1;
    *theirs = -1;
    for (i = 0; i < nseen; i++) {
        if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level != ANTS_LEVEL_QUEEN) continue;
        int x = me.x + seen[i].dx, y = me.y + seen[i].dy;
        if (isfriend(i)) {
            q = i;
            queen_x = x, queen_y = y, queen_tick = me.tick;
        } else if (dist(x - queen_x, y - queen_y) > ANTS_ONE) {
            *theirs = i;
            enemy_x = x, enemy_y = y, enemy_tick = me.tick;
        }
    }
    return q;
}

static int food(int min) {
    int i;
    for (i = 0; i < nseen; i++)
        if (seen[i].kind == ANTS_SEEN_FOOD && (int)seen[i].amount >= min) return i;
    return -1;
}

static void wander(int cx, int cy, int r) {
    static int known, x, y;
    if (!known || ants_near(x - me.x, y - me.y) || iabs(x - cx) > r || iabs(y - cy) > r) {
        x = clampc(cx + ants_rand_range(-r, r));
        y = clampc(cy + ants_rand_range(-r, r));
        known = 1;
    }
    go(x, y);
}

/* She walks: search wider around where she was, the longer ago that was. */
static void go_home(void) {
    static int lost;
    if (lost || ants_near(queen_x - me.x, queen_y - me.y)) {
        int r = 1500 + (int)(me.tick - queen_tick) * 12;
        lost = me.tick - queen_tick >= 2;
        wander(queen_x, queen_y, r > 4 * ANTS_ONE ? 4 * ANTS_ONE : r);
        return;
    }
    go(queen_x, queen_y);
}

static void worker_turn(int q) {
    static int hauling;
    int i;
    if (me.crop + 50 >= me.crop_max) hauling = 1;
    if (me.crop <= 350) hauling = 0;
    if (hauling) {
        if (q >= 0 && ants_near(seen[q].dx, seen[q].dy)) {
            ants_feed(q, me.crop - 350);
            return;
        }
        go_home();
        return;
    }
    i = food(40);
    if (i >= 0) {
        food_x = me.x + seen[i].dx;
        food_y = me.y + seen[i].dy;
        if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
        else go(food_x, food_y);
        return;
    }
    if (food_x != 0x7fff) {
        if (!ants_near(food_x - me.x, food_y - me.y)) {
            go(food_x, food_y);
            return;
        }
        food_x = 0x7fff;
        if (me.crop > 500) hauling = 1;
    }
    wander(ORDERS->home_x, ORDERS->home_y, 2 * ANTS_ONE + (ORDERS->serial & 15) * (ANTS_ONE / 8));
}

static void scout_turn(int q) {
    static uint32_t told;
    static int wx, wy, walking;
    int i = food(1);
    if (i >= 0 && ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);

    /* Fresh news goes home: it is worth nothing out here. */
    if (q >= 0 && dist(seen[q].dx, seen[q].dy) < ANTS_ONE * 3 / 4 && enemy_tick) told = enemy_tick;
    if (enemy_tick > told + 600 || (enemy_tick && !told)) {
        go_home();
        return;
    }
    if (i >= 0 && me.crop < 200) {
        ants_move(seen[i].dx, seen[i].dy);
        return;
    }
    if (!walking || ants_near(wx - me.x, wy - me.y)) {
        int tries = 0;
        do {
            wx = ants_rand_range(-4 * ANTS_ONE - 2000, 4 * ANTS_ONE + 2000);
            wy = ants_rand_range(-4 * ANTS_ONE - 2000, 4 * ANTS_ONE + 2000);
        } while (dist(wx - ORDERS->home_x, wy - ORDERS->home_y) < 5 * ANTS_ONE && ++tries < 8);
        walking = 1;
    }
    go(wx, wy);
}

static void soldier_turn(int theirs) {
    static int arrived, sx, sy, searching;
    int i, st = -1, egg = -1;
    int far = dist(me.x - queen_x, me.y - queen_y) > 2 * ANTS_ONE;

    i = food(1);
    if (i >= 0 && ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);

    if (theirs >= 0) {
        if (ants_near(seen[theirs].dx, seen[theirs].dy)) ants_bite(theirs);
        ants_move(seen[theirs].dx, seen[theirs].dy);
        arrived = 0;
        return;
    }
    if (me.tick < ORDERS->march_tick) return;

    if (far && nheard >= 0)
        for (i = 0; i < nseen; i++) {
            if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level != ANTS_LEVEL_QUEEN && (seen[i].flags & 1) && !isfriend(i) &&
                dist(me.x + seen[i].dx - enemy_x, me.y + seen[i].dy - enemy_y) < ANTS_ONE * 3 / 2) {
                if (st < 0) st = i;
                if (ants_near(seen[i].dx, seen[i].dy)) {
                    st = i;
                    break;
                }
            }
        }
    for (i = 0; i < nseen; i++)
        if (seen[i].kind == ANTS_SEEN_EGG && far) {
            egg = i;
            break;
        }
    if (st >= 0 && ants_near(seen[st].dx, seen[st].dy)) ants_bite(st);
    else if (egg >= 0 && ants_near(seen[egg].dx, seen[egg].dy)) ants_bite(egg);

    if (!arrived) {
        if (!ants_near(enemy_x - me.x, enemy_y - me.y)) {
            go(enemy_x, enemy_y);
            return;
        }
        arrived = 1;
        searching = 0;
    }
    if (egg >= 0) {
        ants_move(seen[egg].dx, seen[egg].dy);
        return;
    }
    i = food(1);
    if (i >= 0 && me.crop < 600) {
        ants_move(seen[i].dx, seen[i].dy);
        return;
    }
    if (st >= 0) {
        ants_move(seen[st].dx, seen[st].dy);
        return;
    }
    if (!searching || ants_near(sx - me.x, sy - me.y)) {
        static int legs;
        int r = ANTS_ONE + ++legs * ANTS_ONE / 2;
        if (r > 6 * ANTS_ONE) r = 6 * ANTS_ONE;
        sx = clampc(enemy_x + ants_rand_range(-r, r));
        sy = clampc(enemy_y + ants_rand_range(-r, r));
        searching = 1;
    }
    go(sx, sy);
}

int main(void) {
    ants_srand(ORDERS->serial * 7919u);
    queen_x = ORDERS->home_x;
    queen_y = ORDERS->home_y;
    enemy_x = ORDERS->enemy_x;
    enemy_y = ORDERS->enemy_y;
    enemy_tick = ORDERS->enemy_tick;
    /* Starting up eats a small brain's first turn; begin on a fresh one, or the password goes out stale. */
    ants_yield();
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(ORDERS->type_id);
        if (me.level == ANTS_LEVEL_QUEEN) {
            queen_turn();
        } else {
            int theirs, q;
            look();
            q = find_queens(&theirs);
            if (ORDERS->role == SOLDIER) soldier_turn(theirs);
            else if (ORDERS->role == SCOUT) scout_turn(q);
            else worker_turn(q);
        }
        ants_yield();
    }
}
