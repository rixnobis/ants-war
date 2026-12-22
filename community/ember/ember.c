/* Ember: a pack that leaves in the first two hundred ticks.
 *
 * Nests lie within 4.5 of the centre (on each axis) and at least 7.0 apart, so what is left for the enemy nest
 * is the far side of the map. While the first eggs lie there the Queen works out the quickest walk along it,
 * and shouts it to a pack of fighters when they hatch. They get a meal, leave on the same
 * tick and walk the same path at the same speed, so they are always in one place; one of them has good
 * eyes and tells the rest what it sees. They bite the Queen dead, eat her store and wait there for her workers
 * to come home. A few ordinary workers keep our own Queen alive in the meantime. */
#include "ants.h"

#ifndef PACK
#define PACK 5 /* fighters in the first wave (serial 0 is the leader) */
#endif
#ifndef OPEN_WORKERS
#define OPEN_WORKERS 3
#endif
#ifndef MEAL
#define MEAL 520 /* a fighter's crop at departure: a meal from the Queen, not a hauling trip */
#endif
#ifndef FIGHTER
#define FIGHTER {.brain = 1, .speed = 10, .strength = 4, .stamina = 7, .sense = 0}
#endif
#ifndef LEADER
#define LEADER {.brain = 1, .speed = 10, .strength = 2, .stamina = 1, .sense = 10}
#endif
#ifndef WORKER
#define WORKER {.brain = 1, .speed = 5, .strength = 5, .stamina = 0, .sense = 3}
#endif
#ifndef LEADER_SEES
#define LEADER_SEES 3440 /* 1024 + 256 x sense, a touch under */
#endif
#ifndef HUNGRY
#define HUNGRY 200
#endif
#ifndef PLANS
#define PLANS 8
#endif
#ifndef RESERVE
#define RESERVE 2500
#endif

enum { WORK, FIGHT, LEAD };
enum { M_HERE = 1, M_QUEEN, M_HUNGRY, M_ROUTE };
#define PATH 24
#define NOWHERE (-32768)

typedef struct { int16_t x, y; } pt;
typedef struct {
    uint32_t type_id;
    pt home;
    uint16_t serial, leave;
    uint8_t role, steps;
    pt path[PATH];
} orders;
#define ORDERS ((orders *)ANTS_SCRATCHPAD)
typedef struct { uint32_t word; pt at; } message; /* M_HERE and M_HUNGRY are the first 4 bytes only */
#define LEG 6
typedef struct { uint32_t word; uint8_t from, steps, pad[2]; pt at[LEG]; } route;

static ants_self me;
static ants_seen seen[32];
static ants_heard heard[16];
static int heard_n, seen_n;

static uint32_t word(uint32_t what) { return (ORDERS->type_id ^ 0x3b9f) * 2654435761u + what; }
static int said(int k) {
    uint32_t w = *(uint32_t *)heard[k].data - word(0);
    return heard[k].length >= 4 && w <= M_ROUTE ? (int)w : 0;
}
static void say(int what) {
    static uint32_t w;
    w = word(what);
    ants_shout(&w, 4);
}
static int iabs(int v) { return v < 0 ? -v : v; }
static int dist(int dx, int dy) { /* octagonal, a few per cent off */
    dx = iabs(dx), dy = iabs(dy);
    return dx > dy ? dx + (dy * 3 >> 3) : dy + (dx * 3 >> 3);
}
static void go(pt p) { ants_move(p.x - me.x, p.y - me.y); }
static int at(pt p) { return ants_near(p.x - me.x, p.y - me.y); }
static pt pos(int i) { return (pt){(int16_t)(me.x + seen[i].dx), (int16_t)(me.y + seen[i].dy)}; }
static int touch(int i) { return ants_near(seen[i].dx, seen[i].dy); }
static int friendly(int i) {
    int k;
    for (k = 0; k < heard_n; k++)
        if (heard[k].dx == seen[i].dx && heard[k].dy == seen[i].dy && said(k)) return 1;
    return 0;
}
static pt around(pt c, int r) {
    int x = c.x + ants_rand_range(-r, r), y = c.y + ants_rand_range(-r, r);
    if (x < -32000 || x > 32000) x = 0;
    if (y < -32000 || y > 32000) y = 0;
    return (pt){(int16_t)x, (int16_t)y};
}
static int find_queen(int own) {
    int i;
    for (i = 0; i < seen_n; i++)
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN &&
            ants_near(me.x + seen[i].dx - ORDERS->home.x, me.y + seen[i].dy - ORDERS->home.y) == own) return i;
    return -1;
}

