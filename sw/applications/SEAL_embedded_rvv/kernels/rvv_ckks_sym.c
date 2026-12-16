/**
 * @file rvv_ckks_sym.c
 * @brief RVV version of ckks_encode_encrypt_sym() (ckks_sym.c).
 *
 * Same steps, in the same order, as the scalar function; the NTTs and the
 * element-wise modular operations run on the vector unit. Sampling, ternary
 * expansion, root generation and plaintext reduction stay scalar (as in the
 * scalar function). Produces bit-identical output.
 */
#include "bench_config.h"
#include "ckks_common.h"
#include "ntt.h"
#include "rvv.h"
#include "sample.h"
#include "scalar_ref.h"

#if !defined(SE_SK_PERSISTENT)
#error "rvv_ckks_encode_encrypt_sym only implements SE_SK_TYPE 2 (SE_SK_PERSISTENT)"
#endif
/* Scalar-only builds (BENCH_SCALAR_ONLY, e.g. the scalar profile in the
   library's fast setting) never call this file: no restriction there. */
#if !BENCH_SCALAR_ONLY && !(defined(SE_NTT_ONE_SHOT) || defined(SE_NTT_REG))
#error "rvv_ntt_inpl needs plain NTT roots: SE_NTT_TYPE must be 1 (one-shot) or 2 (reg)"
#endif

void rvv_ckks_encode_encrypt_sym(const Parms *parms, const int64_t *conj_vals_int,
                                 SE_PRNG *shareable_prng, ZZ *s_small, ZZ *ntt_pte,
                                 ZZ *ntt_roots, const ZZ *ntt_shoup, const ZZ *s_shoup, ZZ *c0_s,
                                 ZZ *c1, ZZ *tmp)
{
    se_assert(parms && conj_vals_int && s_small);
    const size_t n       = parms->coeff_count;
    const Modulus *mod   = parms->curr_modulus;

    /* c1 = a <- U */
    sample_poly_uniform(parms, shareable_prng, c1);

    /* c0 = [-a*s + m + e]_Rq */
    expand_poly_ternary(s_small, parms, c0_s);           /* c0 = s              */
    ntt_roots_initialize(parms, ntt_roots);              /* as in the scalar code */
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, c0_s, tmp); /* c0 = ntt(s)        */
    if (s_shoup)                                         /* c0 = a*s            */
        rvv_poly_mul_mod_shoup_inpl(c0_s, s_shoup, c1, n, mod);
    else
        ref_poly_mul_mod_inpl(c0_s, c1, n, mod);         /* library, scalar     */
    rvv_poly_neg_mod_inpl(c0_s, n, mod);                 /* c0 = -a*s           */

    reduce_set_pte(parms, conj_vals_int, ntt_pte);       /* pte = m + e         */
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_pte, tmp);
    rvv_poly_add_mod_inpl(c0_s, ntt_pte, n, mod);        /* c0 = -a*s + m + e   */
}
