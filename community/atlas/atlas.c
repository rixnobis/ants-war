/* Atlas: a Queen who never stays home, strong haulers, and strike waves that kill a Queen in a few ticks.
 *
 * - The Queen walks for ever along a path drawn from the secret type-ID. Every daughter computes the same
 *   path, so haulers find her and enemy soldiers find an empty nest.
 * - Everybody shouts on even ticks: a password that depends on the tick (useless to repeat), and three
 *   bytes of news. On odd ticks an ant in contact that did not shout is a stranger, and gets bitten.
 * - The map has rotational symmetry: a rich patch at P means another one at -P.
 * - Soldiers are laid as a wave, gather on the Queen, are fed, and travel as one clump. */
#include "ants.h"

enum { WORKER, SOLDIER };
enum { N_NONE, N_FOOD, N_GONE, N_QUEEN, N_BEG };
#define MAXP 24

typedef struct {
    int8_t x, y;
    uint8_t gone, pad;
} patch;

typedef struct {
    uint32_t type_id;
    int16_t start_x, start_y; /* where our Queen began: the enemy's is the mirror image */
    int16_t leg_x, leg_y;     /* the path at laying time */
    int16_t leg, dir;
    uint16_t serial, role;
    uint32_t depart, wave;
    int16_t eq_x, eq_y;
    uint32_t eq_tick;
    uint32_t np;
    patch p[MAXP];
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

/* The big buffers live at fixed addresses, outside .bss: clearing them takes longer than a newborn's first
 * turn, and an ant that has not shouted by the end of that turn is taken for a stranger. */
#define seen ((ants_seen *)0x80100000)
#define heard ((ants_heard *)0x80101000)
#define stamp ((uint8_t *)0x80102000)

static ants_self me;
static int nseen, nheard;
static uint32_t type_id;
static int start_x, start_y;

static const int16_t dirs[16][2] = {{256, 0},     {237, 98},   {181, 181},  {98, 237},  {0, 256},  {-98, 237},
                                    {-181, 181},  {-237, 98},  {-256, 0},   {-237, -98}, {-181, -181}, {-98, -237},
                                    {0, -256},    {98, -237},  {181, -181}, {237, -98}};

static int iabs(int a) { return a < 0 ? -a : a; }
static int dist(int dx, int dy) { /* octagonal, within 7% */
    dx = iabs(dx);
    dy = iabs(dy);
    return dx > dy ? dx + (dy >> 1) - (dy >> 3) : dy + (dx >> 1) - (dx >> 3);
}
static void go(int x, int y) { ants_move(x - me.x, y - me.y); }
static uint32_t mix(uint32_t v) {
    v ^= v >> 15;
    v *= 0x2c1b3c6du;
    v ^= v >> 12;
    v *= 0x297a2d39u;
    return v ^ v >> 15;
}
static uint32_t password(uint32_t tick) { return mix(type_id + tick * 0x9e3779b9u); }

/* ---- the Queen's path: legs of 512 ticks at 15 a tick ---- */
static int leg = -1, leg_x, leg_y, leg_dir;
static int home_x, home_y;

static void pick_dir(void) {
    uint32_t h = mix(type_id ^ (uint32_t)(leg + 1) * 0x51f15e35u);
    int c = h & 15, i;
    leg_dir = -1;
    return;
    for (i = 0; i < 16; i++, c = (c + 5) & 15) {
        int x = leg_x + dirs[c][0] * 30, y = leg_y + dirs[c][1] * 30;
        if (x < -26000 || x > 26000 || y < -26000 || y > 26000) continue;
        if (dist(x + start_x, y + start_y) < 15000) continue;
        if (leg && dist(x - start_x, y - start_y) < 6000) continue;
        leg_dir = c;
        return;
    }
    leg_dir = -1;
}

static void track_home(uint32_t tick) {
    int k = tick >> 9, t = tick & 511;
    while (leg < k) {
        if (leg >= 0 && leg_dir >= 0) {
            leg_x += dirs[leg_dir][0] * 30;
            leg_y += dirs[leg_dir][1] * 30;
        }
        leg++;
        pick_dir();
    }
    home_x = leg_x;
    home_y = leg_y;
    if (leg_dir >= 0) {
        home_x += (dirs[leg_dir][0] * 15 * t) >> 8;
        home_y += (dirs[leg_dir][1] * 15 * t) >> 8;
    }
}

/* ---- what we know ---- */
#define pl ((patch *)0x80103000)
static int np;
static int eq_x, eq_y;
static uint32_t eq_tick; /* 0: never seen */
static int news;

static patch *learn(int x, int y, int gone) {
    int i;
    for (i = 0; i < np; i++)
        if (iabs(pl[i].x - x) <= 1 && iabs(pl[i].y - y) <= 1) {
            pl[i].gone |= gone;
            return &pl[i];
        }
    if (np == MAXP) return 0;
    pl[np].x = x;
    pl[np].y = y;
    pl[np].gone = gone;
    return &pl[np++];
}

static void shout_news(int beg) {
    struct {
        uint32_t pw;
        uint8_t kind;
        int8_t x, y, z;
    } s;
    if (me.tick & 1) return;
    s.pw = password(me.tick);
    s.kind = N_NONE;
    s.x = s.y = 0;
    if (beg) {
        s.kind = N_BEG;
        s.x = ORDERS->role == SOLDIER;
        s.y = me.age > 40;
    } else if (eq_tick && me.tick - eq_tick < 300 && (me.tick - eq_tick < 6 || !(me.tick & 6))) {
        s.kind = N_QUEEN;
        s.x = eq_x >> 8;
        s.y = eq_y >> 8;
    } else if (np) {
        if (++news >= np) news = 0;
        s.kind = pl[news].gone ? N_GONE : N_FOOD;
        s.x = pl[news].x;
        s.y = pl[news].y;
    }
    ants_shout(&s, 7);
}

/* Only on odd ticks. Marks foreign shouts with length 0. */
static void hear(void) {
    uint32_t pw = password(me.tick - 1);
    int i;
    nheard = ants_listen(heard, 16);
    for (i = 0; i < nheard; i++) {
        const int8_t *d = (const int8_t *)heard[i].data;
        if (heard[i].length != 7 || *(const uint32_t *)heard[i].data != pw) {
            heard[i].length = 0;
            continue;
        }
        if (d[4] == N_FOOD || d[4] == N_GONE) {
            learn(d[5], d[6], d[4] == N_GONE);
        } else if (d[4] == N_QUEEN && (!eq_tick || me.tick - eq_tick > 20)) {
            eq_x = d[5] * 256 + 128;
            eq_y = d[6] * 256 + 128;
            eq_tick = me.tick - 10;
        }
    }
}

static int friendly(const ants_seen *s) {
    int i;
    for (i = 0; i < nheard; i++)
        if (heard[i].length && heard[i].dx == s->dx && heard[i].dy == s->dy) return 1;
    return 0;
}

/* Bite a stranger in contact; returns its index or -1. */
static int bite_stranger(void) {
    int i;
    if (!(me.tick & 1) || nheard == 16) return -1;
    for (i = 0; i < nseen; i++) {
        if (!ants_near(seen[i].dx, seen[i].dy)) break;
        if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level == ANTS_LEVEL_QUEEN || friendly(&seen[i])) continue;
        /* An empty crop cannot pay for a shout, so this may be a sister; if not, she is starving anyway. */
        if (!(seen[i].flags & ANTS_FLAG_CARRYING)) continue;
        ants_bite(i);
        return i;
    }
    return -1;
}