/* ------------------------------------------------------------------ Queen */

#define CELLS 170
static pt cells[CELLS];
static int cell_n;

/* Walk from home: first to cell `first`, then always to the nearest one not seen yet. Returns the summed
 * distance at which each cell was seen, so the smallest is the quickest search on average. */
static uint32_t walk(int first, pt *path, uint8_t *steps) {
    static uint8_t done[CELLS];
    int i, left = cell_n, x = me.x, y = me.y, target = first, n = 0;
    uint32_t gone = 0, sum = 0;
    for (i = 0; i < cell_n; i++) done[i] = 0;
    while (left > 0 && n < PATH) {
        int tx = cells[target].x, ty = cells[target].y, d, k, parts, best = -1, bd = 0x7fffffff;
        ants_kick();
        d = dist(tx - x, ty - y);
        parts = d / 2500 + 1;
        for (k = 1; k <= parts; k++) {
            int px = x + (tx - x) * k / parts, py = y + (ty - y) * k / parts;
            for (i = 0; i < cell_n; i++)
                if (!done[i] && dist(cells[i].x - px, cells[i].y - py) < LEADER_SEES) done[i] = 1, left--, sum += (gone + d * k / parts) >> 6;
        }
        x = tx, y = ty, gone += d;
        path[n++] = cells[target];
        if (!done[target]) done[target] = 1, left--;
        for (i = 0; i < cell_n; i++)
            if (!done[i] && (d = dist(cells[i].x - x, cells[i].y - y)) < bd) bd = d, best = i;
        target = best;
    }
    *steps = n;
    return sum;
}

static void plan(orders *o) {
    static pt path[PATH];
    uint8_t steps;
    uint32_t best = 0xffffffff, s;
    int gx, gy, i;
    for (gy = -6; gy <= 6; gy++)
        for (gx = -6; gx <= 6; gx++) {
            int x = gx * 2900, y = gy * 2900, hx = (x - me.x) / 64, hy = (y - me.y) / 64;
            if (hx * hx + hy * hy < 440 * 440) continue;
            if (cell_n < CELLS) cells[cell_n++] = (pt){(int16_t)x, (int16_t)y};
        }
    if (!cell_n) cells[cell_n++] = (pt){(int16_t)-me.x, (int16_t)-me.y};
    for (i = 0; i < cell_n; i += 1 + cell_n / PLANS) {
        s = walk(i, path, &steps);
        if (s < best) {
            int k;
            best = s;
            o->steps = steps;
            for (k = 0; k < steps; k++) o->path[k] = path[k];
        }
    }
}

