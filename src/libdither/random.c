#define MODULE_API_EXPORTS
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include "libdither.h"
#include "random.h"

#ifndef M_PI
#define M_PI (3.14159265358979323846)
#endif

/* Local xorshift32 state; default seed keeps unseeded callers deterministic. */
static uint32_t g_dither_rng_state = 1u;

MODULE_API void dither_rng_seed(uint32_t seed) {
    g_dither_rng_state = seed ? seed : 1u;
}

uint32_t dither_rng_next(void) {
    uint32_t x = g_dither_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_dither_rng_state = x ? x : 1u;
    return g_dither_rng_state;
}

double rand_float(void) {
    /* returns a deterministic pseudo-random number in [0.0, 1.0) */
    return (double)(dither_rng_next() >> 8) * (1.0 / 16777216.0);
}

double box_muller(double sigma, double mean) {
    /* Box-Muller algorithm:
     * generates a normal distributed random number between 0 and 2*mean.
     * useful default values: sigma=2.5, mean=50.0
    */
    double r1 = rand_float();
    double r2 = rand_float();
    if (r1 <= 0.0) r1 = 1e-12;
    double x = sigma * sqrt(-2 * log(r1)) * cos(2 * M_PI * r2) + mean;
    return fmin(fmax(x, 0), mean * 2);
}
