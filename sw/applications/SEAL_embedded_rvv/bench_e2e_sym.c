/**
 * @file bench_e2e_sym.c
 * @brief End-to-end benchmark of symmetric CKKS encryption.
 *
 * For every prime of the modulus chain, on the same inputs and PRNG state:
 *   1. ckks_encode_encrypt_sym()      (SEAL-Embedded library, scalar)
 *   2. rvv_ckks_encode_encrypt_sym()  (kernels/rvv_ckks_sym.c), twice:
 *      a. with the library's scalar poly_mul_mod for a*s (no extra memory)
 *      b. with the vector Shoup multiplication, which needs the Shoup table
 *         of ntt(s) (n words per prime, precomputed once per key: "setup")
 *   3. the same flow step by step, scalar and RVV (RVV with 2b's Shoup
 *      multiplication), timing every step
 * and checks that all versions produce the same ciphertext c0. (c1 is the
 * PRNG output 'a', identical by construction; c0 = -a*s + m + e depends on it.)
 *
 * With BENCH_SCALAR_ONLY=1 (scalar profile) only 1. and the scalar steps run,
 * and c0 is compared by hash.
 *
 * Totals are summed over all primes, i.e. they are the cost of encrypting one
 * message. Encoding (ckks_encode_base, floating point) is not vectorized; it
 * is timed once as an INFO row for reference (BENCH_ENCODE=1).
 */
/* Harness code: optimise for size (ram0 holds only 64 KB of code). The timed
   scalar code is in the library and in scalar_ref.c, both at -O2. */
#pragma GCC optimize("Os")

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench.h"
#include "bench_cases.h"
#include "ckks_common.h"
#include "ckks_sym.h"
#include "ntt.h"
#include "polymodarith.h"
#include "rvv.h"
#include "scalar_ref.h"
#include "sample.h"

enum
{
    S_SAMPLE_A,
    S_EXPAND_S,
    S_ROOTS,
    S_NTT_S,
    S_MUL,
    S_NEG,
    S_PTE,
    S_NTT_PTE,
    S_ADD,
    S_NSTEPS
};

static const char *const s_names[S_NSTEPS] = {
    "sample_poly_uniform", "expand_poly_ternary",
#ifdef SE_NTT_FAST
    "ntt_roots_initialize (load)",
#else
    "ntt_roots_initialize",
#endif
    "ntt(s)",
    "poly_mul_mod(a*s) [rvv: shoup]", "poly_neg_mod",        "reduce_set_pte",       "ntt(m+e)",
    "poly_add_mod",
};

/* Steps that run on the vector unit in the RVV version. */
static const bool s_vec[S_NSTEPS] = {
#if BENCH_SCALAR_ONLY
    false, /* scalar profile: every row is INFO */
#else
    false, false, false, true, true, true, false, true, true,
#endif
};

/* ckks_encode_encrypt_sym() step by step. use_rvv selects the implementation
   of the vectorized steps; everything else is identical. */
static void sym_steps(bool use_rvv, const Parms *parms, const int64_t *conj_vals_int,
                      SE_PRNG *prng, ZZ *s, ZZ *ntt_pte, ZZ *ntt_roots, const ZZ *ntt_shoup,
                      const ZZ *s_shoup, ZZ *c0, ZZ *c1, ZZ *tmp, bench_cnt_t *acc)
{
    const size_t n     = parms->coeff_count;
    const Modulus *mod = parms->curr_modulus;

    BENCH_STEP(acc, S_SAMPLE_A, sample_poly_uniform(parms, prng, c1));
    BENCH_STEP(acc, S_EXPAND_S, expand_poly_ternary(s, parms, c0));
    BENCH_STEP(acc, S_ROOTS, ntt_roots_initialize(parms, ntt_roots));
#if !BENCH_SCALAR_ONLY
    if (use_rvv)
    {
        BENCH_STEP(acc, S_NTT_S, rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, c0, tmp));
        BENCH_STEP(acc, S_MUL, rvv_poly_mul_mod_shoup_inpl(c0, s_shoup, c1, n, mod));
        BENCH_STEP(acc, S_NEG, rvv_poly_neg_mod_inpl(c0, n, mod));
        BENCH_STEP(acc, S_PTE, reduce_set_pte(parms, conj_vals_int, ntt_pte));
        BENCH_STEP(acc, S_NTT_PTE, rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_pte, tmp));
        BENCH_STEP(acc, S_ADD, rvv_poly_add_mod_inpl(c0, ntt_pte, n, mod));
        return;
    }
