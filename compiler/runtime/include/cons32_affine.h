#ifndef CONS32_AFFINE_H
#define CONS32_AFFINE_H

#include <stdint.h>

/* Affine arithmetic stores the low word first. Products use 16-bit partials. */
static inline void cons32_affine_negate(uint32_t value[2])
{
    value[0] = 0u - value[0];
    value[1] = ~value[1] + (value[0] == 0);
}

static inline void cons32_affine_product(int32_t a, int32_t b, uint32_t value[2])
{
    uint32_t x = a < 0 ? 0u - (uint32_t)a : (uint32_t)a;
    uint32_t y = b < 0 ? 0u - (uint32_t)b : (uint32_t)b;
    uint32_t low = (x & 0xFFFFu) * (y & 0xFFFFu);
    uint32_t mid = (x >> 16) * (y & 0xFFFFu) + (low >> 16);
    uint32_t carry = (x & 0xFFFFu) * (y >> 16) + (mid & 0xFFFFu);

    value[0] = (carry << 16) | (low & 0xFFFFu);
    value[1] = (x >> 16) * (y >> 16) + (mid >> 16) + (carry >> 16);
    if ((a < 0) != (b < 0)) {
        cons32_affine_negate(value);
    }
}

static inline void cons32_affine_subtract(uint32_t value[2], const uint32_t term[2])
{
    value[1] -= term[1] + (value[0] < term[0]);
    value[0] -= term[0];
}

static inline int cons32_affine_at_least(const uint32_t a[2], const uint32_t b[2])
{
    return a[1] > b[1] || (a[1] == b[1] && a[0] >= b[0]);
}

/* Divide the unsigned magnitude scaled by 2^16. Start at the first possible
 * quotient bit and clamp beyond all packable bounds. A source offset is at
 * most 33280 in magnitude, so the scaled sum of two products fits in the
 * unsigned two-word remainder even when it exceeds the signed range. */
static inline uint32_t cons32_affine_divide(const uint32_t value[2], const uint32_t divisor[2])
{
    uint32_t remainder[2] = {value[0] << 16, (value[1] << 16) | (value[0] >> 16)};
    uint32_t trial[2] = {divisor[0], divisor[1]};
    uint32_t quotient = 0;
    uint32_t bit = 1;

    while (cons32_affine_at_least(remainder, trial)) {
        if (bit == 65536u) {
            return 65536u;
        }
        if (trial[1] >> 31) {
            break;
        }
        trial[1] = (trial[1] << 1) | (trial[0] >> 31);
        trial[0] <<= 1;
        bit <<= 1;
    }
    while (bit != 0) {
        if (cons32_affine_at_least(remainder, trial)) {
            cons32_affine_subtract(remainder, trial);
            quotient |= bit;
        }
        trial[0] = (trial[0] >> 1) | (trial[1] << 31);
        trial[1] >>= 1;
        bit >>= 1;
    }
    return quotient;
}

static inline int32_t cons32_affine_coordinate(int32_t a, int32_t x, int32_t b, int32_t y,
                                              const uint32_t divisor[2], int negative_det)
{
    uint32_t value[2];
    uint32_t term[2];

    cons32_affine_product(a, x, value);
    cons32_affine_product(b, y, term);
    cons32_affine_subtract(value, term);
    int negative = (value[1] >> 31) != 0;
    if (negative) {
        cons32_affine_negate(value);
    }
    int32_t coordinate = (int32_t)cons32_affine_divide(value, divisor);
    return negative != negative_det ? -coordinate : coordinate;
}

/* If a span exceeds the descriptor's limit, keep a window as centered on the pivot as
 * the span permits. Clip to encodable endpoints and keep a nonzero size. */
static inline int32_t cons32_affine_box_axis(int32_t low, int32_t high, uint32_t *size)
{
    int32_t origin = low;

    if (high - low > 2048) {
        origin = -1024;
        if (origin < low) {
            origin = low;
        }
        if (origin > high - 2048) {
            origin = high - 2048;
        }
        high = origin + 2048;
    }
    if (origin < -32768) {
        origin = -32768;
    }
    if (origin > 32767) {
        origin = 32767;
    }
    int32_t extent = high - origin;
    if (extent < 1) {
        extent = 1;
    }
    if (extent > 2048) {
        extent = 2048;
    }
    *size = (uint32_t)extent;
    return origin;
}

#endif