/* ---- the Queen ---- */
static const ants_genome worker_g = {.brain = 2, .speed = 9, .strength = 13, .stamina = 0, .sense = 5};
static const ants_genome soldier_g = {.brain = 2, .speed = 14, .strength = 24, .stamina = 2, .sense = 4};
#define COST(g) (300 + 20 * ((g).brain + (g).speed + (g).strength + (g).stamina + (g).sense))
#define RATION 300   /* a begging installment, fed one soldier per tick */
#define NWORKERS 6
#define NSOLD 5
#define FUEL 900   /* funded by the rich opening store; refuels again on enemy ground */
#define NRUSH 3    /* soldiers laid first, to kill the enemy Queen before she builds up */


static void lay(int role, uint32_t depart, uint32_t wave) {
    static uint16_t serial;
    orders *o = (orders *)stamp;
    int i;
    o->type_id = type_id;
    o->start_x = start_x;
    o->start_y = start_y;
    o->leg = leg;
    o->leg_x = leg_x;
    o->leg_y = leg_y;
    o->dir = leg_dir;
    o->serial = ++serial;
    o->role = role;
    o->depart = depart;
    o->wave = wave;
    o->eq_x = eq_x;
    o->eq_y = eq_y;
    o->eq_tick = eq_tick;
    o->np = np;
    for (i = 0; i < np; i++) o->p[i] = pl[i];
    ants_lay(role == SOLDIER ? &soldier_g : &worker_g, stamp);
}

