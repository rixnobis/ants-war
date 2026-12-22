/* bramble: the Queen walks away from the address everybody knows, a small economy feeds her, and a few
 * heavy biters go for the other Queen early. */
#include "ants.h"

#ifndef SOLDIERS
#define SOLDIERS 3
#endif
#define KEEP 350
#ifndef WSPD
#define WSPD 6
#define WSEN 4
#endif
#ifndef FIRST_WORKERS
#define FIRST_WORKERS 0
#endif
#ifndef WALK
#define WALK 17000
#endif
#ifndef STOP_LAY
#define STOP_LAY 4600
#endif
#ifndef RESERVE
#define RESERVE 1500
#endif
#ifndef LOAD
#define LOAD 600
#endif
#ifndef SSTR
#define SSTR 16
#endif
#ifndef SPD
#define SPD 14
#endif
#ifndef SQUAD
#define SQUAD 3
#endif
#ifndef WMAX
#define WMAX 4
#endif

enum { WORKER, SOLDIER };

typedef struct {
    uint32_t type_id;
    int16_t start_x, start_y; /* where the Queen began */
    uint16_t serial;
    uint8_t role;
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

enum { M_HELLO, M_FOOD, M_BEG, M_DONE };
typedef struct {
    uint32_t mac;
    int16_t x, y;
    uint8_t what, zero;
} msg;

static ants_self me;
static ants_seen seen[32];
static ants_heard heard[16];
static int nseen, nheard;
static int sx, sy; /* the Queen's first position */
static int won;    /* this ant was there when the other Queen died */

static int clampi(int v) { return v < -32000 ? -32000 : v > 32000 ? 32000 : v; }
static void go(int x, int y) { ants_move(x - me.x, y - me.y); }
static int iabs(int v) { return v < 0 ? -v : v; }
static int dist(int dx, int dy) {
    int a = iabs(dx), b = iabs(dy);
    return a > b ? a + b / 2 : b + a / 2;
}

/* Where the Queen is at a given tick: she walks a quarter turn off her start at 16 a tick. Everybody can
 * work this out, so she never has to say where she is. The start is 16384 from the centre. */
static void nest_at(uint32_t tick, int *x, int *y) {
    int s = tick > 2000 ? WALK : (int)tick * 16;
    if (s > WALK) s = WALK;
    *x = clampi(sx + (int)((-sy * (s >> 2)) >> 12));
    *y = clampi(sy + (int)((sx * (s >> 2)) >> 12));
}

/* A shout is signed with the type-ID, the tick and the place it comes from, so a copy is worthless. */
static uint32_t mac(uint32_t tick, int x, int y, int what) {
    uint32_t h = ORDERS->type_id ^ 0x6252414du;
    h = (h ^ tick) * 2654435761u;
    h = (h ^ (uint16_t)x ^ ((uint32_t)(uint16_t)y << 16)) * 2246822519u;
    h = (h ^ (uint32_t)what) * 3266489917u;
    return h ^ (h >> 15);
}

static void say(int what, int x, int y, int mx, int my) {
    msg m = {0, (int16_t)x, (int16_t)y, (uint8_t)what, 0};
    /* The shout lands where we are after this tick's move (mx, my), and is heard next tick. */
    m.mac = mac(me.tick + 1, mx, my, what);
    ants_shout(&m, sizeof m);
}

static const msg *verify(const ants_heard *h) {
    const msg *m = (const msg *)h->data;
    if (h->length != sizeof *m) return 0;
    if (m->mac != mac(me.tick, me.x + h->dx, me.y + h->dy, m->what)) return 0;
    return m;
}

static int is_friend(int i) {
    int k;
    for (k = 0; k < nheard; k++)
        if (heard[k].dx == seen[i].dx && heard[k].dy == seen[i].dy && verify(&heard[k])) return 1;
    return 0;
}

/* Everybody shouts on the same ticks, so the next tick tells friends from the rest. */
#define ROLL_CALL(t) (((t) & 3) == 0)
#define CAN_TELL(t) (((t) & 3) == 1)

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static uint32_t serial, workers, soldiers, laid;
    static const ants_genome worker = {.brain = 1, .speed = WSPD, .strength = 3, .stamina = 0, .sense = WSEN};
    static const ants_genome soldier = {.brain = 2, .speed = SPD, .strength = SSTR, .stamina = 3, .sense = 5};
    const uint32_t soldier_cost = 300 + 20 * (2 + SPD + SSTR + 3 + 5);
    int i, nx, ny, fed = 0;

    nest_at(me.tick + 1, &nx, &ny);
    go(nx, ny);
    nseen = ants_sense(seen, 32);
    nheard = ants_listen(heard, 16);

    /* Bite anything next to her that did not answer the roll call. */
    if (CAN_TELL(me.tick)) {
        for (i = 0; i < nseen; i++) {
            if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level != ANTS_LEVEL_QUEEN && ants_near(seen[i].dx, seen[i].dy) &&
                seen[i].amount > 25 && !is_friend(i)) { /* our own hatchlings have not answered yet */
                ants_bite(i);
                break;
            }
        }
    }
    /* Fill up a soldier that asks. */
    for (i = 0; i < nheard && !fed; i++) {
        const msg *m = verify(&heard[i]);
        int j;
        if (!m || m->what != M_BEG) continue;
        for (j = 0; j < nseen; j++) {
            if (seen[j].kind == ANTS_SEEN_ANT && seen[j].dx == heard[i].dx && seen[j].dy == heard[i].dy &&
                ants_near(seen[j].dx, seen[j].dy) && me.store > 800) {
                ants_feed(j, LOAD);
                fed = 1;
                break;
            }
        }
    }
    /* The squad is back with the news: there is nothing left to do but outlive their orphans. */
    for (i = 0; i < nheard; i++) {
        const msg *m = verify(&heard[i]);
        if (m && m->what == M_DONE) won = 1;
    }
    /* Food next to her goes into the store. */
    for (i = 0; i < nseen; i++) {
        if (seen[i].kind == ANTS_SEEN_FOOD && ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
            break;
        }
    }

    {
        int want_soldier = (int)workers >= FIRST_WORKERS && ((int)soldiers < SOLDIERS || (SOLDIERS > 0 && me.store > 12000 && me.tick < STOP_LAY));
        uint32_t need = want_soldier ? soldier_cost + LOAD : RESERVE;
        int may = me.tick < STOP_LAY || me.store > 30000;
        /* The opening is paid from the 10000 she starts with; after it, workers have to earn the next. */
        if (won && me.store < 12000) may = 0;
        if (may && me.store > need && me.tick >= laid + ((int)serial < SOLDIERS + FIRST_WORKERS ? 1 : 14) &&
            (want_soldier || workers < WMAX)) {
            orders *o = (orders *)stamp;
            o->type_id = ORDERS->type_id;
            o->start_x = sx;
            o->start_y = sy;
            o->serial = ++serial;
            o->role = want_soldier ? SOLDIER : WORKER;
            ants_lay(want_soldier ? &soldier : &worker, stamp);
            if (want_soldier)
                soldiers++;
            else
                workers++;
            laid = me.tick;
        }
    }
    if (ROLL_CALL(me.tick)) say(M_HELLO, 0, 0, nx, ny);
}

