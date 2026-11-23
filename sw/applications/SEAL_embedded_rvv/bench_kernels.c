/**
 * @file bench_kernels.c
 * @brief Kernel benchmarks: each RVV kernel against its SEAL-Embedded scalar
 *        counterpart, on the same random inputs (first prime of the chain).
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
#include "ntt.h"
#include "polymodarith.h"
#include "rvv.h"
#include "scalar_ref.h"

/* Random input in [0, q) with a few edge values at the start. */
static void make_input(ZZ *p, size_t n, uint32_t q)
{
    bench_rand_poly(p, n, q);
    if (n >= 4)
    {
        p[0] = 0;
        p[1] = 1;
        p[2] = q - 1;
        p[3] = q - 2;
    }
}

static void case_add_mod(size_t n, const Modulus *mod, ZZ *a, ZZ *a0, ZZ *b, ZZ *ref)
{
    bench_meas_t ms, mr;
    make_input(a0, n, mod->value);
    make_input(b, n, mod->value);
    b[2] = mod->value - 1; /* (q-1) + (q-1): largest sum */

    BENCH_MEASURE(ms, memcpy(a, a0, n * sizeof(ZZ)), ref_poly_add_mod_inpl(a, b, n, mod));
    memcpy(ref, a, n * sizeof(ZZ));
    BENCH_MEASURE(mr, memcpy(a, a0, n * sizeof(ZZ)), rvv_poly_add_mod_inpl(a, b, n, mod));
    bool ok = bench_check("poly_add_mod", ref, a, n);
    bench_report("kernel", "poly_add_mod", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
}

static void case_neg_mod(size_t n, const Modulus *mod, ZZ *a, ZZ *a0, ZZ *ref)
{
    bench_meas_t ms, mr;
    make_input(a0, n, mod->value); /* a0[0] == 0: -0 must stay 0 */

    BENCH_MEASURE(ms, memcpy(a, a0, n * sizeof(ZZ)), ref_poly_neg_mod_inpl(a, n, mod));
    memcpy(ref, a, n * sizeof(ZZ));
    BENCH_MEASURE(mr, memcpy(a, a0, n * sizeof(ZZ)), rvv_poly_neg_mod_inpl(a, n, mod));
    bool ok = bench_check("poly_neg_mod", ref, a, n);
    bench_report("kernel", "poly_neg_mod", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
}

static void case_mul_mod(size_t n, const Modulus *mod, ZZ *a, ZZ *a0, ZZ *b, ZZ *ref)
{
    bench_meas_t ms, mr;
    make_input(a0, n, mod->value);
    make_input(b, n, mod->value);

    BENCH_MEASURE(ms, memcpy(a, a0, n * sizeof(ZZ)), ref_poly_mul_mod_inpl(a, b, n, mod));
    memcpy(ref, a, n * sizeof(ZZ));
    BENCH_MEASURE(mr, memcpy(a, a0, n * sizeof(ZZ)), rvv_poly_mul_mod_inpl(a, b, n, mod));
    bool ok = bench_check("poly_mul_mod", ref, a, n);
    bench_report("kernel", "poly_mul_mod", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
}

static void case_ntt_shoup(size_t n, const Modulus *mod, const ZZ *roots, ZZ *shoup, ZZ *ref)
{
    bench_meas_t ms, mr;
    BENCH_MEASURE(ms, , ref_ntt_shoup_table(roots, ref, n, mod));
    BENCH_MEASURE(mr, , rvv_ntt_shoup_table(roots, shoup, n, mod));
    bool ok = bench_check("ntt_shoup_table", ref, shoup, n);
    bench_report("kernel", "ntt_shoup_table", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
}

static void case_ntt(size_t n, const Parms *parms, const ZZ *roots, const ZZ *shoup, ZZ *a,
                     ZZ *a0, ZZ *tmp, ZZ *ref)
{
    bench_meas_t ms, mr;
    make_input(a0, n, parms->curr_modulus->value);

    BENCH_MEASURE(ms, memcpy(a, a0, n * sizeof(ZZ)), ntt_inpl(parms, roots, a));
    memcpy(ref, a, n * sizeof(ZZ));
    BENCH_MEASURE(mr, memcpy(a, a0, n * sizeof(ZZ)), rvv_ntt_inpl(parms, roots, shoup, a, tmp));
    bool ok = bench_check("ntt", ref, a, n);
    bench_report("kernel", "ntt", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
}

void bench_kernels(size_t n, size_t nprimes, uint32_t select)
{
    printf("\n--- kernels (n=%u) ---\n", (unsigned)n);

    Parms parms;
    parms.is_asymmetric = false;
    parms.sample_s      = false;
    parms.small_s       = true;
    parms.small_u       = true;
    parms.pk_from_file  = false;

    uint16_t *index_map = calloc(n, sizeof(uint16_t));
    ZZ *a     = malloc(n * sizeof(ZZ));
    ZZ *a0    = malloc(n * sizeof(ZZ));
    ZZ *b     = malloc(n * sizeof(ZZ));
    ZZ *ref   = malloc(n * sizeof(ZZ));
    ZZ *roots = malloc(n * sizeof(ZZ));
    ZZ *shoup = malloc(n * sizeof(ZZ));
    ZZ *tmp   = malloc(n * sizeof(ZZ));
    if (!index_map || !a || !a0 || !b || !ref || !roots || !shoup || !tmp)
    {
        printf("bench_kernels: out of memory\n");
        bench_report("kernel", "all", n, NULL, NULL, BENCH_SKIP);
        goto out;
    }

    ckks_setup(n, nprimes, index_map, &parms);
    const Modulus *mod = parms.curr_modulus;
    printf("q = %u\n", (unsigned)mod->value);

    if (select & BENCH_SEL_POLY_ADD_MOD) case_add_mod(n, mod, a, a0, b, ref);
    if (select & BENCH_SEL_POLY_NEG_MOD) case_neg_mod(n, mod, a, a0, ref);
    if (select & BENCH_SEL_POLY_MUL_MOD) case_mul_mod(n, mod, a, a0, b, ref);

    if (select & (BENCH_SEL_NTT_SHOUP | BENCH_SEL_NTT))
    {
        ntt_roots_initialize(&parms, roots);
        if (select & BENCH_SEL_NTT_SHOUP)
            case_ntt_shoup(n, mod, roots, shoup, ref);
        else
            rvv_ntt_shoup_table(roots, shoup, n, mod);
        if (select & BENCH_SEL_NTT) case_ntt(n, &parms, roots, shoup, a, a0, tmp, ref);
    }

    delete_parameters(&parms);

out:
    free(tmp);
    free(shoup);
    free(roots);
    free(ref);
    free(b);
    free(a0);
    free(a);
    free(index_map);
}