static void queen_turn(void) {
    static uint32_t born[NWORKERS], last_store, income;
    static int wlaid, slaid;
    static uint32_t slast;
    int i, k;
    shout_news(0);
    nseen = ants_sense(seen, 32);
    if (me.store > last_store && me.tick > 1) income = me.tick;
    last_store = me.store;
    if (!(me.tick & 1)) return;
    hear();
    bite_stranger();
    /* Feed whoever begs with our password and stands where the shout came from. */
    for (i = 0; i < nheard; i++) {
        if (!heard[i].length || heard[i].data[4] != N_BEG || !ants_near(heard[i].dx, heard[i].dy)) continue;
        for (k = 0; k < nseen; k++)
            if (seen[k].kind == ANTS_SEEN_ANT && seen[k].dx == heard[i].dx && seen[k].dy == heard[i].dy) break;
        if (k < nseen && me.store > 900) {
            ants_feed(k, heard[i].data[5] ? RATION : 240);
            break;
        }
    }
    (void)income;
    if (me.tick >= 6000) return;
    /* Rush: spend the opening store on a first wave of soldiers so the enemy Queen dies before she can
     * grow a population. A dead enemy Queen cannot replace workers that age out, so even a modest economy
     * then outlives her. */
    if (slaid < NRUSH) {
        if (me.store > (uint32_t)COST(soldier_g) + 300) { lay(SOLDIER, 0, (uint32_t)slaid); slaid++; slast = me.tick; }
        return;
    }
    /* Keep exactly NWORKERS haulers alive (recycle a slot when one ages out or dies). */
    for (i = 0; i < NWORKERS; i++)
        if (!born[i] || me.tick - born[i] > 1850) {
            uint32_t reserve = wlaid < NWORKERS ? 1800u : 1300u;
            if (me.store > (uint32_t)COST(worker_g) + reserve) {
                lay(WORKER, 0, 0);
                born[i] = me.tick;
                wlaid++;
            }
            return;
        }
    /* Launch the strike from a deep surplus only, staggered, so the Queen always keeps her reserve.
     * After NSOLD soldiers she lays nothing more: the store climbs and she outlives an enemy whose own
     * Queen our soldiers have killed and who can no longer replace workers that age out at 2000 ticks. */
    if (slaid < NSOLD && me.tick > slast + 60 && me.store > (uint32_t)COST(soldier_g) + 1900) {
        lay(SOLDIER, 0, (uint32_t)slaid);
        slaid++;
        slast = me.tick;
    }
}

/* ---- everybody else ---- */

