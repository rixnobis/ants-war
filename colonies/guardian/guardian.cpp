// Guardian: workers, and guards that circle the nest and bite strangers. In C++, with psyqo's maths.
//
// psyqo is the PlayStation SDK in https://github.com/pcsx-redux/nugget. The map's 1.3.12 coordinates are
// exactly psyqo's default FixedPoint<12>, so Vec2 and SoftMath work on them as they are. Only the maths
// is of use here: an ant has no GPU, no BIOS and no interrupts for the rest of psyqo to talk to.
//
// Everyone near the nest shouts a password every four ticks. An ant that is not standing where one of those
// shouts came from is a stranger. The Queen raises an alarm when she is bitten. Build: make NUGGET=<nugget checkout>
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

// The password comes in three meanings: here I am, I am hungry, and the Queen is under attack.
enum Word : uint32_t { Here, Hungry, Alarm };
void shout(Word w) {
    const uint32_t word = password() + w;
    ants_shout(&word, sizeof word);
}
int wordAt(int k) {
    if (heard[k].length != 4) return -1;
    const uint32_t w = *reinterpret_cast<uint32_t*>(heard[k].data) - password();
    return w <= Alarm ? int(w) : -1;
}

// Everyone who is near the nest shouts on every fourth tick. The tick after, whoever did not is a stranger.
bool isRoundTick() { return me.tick % 4 == 0; }
bool canTell() { return me.tick % 4 == 1; }
bool friendly(const ants_seen& s, int m) {
    for (int k = 0; k < m; k++) {
        if (wordAt(k) >= 0 && heard[k].dx == s.dx && heard[k].dy == s.dy) return true;
    }
    return false;
}

// The stranger being fought. sense gives no names, so between two password rounds it is whoever stands
// closest to where it was a tick ago.
struct {
    uint32_t until;
    int x, y;
    // Returns its handle in this tick's list, or -1.
    int find(int n, int m) {
        if (canTell() && m < 16) {
            until = 0;
            for (int i = 0; i < n; i++) {
                if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level == ANTS_LEVEL_QUEEN || friendly(seen[i], m)) continue;
                until = me.tick + 4;
                return follow(i);
            }
        }
        if (me.tick >= until) return -1;
        int best = -1, bestDistance = ANTS_ONE / 8;
        for (int i = 0; i < n; i++) {
            if (seen[i].kind != ANTS_SEEN_ANT || seen[i].level == ANTS_LEVEL_QUEEN) continue;
            const int dx = me.x + seen[i].dx - x, dy = me.y + seen[i].dy - y;
            const int distance = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (distance >= bestDistance) continue;
            best = i;
            bestDistance = distance;
        }
        return best < 0 ? -1 : follow(best);
    }
    int follow(int i) {
        x = me.x + seen[i].dx;
        y = me.y + seen[i].dy;
        return i;
    }
} stranger;

void queenTurn() {
    alignas(4) static uint8_t stamp[1024];
    static uint32_t laid;
    static uint16_t serial, lastHp;
    static const ants_genome worker = {2, 5, 3, 1, 2, 0, 0, 0};
    static const ants_genome guard = {8, 6, 7, 7, 3, 0, 0, 0};
    const bool isGuard = serial >= 4 && serial % 4 == 0;

    const ants_genome& g = isGuard ? guard : worker;
    // A hatchling cannot shout on the tick it hatches, so an egg must not hatch on a round tick.
    const uint32_t hatch = me.tick + 50 + (300 + 20 * (g.brain + g.speed + g.strength + g.stamina + g.sense)) / 10;
    if (me.store > (isGuard ? 2200u : 1500u) && me.tick >= laid + 12 && hatch % 4 != 0) {
        auto& o = *reinterpret_cast<Orders*>(stamp);
        o = {orders.typeId, me.x, me.y, ++serial, isGuard ? Guard : Worker};
        ants_lay(&g, stamp);
        laid = me.tick;
    }
    const bool attacked = me.hp < lastHp && me.crop > 0;
    lastHp = me.hp;
    if (attacked || isRoundTick()) shout(attacked ? Alarm : Here);

    // She has jaws too: bite the stranger that stands on her, and feed a guard that begs.
    const int n = ants_sense(seen, 32), m = ants_listen(heard, 16);
    const int enemy = stranger.find(n, m);
    if (enemy >= 0 && ants_near(seen[enemy].dx, seen[enemy].dy)) ants_bite(enemy);
    for (int k = 0; k < m && me.store > 900; k++) {
        if (wordAt(k) != Hungry) continue;
        for (int i = 0; i < n && ants_near(seen[i].dx, seen[i].dy); i++) {
            if (seen[i].kind != ANTS_SEEN_ANT || seen[i].dx != heard[k].dx || seen[i].dy != heard[k].dy) continue;
            ants_feed(i, 400);
            return;
        }
    }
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
    static uint32_t alarmUntil;
    const int m = ants_listen(heard, 16);
    for (int k = 0; k < m; k++) {
        if (wordAt(k) == Alarm) alarmUntil = me.tick + 12;
    }
    const bool alarm = me.tick < alarmUntil;

    if (isRoundTick()) shout(Here);

    const int enemy = stranger.find(n, m);
    if (enemy >= 0) {
        if (ants_near(seen[enemy].dx, seen[enemy].dy)) ants_bite(enemy);
        ants_move(seen[enemy].dx, seen[enemy].dy);
        return;
    }

    // On an alarm, or hungry: go to the Queen. She feeds whoever begs while standing next to her.
    if (alarm || me.crop < 250) {
        if (!alarm && !isRoundTick() && near(home())) shout(Hungry);
        go(home());
        return;
    }
    patrol();
}

void workerTurn(int n) {
    static bool hauling, foodKnown, targetKnown;
    static int foodX, foodY, targetX, targetY;

    // The password, but only where the guards are: a shout costs a calorie. A square root costs a good part
    // of a worker's turn, so this distance is the larger of the two axes instead.
    if (isRoundTick() && closerThan(1.5_fp)) shout(Here);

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