#else
    (void)use_rvv; (void)ntt_shoup; (void)s_shoup; (void)tmp;
#endif
    {
        BENCH_STEP(acc, S_NTT_S, ntt_inpl(parms, ntt_roots, c0));
        BENCH_STEP(acc, S_MUL, ref_poly_mul_mod_inpl(c0, c1, n, mod));
        BENCH_STEP(acc, S_NEG, ref_poly_neg_mod_inpl(c0, n, mod));
        BENCH_STEP(acc, S_PTE, reduce_set_pte(parms, conj_vals_int, ntt_pte));
        BENCH_STEP(acc, S_NTT_PTE, ntt_inpl(parms, ntt_roots, ntt_pte));
        BENCH_STEP(acc, S_ADD, ref_poly_add_mod_inpl(c0, ntt_pte, n, mod));
    }
}

/* Prepares the integer plaintext conj_vals_int (see BENCH_ENCODE). Shared
   with bench_e2e_asym.c. Returns false if encoding failed. */
bool bench_e2e_plaintext(const Parms *parms, flpt *v, uint16_t *index_map,
                         double complex *ifft_roots, double complex *conj_vals,
                         int64_t *conj_vals_int, bool report)
{
    const size_t n = parms->coeff_count;
#if BENCH_ENCODE
    /* Deterministic message: small values, positive and negative. */
    for (size_t i = 0; i < n / 2; i++) v[i] = (flpt)((int)(i % 17) - 8) * (flpt)0.25;
    bench_cnt_t t0 = bench_now();
    bool ok        = ckks_encode_base(parms, v, n / 2, index_map, ifft_roots, conj_vals);
    bench_cnt_t t1 = bench_now();
    bench_meas_t m = {bench_elapsed(t0, t1), 0};
    if (report) bench_report("encode", "ckks_encode_base", n, &m, NULL, ok ? BENCH_INFO : BENCH_FAIL);
    return ok;
#else
    (void)v; (void)index_map; (void)ifft_roots; (void)conj_vals; (void)report;
    for (size_t i = 0; i < n; i++) conj_vals_int[i] = (int64_t)(bench_rand() & 0xFFFF) - 0x8000;
    return true;
#endif
}

