/* Freestanding helpers: what the compiler may call, and the debug log. */
#include <stdarg.h>

#include "ants.h"

void *memset(void *d, int c, size_t n) {
    uint8_t *p = d;
    while (n--) *p++ = (uint8_t)c;
    return d;
}

void *memcpy(void *d, const void *s, size_t n) {
    uint8_t *p = d;
    const uint8_t *q = s;
    while (n--) *p++ = *q++;
    return d;
}

void *memmove(void *d, const void *s, size_t n) {
    uint8_t *p = d;
    const uint8_t *q = s;
    if (p < q) {
        while (n--) *p++ = *q++;
    } else {
        p += n;
        q += n;
        while (n--) *--p = *--q;
    }
    return d;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *p = a, *q = b;
    for (; n; n--, p++, q++)
        if (*p != *q) return *p - *q;
    return 0;
}

static uint32_t rand_state = 0x9e3779b9u;

void ants_srand(uint32_t seed) {
    rand_state = seed * 2654435761u + 0x9e3779b9u;
    if (!rand_state) rand_state = 1;
}

uint32_t ants_rand(void) {
    rand_state ^= rand_state << 13;
    rand_state ^= rand_state >> 17;
    rand_state ^= rand_state << 5;
    return rand_state;
}

int ants_rand_range(int lo, int hi) { return lo + (int)((ants_rand() >> 8) % (uint32_t)(hi - lo + 1)); }

/* %d %u %x %c %s and %%, into one log line of at most 128 characters. */
void ants_printf(const char *fmt, ...) {
    char line[128];
    char num[12];
    int n = 0;
    va_list ap;
    va_start(ap, fmt);
    while (*fmt && n < (int)sizeof line) {
        const char *s = num;
        uint32_t v;
        int k = 0, base = 10, neg = 0;
        if (*fmt != '%') {
            line[n++] = *fmt++;
            continue;
        }
        fmt++;
        switch (*fmt) {
            case 0:
                continue;
            case 's':
                for (s = va_arg(ap, const char *); *s && n < (int)sizeof line;) line[n++] = *s++;
                fmt++;
                continue;
            case 'c':
                line[n++] = (char)va_arg(ap, int);
                fmt++;
                continue;
            case 'd':
                v = va_arg(ap, uint32_t);
                neg = (int32_t)v < 0;
                if (neg) v = -v;
                break;
            case 'x':
                base = 16;
                v = va_arg(ap, uint32_t);
                break;
            case 'u':
                v = va_arg(ap, uint32_t);
                break;
            default:
                line[n++] = *fmt++;
                continue;
        }
        fmt++;
        do {
            num[k++] = "0123456789abcdef"[v % base];
            v /= base;
        } while (v);
        if (neg) num[k++] = '-';
        while (k && n < (int)sizeof line) line[n++] = num[--k];
    }
    va_end(ap);
    if (n) ants_log(line, n);
}

/* The default exception hook: say what happened, then sit still until the watchdog reloads the ant.
 * Define your own ants_on_exception to do something else. It must not return to the faulting code. */
__attribute__((weak)) void ants_on_exception(uint32_t cause, uint32_t epc, uint32_t badvaddr) {
    static const char *const names[] = {"interrupt", "?",  "?",         "?",       "bad read address", "bad write address",
                                        "bus error", "bus error", "syscall", "break", "bad instruction", "no coprocessor",
                                        "overflow"};
    cause &= 31;
    ants_printf("exception: %s, epc=%x badvaddr=%x", cause < 13 ? names[cause] : "?", epc, badvaddr);
    for (;;) ants_yield();
}
