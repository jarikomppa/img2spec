#pragma once
#ifndef RANDOM_H
#define RANDOM_H

#include <stdint.h>

/* Deterministic PRNG shared by all libdither algorithms that need randomness.
 * Replaces the previous wall-clock seeded rand()/srand(time(NULL)) calls so
 * output is reproducible across runs and platforms. */
void dither_rng_seed(uint32_t seed);
uint32_t dither_rng_next(void);
double rand_float(void);
double box_muller(double sigma, double mean);

#endif  // RANDOM_H
