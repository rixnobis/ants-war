// Guardian: workers, and guards that circle the nest and bite strangers. In C++, with psyqo's maths.
//
// psyqo is the PlayStation SDK in https://github.com/pcsx-redux/nugget. The map's 1.3.12 coordinates are
// exactly psyqo's default FixedPoint<12>, so Vec2 and SoftMath work on them as they are. Only the maths
// is of use here: an ant has no GPU, no BIOS and no interrupts for the rest of psyqo to talk to.
//
// Everyone near the nest shouts a password every few ticks. A guard remembers where it last heard it; an
// ant that is not standing at one of those places is a stranger. Build: make NUGGET=<nugget checkout>
#include "ants.h"
#include "psyqo/fixed-point.hh"
#include "psyqo/soft-math.hh"
#include "psyqo/vector.hh"

namespace {

using Fixed = psyqo::FixedPoint<>;
using psyqo::Vec2;
using namespace psyqo::fixed_point_literals;

enum Role : uint8_t { Worker, Guard };

struct Orders {
    uint32_t typeId;
    int16_t homeX, homeY;
    uint16_t serial;
    Role role;
};
const Orders& orders = *reinterpret_cast<const Orders*>(ANTS_SCRATCHPAD);

ants_self me;
ants_seen seen[32];
ants_heard heard[16];

Vec2 vec(int x, int y) { return {Fixed(x, Fixed::RAW), Fixed(y, Fixed::RAW)}; }
void go(Vec2 v) { ants_move(v.x.raw(), v.y.raw()); }
Vec2 home() { return vec(orders.homeX - me.x, orders.homeY - me.y); }
Fixed length(Vec2 v) { return psyqo::SoftMath::squareRoot(v.x * v.x + v.y * v.y); }
bool near(Vec2 v) { return ants_near(v.x.raw(), v.y.raw()); }

bool closerThan(Fixed d) {
    Vec2 h = home();
    return h.x < d && h.x > -d && h.y < d && h.y > -d;
}

uint32_t password() { return (orders.typeId ^ 0x47554152u) * 2654435761u; }

void queenTurn() {
    alignas(4) static uint8_t stamp[1024];
    static uint32_t laid;
    static uint16_t serial;
    static const ants_genome worker = {2, 5, 3, 1, 2, 0, 0, 0};
    static const ants_genome guard = {8, 6, 7, 7, 3, 0, 0, 0};
    const bool isGuard = serial >= 4 && serial % 4 == 0;

    if (me.store > (isGuard ? 2200u : 1500u) && me.tick >= laid + 12) {
        auto& o = *reinterpret_cast<Orders*>(stamp);
        o = {orders.typeId, me.x, me.y, ++serial, isGuard ? Guard : Worker};
        ants_lay(isGuard ? &guard : &worker, stamp);
        laid = me.tick;
    }
    const uint32_t word = password();
    if (me.tick % 4 == 0) ants_shout(&word, sizeof word);
}

// Walk a circle of radius 0.25 around the nest: a step along the tangent, plus one in or out to correct.
void patrol() {
    Vec2 h = home();
    Fixed d = length(h);
    if (d < 0.05_fp) {
        go({0.05_fp, 0.0_fp});
        return;
    }
    Fixed off = d - 0.25_fp;
    Fixed inX = h.x / d, inY = h.y / d;
    go({inX * off - inY / 32, inY * off + inX / 32});
}

void guardTurn(int n) {
    static uint32_t lastStranger;
    const uint32_t word = password();
    // Shout on the same ticks as everyone else, listen on the next.
    if (me.tick % 4 == 0) ants_shout(&word, sizeof word);

    // Hungry: the nest store feeds nobody by itself, so go and eat from the nearest food.
    if (me.crop < 100) {
        for (int i = 0; i < n; i++) {
            if (seen[i].kind != ANTS_SEEN_FOOD) continue;
            if (ants_near(seen[i].dx, seen[i].dy)) ants_eat(i);
            ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }

    // Only the tick after a password round tells friends from strangers.
    if (me.tick % 4 == 1) {
        const int m = ants_listen(heard, 16);
        for (int i = 0; i < n; i++) {
            if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level == ANTS_LEVEL_QUEEN) continue;
            bool friendly = false;
            for (int k = 0; k < m; k++) {
                friendly |= heard[k].length == 4 && *reinterpret_cast<uint32_t*>(heard[k].data) == word &&
                            heard[k].dx == seen[i].dx && heard[k].dy == seen[i].dy;
            }
            if (friendly || m == 16) continue;
            if (ants_near(seen[i].dx, seen[i].dy)) ants_bite(i);
            ants_move(seen[i].dx, seen[i].dy);
            lastStranger = me.tick;
            return;
        }
    }
    // Keep chasing between the rounds: go for the nearest ant, but do not bite without a check.
    if (lastStranger && me.tick < lastStranger + 4) {
        for (int i = 0; i < n; i++) {
            if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level == ANTS_LEVEL_QUEEN) continue;
            ants_move(seen[i].dx, seen[i].dy);
            return;
        }
    }
    patrol();
}

void workerTurn(int n) {
    static bool hauling, foodKnown, targetKnown;
    static int foodX, foodY, targetX, targetY;

    // The password, but only where the guards are: a shout costs a calorie. A square root costs a good part
    // of a worker's turn, so this distance is the larger of the two axes instead.
    const uint32_t word = password();
    if (me.tick % 4 == 0 && closerThan(1.5_fp)) ants_shout(&word, sizeof word);

    if (me.crop + 50 >= me.crop_max) hauling = true;
    if (me.crop <= 150) hauling = false;
    if (hauling) {
        for (int i = 0; i < n; i++) {
            if (seen[i].kind == ANTS_SEEN_ANT && seen[i].level == ANTS_LEVEL_QUEEN && ants_near(seen[i].dx, seen[i].dy)) {
                if (me.crop > 150) ants_feed(i, me.crop - 150);
                return;
            }
        }
        go(home());
        return;
    }
    for (int i = 0; i < n; i++) {
        if (seen[i].kind != ANTS_SEEN_FOOD || seen[i].amount < 20) continue;
        foodKnown = true;
        foodX = me.x + seen[i].dx;
        foodY = me.y + seen[i].dy;
        if (ants_near(seen[i].dx, seen[i].dy)) {
            ants_eat(i);
        } else {
            ants_move(seen[i].dx, seen[i].dy);
        }
        return;
    }
    if (foodKnown && !near(vec(foodX - me.x, foodY - me.y))) {
        go(vec(foodX - me.x, foodY - me.y));
        return;
    }
    foodKnown = false;
    if (!targetKnown || near(vec(targetX - me.x, targetY - me.y))) {
        const int r = 3 * ANTS_ONE + orders.serial * (ANTS_ONE / 16);
        targetX = orders.homeX + ants_rand_range(-r, r);
        targetY = orders.homeY + ants_rand_range(-r, r);
        if (targetX < -32000 || targetX > 32000 || targetY < -32000 || targetY > 32000) targetX = targetY = 0;
        targetKnown = true;
    }
    go(vec(targetX - me.x, targetY - me.y));
}

}  // namespace

int main() {
    ants_srand(orders.serial);
    for (;;) {
        ants_kick();
        ants_self_get(&me);
        ants_set_type(orders.typeId);
        if (me.level == ANTS_LEVEL_QUEEN) {
            queenTurn();
        } else if (orders.role == Guard) {
            guardTurn(ants_sense(seen, 32));
        } else {
            workerTurn(ants_sense(seen, 32));
        }
        ants_yield();
    }
}
