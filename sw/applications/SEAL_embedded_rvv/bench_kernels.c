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

#if (BENCH_SELECT & BENCH_SEL_POLY_MUL_SHOUP) /* compiled only when selected (code size) */
/* w = w * x mod q with Shoup multiplication, w fixed (its table is computed
   once): rows
     mul_shoup_table               table of w, scalar vs RVV
     poly_mul_mod_shoup            Shoup multiplication, scalar vs RVV
     poly_mul_mod_shoup_vs_barrett library's Barrett (scalar) vs RVV Shoup
   All products are checked against the library's Barrett. */
static void case_mul_mod_shoup(size_t n, const Modulus *mod, ZZ *a, ZZ *a0, ZZ *b, ZZ *ref,
                               ZZ *w_shoup, ZZ *ref_shoup)
{
    bench_meas_t mt_s, mt_r, ms, mr, mb;
    const size_t nb = n * sizeof(ZZ);
    make_input(b, n, mod->value);  /* w */
    make_input(a0, n, mod->value); /* x */

    BENCH_MEASURE(mt_s, , ref_ntt_shoup_table(b, ref_shoup, n, mod));
    BENCH_MEASURE(mt_r, , rvv_ntt_shoup_table(b, w_shoup, n, mod));
    bool ok_t = bench_check("mul_shoup_table", ref_shoup, w_shoup, n);
    bench_report("kernel", "mul_shoup_table", n, &mt_s, &mt_r, ok_t ? BENCH_PASS : BENCH_FAIL);

    BENCH_MEASURE(mb, memcpy(a, b, nb), ref_poly_mul_mod_inpl(a, a0, n, mod));
    memcpy(ref, a, nb);
    BENCH_MEASURE(ms, memcpy(a, b, nb), ref_poly_mul_mod_shoup_inpl(a, w_shoup, a0, n, mod));
    bool ok = bench_check("poly_mul_mod_shoup (scalar)", ref, a, n);
    BENCH_MEASURE(mr, memcpy(a, b, nb), rvv_poly_mul_mod_shoup_inpl(a, w_shoup, a0, n, mod));
    ok &= bench_check("poly_mul_mod_shoup (rvv)", ref, a, n);
    ok &= ok_t;
    bench_report("kernel", "poly_mul_mod_shoup", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
    bench_report("kernel", "poly_mul_mod_shoup_vs_barrett", n, &mb, &mr,
                 ok ? BENCH_PASS : BENCH_FAIL);
}
#endif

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

/* Cooley-Tukey NTT: same input, same reference (ntt_inpl) as case_ntt. */
static void case_ntt_ct(size_t n, const Parms *parms, const ZZ *roots, ZZ *a, ZZ *a0, ZZ *ref)
{
    bench_meas_t ms, mr;
    make_input(a0, n, parms->curr_modulus->value);

    BENCH_MEASURE(ms, memcpy(a, a0, n * sizeof(ZZ)), ntt_inpl(parms, roots, a));
    memcpy(ref, a, n * sizeof(ZZ));
    BENCH_MEASURE(mr, memcpy(a, a0, n * sizeof(ZZ)), rvv_ntt_ct_inpl(parms, roots, a));
    bool ok = bench_check("ntt_ct", ref, a, n);
    bench_report("kernel", "ntt_ct", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
}

/* rvv_ntt_inpl against the library's fast NTT mode (SE_NTT_FAST): the
   strongest scalar baseline, which like rvv_ntt_inpl uses precomputed
   multiplication quotients. Both tables are built before timing. */
static void case_ntt_fast(size_t n, const Parms *parms, const ZZ *roots, const ZZ *shoup,
                          MUMO *fast_roots, ZZ *a, ZZ *a0, ZZ *tmp, ZZ *ref)
{
    bench_meas_t ms, mr;
    make_input(a0, n, parms->curr_modulus->value);
    ref_ntt_fast_table(roots, shoup, fast_roots, n);

    /* the fast-mode NTT must give exactly the one-shot result */
    memcpy(a, a0, n * sizeof(ZZ));
    ntt_inpl(parms, roots, a);
    memcpy(ref, a, n * sizeof(ZZ));
    BENCH_MEASURE(ms, memcpy(a, a0, n * sizeof(ZZ)), ref_ntt_fast_inpl(parms, fast_roots, a));
    bool ok = bench_check("ntt_fast (scalar fast mode)", ref, a, n);
    BENCH_MEASURE(mr, memcpy(a, a0, n * sizeof(ZZ)), rvv_ntt_inpl(parms, roots, shoup, a, tmp));
    ok &= bench_check("ntt_fast (rvv)", ref, a, n);
    bench_report("kernel", "ntt_fast", n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);
}

/* RAM used by each NTT variant (twiddle tables, work buffers, static arrays). */
static void report_ntt_memory(size_t n)
{
    const uint32_t w = (uint32_t)(n * sizeof(ZZ));
    bench_report_mem("ntt_oneshot", n, w, 0, 0);                 /* roots                  */
    bench_report_mem("ntt_fast", n, (uint32_t)(n * sizeof(MUMO)), 0, 0); /* (root, quotient) */
    bench_report_mem("rvv_ntt_ct", n, w, 0, 0);                  /* roots                  */
    bench_report_mem("rvv_ntt_kl", n, 2 * w, w,               /* roots + Shoup, tmp     */
                     (uint32_t)rvv_ntt_kl_static_bytes());    /* twiddle patterns       */
    bench_report_mem("rvv_ntt_kl_reuse", n, 2 * w, w,         /* roots + Shoup, tmp     */
                     (uint32_t)rvv_ntt_pattern_static_bytes()); /* twiddle patterns     */
    bench_report_mem("rvv_ntt_kl_lazy", n, 2 * w, w,          /* roots + Shoup, tmp     */
                     (uint32_t)rvv_ntt_pattern_static_bytes()); /* twiddle patterns     */
}

/* NTT variants (kernels/ntt/) against the library's fast scalar NTT, on the
   same input. Row group "ntt", one row per variant; every output is checked
   against the one-shot ntt_inpl(). The scalar fast NTT is timed once. */
#if (BENCH_SELECT & BENCH_SEL_NTT_VARIANTS)
static void case_ntt_variants(size_t n, const Parms *parms, const ZZ *roots, const ZZ *shoup,
                              MUMO *fast_roots, ZZ *a, ZZ *a0, ZZ *tmp, ZZ *ref, uint32_t select)
{
    bench_meas_t ms, mr;
    make_input(a0, n, parms->curr_modulus->value);
    ref_ntt_fast_table(roots, shoup, fast_roots, n);

    memcpy(a, a0, n * sizeof(ZZ));
    ntt_inpl(parms, roots, a);
    memcpy(ref, a, n * sizeof(ZZ));
    BENCH_MEASURE(ms, memcpy(a, a0, n * sizeof(ZZ)), ref_ntt_fast_inpl(parms, fast_roots, a));
    bool fast_ok = bench_check("ntt variants: scalar fast mode", ref, a, n);

#define NTT_VARIANT(bit, name, call)                                                        \
    if (select & (bit))                                                                      \
    {                                                                                        \
        BENCH_MEASURE(mr, memcpy(a, a0, n * sizeof(ZZ)), call);                              \
        bool ok = fast_ok & bench_check("ntt variant " name, ref, a, n);                     \
        bench_report("ntt", name, n, &ms, &mr, ok ? BENCH_PASS : BENCH_FAIL);                \
    }
    NTT_VARIANT(BENCH_SEL_NTTV_KL_V1, "kl_v1", rvv_ntt_kl_inpl(parms, roots, shoup, a, tmp))
    NTT_VARIANT(BENCH_SEL_NTTV_KL_REUSE, "kl_reuse", rvv_ntt_kl_reuse_inpl(parms, roots, shoup, a, tmp))
    NTT_VARIANT(BENCH_SEL_NTTV_KL_LAZY, "kl_lazy", rvv_ntt_kl_lazy_inpl(parms, roots, shoup, a, tmp))
    NTT_VARIANT(BENCH_SEL_NTTV_CT, "ct", rvv_ntt_ct_inpl(parms, roots, a))
#undef NTT_VARIANT
}
#endif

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
    const bool need_fast = (select & (BENCH_SEL_NTT_FAST | BENCH_SEL_NTT_VARIANTS)) != 0;
    MUMO *fast_roots     = need_fast ? malloc(n * sizeof(MUMO)) : NULL;
    if (!index_map || !a || !a0 || !b || !ref || !roots || !shoup || !tmp ||
        (need_fast && !fast_roots))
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
#if (BENCH_SELECT & BENCH_SEL_POLY_MUL_SHOUP)
    if (select & BENCH_SEL_POLY_MUL_SHOUP) case_mul_mod_shoup(n, mod, a, a0, b, ref, shoup, tmp);
#endif

    if (select & (BENCH_SEL_NTT_SHOUP | BENCH_SEL_NTT | BENCH_SEL_NTT_CT | BENCH_SEL_NTT_FAST |
                  BENCH_SEL_NTT_VARIANTS))
    {
        report_ntt_memory(n);
        ntt_roots_initialize(&parms, roots);
        if (select & BENCH_SEL_NTT_SHOUP)
            case_ntt_shoup(n, mod, roots, shoup, ref);
        else
            rvv_ntt_shoup_table(roots, shoup, n, mod);
        if (select & BENCH_SEL_NTT) case_ntt(n, &parms, roots, shoup, a, a0, tmp, ref);
        if (select & BENCH_SEL_NTT_CT) case_ntt_ct(n, &parms, roots, a, a0, ref);
        if (select & BENCH_SEL_NTT_FAST)
            case_ntt_fast(n, &parms, roots, shoup, fast_roots, a, a0, tmp, ref);
#if (BENCH_SELECT & BENCH_SEL_NTT_VARIANTS)  /* compiled only when selected (code size) */
        if (select & BENCH_SEL_NTT_VARIANTS)
            case_ntt_variants(n, &parms, roots, shoup, fast_roots, a, a0, tmp, ref, select);
#endif
    }

    delete_parameters(&parms);

out:
    free(fast_roots);
    free(tmp);
    free(shoup);
    free(roots);
    free(ref);
    free(b);
    free(a0);
    free(a);
    free(index_map);
}
