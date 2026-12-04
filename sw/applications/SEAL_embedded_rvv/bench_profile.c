/**
 * @file bench_profile.c
 * @brief Scalar profile of SEAL-Embedded on the host core (CV32E40X) alone:
 *        no vector instruction runs in this file. Used by
 *        scripts/seal_benchmark/seal_embedded_profile.sh.
 *
 * The library is built with the settings of the profiled version
 * ("balanced" = user_defines.h defaults, "fast" = IFFT and NTT roots loaded,
 * see the script), so every function below runs as in that version.
 *
 *   prof_encode       ckks_encode_base(), step by step: placement of the
 *                     values (index map), [fast: copy of the IFFT root table],
 *                     IFFT, scaling and rounding. Same calls as the library
 *                     (the two encoding helpers it keeps static are copied in
 *                     scalar_ref.c); the sum of the steps is the encoding cost.
 *   prof_sample_sym   ckks_sym_init(): the per-message sampling of the error e
 *                     (added to the plaintext), before the per-prime loop.
 *   prof_sample_asym  ckks_asym_init(), step by step: u (ternary), e0 (added
 *                     to the plaintext), e1.
 *
 * The per-prime encryption is timed by bench_e2e_sym.c / bench_e2e_asym.c
 * (built with BENCH_SCALAR_ONLY=1).
 *
 * Checks (BENCH_PROF_VERIFY=1; they run the library function once more, i.e.
 * double the simulation time of the job): the encoding steps against
 * ckks_encode_base(), the asymmetric sampling steps against ckks_asym_init().
 */
/* Harness code: optimise for size. The timed code is in the library and in
   scalar_ref.c, both at -O2. */
#pragma GCC optimize("Os")

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench.h"
#include "bench_cases.h"
#include "ckks_asym.h"
#include "ckks_common.h"
#include "ckks_sym.h"
#include "fft.h"
#include "fileops.h"
#include "rng.h"
#include "sample.h"
#include "scalar_ref.h"

#ifndef BENCH_PROF_VERIFY
#define BENCH_PROF_VERIFY 0
#endif

static void report_cycles(const char *group, const char *name, size_t n, bench_cnt_t c)
{
    bench_meas_t m = {c, 0};
    bench_report(group, name, n, &m, NULL, BENCH_INFO);
}

/* Last row of a group: the outcome of its checks. */
static void report_check(const char *group, size_t n, int status)
{
    bench_report(group, "check", n, NULL, NULL, status);
}

/* ------------------------------------------------------------------------- */
/* Encoding: ckks_encode_base()                                              */
/* ------------------------------------------------------------------------- */
enum
{
    E_PLACE,
    E_LOAD,
    E_IFFT,
    E_ROUND,
    E_NSTEPS
};