static uint32_t cost_of(const ants_genome *g) {
    return 300 + 20 * (g->brain + g->speed + g->strength + g->stamina + g->sense);
}

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static const ants_genome worker = WORKER, fighter = FIGHTER, leader = LEADER;
    static int serial, last_hp = 400, planned, fighters;
    static uint32_t laid;
    orders *o = (orders *)stamp;
    const ants_genome *g;
    int i, j, role;

    if (!planned) {
        ORDERS->home = o->home = (pt){me.x, me.y};
        o->type_id = ORDERS->type_id;
        if (!o->leave) o->leave = me.tick + 50 + cost_of(&fighter) / 10 + PACK + 3 + PACK;
        if (serial == PACK + OPEN_WORKERS) {
            planned = 1;
            plan(ORDERS); /* takes many turns, and there is nothing else to do */
            ants_self_get(&me);
            ants_printf("t%d cells %d steps %d leave %d", me.tick, cell_n, ORDERS->steps, o->leave);
        }
    }
    if (planned && me.tick + 6 > o->leave && me.tick < o->leave) {
        static route r;
        r.word = word(M_ROUTE);
        r.steps = ORDERS->steps;
        r.from = (o->leave - 1 - me.tick) * LEG;
        if (r.from < r.steps) {
            for (i = 0; i < LEG; i++) r.at[i] = ORDERS->path[r.from + i];
            ants_shout(&r, sizeof r);
        }
    }
    heard_n = ants_listen(heard, 16);
    seen_n = ants_sense(seen, 32);

    /* One meal per tick for whoever begs with the right word. */
    for (i = 0; i < heard_n; i++) {
        if (said(i) != M_HUNGRY || me.store < 300) continue;
        for (j = 0; j < seen_n; j++)
            if (seen[j].kind == ANTS_SEEN_ANT && seen[j].dx == heard[i].dx && seen[j].dy == heard[i].dy && touch(j)) {
                ants_feed(j, (MEAL - 200) * 10 / 9 + 1);
                goto fed;
            }
    }
fed:
    /* Jaws. An ant with an empty crop cannot shout, so a silent one is only bitten once she has been hurt. */
    if (me.hp + 1 < last_hp)
        for (i = 0; i < seen_n; i++)
            if (seen[i].kind == ANTS_SEEN_ANT && touch(i) && !friendly(i)) {
                ants_bite(i);
                break;
            }
    last_hp = me.hp;

    role = serial == 0 ? LEAD : serial < PACK ? FIGHT : WORK;
    g = role == LEAD ? &leader : role == FIGHT ? &fighter : &worker;
    if (serial < PACK + OPEN_WORKERS || (me.store > cost_of(g) + RESERVE && me.tick > laid + 12)) {
        if (me.store > cost_of(g)) {
            serial++;
            laid = me.tick;
            o->serial = serial;
            o->role = role;
            ants_lay(g, stamp);
        }
    }
    (void)fighters;
    if (me.tick % 250 == 0) ants_printf("t%d store %d hp %d laid %d", me.tick, me.store, me.hp, serial);
}

/* ---------------------------------------------------------------- workers */

static int eat_here(int least) {
    int i;
    for (i = 0; i < seen_n; i++)
        if (seen[i].kind == ANTS_SEEN_FOOD && (int)seen[i].amount >= least) {
            if (touch(i)) ants_eat(i);
            else ants_move(seen[i].dx, seen[i].dy);
            return 1;
        }
    return 0;
}

static void worker_turn(void) {
    static int hauling, target_known, radius = 3 * ANTS_ONE;
    static pt target, patch[2];
    static int patch_n;
    int i;

    seen_n = ants_sense(seen, 12);
    if (me.crop + 50 >= me.crop_max) hauling = 1;
    if (hauling) {
        i = find_queen(1);
        if (i >= 0 && touch(i)) {
            ants_feed(i, me.crop - 300);
            hauling = 0;
        }
        go(ORDERS->home);
        return;
    }
    for (i = 0; i < seen_n; i++)
        if (seen[i].kind == ANTS_SEEN_FOOD && seen[i].amount >= 100) {
            patch_n = 1;
            patch[0] = pos(i);
            eat_here(100);
            return;
        }
    if (patch_n) {
        if (!at(patch[0])) { go(patch[0]); return; }
        patch_n = 0;
        if (me.crop > 700) { hauling = 1; go(ORDERS->home); return; }
    }
    if (!target_known || at(target)) {
        target_known = 1;
        target = around(ORDERS->home, radius);
        radius += 512;
    }
    go(target);
}

