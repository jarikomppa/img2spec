#define MODULE_API_EXPORTS
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "libdither.h"
#include "queue.h"
#include "dither_riemersma_data.h"

const int MAX_ITER = 20; // maximum iterations for curve generation

MODULE_API RiemersmaCurve* RiemersmaCurve_new(int base, int add_adjust, int exp_adjust, const char* axiom, int rule_count, const char* rules[], const char* keys, const int orientation[2], enum AdjustCurve adjust) {
    /* Initializes a new space filling curve but does not generate it yet.
     * Use the create_curve function to actually generate the curve. */
    RiemersmaCurve* self = calloc(1, sizeof(RiemersmaCurve));
    self->axiom = (char*)calloc(strlen(axiom) + 1, sizeof(char));

#if defined (_WIN32) && ! defined (__MINGW32__)
    strcpy_s(self->axiom, strlen(axiom) + 1, axiom);
#else
    strcpy(self->axiom, axiom);
#endif
    self->rules = (char**)calloc((size_t)rule_count, sizeof(char*));
    self->keys = (char*)calloc((size_t)rule_count, sizeof(char));
    for(int i = 0; i < rule_count; i++) {
        self->rules[i] = (char*)calloc(strlen(rules[i]) + 1, sizeof(char));
#if defined (_WIN32) && ! defined (__MINGW32__)
    strcpy_s(self->rules[i], strlen(rules[i]) + 1, rules[i]);
#else
    strcpy(self->rules[i], rules[i]);
#endif
        self->keys[i] = keys[i];
    }
    self->base = base;
    self->add_adjust = add_adjust;
    self->exp_adjust = exp_adjust;
    self->rule_count = rule_count;
    for(int i = 0; i < 2; i ++) {
        self->orientation[i] = orientation[i];
    }
    switch(adjust) {
        case center_xy: self->adjust = 1; break;
        case center_x: self->adjust = 2; break;
        case center_y: self->adjust = 3; break;
        default: self->adjust = 0;
    }
    return self;
}

MODULE_API void RiemersmaCurve_free(RiemersmaCurve* self) {
    if(self) {
        for(int i = 0; i < self->rule_count; i++)
            free(self->rules[i]);
        free(self->rules);
        free(self->axiom);
        free(self->keys);
        free(self);
        self = NULL;
    }
}

MODULE_API RiemersmaCurve* get_hilbert_curve(void) { return RiemersmaCurve_new(2, 0, 0, hilbert_axiom, 2, hilbert_rules, hilbert_keys, hilbert_orientation, center_none); }
MODULE_API RiemersmaCurve* get_hilbert_mod_curve(void) { return RiemersmaCurve_new(2, 0, 1, hilbert_mod_axiom, 2, hilbert_mod_rules, hilbert_mod_keys, hilbert_mod_orientation, center_x); }
MODULE_API RiemersmaCurve* get_peano_curve(void) { return RiemersmaCurve_new(3, 0, 0, peano_axiom, 2, peano_rules, peano_keys, peano_orientation, center_none); }
MODULE_API RiemersmaCurve* get_fass0_curve(void) { return RiemersmaCurve_new(4, 0, 0, fass0_axiom, 2, fass0_rules, fass0_keys, fass0_orientation, center_none); }
MODULE_API RiemersmaCurve* get_fass1_curve(void) { return RiemersmaCurve_new(3, 0, 0, fass1_axiom, 2, fass1_rules, fass1_keys, fass1_orientation, center_none); }
MODULE_API RiemersmaCurve* get_fass2_curve(void) { return RiemersmaCurve_new(4, 0, 0, fass2_axiom, 2, fass2_rules, fass2_keys, fass2_orientation, center_none); }
MODULE_API RiemersmaCurve* get_gosper_curve(void) { return RiemersmaCurve_new(5, -1, 0, gosper_axiom, 2, gosper_rules, gosper_keys, gosper_orientation, center_none); }
MODULE_API RiemersmaCurve* get_fass_spiral_curve(void) { return RiemersmaCurve_new(3, 0, 0, fass_spiral_axiom, 3, fass_spiral_rules, fass_spiral_keys, fass_spiral_orientation, center_xy); }

int get_rule_size(char *rule, char rule_key[], int rule_count) {
    /* A helper function for allocating memory for the generated curve */
    int rule_size = 0;
    size_t rule_len = strlen(rule);
    for(size_t i = 0; i < rule_len; i++) {
        for(int j = 0; j < rule_count; j++) {
            if(rule[i] == rule_key[j]) {
                rule_size++;
                break;
            }
        }
    }
    return rule_size;
}

