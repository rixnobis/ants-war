/* Reference for tests/test_prng.lua: build with gcc and run to print the expected values. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint32_t s[4];
static uint32_t rotl(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }
static uint32_t next(void) {
    uint32_t r = rotl(s[1] * 5, 7) * 9, t = s[1] << 9;
    s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3]; s[2] ^= t; s[3] = rotl(s[3], 11);
    return r;
}
static uint32_t below(uint32_t n) {
    uint32_t th = (uint32_t)(-n) % n; /* 2^32 mod n */
    for (;;) { uint32_t r = next(); if (r >= th) return r % n; }
}
static uint32_t sm(uint32_t *x) {
    uint32_t z = (*x += 0x9e3779b9u);
    z = (z ^ (z >> 16)) * 0x85ebca6bu; z = (z ^ (z >> 13)) * 0xc2b2ae35u; return z ^ (z >> 16);
}
int main(void) {
    const char *seed = "ants";
    uint32_t h = 2166136261u;
    for (const char *p = seed; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    printf("fnv %u\n", h);
    uint32_t x = h;
    for (int i = 0; i < 4; i++) s[i] = sm(&x);
    printf("state %u %u %u %u\n", s[0], s[1], s[2], s[3]);
    for (int i = 0; i < 8; i++) printf("u32 %u\n", next());
    uint32_t bounds[] = {1, 2, 3, 10, 1000, 3000000000u};
    for (int i = 0; i < 6; i++) printf("below %u %u\n", bounds[i], below(bounds[i]));
    return 0;
}
