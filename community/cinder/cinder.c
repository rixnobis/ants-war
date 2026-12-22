/* Cinder, season two: scouts, haulers, and haulers that march together.
 *
 * Nests lie within 4.5 of the centre and at least 7 apart, so the other one is somewhere in a crescent
 * on the far side of the map. Two scouts sweep it in opposite directions and bring home the place. Half
 * of the haulers are tanks: slow, strong, 85 hp. They haul like everyone else until the Queen calls a
 * tick; then they gather, leave together and bite the other Queen all at once, because she kills
 * whoever comes alone. Password, atlas of patches and explored cells travel by shout. */
#include "ants.h"

enum { FORAGER, RAIDER, SCOUT, SURVEY };
enum { SAY_FRIEND, SAY_BEG, SAY_DONE };

/* Patches, seen or heard of. */
#define MAX_SPOTS 32
typedef struct {
    int16_t x, y;
} spot;
typedef struct {
    spot at[MAX_SPOTS];
    uint8_t live[MAX_SPOTS];
    uint32_t count;
    uint32_t been[4]; /* 10 x 10 cells of 5000 */
} atlas;
#define CELL 5000

typedef struct {
    uint32_t type_id;
    int16_t home_x, home_y;
    uint16_t serial;
    uint8_t role, index;
    uint8_t done;
    int16_t eq_x, eq_y, eq_seen, march;
    atlas map;
} orders;
#define ORDERS ((const orders *)ANTS_SCRATCHPAD)

#define TANK_HP 60 /* nobody else is likely to have more */
#define MAX_SEEN 14
#define MAX_HEARD 10
static ants_self me;
static ants_seen seen[MAX_SEEN];
static ants_heard heard[MAX_HEARD];
static int n_seen, n_heard;
static int hx, hy;                 /* where our Queen started */
static int px, py;                 /* where she is now */
static int role;
static uint8_t friendly[MAX_SEEN]; /* what it said + 1, 0 for a stranger */
static int ox, oy;                 /* sisters never stand on exactly the same spot */
static int streak, strangers, any_ant, talk, news_now;
static struct { int x, y; } eggs[8]; /* where eggs were: a hatchling needs two ticks to find its voice */
static int next_egg;
static int say, march; /* when the next raid leaves */
static atlas map;
static int done;                   /* the other Queen is dead */
static int eq_x, eq_y, eq_seen;    /* the other Queen, and when somebody saw her */

static uint32_t password(uint32_t t) {
    uint32_t h = (ORDERS->type_id ^ (t * 0x9e3779b9u)) * 2654435761u;
    h ^= h >> 15;
    return (h * 0x85ebca6bu) & ~3u;
}

static void go(int x, int y) { ants_move(x - me.x, y - me.y); }
static int iabs(int v) { return v < 0 ? -v : v; }
static int cheb(int dx, int dy) {
    dx = iabs(dx);
    dy = iabs(dy);
    return dx > dy ? dx : dy;
}

static void learn(int x, int y) {
    unsigned k;
    for (k = 0; k < map.count; k++)
        if (cheb(map.at[k].x - x, map.at[k].y - y) < 40) return;
    if (k == MAX_SPOTS) return;
    map.at[k].x = x;
    map.at[k].y = y;
    map.live[k] = 1;
    map.count++;
}

/* What a long shout holds: one patch, the explored cells, the other Queen, when seen, when to march. */
typedef struct {
    uint32_t word;
    int16_t x, y;
    uint32_t been[4];
    int16_t eq_x, eq_y, eq_seen, march;
} news;