MODULE_API char* create_curve(RiemersmaCurve* curve, int width, int height, int* curve_dim) {
    /* creates a space filling curve */
    // determine iterations required
    int iterations = -1;
    for(int j = 0; j < MAX_ITER; j++) {
        *curve_dim = (int)pow(curve->base, j + curve->exp_adjust) + curve->add_adjust;
        if(*curve_dim > width && *curve_dim > height) {
            iterations = j;
            break;
        }
    }
    if(iterations == -1)
        return NULL;
    // determine memory heuristics
    size_t* rule_len = (size_t*)calloc((size_t)curve->rule_count, sizeof(size_t));
    float max_rule_size = 0.0;
    size_t max_rule_strlen = 0;
    for(int i=0; i < curve->rule_count; i ++) {
        rule_len[i] = (size_t)strlen(curve->rules[i]);
        float rs = (float)get_rule_size(curve->rules[i], curve->keys, curve->rule_count);
        rs = rs / (float)rule_len[i];
        if(rs > max_rule_size)
            max_rule_size = rs;
        size_t sl = strlen(curve->rules[i]);
        if(sl > max_rule_strlen)
            max_rule_strlen = sl;
    }
    // generate the curve
    char* axiom = (char*)calloc(strlen(curve->axiom) + 1, sizeof(char));
#if defined (_WIN32) && ! defined (__MINGW32__)
    strcpy_s(axiom, strlen(curve->axiom) + 1, curve->axiom);
#else
    strcpy(axiom, curve->axiom);
#endif
    for(int i = 0; i < iterations; i++) {
        size_t bufsize = (size_t)ceil((double)(strlen(axiom) + 1) * max_rule_size + 1) * max_rule_strlen + 1;
        char* out = (char*)calloc(bufsize, sizeof(char));
        char* p = out;
        size_t axlen = strlen(axiom);
        for(size_t j = 0; j < axlen; j++) {
            for(int k = 0; k < curve->rule_count; k++) {
                if(axiom[j] == curve->keys[k]) {
                    memcpy(p, curve->rules[k], rule_len[k]);
                    p += rule_len[k];
                    goto cont;
                }
            }
            *p = axiom[j];
            p++;
        cont:
            continue;
        }
        free(axiom);
        axiom = out;
    }
    free(rule_len);
    return axiom;
}

/* The address traversal of the space-filling curve depends only on the
 * curve definition and the image dimensions, not on pixel values. A video
 * reuses the same curve for every frame, so build the in-bounds address
 * sequence once and replay it. */
typedef struct RiemersmaAddrCache {
    int valid;
    int width, height;
    int base, add_adjust, exp_adjust, rule_count, adjust;
    int orientation[2];
    char* axiom;
    char* keys;
    char** rules;
    int* addrs;
    size_t count;
    size_t cap;
} RiemersmaAddrCache;

static RiemersmaAddrCache g_riem_cache = {0};

static void riem_cache_clear(RiemersmaAddrCache* c) {
    free(c->axiom);
    free(c->keys);
    if (c->rules) {
        for (int i = 0; i < c->rule_count; i++) free(c->rules[i]);
        free(c->rules);
    }
    free(c->addrs);
    memset(c, 0, sizeof(*c));
}

static int riem_cache_matches(const RiemersmaAddrCache* c, const RiemersmaCurve* rcurve,
    int width, int height) {
    if (!c->valid || c->width != width || c->height != height) return 0;
    if (c->base != rcurve->base || c->add_adjust != rcurve->add_adjust ||
        c->exp_adjust != rcurve->exp_adjust || c->rule_count != rcurve->rule_count ||
        c->adjust != rcurve->adjust) return 0;
    if (c->orientation[0] != rcurve->orientation[0] ||
        c->orientation[1] != rcurve->orientation[1]) return 0;
    if (strcmp(c->axiom, rcurve->axiom) != 0) return 0;
    if (memcmp(c->keys, rcurve->keys, (size_t)rcurve->rule_count) != 0) return 0;
    for (int i = 0; i < rcurve->rule_count; i++) {
        if (strcmp(c->rules[i], rcurve->rules[i]) != 0) return 0;
    }
    return 1;
}

