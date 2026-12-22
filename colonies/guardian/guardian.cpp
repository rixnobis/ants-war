// Guardian: a defensive colony written in C++ with psyqo's fixed-point maths. Foragers gather food the
// way the others do, but a share of each brood are guards that stay in a ring around the Queen and bite
// any ant that is not one of ours. The steering uses psyqo::Vec2 and psyqo::SoftMath::squareRoot, which
// run on the same R3000A the ant is, to turn a direction into a step no longer than the ant's speed.
//
// psyqo is nugget's PS1 SDK (https://github.com/pcsx-redux/nugget). Only its header-only maths is used;
// an ant has no GPU or kernel, so none of psyqo's hardware framework is linked. Build: NUGGET=<path> make.
#include "ants.h"

#include "psyqo/fixed-point.hh"
#include "psyqo/soft-math.hh"
#include "psyqo/vector.hh"

using psyqo::FixedPoint;
using psyqo::Vec2;

static ants_self me;
static ants_seen seen[32];
static uint8_t stamp[1024] __attribute__((aligned(4)));
static uint32_t rng_state;

static uint32_t rng() {
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state >> 8;
}

static bool in_contact(int dx, int dy) {
    return (uint32_t)(dx * dx) + (uint32_t)(dy * dy) <= (uint32_t)(ANTS_CONTACT * ANTS_CONTACT);
}

// Step toward (dx, dy) in 1.3.12 units, scaled to the ant's top speed with psyqo fixed-point maths.
static void walk(int dx, int dy) {
    int lim = 16 + 8 * me.speed;
    // dx, dy are raw 1.3.12 units; treat them as integers and let psyqo give the length and the scale.
    Vec2 v{FixedPoint<12>(dx, 0), FixedPoint<12>(dy, 0)};
    auto len = psyqo::SoftMath::squareRoot(v.x * v.x + v.y * v.y);
    if (len.integer() > lim) {
        FixedPoint<12> scale = FixedPoint<12>(lim, 0) / len;   // lim / length
        dx = (v.x * scale).integer();
        dy = (v.y * scale).integer();
    }
    ants_move(dx, dy);
}

static void wander() {
    static int hx, hy, ttl;
    if (ttl <= 0) {
        uint32_t r = rng();
        int lim = 16 + 8 * me.speed;
        hx = ((int)(r % 3) - 1) * lim;
        hy = ((int)((r >> 4) % 3) - 1) * lim;
        if (!hx && !hy) hx = lim;
        ttl = 6 + (int)((r >> 8) & 7);
    }
    ttl--;
    ants_move(hx, hy);
}

// Our shout is a friend token derived from the colony type-ID, so a guard can tell kin from a stranger.
static uint32_t token() { return (*(uint32_t *)ANTS_SCRATCHPAD * 2654435761u) ^ 0x5bd1e995u; }

static void queen_turn() {
    static uint32_t laid;
    ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);
    uint32_t t = token();
    ants_shout(&t, 4);
    // Every third egg is a guard: tougher and stronger, the low bit of the stamp counter flags it.
    static uint32_t n;
    bool guard = (n % 3) == 0;
    ants_genome g = guard ? ants_genome{1, 2, 5, 5, 2, 0, 0, 0} : ants_genome{2, 3, 2, 1, 3, 0, 0, 0};
    if (me.store > 800 && me.tick - laid >= 6) {
        *(uint32_t *)stamp = *(uint32_t *)ANTS_SCRATCHPAD;
        *(int16_t *)(stamp + 4) = me.x;
        *(int16_t *)(stamp + 6) = me.y;
        *(uint8_t *)(stamp + 8) = guard ? 1 : 0;
        if (ants_lay(&g, stamp) == 0) { laid = me.tick; n++; }
    }
}

static bool heard_friend(int dx, int dy, uint32_t t, ants_heard *heard, int nh) {
    for (int i = 0; i < nh; i++) {
        if (heard[i].length < 4 || *(uint32_t *)heard[i].data != t) continue;
        int rx = heard[i].dx - dx, ry = heard[i].dy - dy;
        if (rx > -ANTS_CONTACT && rx < ANTS_CONTACT && ry > -ANTS_CONTACT && ry < ANTS_CONTACT) return true;
    }
    return false;
}

static void worker_turn(bool guard) {
    static ants_heard heard[16];
    int hx = *(int16_t *)(ANTS_SCRATCHPAD + 4) - me.x;
    int hy = *(int16_t *)(ANTS_SCRATCHPAD + 6) - me.y;
    uint32_t t = token();
    ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);
    ants_shout(&t, 4);
    int n = ants_sense(seen, 32);
    int nh = ants_listen(heard, 16);

    if (guard) {
        // Hold a ring about 1.0 from the nest; bite any stranger in contact.
        for (int i = 0; i < n; i++)
            if (seen[i].kind == ANTS_SEEN_ANT && in_contact(seen[i].dx, seen[i].dy) &&
                !heard_friend(seen[i].dx, seen[i].dy, t, heard, nh)) {
                ants_bite(i);
                break;
            }
        int ring = ANTS_ONE;                       // stand ~1.0 out from the Queen
        int dist2 = hx * hx + hy * hy;
        if (dist2 > (ring + ring / 2) * (ring + ring / 2)) walk(hx, hy);          // too far out, come in
        else if (dist2 < (ring / 2) * (ring / 2)) walk(-hx, -hy);                 // too close, move out
        else walk(-hy, hx);                                                       // patrol the ring
        return;
    }

    int food = -1, queen = -1;
    for (int i = 0; i < n; i++) {
        if (seen[i].kind == ANTS_SEEN_FOOD && food < 0) food = i;
        if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN && in_contact(seen[i].dx, seen[i].dy)) queen = i;
    }
    bool full = me.crop * 4 >= me.crop_max * 3;
    if (full) {
        if (queen >= 0) ants_feed(queen, me.crop > 10 ? me.crop - 10 : me.crop);
        else walk(hx, hy);
        return;
    }
    if (food >= 0) {
        if (me.crop < me.crop_max && in_contact(seen[food].dx, seen[food].dy)) ants_eat(food);
        else walk(seen[food].dx, seen[food].dy);
        return;
    }
    wander();
}

int main() {
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        if (rng_state == 0) rng_state = (uint32_t)(me.x * 31 + me.y * 17) ^ 0x9e3779b9u;
        rng_state += me.tick;
        if (me.level == ANTS_LEVEL_QUEEN) queen_turn();
        else worker_turn(*(uint8_t *)(ANTS_SCRATCHPAD + 8) != 0);
        ants_yield();
    }
}