static void look(void) {
    int i, k;
    uint32_t word, late, w0;
    int n_ours = 0;
    static struct { int dx, dy; uint32_t code; const news *w; int len, used; } ours[MAX_HEARD];
    n_seen = ants_sense(seen, MAX_SEEN);
    strangers = any_ant = talk = 0;
    for (i = 0; i < n_seen; i++) {
        if (seen[i].kind == ANTS_SEEN_ANT) {
            any_ant = 1;
            /* Shouting costs more than walking. The Queen is known by her place and a tank by its hp. */
            if (seen[i].level != ANTS_LEVEL_QUEEN && (me.strength != 16 || seen[i].amount <= TANK_HP)) talk = 1;
        }
        if (seen[i].kind == ANTS_SEEN_EGG) {
            int x = me.x + seen[i].dx, y = me.y + seen[i].dy;
            for (k = 0; k < 8 && (eggs[k].x != x || eggs[k].y != y); k++);
            if (k == 8) {
                eggs[next_egg].x = x;
                eggs[next_egg].y = y;
                next_egg = (next_egg + 1) & 7;
            }
        }
    }
    for (i = 0, k = 0; i < n_seen && k < 4; i++) {
        if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 300) continue;
        learn(me.x + seen[i].dx, me.y + seen[i].dy);
        k++;
    }
    n_heard = 0;
    if (!any_ant) {
        streak = 0;
        return;
    }
    /* Speak first: a turn that runs out of cycles in a crowd must not be a silent one. */
    if (talk && me.level != ANTS_LEVEL_QUEEN) {
        w0 = password(me.tick) | say;
        ants_shout(&w0, 4);
    }
    n_heard = ants_listen(heard, MAX_HEARD);
    word = password(me.tick - 1);
    late = password(me.tick - 2); /* from a sister whose turn ran over */
    for (k = 0; k < n_heard; k++) {
        const uint32_t *w = (const uint32_t *)heard[k].data;
        if (heard[k].length < 4 || ((w[0] & ~3u) != word && (w[0] & ~3u) != late)) continue;
        ours[n_ours].dx = heard[k].dx;
        ours[n_ours].dy = heard[k].dy;
        ours[n_ours].code = w[0] & 3;
        ours[n_ours].len = heard[k].length;
        ours[n_ours].w = (const news *)w;
        ours[n_ours++].used = 0;
    }
    for (i = 0; i < n_seen; i++) {
        if (seen[i].kind != ANTS_SEEN_ANT) continue;
        friendly[i] = 0;
        if (seen[i].level == ANTS_LEVEL_QUEEN) {
            /* We know where ours is. */
            friendly[i] = cheb(me.x + seen[i].dx - px, me.y + seen[i].dy - py) < 100;
            if (!friendly[i]) {
                strangers++;
                eq_x = me.x + seen[i].dx;
                eq_y = me.y + seen[i].dy;
                eq_seen = me.tick;
            }
            continue;
        }
        for (k = 0; k < n_ours; k++) {
            if (ours[k].dx != seen[i].dx || ours[k].dy != seen[i].dy) continue;
            friendly[i] = 1;
            if (ours[k].used) continue; /* one shout for each ant on a spot */
            ours[k].used = 1;
            friendly[i] = 1 + ours[k].code;
            break;
        }
        /* A sister too poor to shout still waits on her own spot beside the Queen. */
        if (!friendly[i]) {
            int x = me.x + seen[i].dx - px, y = me.y + seen[i].dy - py;
            if (cheb(x, y) < 125 && (x & 15) == 7 && (y & 15) == 5) friendly[i] = 1;
        }
        if (!friendly[i] && seen[i].amount > TANK_HP) friendly[i] = 1;
        /* An ant with an empty crop can neither shout nor bite: a starving sister, or no danger. */
        if (!friendly[i] && !(seen[i].flags & ANTS_FLAG_CARRYING)) friendly[i] = 1;
        /* Beyond the list of a crowded moment nobody can be told apart. */
        if (!friendly[i] && n_heard == MAX_HEARD) friendly[i] = 1;
        if (!friendly[i]) {
            int x = me.x + seen[i].dx, y = me.y + seen[i].dy;
            for (k = 0; k < 8 && seen[i].level == 1 && cheb(x - hx, y - hy) < 6500; k++)
                if (eggs[k].x == x && eggs[k].y == y) friendly[i] = 1;
        }
        if (!friendly[i]) strangers++;
    }
    for (k = 0; k < n_ours; k++) {
        const news *w = ours[k].w;
        if (ours[k].code == SAY_DONE) done = 1;
        if (ours[k].len >= 8 && (w->x || w->y)) learn(w->x, w->y);
        if (ours[k].len != sizeof(news)) continue;
        for (i = 0; i < 4; i++) map.been[i] |= w->been[i];
        if (w->eq_seen > eq_seen) {
            eq_x = w->eq_x;
            eq_y = w->eq_y;
            eq_seen = w->eq_seen;
        }
        if (w->march > march) march = w->march;
    }
    streak = strangers ? streak + 1 : 0;
}