/* The enemy Queen in sight: remember, chase, bite. */
static int attack_queen(void) {
    int i;
    for (i = 0; i < nseen; i++) {
        int x, y;
        if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level != ANTS_LEVEL_QUEEN) continue;
        x = me.x + seen[i].dx;
        y = me.y + seen[i].dy;
        if (dist(x - start_x, y - start_y) <= dist(x + start_x, y + start_y)) continue; /* ours */
        if (!eq_tick) ants_printf("t%u #%u role %u sees queen at %d,%d hp %u", me.tick, ORDERS->serial, ORDERS->role, x, y, seen[i].amount);
        eq_x = x;
        eq_y = y;
        eq_tick = me.tick;
        if (ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
        ants_move(seen[i].dx, seen[i].dy);
        return 1;
    }
    return 0;
}

static void notice_food(void) {
    int i;
    for (i = 0; i < nseen; i++) {
        int x, y;
        if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount <= 600) continue;
        x = me.x + seen[i].dx;
        y = me.y + seen[i].dy;
        learn(x >> 8, y >> 8, 0);
        if (seen[i].amount == 3000) learn(-x >> 8, -y >> 8, 0);
    }
}

static int find_food(uint32_t least) {
    int i;
    for (i = 0; i < nseen; i++)
        if (seen[i].kind == ANTS_SEEN_FOOD && seen[i].amount >= least) return i;
    return -1;
}

static patch *goal;

static void pick_goal(void) {
    int i, best = 1 << 30;
    goal = 0;
    for (i = 0; i < np; i++) {
        int d;
        if (pl[i].gone) continue;
        d = dist(pl[i].x * 256 + 128 - me.x, pl[i].y * 256 + 128 - me.y) + (mix(ORDERS->serial * 64 + i) & 4095);
        if (d < best) {
            best = d;
            goal = &pl[i];
        }
    }
}

static int wander_x, wander_y, wandering;
static void wander(void) {
    /* A deterministic radial sweep around home, not a random walk: each worker owns a set of angles from
     * its serial and steps outward ring by ring, so the colony always covers every direction and finds
     * its food whatever the seed. A little jitter only breaks ties. Found patches are shouted and shared. */
    static int ring;
    if (!wandering || dist(wander_x - me.x, wander_y - me.y) < 500) {
        int ang = (ORDERS->serial * 7 + ring * 3) & 15;
        int rad = ANTS_ONE + ring * (ANTS_ONE * 3 / 4);
        if (rad > 6 * ANTS_ONE) { ring = 0; rad = ANTS_ONE; }
        wander_x = home_x + dirs[ang][0] * (rad >> 8) + ants_rand_range(-700, 700);
        wander_y = home_y + dirs[ang][1] * (rad >> 8) + ants_rand_range(-700, 700);
        if (wander_x > 30000) wander_x = 30000;
        if (wander_x < -30000) wander_x = -30000;
        if (wander_y > 30000) wander_y = 30000;
        if (wander_y < -30000) wander_y = -30000;
        ring++;
        wandering = 1;
    }
    go(wander_x, wander_y);
}

#define KEEP 150

static int deliver(void) {
    int i;
    for (i = 0; i < nseen; i++) {
        if (!ants_near(seen[i].dx, seen[i].dy)) break;
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN &&
            dist(me.x + seen[i].dx - home_x, me.y + seen[i].dy - home_y) < 600) {
            ants_feed(i, me.crop - KEEP);
            return 1;
        }
    }
    return 0;
}