static int rand_coord(int centre, int r) { return clampi(centre + ants_rand_range(-r, r)); }

static void worker_turn(void) {
    static int hauling, food_known, food_x, food_y, target_known, target_x, target_y, orphan;
    int i, nx, ny, mx, my, gx = 0, gy = 0, moving = 0, queen = -1, what = M_HELLO;

    nest_at(me.tick, &nx, &ny);
    nseen = ants_sense(seen, 24);
    /* Last trip before old age: give it all to her. */
    if (me.crop + 50 >= me.crop_max || me.age > 1850) hauling = 1;
    if (me.crop <= KEEP && me.age <= 1850) hauling = 0;

    for (i = 0; i < nseen; i++)
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN &&
            dist(me.x + seen[i].dx - nx, me.y + seen[i].dy - ny) < 1200)
            queen = i;

    /* She is not where she must be: stop carrying, and stay alive longer than the other side. */
    if (queen < 0 && dist(nx - me.x, ny - me.y) < 600) orphan = 1;
    if (queen >= 0) orphan = 0;
    if (orphan) hauling = 0;

    if (hauling) {
        if (queen >= 0 && ants_near(seen[queen].dx, seen[queen].dy)) {
            uint32_t keep = me.age > 1850 ? 20 : KEEP;
            if (me.crop > keep) ants_feed(queen, me.crop - keep);
        } else {
            moving = 1;
            gx = queen >= 0 ? me.x + seen[queen].dx : nx;
            gy = queen >= 0 ? me.y + seen[queen].dy : ny;
        }
        if (food_known) what = M_FOOD;
    } else {
        for (i = 0; i < nseen; i++) {
            if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < (me.crop < 100 ? 1u : 20u)) continue;
            food_known = 1;
            food_x = me.x + seen[i].dx;
            food_y = me.y + seen[i].dy;
            if (ants_near(seen[i].dx, seen[i].dy)) {
                ants_eat(i);
            } else {
                moving = 1;
                gx = food_x;
                gy = food_y;
            }
            break;
        }
        if (i == nseen) {
            if (food_known && !ants_near(food_x - me.x, food_y - me.y)) {
                moving = 1;
                gx = food_x;
                gy = food_y;
            } else {
                if (food_known) {
                    food_known = 0;
                    if (me.crop > KEEP + 250) hauling = 1;
                }
                nheard = ants_listen(heard, 8);
                for (i = 0; i < nheard; i++) {
                    const msg *m = verify(&heard[i]);
                    if (!m || m->what != M_FOOD || ants_near(m->x - me.x, m->y - me.y)) continue;
                    food_known = 1;
                    food_x = m->x;
                    food_y = m->y;
                    break;
                }
                if (!target_known || ants_near(target_x - me.x, target_y - me.y)) {
                    /* Food lies within 6.0 of the centre of the map. */
                    int r = 3 * ANTS_ONE + ORDERS->serial * (ANTS_ONE / 8);
                    if (r > 6 * ANTS_ONE) r = 6 * ANTS_ONE;
                    target_x = rand_coord(ORDERS->serial < 8 ? nx : 0, r);
                    target_y = rand_coord(ORDERS->serial < 8 ? ny : 0, r);
                    target_known = 1;
                }
                moving = 1;
                gx = food_known ? food_x : target_x;
                gy = food_known ? food_y : target_y;
            }
        }
    }
    mx = me.x;
    my = me.y;
    if (moving) {
        /* Step by hand, so that we know where the shout will come from: never more than a step. */
        int dx = gx - me.x, dy = gy - me.y, step = 64 + 12 * me.speed - 3, d = dist(dx, dy);
        if (d > step) {
            dx = dx * step / d;
            dy = dy * step / d;
        }
        ants_move(dx, dy);
        mx = clampi(me.x + dx);
        my = clampi(me.y + dy);
    }
    if (ROLL_CALL(me.tick)) say(won ? M_DONE : what, food_x, food_y, mx, my);
}