static void speak(void) {
    static unsigned turn;
    news w;
    int len = 4, k;
    if (!talk && !news_now && say != SAY_BEG) return;
    if (me.level == ANTS_LEVEL_QUEEN && (me.tick & 7)) return;
    w.x = w.y = 0;
    if (map.count && n_heard) {
        /* Gossip: one patch a shout. */
        if (++turn >= map.count) turn = 0;
        if (map.live[turn]) {
            w.x = map.at[turn].x;
            w.y = map.at[turn].y;
            len = 8;
        }
    }
    if (news_now || (me.strength != 16 && n_heard && ((me.tick + ORDERS->serial) & 7) == 0) ||
        me.level == ANTS_LEVEL_QUEEN || (eq_seen + 3 > (int)me.tick && ((me.tick + ORDERS->serial) & 3) == 0)) {
        for (k = 0; k < 4; k++) w.been[k] = map.been[k];
        w.eq_x = eq_x;
        w.eq_y = eq_y;
        w.eq_seen = eq_seen;
        w.march = march;
        len = sizeof w;
    }
    if (me.crop < 20) len = 4;
    w.word = password(me.tick) | say;
    ants_shout(&w, len);
}

static int find_stranger(int queen) {
    int i;
    if (streak < 3 || (me.level == 1 && me.age < 12)) return -1;
    for (i = 0; i < n_seen; i++)
        if (seen[i].kind == ANTS_SEEN_ANT && !friendly[i] && (seen[i].level == ANTS_LEVEL_QUEEN) == queen) return i;
    return -1;
}

/* ---- the Queen ---- */

static void queen_turn(void) {
    static uint8_t stamp[1024] __attribute__((aligned(4)));
    static const ants_genome seeker = {.brain = 2, .speed = 7, .strength = 4, .stamina = 0, .sense = 4};
    static const ants_genome scout = {.brain = 2, .speed = 8, .strength = 7, .stamina = 0, .sense = 12};
    static const ants_genome tank = {.brain = 2, .speed = 12, .strength = 16, .stamina = 15, .sense = 0};
    static const uint8_t plan[] = {FORAGER, SCOUT, FORAGER, SCOUT, FORAGER, FORAGER, SCOUT, FORAGER, FORAGER};
    static uint32_t serial, last, last_scout, tanks = -3, hurt, last_hp;
    uint32_t reserve = serial < 6 ? 1200 : 2500;
    int i, what = serial < sizeof plan ? plan[serial] : (serial & 1) ? RAIDER : FORAGER;

    if (done) {
        reserve = 6000;
        what = FORAGER;
    } else if (serial > 5 && !eq_seen && me.tick > last_scout + 500) {
        what = SCOUT;
    }
    if (what == RAIDER && !eq_seen) what = FORAGER;
    if (me.store > reserve && (serial < 6 || (me.tick > 200 && me.tick > last + 20))) {
        orders *o = (orders *)stamp;
        if (what == SCOUT) last_scout = me.tick;
        if (what == RAIDER) tanks++;
        last = me.tick;
        o->type_id = ORDERS->type_id;
        o->home_x = hx;
        o->home_y = hy;
        o->index = serial;
        o->serial = ++serial;
        o->role = what;
        o->done = done;
        o->eq_x = eq_x;
        o->eq_y = eq_y;
        o->eq_seen = eq_seen;
        o->march = march;
        o->map = map;
        ants_lay(what == RAIDER ? &tank : what == SCOUT ? &scout : &seeker, stamp);
    }
    if (eq_seen && !done && (int)tanks >= 4 && (int)me.tick > march) {
        march = me.tick + 200;
        tanks = 0;
        ants_printf("march at %d to %d %d, seen %d", march, eq_x, eq_y, eq_seen);
    }

    for (i = 0; i < n_seen; i++) {
        if (!ants_near(seen[i].dx, seen[i].dy)) break;
        if (seen[i].kind == ANTS_SEEN_FOOD) {
            ants_eat(i);
        } else if (seen[i].kind == ANTS_SEEN_ANT && friendly[i] == 1 + SAY_BEG && me.store > 3000 &&
                   seen[i].amount > 60 /* a tank provisioning for the raid */) {
            ants_feed(i, me.store > 5000 ? 1500 : 700);
        }
    }
    /* Her bite kills a sister in two ticks, so she waits until somebody has started it. */
    if (me.hp < last_hp) hurt = me.tick;
    last_hp = me.hp;
    i = find_stranger(0);
    if (i >= 0 && hurt && me.tick < hurt + 30 && me.store > 20 && ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
}

/* ---- everybody else ---- */

static int food_known, food_x, food_y, food_spot;

/* Walk to the nearest cell none of us has been to, those near the nest first: that is where the food is. */
static void explore(void) {
    static int target = -1, x, y;
    if (target >= 0 && !(map.been[target >> 5] >> (target & 31) & 1) && cheb(x - me.x, y - me.y) > 1200) {
        go(x, y);
        return;
    }
    if (target >= 0) map.been[target >> 5] |= 1u << (target & 31);
    int best = 1 << 30, c, cx, cy = CELL / 2 - 5 * CELL, k;
    for (c = 0, k = 0; k < 10; k++, cy += CELL) {
        for (cx = CELL / 2 - 5 * CELL; cx < 5 * CELL; cx += CELL, c++) {
            int d;
            if (map.been[c >> 5] >> (c & 31) & 1) continue;
            d = cheb(cx - me.x, cy - me.y) + cheb(cx - px, cy - py);
            if (c % 3 == ORDERS->serial % 3) d -= 2500; /* sisters part ways */
            if (d < best) {
                best = d;
                target = c;
                x = cx;
                y = cy;
            }
        }
    }
    if (best == 1 << 30) {
        map.been[0] = map.been[1] = map.been[2] = map.been[3] = 0;
        target = -1;
        go(ants_rand_range(-22000, 22000), ants_rand_range(-22000, 22000));
        return;
    }
    go(x, y);
}

/* The nearest patch we know of, but not on the other Queen's doorstep. */
static int pick_spot(int best, int home) {
    unsigned k;
    food_spot = -1;
    for (k = 0; k < map.count; k++) {
        int d;
        if (!map.live[k]) continue;
        if (!done && eq_seen && cheb(map.at[k].x - eq_x, map.at[k].y - eq_y) < 3500) continue;
        d = cheb(map.at[k].x - me.x, map.at[k].y - me.y);
        if (home) d += cheb(map.at[k].x - px, map.at[k].y - py) >> 1;
        if (d < best) {
            best = d;
            food_spot = k;
        }
    }
    if (food_spot < 0) return 0;
    food_known = 1;
    food_x = map.at[food_spot].x;
    food_y = map.at[food_spot].y;
    go(food_x, food_y);
    return 1;
}

/* At or on the way to the Queen: hand over the load, or beg. */
static void home_turn(int begging) {
    int i;
    for (i = 0; i < n_seen; i++) {
        if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level != ANTS_LEVEL_QUEEN || !friendly[i]) continue;
        if (!ants_near(seen[i].dx, seen[i].dy)) break;
        if (begging) {
            if ((me.tick ^ ORDERS->serial) & 1) say = SAY_BEG; /* the answer takes two ticks */
        } else if (me.crop > 150) {
            ants_feed(i, me.crop - 150);
        }
        break;
    }
    go(px + ox, py + oy);
}