static void riem_cache_build(RiemersmaAddrCache* c, const RiemersmaCurve* rcurve,
    const DitherImage* img) {
    riem_cache_clear(c);
    c->width = img->width;
    c->height = img->height;
    c->base = rcurve->base;
    c->add_adjust = rcurve->add_adjust;
    c->exp_adjust = rcurve->exp_adjust;
    c->rule_count = rcurve->rule_count;
    c->adjust = rcurve->adjust;
    c->orientation[0] = rcurve->orientation[0];
    c->orientation[1] = rcurve->orientation[1];
    c->axiom = (char*)malloc(strlen(rcurve->axiom) + 1);
    strcpy(c->axiom, rcurve->axiom);
    c->keys = (char*)malloc((size_t)rcurve->rule_count);
    memcpy(c->keys, rcurve->keys, (size_t)rcurve->rule_count);
    c->rules = (char**)calloc((size_t)rcurve->rule_count, sizeof(char*));
    for (int i = 0; i < rcurve->rule_count; i++) {
        c->rules[i] = (char*)malloc(strlen(rcurve->rules[i]) + 1);
        strcpy(c->rules[i], rcurve->rules[i]);
    }

    int curve_dim;
    char* curve = create_curve((RiemersmaCurve*)rcurve, img->width, img->height, &curve_dim);
    if (!curve) { c->valid = 1; return; }
    float xc = (rcurve->adjust == 1 || rcurve->adjust == 2)? 0.5f : 0;
    float yc = (rcurve->adjust == 1 || rcurve->adjust == 3)? 0.5f : 0;
    int x = (int)((float)curve_dim * xc);
    int y = (int)((float)curve_dim * yc);
    int rx = rcurve->orientation[0];
    int ry = rcurve->orientation[1];
    size_t lc = strlen(curve);
    c->cap = (size_t)img->width * (size_t)img->height + 64;
    c->addrs = (int*)malloc(c->cap * sizeof(int));
    c->count = 0;
    for (size_t j = 0; j < lc; j++) {
        char ch = curve[j];
        if (ch == 'F') {
            x += rx;
            y += ry;
            if (x >= 0 && y >= 0 && x < img->width && y < img->height) {
                if (c->count == c->cap) {
                    c->cap *= 2;
                    c->addrs = (int*)realloc(c->addrs, c->cap * sizeof(int));
                }
                c->addrs[c->count++] = y * img->width + x;
            }
        } else if (ch == '+') {
            int dx = ry; ry = -rx; rx = dx;
        } else if (ch == '-') {
            int dx = -ry; ry = rx; rx = dx;
        }
    }
    free(curve);
    c->valid = 1;
}

void riemersma_dither(const DitherImage* img, RiemersmaCurve* rcurve, bool use_riemersma, uint8_t* out) {
    /* Riemersma dither. Uses a space filling curve to distribute the dithering error.
     * parameter use_riemersma: when true, uses a slightly modified version of the Riemersma calculations which may
     *                          improve dithering results
     */
    int max = 16;
    int err_len = use_riemersma? 16 : 8;
    double q_err[16];
    memset(q_err, 0, sizeof(q_err));
    // set up weights
    double weights[16];
    if(use_riemersma) {  // original riemersma algorithm
        double m = exp(log((float)max) / (float)(err_len - 1));
        double v = 1.0;
        for(int i = 0; i < err_len; i++) {
            weights[i] = round(v);
            v *= m;
        }
    } else {  // modified riemersma algorithm
        double weights_sum = 0.0;
        for(int i = 0; i < err_len; i++) {
            double w = exp2(((float)i / (float)err_len) * 10.0) / 1000.0 * max;
            weights[i] = w;
            weights_sum += w;
        }
        for(int i = 0; i < err_len; i++)
            weights[i] /= weights_sum;
    }
    if (!riem_cache_matches(&g_riem_cache, rcurve, img->width, img->height))
        riem_cache_build(&g_riem_cache, rcurve, img);

    const int* addrs = g_riem_cache.addrs;
    size_t count = g_riem_cache.count;
    for (size_t k = 0; k < count; k++) {
        size_t addr = (size_t)addrs[k];
        double err = 0.0;
        for(int i = 0; i < err_len; i++) {
            err += q_err[i] * weights[i];
        }
        for (int i = 1; i < err_len; i++)
            q_err[i - 1] = q_err[i];
        q_err[err_len - 1] = 0.0;

        if (img->transparency[addr] != 0) {
            double p = img->buffer[addr];
            if (use_riemersma) {  // original riemersma algorithm
                if (p + err / max > 0.5) {
                    out[addr] = 0xff;
                    q_err[err_len - 1] = p - 1.0;
                } else
                    q_err[err_len - 1] = p;
            } else {  // modified riemersma algorithm
                if (err + p > 0.5) {
                    out[addr] = 0xff;
                    q_err[err_len - 1] = err + p - 1.0;
                } else
                    q_err[err_len - 1] = err + p;
            }
        } else
            out[addr] = 128;
    }
}