static void soldier_turn(void) {
    static int marching, waited, found, leg, search_x, search_y, killed;
    int nx, ny, i, gx, gy, moving = 1, what = M_HELLO;
    int ex = -sx, ey = -sy; /* where the other Queen started */
    int target = -1, rank = 0;

    /* Her Queen is dead: her body and the patches around are loot, and ours needs it. */
    if (killed) {
        worker_turn();
        return;
    }
    nest_at(me.tick, &nx, &ny);
    nseen = ants_sense(seen, 24);
    nheard = ants_listen(heard, 8);

    if (!marching) {
        if (me.crop >= LOAD || ++waited > 250) {
            marching = 1;
        } else {
            what = M_BEG;
        }
    }

    /* Choose a target: the Queen, then an ant next to us, an egg, any stranger. */
    for (i = 0; i < nseen; i++) {
        const ants_seen *s = &seen[i];
        int x = me.x + s->dx, y = me.y + s->dy, r = 0;
        int ours_area = dist(x - nx, y - ny) < 6000;
        if (s->kind == ANTS_SEEN_ANT && s->level == ANTS_LEVEL_QUEEN) {
            if (dist(x - nx, y - ny) > 1200) r = 100;
        } else if (s->kind == ANTS_SEEN_ANT) {
            if (CAN_TELL(me.tick) && !is_friend(i) && (!ours_area || s->amount > 25)) r = ants_near(s->dx, s->dy) ? 60 : 30;
        } else if (s->kind == ANTS_SEEN_EGG) {
            if (!ours_area && marching) r = 50;
        }
        if (r > rank) {
            rank = r;
            target = i;
        }
    }

    if (found && rank != 100 && dist(search_x - me.x, search_y - me.y) < 700) killed = won = 1;

    if (target >= 0 && (marching || rank == 60 || (rank == 30 && dist(seen[target].dx, seen[target].dy) < 1500))) {
        const ants_seen *s = &seen[target];
        if (ants_near(s->dx, s->dy)) ants_bite(target);
        gx = me.x + s->dx;
        gy = me.y + s->dy;
        if (rank == 100) {
            found = 1;
            search_x = gx;
            search_y = gy;
        }
        moving = !ants_near(s->dx, s->dy) || rank == 100;
    } else {
        int food = -1;
        for (i = 0; i < nseen; i++)
            if (seen[i].kind == ANTS_SEEN_FOOD) {
                food = i;
                break;
            }
        if (!marching) {
            gx = nx;
            gy = ny;
            moving = !ants_near(nx - me.x, ny - me.y);
        } else if (food >= 0 && (me.crop < 500 || (ants_near(seen[food].dx, seen[food].dy) && me.crop + 200 < me.crop_max))) {
            gx = me.x + seen[food].dx;
            gy = me.y + seen[food].dy;
            if (ants_near(seen[food].dx, seen[food].dy)) {
                ants_eat(food);
                moving = 0;
            }
        } else {
            /* The enemy's start, then where she would be had she walked as ours does, then anywhere. */
            if (leg == 0) {
                gx = ex;
                gy = ey;
            } else if (leg == 1) {
                gx = clampi(ex - ((-sy * (WALK >> 2)) >> 12));
                gy = clampi(ey - ((sx * (WALK >> 2)) >> 12));
            } else if (leg == 2) {
                gx = clampi(ex + ((-sy * (WALK >> 2)) >> 12));
                gy = clampi(ey + ((sx * (WALK >> 2)) >> 12));
            } else {
                gx = search_x;
                gy = search_y;
            }
            if (found) {
                gx = search_x;
                gy = search_y;
            }
            if (ants_near(gx - me.x, gy - me.y)) {
                found = 0;
                leg++;
                search_x = rand_coord(leg & 1 ? ex : 0, 3 * ANTS_ONE);
                search_y = rand_coord(leg & 1 ? ey : 0, 3 * ANTS_ONE);
            }
        }
    }
    {
        int dx = 0, dy = 0;
        if (moving) {
            int step = 64 + 12 * me.speed - 3, d;
            dx = gx - me.x;
            dy = gy - me.y;
            d = dist(dx, dy);
            if (d > step) {
                dx = dx * step / d;
                dy = dy * step / d;
            }
            ants_move(dx, dy);
        }
        if (ROLL_CALL(me.tick) || (what == M_BEG && ants_near(nx - me.x, ny - me.y)))
            say(what, 0, 0, clampi(me.x + dx), clampi(me.y + dy));
    }
}

int main(void) {
    ants_srand(ORDERS->serial);
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(ORDERS->type_id);
        if (me.level == ANTS_LEVEL_QUEEN) {
            if (!sx && !sy) {
                sx = me.x;
                sy = me.y;
            }
            queen_turn();
        } else {
            sx = ORDERS->start_x;
            sy = ORDERS->start_y;
            if (ORDERS->role == SOLDIER)
                soldier_turn();
            else
                worker_turn();
        }
        ants_yield();
    }
}