static void bite_near(int i) {
    if (i >= 0 && ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
}

static void forager_turn(void) {
    static int hauling, begging, waited;
    static uint32_t revived = 400;
    int i, prey = find_stranger(0), low = 150 + (cheb(px - me.x, py - me.y) >> 6);

    bite_near(prey);
    if (me.crop + 120 >= me.crop_max) hauling = 1;
    if (me.crop <= 150) hauling = 0;
    begging = 0;
    /* Nobody answers at an empty nest: better to starve looking than waiting. */
    if (!begging) {
        waited = 0;
    } else if (cheb(px - me.x, py - me.y) < 300 && ++waited > 16) {
        begging = 0;
    }
    if (hauling) {
        home_turn(0);
        return;
    }
    if (prey >= 0 && seen[prey].amount <= 44) {
        ants_move(seen[prey].dx, seen[prey].dy);
        return;
    }
    for (i = 0; i < n_seen; i++) {
        if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 80) continue;
        food_known = 1;
        food_spot = -1;
        food_x = me.x + seen[i].dx;
        food_y = me.y + seen[i].dy;
        if (ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
        } else {
            ants_move(seen[i].dx, seen[i].dy);
        }
        return;
    }
    if (begging && !(food_known && (cheb(food_x - me.x, food_y - me.y) >> 6) + 60 < (int)me.crop)) {
        if (!pick_spot(((int)me.crop - 60) << 6, 0)) home_turn(1);
        return;
    }
    if (food_known) {
        if (food_spot < 0) {
            unsigned k;
            for (k = 0; k < map.count; k++)
                if (cheb(map.at[k].x - food_x, map.at[k].y - food_y) < 40) food_spot = k;
        }
        if (cheb(food_x - me.x, food_y - me.y) > 600) {
            go(food_x, food_y);
            return;
        }
        food_known = 0;
        if (food_spot >= 0) map.live[food_spot] = 0;
        food_spot = -1;
        if (me.crop > 1500) {
            hauling = 1;
            return;
        }
    }
    if (done && eq_seen && me.crop > 700) {
        /* What is left of the other colony keeps coming home. Wait for it there. */
        go(eq_x + ox * 2, eq_y + oy * 2);
        return;
    }
    if (pick_spot(1 << 30, 1)) return;
    if (me.tick > revived + 600) {
        /* The lean ones have grown back a little. */
        unsigned k;
        revived = me.tick;
        for (k = 0; k < map.count; k++) map.live[k] = 1;
    }
    explore();
}