void bench_e2e_sym(size_t n, size_t nprimes)
{
    printf("\n--- ckks_encode_encrypt_sym (n=%u, nprimes=%u) ---\n", (unsigned)n,
           (unsigned)nprimes);

    Parms parms;
    parms.is_asymmetric = false;
    parms.sample_s      = true; /* sample a real secret key (false leaves s = 0) */
    parms.small_s       = true;
    parms.small_u       = true;
    parms.pk_from_file  = false;

    ZZ *mempool = ckks_mempool_setup_sym(n);
#if BENCH_SCALAR_ONLY
    ZZ *c0_ref = NULL, *shoup = NULL, *s_shoup = NULL, *tmp = NULL; /* c0 compared by hash */
    if (!mempool)
#else
    ZZ *c0_ref  = malloc(n * sizeof(ZZ));
    ZZ *shoup   = malloc(n * sizeof(ZZ));
    ZZ *s_shoup = malloc(n * sizeof(ZZ)); /* Shoup table of ntt(s), current prime */
    ZZ *tmp     = malloc(n * sizeof(ZZ));
    if (!mempool || !c0_ref || !shoup || !s_shoup || !tmp)
#endif
    {
        printf("bench_e2e_sym: out of memory\n");
        bench_report("sym_total", "ckks_encode_encrypt_sym", n, NULL, NULL, BENCH_SKIP);
        goto out;
    }

    SE_PTRS p;
    ckks_set_ptrs_sym(n, mempool, &p);
    double complex *conj_vals = p.conj_vals;
    int64_t *conj_vals_int    = p.conj_vals_int_ptr;
    double complex *ifft_rts  = p.ifft_roots;
    ZZ *c0                    = p.c0_ptr;
    ZZ *c1                    = p.c1_ptr;
    uint16_t *index_map       = p.index_map_ptr;
    ZZ *ntt_roots             = p.ntt_roots_ptr;
    ZZ *ntt_pte               = p.ntt_pte_ptr;
    ZZ *s                     = p.ternary;
    flpt *v                   = p.values;

    SE_PRNG prng, shareable_prng;
    ckks_setup(n, nprimes, index_map, &parms);
    ckks_setup_s(&parms, NULL, &prng, s);

    bool enc_ok = bench_e2e_plaintext(&parms, v, index_map, ifft_rts, conj_vals, conj_vals_int, true);
    se_assert(enc_ok);

    ckks_sym_init(&parms, NULL, NULL, &shareable_prng, &prng, conj_vals_int);

    bench_meas_t tot_lib = {{0, 0}, 0}, tot_rvv = {{0, 0}, 0}, tot_shp = {{0, 0}, 0};
    bench_meas_t setup = {{0, 0}, 0}, setup_s = {{0, 0}, 0};
    bench_cnt_t st_s[S_NSTEPS], st_r[S_NSTEPS];
    memset(st_s, 0, sizeof(st_s));
    memset(st_r, 0, sizeof(st_r));
    bool ok = true;

    ckks_reset_primes(&parms);
    for (size_t i = 0; i < parms.nprimes; i++)
    {
        printf("prime %u: q = %u\n", (unsigned)i, (unsigned)parms.curr_modulus->value);
        const SE_PRNG snap = shareable_prng;
        bench_meas_t m;
#if BENCH_SCALAR_ONLY
        /* 1. library */
        BENCH_MEASURE(m, shareable_prng = snap,
                      ckks_encode_encrypt_sym(&parms, conj_vals_int, NULL, &shareable_prng, s,
                                              ntt_pte, ntt_roots, c0, c1, NULL, NULL));
        bench_meas_accumulate(&tot_lib, &m);
        const uint64_t h_ref = bench_hash(c0, n);
        /* 3. step by step */
        shareable_prng = snap;
        sym_steps(false, &parms, conj_vals_int, &shareable_prng, s, ntt_pte, ntt_roots, shoup,
                  s_shoup, c0, c1, tmp, st_s);
        if (bench_hash(c0, n) != h_ref)
        {
            printf("sym c0 (scalar steps): differs from the library\n");
            ok = false;
        }
#else
        /* One-time setup of the RVV NTT for this prime: the Shoup table of the
           roots. Like a constant table, it is not part of the encryption; its
           cost is reported separately ("setup" row). */
        ntt_roots_initialize(&parms, ntt_roots);
        bench_cnt_t su0 = bench_now();
        rvv_ntt_shoup_table(ntt_roots, shoup, n, parms.curr_modulus);
        bench_cnt_t su1 = bench_now();
        bench_cnt_add(&setup.min, bench_elapsed(su0, su1));

        /* One-time setup of the Shoup multiplication: the table of ntt(s) for
           this prime, computed once per key (c0 is scratch here). */
        expand_poly_ternary(s, &parms, c0);
        ntt_inpl(&parms, ntt_roots, c0);
        su0 = bench_now();
        rvv_ntt_shoup_table(c0, s_shoup, n, parms.curr_modulus);
        su1 = bench_now();
        bench_cnt_add(&setup_s.min, bench_elapsed(su0, su1));

        /* 1. library, scalar (reference output) */
        BENCH_MEASURE(m, shareable_prng = snap,
                      ckks_encode_encrypt_sym(&parms, conj_vals_int, NULL, &shareable_prng, s,
                                              ntt_pte, ntt_roots, c0, c1, NULL, NULL));
        bench_meas_accumulate(&tot_lib, &m);
        memcpy(c0_ref, c0, n * sizeof(ZZ));

        /* 2a. RVV, scalar multiplication a*s */
        BENCH_MEASURE(m, shareable_prng = snap,
                      rvv_ckks_encode_encrypt_sym(&parms, conj_vals_int, &shareable_prng, s,
                                                  ntt_pte, ntt_roots, shoup, NULL, c0, c1, tmp));
        bench_meas_accumulate(&tot_rvv, &m);
        ok &= bench_check("sym c0 (rvv, scalar mul)", c0_ref, c0, n);

        /* 2b. RVV, vector Shoup multiplication a*s */
        BENCH_MEASURE(m, shareable_prng = snap,
                      rvv_ckks_encode_encrypt_sym(&parms, conj_vals_int, &shareable_prng, s,
                                                  ntt_pte, ntt_roots, shoup, s_shoup, c0, c1, tmp));
        bench_meas_accumulate(&tot_shp, &m);
        ok &= bench_check("sym c0 (rvv, shoup mul)", c0_ref, c0, n);

        /* 3. step by step */
        shareable_prng = snap;
        sym_steps(false, &parms, conj_vals_int, &shareable_prng, s, ntt_pte, ntt_roots, shoup,
                  s_shoup, c0, c1, tmp, st_s);
        ok &= bench_check("sym c0 (scalar steps)", c0_ref, c0, n);
        shareable_prng = snap;
        sym_steps(true, &parms, conj_vals_int, &shareable_prng, s, ntt_pte, ntt_roots, shoup,
                  s_shoup, c0, c1, tmp, st_r);
        ok &= bench_check("sym c0 (rvv steps)", c0_ref, c0, n);
#endif

        bool more = ckks_next_prime_sym(&parms, s);
        se_assert(more || i + 1 == parms.nprimes);
    }

#if BENCH_SCALAR_ONLY
    (void)setup; (void)setup_s; (void)tot_rvv; (void)tot_shp;
    bench_report_steps("sym_step", s_names, s_vec, S_NSTEPS, n, st_s, st_r, ok);
    /* PASS: the scalar steps reproduce the library's c0 */
    bench_report("sym_total", "ckks_encode_encrypt_sym", n, &tot_lib, NULL,
                 ok ? BENCH_PASS : BENCH_FAIL);
#else
    bench_report("setup", "ntt_shoup_table", n, NULL, &setup, BENCH_INFO);
    bench_report("setup", "mul_shoup_table(ntt(s))", n, NULL, &setup_s, BENCH_INFO);
    bench_report_steps("sym_step", s_names, s_vec, S_NSTEPS, n, st_s, st_r, ok);
    bench_report("sym_total", "ckks_encode_encrypt_sym [mul: scalar]", n, &tot_lib, &tot_rvv,
                 ok ? BENCH_PASS : BENCH_FAIL);
    bench_report("sym_total", "ckks_encode_encrypt_sym [mul: shoup]", n, &tot_lib, &tot_shp,
                 ok ? BENCH_PASS : BENCH_FAIL);

    /* Same totals without sampling 'a' (scalar SHAKE-256 in both versions, the
       vector unit cannot speed it up): the cost of the arithmetic only. */
    bench_meas_t nos_lib = tot_lib, nos_rvv = tot_rvv, nos_shp = tot_shp;
    nos_lib.min.cycles -= st_s[S_SAMPLE_A].cycles;
    nos_lib.min.instret -= st_s[S_SAMPLE_A].instret;
    nos_rvv.min.cycles -= st_r[S_SAMPLE_A].cycles;
    nos_rvv.min.instret -= st_r[S_SAMPLE_A].instret;
    nos_shp.min.cycles -= st_r[S_SAMPLE_A].cycles;
    nos_shp.min.instret -= st_r[S_SAMPLE_A].instret;
    bench_report("sym_total", "encrypt_sym_excl_sampling [mul: scalar]", n, &nos_lib, &nos_rvv,
                 ok ? BENCH_PASS : BENCH_FAIL);
    bench_report("sym_total", "encrypt_sym_excl_sampling [mul: shoup]", n, &nos_lib, &nos_shp,
                 ok ? BENCH_PASS : BENCH_FAIL);
#endif

    delete_parameters(&parms);

out:
    free(tmp);
    free(s_shoup);
    free(shoup);
    free(c0_ref);
    free(mempool);
}

