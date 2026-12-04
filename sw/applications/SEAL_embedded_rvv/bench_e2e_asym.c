/**
 * @file bench_e2e_asym.c
 * @brief End-to-end benchmark of asymmetric (public-key) CKKS encryption.
 *
 * For every prime of the modulus chain a public key is generated (not timed),
 * then, on the same inputs:
 *   1. ckks_encode_encrypt_asym()      (SEAL-Embedded library, scalar)
 *   2. rvv_ckks_encode_encrypt_asym()  (kernels/rvv_ckks_asym.c)
 *   3. the same flow step by step, scalar and RVV, timing every step
 * and checks that all versions produce the same ciphertext (c0, c1).
 * The encryption overwrites the public key in place, so it is restored before
 * every run (not timed).
 * With BENCH_SCALAR_ONLY=1 (scalar profile) only 1. and the scalar steps run,
 * and (c0, c1) are compared by hash.
 *
 * Totals are summed over all primes, i.e. they are the cost of encrypting one
 * message.
 */
/* Harness code: optimise for size (ram0 holds only 64 KB of code). The timed
   scalar code is in the library and in scalar_ref.c, both at -O2. */
#pragma GCC optimize("Os")

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench.h"
#include "bench_cases.h"
#include "ckks_asym.h"
#include "ckks_common.h"
#include "ckks_sym.h"
#include "ntt.h"
#include "polymodarith.h"
#include "rvv.h"
#include "scalar_ref.h"
#include "sample.h"

enum
{
    A_EXPAND_U,
    A_ROOTS,
    A_NTT_U,
    A_MUL_PK1,
    A_MUL_PK0,
    A_E1,
    A_NTT_E1,
    A_ADD_C1,
    A_PTE,
    A_NTT_PTE,
    A_ADD_C0,
    A_NSTEPS
};

static const char *const a_names[A_NSTEPS] = {
    "expand_poly_ternary(u)",
#ifdef SE_NTT_FAST
    "ntt_roots_initialize (load)",
#else
    "ntt_roots_initialize",
#endif
    "ntt(u)",
    "poly_mul_mod(pk1*u)",    "poly_mul_mod(pk0*u)",  "reduce_set_e_small", "ntt(e1)",
    "poly_add_mod(c1)",       "reduce_set_pte",       "ntt(m+e0)",          "poly_add_mod(c0)",
};

static const bool a_vec[A_NSTEPS] = {
#if BENCH_SCALAR_ONLY
    false, /* scalar profile: every row is INFO */
#else
    false, false, true, true, true, false, true, true, false, true, true,
#endif
};

/* ckks_encode_encrypt_asym() step by step. */
static void asym_steps(bool use_rvv, const Parms *parms, const int64_t *conj_vals_int,
                       const ZZ *u, const int8_t *e1, ZZ *ntt_roots, const ZZ *ntt_shoup, ZZ *pte,
                       ZZ *pk_c0, ZZ *pk_c1, ZZ *tmp, bench_cnt_t *acc)
{
    const size_t n     = parms->coeff_count;
    const Modulus *mod = parms->curr_modulus;

    BENCH_STEP(acc, A_EXPAND_U, expand_poly_ternary(u, parms, pte));
    BENCH_STEP(acc, A_ROOTS, ntt_roots_initialize(parms, ntt_roots));
#if !BENCH_SCALAR_ONLY
    if (use_rvv)
    {
        BENCH_STEP(acc, A_NTT_U, rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, pte, tmp));
        BENCH_STEP(acc, A_MUL_PK1, rvv_poly_mul_mod_inpl(pk_c1, pte, n, mod));
        BENCH_STEP(acc, A_MUL_PK0, rvv_poly_mul_mod_inpl(pk_c0, pte, n, mod));
        BENCH_STEP(acc, A_E1, reduce_set_e_small(parms, e1, pte));
        BENCH_STEP(acc, A_NTT_E1, rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, pte, tmp));
        BENCH_STEP(acc, A_ADD_C1, rvv_poly_add_mod_inpl(pk_c1, pte, n, mod));
        BENCH_STEP(acc, A_PTE, reduce_set_pte(parms, conj_vals_int, pte));
        BENCH_STEP(acc, A_NTT_PTE, rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, pte, tmp));
        BENCH_STEP(acc, A_ADD_C0, rvv_poly_add_mod_inpl(pk_c0, pte, n, mod));
        return;
    }
#else
    (void)use_rvv; (void)ntt_shoup; (void)tmp;
