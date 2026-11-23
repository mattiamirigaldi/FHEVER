/**
 * @file rvv_ckks_asym.c
 * @brief RVV version of ckks_encode_encrypt_asym() (ckks_asym.c).
 *
 * Same steps, in the same order, as the scalar function; the NTTs and the
 * element-wise modular operations run on the vector unit. Produces
 * bit-identical output.
 */
#include "ckks_common.h"
#include "ntt.h"
#include "rvv.h"
#include "sample.h"

#if !(defined(SE_NTT_ONE_SHOT) || defined(SE_NTT_REG))
#error "rvv_ntt_inpl needs plain NTT roots: SE_NTT_TYPE must be 1 (one-shot) or 2 (reg)"
#endif

void rvv_ckks_encode_encrypt_asym(const Parms *parms, const int64_t *conj_vals_int, const ZZ *u,
                                  const int8_t *e1, ZZ *ntt_roots, ZZ *ntt_shoup,
                                  ZZ *ntt_u_e1_pte, ZZ *pk_c0, ZZ *pk_c1, ZZ *tmp)
{
    se_assert(parms);
    const size_t n     = parms->coeff_count;
    const Modulus *mod = parms->curr_modulus;

    /* ntt(u) */
    if (parms->small_u) expand_poly_ternary(u, parms, ntt_u_e1_pte);
    ntt_roots_initialize(parms, ntt_roots);
    rvv_ntt_shoup_table(ntt_roots, ntt_shoup, n, mod);          /* RVV-only extra step */
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_u_e1_pte, tmp);

    /* pk_c1 = pk1 * u,  pk_c0 = pk0 * u */
    rvv_poly_mul_mod_inpl(pk_c1, ntt_u_e1_pte, n, mod);
    rvv_poly_mul_mod_inpl(pk_c0, ntt_u_e1_pte, n, mod);

    /* c1 = pk1*u + e1 */
    reduce_set_e_small(parms, e1, ntt_u_e1_pte);
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_u_e1_pte, tmp);
    rvv_poly_add_mod_inpl(pk_c1, ntt_u_e1_pte, n, mod);

    /* c0 = pk0*u + m + e0 */
    reduce_set_pte(parms, conj_vals_int, ntt_u_e1_pte);
    rvv_ntt_inpl(parms, ntt_roots, ntt_shoup, ntt_u_e1_pte, tmp);
    rvv_poly_add_mod_inpl(pk_c0, ntt_u_e1_pte, n, mod);
}