static void worker_turn(void) {
    static int hauling;
    int i;
    bite_stranger();
    if (me.crop + 60 >= me.crop_max) hauling = 1;
    if (me.crop <= KEEP + 50) hauling = 0;
    if (!hauling) {
        i = find_food(40);
        if (i >= 0) {
            if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
            else ants_move(seen[i].dx, seen[i].dy);
            return;
        }
        if (me.crop > me.crop_max / 2) hauling = 1;
    }
    if (hauling && !deliver()) {
        go(home_x, home_y);
        return;
    }
    if (goal && !goal->gone) {
        int x = goal->x * 256 + 128, y = goal->y * 256 + 128;
        if (dist(x - me.x, y - me.y) > 500) { go(x, y); return; }
        goal->gone = 1;
    }
    if (me.crop < 90 && dist(home_x - me.x, home_y - me.y) > 3 * ANTS_ONE) {
        go(home_x, home_y); /* low and far: head back toward home ground rather than starve out here */
        return;
    }
    pick_goal();
    if (goal) go(goal->x * 256 + 128, goal->y * 256 + 128);
    else wander();
}

static void soldier_turn(void) {
    static int step, tx, ty, have;
    int i;
    /* Bite the enemy Queen when we can see her AND can pay for a bite; otherwise fall through to refuel. */
    if (me.crop >= 4 && attack_queen()) return;
    bite_stranger();
    /* Low on fuel: go and eat the nearest food. Near the enemy nest her own rich patches top us up. */
    if (me.crop < 1200) {
        i = find_food(60);
        if (i >= 0) {
            if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
            else ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }
    /* Beg at home, in installments, until fuelled for the trip; do not wait for ever. */
    if (me.crop < FUEL && me.age < 90 && dist(home_x - me.x, home_y - me.y) < 1400) {
        shout_news(1);
        go(home_x, home_y);
        return;
    }
    if (eq_tick && me.tick - eq_tick < 900) {
        if (dist(eq_x - me.x, eq_y - me.y) > 400) { go(eq_x, eq_y); return; }
        eq_tick = 0;
        have = 0;
    }
    if (!have || dist(tx - me.x, ty - me.y) < 500) {
        if (step == 0) {
            tx = -start_x;
            ty = -start_y;
        } else {
            const int16_t *d = dirs[(step * 2 + ORDERS->wave * 3) & 15];
            int r2 = 20 + (step & 7) * 18;
            tx = -start_x + d[0] * r2;
            ty = -start_y + d[1] * r2;
        }
        if (tx > 30000) tx = 30000;
        if (tx < -30000) tx = -30000;
        if (ty > 30000) ty = 30000;
        if (ty < -30000) ty = -30000;
        step++;
        have = 1;
    }
    go(tx, ty);
}

int main(void) {
    int i;
    ants_kick();
    ants_self_get(&me);
    type_id = ORDERS->type_id;
    ants_set_type(type_id);
    if (me.level == ANTS_LEVEL_QUEEN) {
        start_x = me.x;
        start_y = me.y;
        leg = 0;
        leg_x = start_x;
        leg_y = start_y;
        pick_dir();
    } else {
        start_x = ORDERS->start_x;
        start_y = ORDERS->start_y;
        leg = ORDERS->leg;
        leg_x = ORDERS->leg_x;
        leg_y = ORDERS->leg_y;
        leg_dir = ORDERS->dir;
        eq_x = ORDERS->eq_x;
        eq_y = ORDERS->eq_y;
        eq_tick = ORDERS->eq_tick;
        shout_news(1);
        np = ORDERS->np;
        for (i = 0; i < np; i++) pl[i] = ORDERS->p[i];
        ants_srand(ORDERS->serial);
        ants_yield();
    }
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(type_id);
        if (me.level == ANTS_LEVEL_QUEEN) {
            queen_turn();
        } else {
            shout_news(ORDERS->role == SOLDIER && me.tick < ORDERS->depart && me.crop < FUEL);
            track_home(me.tick + 1);
            nseen = ants_sense(seen, 32);
            if (me.tick & 1) hear();
            notice_food();
            if (ORDERS->role == SOLDIER) {
                soldier_turn();
            } else {
                worker_turn();
            }
        }
        ants_yield();
    }
}