static int isqrt(uint32_t v) {
    uint32_t x = 0, b = 1u << 30;
    while (b) {
        if (v >= x + b) {
            v -= x + b;
            x = (x >> 1) + b;
        } else {
            x >>= 1;
        }
        b >>= 2;
    }
    return x;
}

/* Where the other nest can be: every nest is within 4.5 of the centre on each axis, and 7.0 from ours. A
 * list of points 0.75 apart covers that region; its centroid is where the first tanks wait. */
static spot region[100];
static int n_region, mid_x, mid_y;
static void find_region(void) {
    int least = 7168 * 7168, x, y, sx = 0, sy = 0; /* in units of 4 */
    do {
        n_region = sx = sy = 0;
        for (y = -18432; y <= 18432; y += 3072) {
            int dy = (y - hy) >> 2, dy2 = dy * dy;
            for (x = -18432; x <= 18432; x += 3072) {
                int dx = (x - hx) >> 2;
                if (dx * dx + dy2 < least || n_region == 100) continue;
                region[n_region].x = x;
                region[n_region++].y = y;
                sx += x;
                sy += y;
            }
        }
        least -= least >> 3;
        ants_kick();
    } while (n_region < 4);
    mid_x = sx / n_region;
    mid_y = sy / n_region;
}

/* Walk that region until she is found. */
static void scout_turn(void) {
    static int known, told, snack;
    int i, best = 1 << 30, x = 0, y = 0;
    if (!known) {
        known = 1;
        find_region();
        return;
    }
    if (eq_seen) {
        news_now = 1;
        if (cheb(px - me.x, py - me.y) < 1500) role = FORAGER;
        go(px, py);
        return;
    }
    if (me.crop < 800) snack = 1;
    if (me.crop >= me.crop_max - 120) snack = 0;
    if (snack) {
        for (i = 0; i < n_seen; i++) {
            if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 80) continue;
            if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
            ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }
    for (i = 0; i < n_region;) {
        int d = cheb(region[i].x - me.x, region[i].y - me.y);
        if (d < 2500) {
            region[i] = region[--n_region];
            continue;
        }
        if (d < best) {
            best = d;
            x = region[i].x;
            y = region[i].y;
        }
        i++;
    }
    if (!n_region) {
        role = FORAGER;
        return;
    }
    go(x, y);
}

/* The patches of a nest lie between 0.75 and 3.0 from it. Two ants walk half a ring each at 1.9 and see
 * them all; then everybody knows where to go. */
static void survey_turn(void) {
    static int ux, uy, step, known;
    int i, x, y;
    if (!known) {
        int d = isqrt(hx * hx + hy * hy);
        known = 1;
        ux = d > 300 ? hx * 4096 / d : 4096;
        uy = d > 300 ? hy * 4096 / d : 0;
    }
    if (me.crop < 700) {
        for (i = 0; i < n_seen; i++) {
            if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 80) continue;
            if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
            ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }
    x = hx + ((ux * 77) >> 5) * 100 / 128;
    y = hy + ((uy * 77) >> 5) * 100 / 128;
    if (x > 31000) x = 31000;
    if (x < -31000) x = -31000;
    if (y > 31000) y = 31000;
    if (y < -31000) y = -31000;
    if (cheb(x - me.x, y - me.y) < 700) {
        /* 30 degrees on: cos 3547, sin 2048. */
        int s = ORDERS->index & 1 ? 2048 : -2048, vx = (ux * 3547 - uy * s) >> 12;
        uy = (uy * 3547 + ux * s) >> 12;
        ux = vx;
        if (++step > 6) role = FORAGER;
    }
    go(x, y);
}