void bench_profile_encode(size_t n, size_t nprimes)
{
    printf("\n--- profile: ckks_encode_base (n=%u) ---\n", (unsigned)n);
    Parms parms;
    parms.is_asymmetric = false;
    parms.sample_s      = false;
    parms.small_s       = true;
    parms.small_u       = true;
    parms.pk_from_file  = false;

    ZZ *mempool = ckks_mempool_setup_sym(n);
    if (!mempool)
    {
        printf("bench_profile_encode: out of memory\n");
        report_check("prof_encode", n, BENCH_SKIP);
        return;
    }
    SE_PTRS p;
    ckks_set_ptrs_sym(n, mempool, &p);
    ckks_setup(n, nprimes, p.index_map_ptr, &parms);
    const size_t logn        = parms.logn;
    flpt *v                  = p.values;
    double complex *cv       = p.conj_vals;
    double complex *ifft_rts = p.ifft_roots;
    for (size_t i = 0; i < n / 2; i++) v[i] = (flpt)((int)(i % 17) - 8) * (flpt)0.25;

    bench_cnt_t st[E_NSTEPS];
    memset(st, 0, sizeof(st));
    bool ok    = true;
    int status = BENCH_INFO;

    /* The body of ckks_encode_base() (ckks_common.c), step by step. */
    BENCH_STEP(st, E_PLACE, ref_encode_place(v, n / 2, p.index_map_ptr, n, cv));
#ifdef SE_IFFT_LOAD_FULL
    BENCH_STEP(st, E_LOAD, load_ifft_roots(n, ifft_rts));
#else
    ifft_rts = NULL; /* roots computed on the fly inside the IFFT */
#endif
    BENCH_STEP(st, E_IFFT, ifft_inpl(cv, n, logn, ifft_rts));
    BENCH_STEP(st, E_ROUND, ok &= ref_encode_scale_round(&parms, cv));

#if BENCH_PROF_VERIFY
    int64_t *steps = malloc(n * sizeof(int64_t));
    if (steps)
    {
        memcpy(steps, cv, n * sizeof(int64_t));
        bench_cnt_t t0 = bench_now();
        ok &= ckks_encode_base(&parms, v, n / 2, p.index_map_ptr, p.ifft_roots, cv);
        bench_cnt_t lib = bench_elapsed(t0, bench_now());
        const bool same = !memcmp(steps, cv, n * sizeof(int64_t));
        free(steps);
        printf("encode steps vs ckks_encode_base: %s\n", same ? "identical" : "DIFFER");
        report_cycles("prof_encode", "ckks_encode_base (library; check run)", n, lib);
        ok &= same;
        status = BENCH_PASS;
    }
#endif
    if (!ok) status = BENCH_FAIL;

    bench_cnt_t total = {0, 0};
    for (int i = 0; i < E_NSTEPS; i++) bench_cnt_add(&total, st[i]);
    report_cycles("prof_encode", "place_values", n, st[E_PLACE]);
#ifdef SE_IFFT_LOAD_FULL
    report_cycles("prof_encode", "ifft_roots (load)", n, st[E_LOAD]);
#endif
    report_cycles("prof_encode", "ifft", n, st[E_IFFT]);
    report_cycles("prof_encode", "scale_round", n, st[E_ROUND]);
    report_cycles("prof_encode", "ckks_encode_base", n, total);
    report_check("prof_encode", n, status);
    delete_parameters(&parms);
    free(mempool);
}

/* ------------------------------------------------------------------------- */
/* Sampling: ckks_sym_init()                                                 */
/* ------------------------------------------------------------------------- */
void bench_profile_sample_sym(size_t n, size_t nprimes)
{
    printf("\n--- profile: sampling, ckks_sym_init (n=%u) ---\n", (unsigned)n);
    Parms parms;
    parms.is_asymmetric = false;
    parms.sample_s      = false;
    parms.small_s       = true;
    parms.small_u       = true;
    parms.pk_from_file  = false;

    ZZ *mempool = ckks_mempool_setup_sym(n);
    if (!mempool)
    {
        printf("bench_profile_sample_sym: out of memory\n");
        report_check("prof_sample_sym", n, BENCH_SKIP);
        return;
    }
    SE_PTRS p;
    ckks_set_ptrs_sym(n, mempool, &p);
    ckks_setup(n, nprimes, p.index_map_ptr, &parms);
    int64_t *pt = p.conj_vals_int_ptr;
    /* The plaintext values do not change the cost: the error is added to it. */
    for (size_t i = 0; i < n; i++) pt[i] = (int64_t)(bench_rand() & 0xFFFF) - 0x8000;

    SE_PRNG prng, shareable_prng;
    bench_cnt_t sym = {0, 0};
    /* Two PRNG resets + e (CBD), added to the plaintext. */
    BENCH_STEP(&sym, 0, ckks_sym_init(&parms, NULL, NULL, &shareable_prng, &prng, pt));
    report_cycles("prof_sample_sym", "ckks_sym_init", n, sym);
    delete_parameters(&parms);
    free(mempool);
}

