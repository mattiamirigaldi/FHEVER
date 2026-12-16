/**
 * @file rvv_ckks_asym.c
 * @brief RVV version of ckks_encode_encrypt_asym() (ckks_asym.c).
 *
 * Same steps, in the same order, as the scalar function. The NTTs and the
 * element-wise modular operations run on the vector unit. 
 * Verified against scalar and it produces bit-identical output.
 */
#include "bench_config.h"
#include "ckks_common.h"
#include "ntt.h"
#include "rvv.h"
#include "sample.h"
#include "scalar_ref.h"

/* Scalar-only builds (BENCH_SCALAR_ONLY, e.g. the scalar profile in the
   library's fast setting) never call this file: no restriction there. */
#if !BENCH_SCALAR_ONLY && !(defined(SE_NTT_ONE_SHOT) || defined(SE_NTT_REG))
#error "rvv_ntt_inpl needs plain NTT roots: SE_NTT_TYPE must be 1 (one-shot) or 2 (reg)"
#endif

void rvv_ckks_encode_encrypt_asym(const Parms *parms, const int64_t *conj_vals_int, const ZZ *u,
                                  const int8_t *e1, ZZ *ntt_roots, const ZZ *ntt_shoup,
                                  const ZZ *pk0_shoup, const ZZ *pk1_shoup, ZZ *ntt_u_e1_pte,
                                  ZZ *pk_c0, ZZ *pk_c1, ZZ *tmp)
{
    se_assert(parms);
    const size_t n     = parms->coeff_count;
    const Modulus *mod = parms->curr_modulus;

    /* ntt(u) */
    if (parms->small_u) expand_poly_ternary(u, parms, ntt_u_e1_pte);
    ntt_roots_initialize(parms, ntt_roots);                    
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_u_e1_pte, tmp);

    /* pk_c1 = pk1 * u,  pk_c0 = pk0 * u */
    if (pk0_shoup && pk1_shoup)
    {
        rvv_poly_mul_mod_shoup_inpl(pk_c1, pk1_shoup, ntt_u_e1_pte, n, mod);
        rvv_poly_mul_mod_shoup_inpl(pk_c0, pk0_shoup, ntt_u_e1_pte, n, mod);
    }
    else
    {   /* library, scalar */
        ref_poly_mul_mod_inpl(pk_c1, ntt_u_e1_pte, n, mod);
        ref_poly_mul_mod_inpl(pk_c0, ntt_u_e1_pte, n, mod);
    }

    /* c1 = pk1*u + e1 */
    reduce_set_e_small(parms, e1, ntt_u_e1_pte);
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_u_e1_pte, tmp);
    rvv_poly_add_mod_inpl(pk_c1, ntt_u_e1_pte, n, mod);

    /* c0 = pk0*u + m + e0 */
    reduce_set_pte(parms, conj_vals_int, ntt_u_e1_pte);
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_u_e1_pte, tmp);
    rvv_poly_add_mod_inpl(pk_c0, ntt_u_e1_pte, n, mod);
}
