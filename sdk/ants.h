/* Ants War SDK: wrappers for the engine's exec slots.
 * An exec call is a byte store of the slot number to 0x1f802081, with
 * arguments in a0-a3. The engine writes the result into v0 before the next
 * instruction runs. */
#ifndef ANTS_H
#define ANTS_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#define _Static_assert static_assert
#endif

typedef int32_t fx_t; /* 1.3.12 fixed point */
#define ANTS_ONE 4096
#define ANTS_CONTACT 256
#define ANTS_SCRATCHPAD ((uint8_t *)0x1f800000)

static inline fx_t fx_from_int(int v) { return (fx_t)v * ANTS_ONE; }
static inline fx_t fx_mul(fx_t a, fx_t b) { return (fx_t)(((int64_t)a * b) >> 12); }

enum {
    ANTS_SLOT_YIELD = 1,
    ANTS_SLOT_SET_TYPE = 2,
    ANTS_SLOT_SELF = 3,
    ANTS_SLOT_SENSE = 4,
    ANTS_SLOT_MOVE = 5,
    ANTS_SLOT_SHOUT = 6,
    ANTS_SLOT_LISTEN = 7,
    ANTS_SLOT_MARK = 8,
    ANTS_SLOT_SMELL = 9,
    ANTS_SLOT_EAT = 10,
    ANTS_SLOT_FEED = 11,
    ANTS_SLOT_BITE = 12,
    ANTS_SLOT_LAY = 13,
    ANTS_SLOT_KICK = 14,
    ANTS_SLOT_LOG = 15,
};

enum { ANTS_SEEN_ANT = 1, ANTS_SEEN_EGG = 2, ANTS_SEEN_FOOD = 3 };
#define ANTS_FLAG_CARRYING 1
#define ANTS_LEVEL_QUEEN 4

typedef struct {
    uint32_t tick;
    uint32_t type_id;
    int16_t x, y;
    uint16_t hp, hp_max;
    uint32_t crop, crop_max;
    uint8_t level, brain, speed, strength, stamina, sense;
    uint16_t age;
    uint32_t store;
} ants_self;

typedef struct {
    uint8_t kind, level;
    uint16_t flags;
    int16_t dx, dy;
    uint32_t amount;
    uint32_t zero;
} ants_seen;

typedef struct {
    int16_t dx, dy;
    uint8_t length, zero8;
    uint16_t zero16;
    uint8_t data[32];
} ants_heard;

typedef struct {
    int16_t dx, dy;
    uint32_t value;
    uint16_t strength, zero;
} ants_scent;

typedef struct {
    uint8_t brain, speed, strength, stamina, sense, z0, z1, z2;
} ants_genome;

_Static_assert(sizeof(ants_self) == 36, "ants_self");
_Static_assert(sizeof(ants_seen) == 16, "ants_seen");
_Static_assert(sizeof(ants_heard) == 40, "ants_heard");
_Static_assert(sizeof(ants_scent) == 12, "ants_scent");
_Static_assert(sizeof(ants_genome) == 8, "ants_genome");

/* The slot number goes through v0, which the engine overwrites with the
 * result. The address register is a scratch output. */
#define ANTS_CALL1(slot, A0)                                                               \
    ({                                                                                     \
        register uint32_t v0_ asm("v0");                                                   \
        register uint32_t a0_ asm("a0") = (uint32_t)(A0);                                  \
        uint32_t t_;                                                                       \
        __asm__ __volatile__(".set push\n\t.set noreorder\n\tli %0, %3\n\tlui %1, 0x1f80\n\tsb %0, 0x2081(%1)\n\tnop\n\t.set pop"            \
                             : "=&r"(v0_), "=&r"(t_)                                       \
                             : "r"(a0_), "i"(slot)                                         \
                             : "memory");                                                  \
        v0_;                                                                               \
    })

#define ANTS_CALL2(slot, A0, A1)                                                           \
    ({                                                                                     \
        register uint32_t v0_ asm("v0");                                                   \
        register uint32_t a0_ asm("a0") = (uint32_t)(A0);                                  \
        register uint32_t a1_ asm("a1") = (uint32_t)(A1);                                  \
        uint32_t t_;                                                                       \
        __asm__ __volatile__(".set push\n\t.set noreorder\n\tli %0, %4\n\tlui %1, 0x1f80\n\tsb %0, 0x2081(%1)\n\tnop\n\t.set pop"            \
                             : "=&r"(v0_), "=&r"(t_)                                       \
                             : "r"(a0_), "r"(a1_), "i"(slot)                               \
                             : "memory");                                                  \
        v0_;                                                                               \
    })