/* --------------------------------------------------------------- the pack */

static void fighter_turn(void) {
    static int step, enemy_known, killed, r = 2500, told;
    static pt enemy, target;
    int i, q, foe = -1;

    if (me.tick <= ORDERS->leave) {
        heard_n = ants_listen(heard, 16);
        for (i = 0; i < heard_n; i++)
            if (said(i) == M_ROUTE && heard[i].length == sizeof(route)) {
                const route *r = (const route *)heard[i].data;
                int k;
                ORDERS->steps = r->steps;
                for (k = 0; k < LEG && r->from + k < PATH; k++) ORDERS->path[r->from + k] = r->at[k];
            }
        if (me.tick == ORDERS->leave) return;
        if (me.crop < MEAL - 60) say(M_HUNGRY);
        return;
    }
    seen_n = ants_sense(seen, 32);
    heard_n = ants_listen(heard, 16);
    q = find_queen(0);
    if (q >= 0) {
        enemy_known = 1;
        enemy = pos(q);
        if (!told++) ants_printf("t%d queen in sight, hp %d", me.tick, seen[q].amount);
    } else {
        for (i = 0; i < heard_n; i++)
            if (said(i) == M_QUEEN && heard[i].length == sizeof(message)) {
                enemy_known = 1;
                enemy = ((message *)heard[i].data)->at;
                break;
            }
    }
    /* Everybody says so who is where it matters: silence means enemy. */
    if (q >= 0 && ORDERS->role == LEAD) {
        static message m;
        m.word = word(M_QUEEN);
        m.at = enemy;
        ants_shout(&m, sizeof m);
    } else if (enemy_known) {
        say(M_HERE);
    }
    if (q >= 0) {
        if (touch(q)) ants_bite(q);
        ants_move(seen[q].dx, seen[q].dy);
        return;
    }
    if (enemy_known) {
        for (i = 0; i < seen_n; i++) {
            if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level != ANTS_LEVEL_QUEEN && !friendly(i)) { foe = i; break; }
            if (seen[i].kind == ANTS_SEEN_EGG && touch(i)) { foe = i; break; }
        }
        if (foe >= 0 && touch(foe)) ants_bite(foe);
        if (!killed && !at(enemy)) { go(enemy); return; }
        if (!killed) killed = 1, target = enemy, ants_printf("t%d nest empty", me.tick);
        if (me.crop + 100 < me.crop_max) {
            for (i = 0; i < seen_n; i++)
                if (seen[i].kind == ANTS_SEEN_FOOD && touch(i) && seen[i].amount) { ants_eat(i); break; }
            if (i < seen_n && (foe < 0 || me.crop < 300)) return;
        }
        if (foe >= 0) { ants_move(seen[foe].dx, seen[foe].dy); return; }
        if (me.crop < 500 && eat_here(40)) return;
        if (at(target)) {
            target = around(enemy, r);
            if (r < 20000) r += 300;
        }
        go(target);
        return;
    }
    /* Eating does not stop anybody from walking on, so take what lies underfoot. Only the hungry make a detour. */
    if (me.crop < HUNGRY && eat_here(150)) return;
    for (i = 0; i < seen_n && touch(i); i++)
        if (seen[i].kind == ANTS_SEEN_FOOD && seen[i].amount) { ants_eat(i); break; }
    while (step < ORDERS->steps && at(ORDERS->path[step])) step++;
    if (step < ORDERS->steps) { go(ORDERS->path[step]); return; }
    if (step == ORDERS->steps || at(target)) step = ORDERS->steps + 1, target = around((pt){0, 0}, 20000);
    go(target);
}

int main(void) {
    ants_srand(ORDERS->serial * 7919 + 1);
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(ORDERS->type_id);
        if (me.level == ANTS_LEVEL_QUEEN) queen_turn();
        else if (ORDERS->role == WORK) worker_turn();
        else fighter_turn();
        ants_yield();
    }
}