static void raider_turn(void) {
    static const int8_t dir[8][2] = {{64, 0}, {45, 45}, {0, 64}, {-45, 45}, {-64, 0}, {-45, -45}, {0, -64}, {45, -45}};
    static int provisioned, step, sx, sy, searching;
    int i, full = me.crop > 2300;

    /* Phase 1: wait at the nest, beg to a full crop, eat anything nearby. The whole point of a tank is
     * to reach the enemy Queen still carrying enough food to sit on her for 80 bites. */
    if (!provisioned) {
        bite_near(find_stranger(0));
        for (i = 0; i < n_seen; i++) {
            if (seen[i].kind == ANTS_SEEN_FOOD && seen[i].amount >= 80 && me.crop < 2600) {
                if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
                ants_move(seen[i].dx, seen[i].dy);
                return;
            }
        }
        if (full && eq_seen) {
            provisioned = 1;
        } else if (!eq_seen) {
            forager_turn(); /* no target yet: earn your keep */
            return;
        } else {
            home_turn(me.crop < 2300);
            return;
        }
    }

    /* Phase 2: the other Queen. Bite her, and stay on her if she walks. */
    i = find_stranger(1);
    if (i >= 0) {
        if (!eq_seen) ants_printf("enemy queen at %d %d t%d", me.x + seen[i].dx, me.y + seen[i].dy, me.tick);
        eq_x = me.x + seen[i].dx;
        eq_y = me.y + seen[i].dy;
        eq_seen = me.tick;
        searching = 0;
        if (ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
        ants_move(seen[i].dx + ox, seen[i].dy + oy);
        return;
    }
    if (done) {
        food_known = 1;
        food_x = eq_x;
        food_y = eq_y;
        provisioned = 0;
        forager_turn();
        return;
    }
    bite_near(find_stranger(0));
    /* Top up from food on the way if the trek has drained us, but do not dawdle. */
    if (me.crop < 1200) {
        for (i = 0; i < n_seen; i++) {
            if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 80) continue;
            if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
            ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }
    if (!searching || (int)me.tick < eq_seen + 30) {
        sx = eq_x + ox;
        sy = eq_y + oy;
        searching = cheb(sx - me.x, sy - me.y) < 400;
    }
    if (searching && cheb(sx - me.x, sy - me.y) < 500) {
        /* She walked out of our sight. Widening spiral around where she was. */
        int rr = 900 + step * 350, a = (step + ORDERS->index * 3) & 7;
        if (++step > 36) {
            searching = step = 0;
            eq_seen = 0;
            provisioned = 0; /* go home, refill, try again */
            return;
        }
        sx = eq_x + ((dir[a][0] * rr) >> 6);
        sy = eq_y + ((dir[a][1] * rr) >> 6);
        if (sx > 31000) sx = 31000;
        if (sx < -31000) sx = -31000;
        if (sy > 31000) sy = 31000;
        if (sy < -31000) sy = -31000;
    }
    go(sx, sy);
}

int main(void) {
    ants_set_type(ORDERS->type_id);
    ants_srand(ORDERS->serial + ORDERS->type_id);
    role = ORDERS->role;
    map = ORDERS->map;
    done = ORDERS->done;
    ox = ((int)(ORDERS->serial * 7 % 15) - 7) * 16 + 7;
    oy = ((int)(ORDERS->serial * 4 % 13) - 6) * 16 + 5;
    food_spot = -1;
    eq_x = ORDERS->eq_x;
    eq_y = ORDERS->eq_y;
    eq_seen = ORDERS->eq_seen;
    march = ORDERS->march;
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        if (me.level == ANTS_LEVEL_QUEEN && !hx && !hy) {
            hx = me.x;
            hy = me.y;
        } else if (me.level != ANTS_LEVEL_QUEEN) {
            hx = ORDERS->home_x;
            hy = ORDERS->home_y;
        }
        news_now = 0;
        say = done ? SAY_DONE : SAY_FRIEND;
        px = hx;
        py = hy;
        look();
        if (me.level == ANTS_LEVEL_QUEEN) {
            queen_turn();
        } else if (role == RAIDER) {
            raider_turn();
        } else if (role == SCOUT) {
            scout_turn();
        } else if (role == SURVEY) {
            survey_turn();
        } else {
            forager_turn();
        }
        speak();
        ants_yield();
    }
}