/* ------------------------------------------------------------------------- */
/* Sampling: ckks_asym_init()                                                */
/* ------------------------------------------------------------------------- */
enum
{
    A_RESET,
    A_U,
    A_E0,
    A_E1,
    A_NSTEPS
};

static const char *const a_names[A_NSTEPS] = {
    "prng_randomize_reset",
    "u (ternary)",
    "e0 (cbd) added to pt",
    "e1 (cbd)",
};

void bench_profile_sample_asym(size_t n, size_t nprimes)
{
    printf("\n--- profile: sampling, ckks_asym_init (n=%u) ---\n", (unsigned)n);
    Parms parms;
    parms.is_asymmetric = true;
    parms.sample_s      = false;
    parms.small_s       = true;
    parms.small_u       = true; /* as se_setup() and bench_e2e_asym() */
    parms.pk_from_file  = false;

    ZZ *mempool = ckks_mempool_setup_asym(n);
    if (!mempool)
    {
        printf("bench_profile_sample_asym: out of memory\n");
        report_check("prof_sample_asym", n, BENCH_SKIP);
        return;
    }
    SE_PTRS p;
    ckks_set_ptrs_asym(n, mempool, &p);
    ckks_setup(n, nprimes, p.index_map_ptr, &parms);
    int64_t *pt = p.conj_vals_int_ptr;
    ZZ *u       = p.ternary;
    int8_t *e1  = p.e1_ptr;
    for (size_t i = 0; i < n; i++) pt[i] = (int64_t)(bench_rand() & 0xFFFF) - 0x8000;

    SE_PRNG prng;
    bench_cnt_t st[A_NSTEPS];
    memset(st, 0, sizeof(st));
    int status = BENCH_INFO;

#if BENCH_PROF_VERIFY
    int64_t *pt0 = malloc(n * sizeof(int64_t));
    if (pt0) memcpy(pt0, pt, n * sizeof(int64_t));
#endif
    /* The body of ckks_asym_init() (ckks_asym.c), step by step. */
    BENCH_STEP(st, A_RESET, prng_randomize_reset(&prng, NULL));
    BENCH_STEP(st, A_U, sample_small_poly_ternary_prng_96(n, &prng, u));
    BENCH_STEP(st, A_E0, sample_add_poly_cbd_generic_inpl_prng_16(pt, n, &prng));
    BENCH_STEP(st, A_E1, sample_poly_cbd_generic_prng_16(n, &prng, e1));
#if BENCH_PROF_VERIFY
    /* The seed is NULL, so ckks_asym_init() resets the PRNG to the same state
       and must draw exactly the same u, e0, e1. */
    if (pt0)
    {
        const uint64_t hu = bench_hash(u, n / 16), he1 = bench_hash(e1, n / 4);
        const uint64_t hpt = bench_hash(pt, 2 * n);
        memcpy(pt, pt0, n * sizeof(int64_t));
        free(pt0);
        ckks_asym_init(&parms, NULL, &prng, pt, u, e1);
        const bool ok_u = bench_hash(u, n / 16) == hu, ok_e1 = bench_hash(e1, n / 4) == he1;
        const bool ok_pt = bench_hash(pt, 2 * n) == hpt;
        printf("asym sampling steps vs ckks_asym_init: u %s, pt+e0 %s, e1 %s\n",
               ok_u ? "same" : "DIFFERS", ok_pt ? "same" : "DIFFERS", ok_e1 ? "same" : "DIFFERS");
        status = (ok_u && ok_e1 && ok_pt) ? BENCH_PASS : BENCH_FAIL;
    }
#endif

    bench_cnt_t asym = {0, 0};
    for (int i = 0; i < A_NSTEPS; i++)
    {
        report_cycles("prof_sample_asym", a_names[i], n, st[i]);
        bench_cnt_add(&asym, st[i]);
    }
    report_cycles("prof_sample_asym", "ckks_asym_init", n, asym);
    report_check("prof_sample_asym", n, status);
    delete_parameters(&parms);
    free(mempool);
}