#endif
    {
        BENCH_STEP(acc, A_NTT_U, ntt_inpl(parms, ntt_roots, pte));
        BENCH_STEP(acc, A_MUL_PK1, ref_poly_mul_mod_inpl(pk_c1, pte, n, mod));
        BENCH_STEP(acc, A_MUL_PK0, ref_poly_mul_mod_inpl(pk_c0, pte, n, mod));
        BENCH_STEP(acc, A_E1, reduce_set_e_small(parms, e1, pte));
        BENCH_STEP(acc, A_NTT_E1, ntt_inpl(parms, ntt_roots, pte));
        BENCH_STEP(acc, A_ADD_C1, ref_poly_add_mod_inpl(pk_c1, pte, n, mod));
        BENCH_STEP(acc, A_PTE, reduce_set_pte(parms, conj_vals_int, pte));
        BENCH_STEP(acc, A_NTT_PTE, ntt_inpl(parms, ntt_roots, pte));
        BENCH_STEP(acc, A_ADD_C0, ref_poly_add_mod_inpl(pk_c0, pte, n, mod));
    }
}

void bench_e2e_asym(size_t n, size_t nprimes)
{
    printf("\n--- ckks_encode_encrypt_asym (n=%u, nprimes=%u) ---\n", (unsigned)n,
           (unsigned)nprimes);

    Parms parms;
    parms.is_asymmetric = true;
    parms.sample_s      = true; /* sample a real secret key (for the public key) */
    parms.small_s       = true;
    parms.small_u       = true;
    parms.pk_from_file  = false;

    const size_t nb  = n * sizeof(ZZ);
    ZZ *mempool      = ckks_mempool_setup_asym(n);
    ZZ *s            = calloc(n / 16, sizeof(ZZ)); /* secret key, small form */
    int8_t *ep_small = calloc(n, sizeof(int8_t));  /* public-key error       */
    ZZ *pk0_in       = malloc(nb);
    ZZ *pk1_in       = malloc(nb);
    ZZ *tmp          = malloc(nb); /* scratch of gen_pk() and of the RVV NTT */
#if BENCH_SCALAR_ONLY
    /* (c0, c1) compared by hash, no RVV NTT: keeps the heap small enough for
       the fast setting at N = 4096 (its NTT tables are in rodata). */
    ZZ *c0_ref = NULL, *c1_ref = NULL, *shoup = NULL;
    if (!mempool || !s || !ep_small || !pk0_in || !pk1_in || !tmp)
#else
    ZZ *c0_ref       = malloc(nb);
    ZZ *c1_ref       = malloc(nb);
    ZZ *shoup        = malloc(nb);
    if (!mempool || !s || !ep_small || !pk0_in || !pk1_in || !c0_ref || !c1_ref || !shoup || !tmp)
#endif
    {
        printf("bench_e2e_asym: out of memory\n");
        bench_report("asym_total", "ckks_encode_encrypt_asym", n, NULL, NULL, BENCH_SKIP);
        goto out;
    }

    SE_PTRS p;
    ckks_set_ptrs_asym(n, mempool, &p);
    double complex *conj_vals = p.conj_vals;
    int64_t *conj_vals_int    = p.conj_vals_int_ptr;
    double complex *ifft_rts  = p.ifft_roots;
    ZZ *pk_c0                 = p.c0_ptr;
    ZZ *pk_c1                 = p.c1_ptr;
    uint16_t *index_map       = p.index_map_ptr;
    ZZ *ntt_roots             = p.ntt_roots_ptr;
    ZZ *pte                   = p.ntt_pte_ptr;
    ZZ *u                     = p.ternary;
    flpt *v                   = p.values;
    int8_t *e1                = p.e1_ptr;

    SE_PRNG prng, shareable_prng;
    ckks_setup(n, nprimes, index_map, &parms);
    ckks_setup_s(&parms, NULL, &prng, s);

    bool enc_ok = bench_e2e_plaintext(&parms, v, index_map, ifft_rts, conj_vals, conj_vals_int, false);
    se_assert(enc_ok);
    sample_poly_cbd_generic_prng_16(n, &prng, ep_small);
    ckks_asym_init(&parms, NULL, &prng, conj_vals_int, u, e1);

    bench_meas_t tot_lib = {{0, 0}, 0}, tot_rvv = {{0, 0}, 0}, setup = {{0, 0}, 0};
    bench_cnt_t st_s[A_NSTEPS], st_r[A_NSTEPS];
    memset(st_s, 0, sizeof(st_s));
    memset(st_r, 0, sizeof(st_r));
    bool ok = true;

#define RESTORE_PK()                   \
    do                                 \
    {                                  \
        memcpy(pk_c0, pk0_in, nb);     \
        memcpy(pk_c1, pk1_in, nb);     \
    } while (0)

    ckks_reset_primes(&parms);
    for (size_t i = 0; i < parms.nprimes; i++)
    {
        printf("prime %u: q = %u\n", (unsigned)i, (unsigned)parms.curr_modulus->value);

        /* Public key for this prime (not timed). tmp is used as scratch. */
        gen_pk(&parms, s, ntt_roots, NULL, &shareable_prng, NULL, ep_small, tmp, pk_c0, pk_c1);
        memcpy(pk0_in, pk_c0, nb);
        memcpy(pk1_in, pk_c1, nb);

        bench_meas_t m;
#if BENCH_SCALAR_ONLY
        /* 1. library */
        BENCH_MEASURE(m, RESTORE_PK(),
                      ckks_encode_encrypt_asym(&parms, conj_vals_int, u, e1, ntt_roots, pte, NULL,
                                               NULL, pk_c0, pk_c1));
        bench_meas_accumulate(&tot_lib, &m);
        const uint64_t h0 = bench_hash(pk_c0, n), h1 = bench_hash(pk_c1, n);
        /* 3. step by step */
        RESTORE_PK();
        asym_steps(false, &parms, conj_vals_int, u, e1, ntt_roots, shoup, pte, pk_c0, pk_c1, tmp,
                   st_s);
        if (bench_hash(pk_c0, n) != h0 || bench_hash(pk_c1, n) != h1)
        {
            printf("asym (c0, c1) (scalar steps): differ from the library\n");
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

        /* 1. library, scalar (reference output) */
        BENCH_MEASURE(m, RESTORE_PK(),
                      ckks_encode_encrypt_asym(&parms, conj_vals_int, u, e1, ntt_roots, pte, NULL,
                                               NULL, pk_c0, pk_c1));
        bench_meas_accumulate(&tot_lib, &m);
        memcpy(c0_ref, pk_c0, nb);
        memcpy(c1_ref, pk_c1, nb);

        /* 2. RVV */
        BENCH_MEASURE(m, RESTORE_PK(),
                      rvv_ckks_encode_encrypt_asym(&parms, conj_vals_int, u, e1, ntt_roots, shoup,
                                                   pte, pk_c0, pk_c1, tmp));
        bench_meas_accumulate(&tot_rvv, &m);
        ok &= bench_check("asym c0 (rvv)", c0_ref, pk_c0, n);
        ok &= bench_check("asym c1 (rvv)", c1_ref, pk_c1, n);

        /* 3. step by step */
        RESTORE_PK();
        asym_steps(false, &parms, conj_vals_int, u, e1, ntt_roots, shoup, pte, pk_c0, pk_c1, tmp,
                   st_s);
        ok &= bench_check("asym c0 (scalar steps)", c0_ref, pk_c0, n);
        ok &= bench_check("asym c1 (scalar steps)", c1_ref, pk_c1, n);
        RESTORE_PK();
        asym_steps(true, &parms, conj_vals_int, u, e1, ntt_roots, shoup, pte, pk_c0, pk_c1, tmp,
                   st_r);
        ok &= bench_check("asym c0 (rvv steps)", c0_ref, pk_c0, n);
        ok &= bench_check("asym c1 (rvv steps)", c1_ref, pk_c1, n);
#endif

        bool more = ckks_next_prime_asym(&parms, u);
        se_assert(more || i + 1 == parms.nprimes);
    }
#undef RESTORE_PK

#if BENCH_SCALAR_ONLY
    (void)setup;
    bench_report_steps("asym_step", a_names, a_vec, A_NSTEPS, n, st_s, st_r, ok);
    /* PASS: the scalar steps reproduce the library's (c0, c1) */
    bench_report("asym_total", "ckks_encode_encrypt_asym", n, &tot_lib, NULL,
                 ok ? BENCH_PASS : BENCH_FAIL);
#else
    bench_report("setup", "ntt_shoup_table", n, NULL, &setup, BENCH_INFO);
    bench_report_steps("asym_step", a_names, a_vec, A_NSTEPS, n, st_s, st_r, ok);
    bench_report("asym_total", "ckks_encode_encrypt_asym", n, &tot_lib, &tot_rvv,
                 ok ? BENCH_PASS : BENCH_FAIL);
#endif

    delete_parameters(&parms);

out:
    free(tmp);
    free(shoup);
    free(c1_ref);
    free(c0_ref);
    free(pk1_in);
    free(pk0_in);
    free(ep_small);
    free(s);
    free(mempool);
}