void bench_encode(size_t n, size_t nprimes)
{
    printf("\n--- ckks_encode_base (n=%u) ---\n", (unsigned)n);
    Parms parms;
    parms.is_asymmetric = false;
    parms.sample_s      = false;
    parms.small_s       = true;
    parms.small_u       = true;
    parms.pk_from_file  = false;

    ZZ *mempool = ckks_mempool_setup_sym(n);
    if (!mempool)
    {
        bench_report("encode", "ckks_encode_base", n, NULL, NULL, BENCH_SKIP);
        return;
    }
    SE_PTRS p;
    ckks_set_ptrs_sym(n, mempool, &p);
    ckks_setup(n, nprimes, p.index_map_ptr, &parms);

    /* Always encode here, whatever BENCH_ENCODE says. */
    for (size_t i = 0; i < n / 2; i++) p.values[i] = (flpt)((int)(i % 17) - 8) * (flpt)0.25;
    bench_cnt_t t0 = bench_now();
    bool ok = ckks_encode_base(&parms, p.values, n / 2, p.index_map_ptr, p.ifft_roots, p.conj_vals);
    bench_cnt_t t1 = bench_now();
    bench_meas_t m = {bench_elapsed(t0, t1), 0};
    bench_report("encode", "ckks_encode_base", n, &m, NULL, ok ? BENCH_INFO : BENCH_FAIL);

    delete_parameters(&parms);
    free(mempool);
}