static inline void ants_yield(void) {
    register uint32_t v0_ asm("v0");
    uint32_t t_;
    __asm__ __volatile__(".set push\n\t.set noreorder\n\tli %0, 1\n\tlui %1, 0x1f80\n\tsb %0, 0x2081(%1)\n\tnop\n\t.set pop"
                         : "=&r"(v0_), "=&r"(t_)
                         :
                         : "memory");
}

static inline void ants_kick(void) {
    register uint32_t v0_ asm("v0");
    uint32_t t_;
    __asm__ __volatile__(".set push\n\t.set noreorder\n\tli %0, 14\n\tlui %1, 0x1f80\n\tsb %0, 0x2081(%1)\n\tnop\n\t.set pop"
                         : "=&r"(v0_), "=&r"(t_)
                         :
                         : "memory");
}

static inline void ants_set_type(uint32_t type_id) { (void)ANTS_CALL1(ANTS_SLOT_SET_TYPE, type_id); }
static inline void ants_self_get(ants_self *out) { (void)ANTS_CALL1(ANTS_SLOT_SELF, out); }
static inline int ants_sense(ants_seen *out, int max) { return (int)ANTS_CALL2(ANTS_SLOT_SENSE, out, max); }
static inline void ants_move(int dx, int dy) { (void)ANTS_CALL2(ANTS_SLOT_MOVE, dx, dy); }
static inline void ants_shout(const void *data, int len) { (void)ANTS_CALL2(ANTS_SLOT_SHOUT, data, len); }
static inline int ants_listen(ants_heard *out, int max) { return (int)ANTS_CALL2(ANTS_SLOT_LISTEN, out, max); }
static inline void ants_mark(uint32_t value) { (void)ANTS_CALL1(ANTS_SLOT_MARK, value); }
static inline int ants_smell(ants_scent *out, int max) { return (int)ANTS_CALL2(ANTS_SLOT_SMELL, out, max); }
static inline void ants_eat(int handle) { (void)ANTS_CALL1(ANTS_SLOT_EAT, handle); }
static inline void ants_feed(int handle, uint32_t calories) { (void)ANTS_CALL2(ANTS_SLOT_FEED, handle, calories); }
static inline void ants_bite(int handle) { (void)ANTS_CALL1(ANTS_SLOT_BITE, handle); }
static inline int ants_lay(const ants_genome *g, const void *stamp) { return (int)ANTS_CALL2(ANTS_SLOT_LAY, g, stamp); }

/* Small helpers, plain C with no engine call behind them. */

/* Is something at (dx, dy) close enough to eat, feed or bite? */
static inline int ants_near(int dx, int dy) {
    if (dx < -ANTS_CONTACT || dx > ANTS_CONTACT || dy < -ANTS_CONTACT || dy > ANTS_CONTACT) return 0;
    return dx * dx + dy * dy <= ANTS_CONTACT * ANTS_CONTACT;
}

/* A random number generator of the ant's own. Every ant boots from the same executable, so seed it with
 * something that differs between ants, such as a serial number the Queen puts in the stamp. */
void ants_srand(uint32_t seed);
uint32_t ants_rand(void);
int ants_rand_range(int lo, int hi); /* both ends included */

/* Debugging. A line of up to 128 characters for your colony's log file (run-match.sh --log-dir). It
 * changes nothing in the match and nobody else in the match can see it. Costs 50 cycles. */
static inline void ants_log(const char *text, int len) { (void)ANTS_CALL2(ANTS_SLOT_LOG, text, len); }
void ants_printf(const char *fmt, ...); /* %d %u %x %c %s only */

/* Called on a CPU exception (unaligned access, division by zero, ...). The SDK's version logs it and
 * idles until the watchdog reloads the ant; define your own to replace it. */
void ants_on_exception(uint32_t cause, uint32_t epc, uint32_t badvaddr);

#ifdef __cplusplus
}
#endif
#endif
