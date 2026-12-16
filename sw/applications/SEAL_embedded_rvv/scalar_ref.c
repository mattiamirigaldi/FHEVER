/**
 * @file scalar_ref.c
 * @brief Scalar reference functions (see scalar_ref.h). Compiled with the
 *        project's default -O2: do NOT add an optimize pragma here.
 */
#include "scalar_ref.h"

#include <math.h>

#include "fft.h"
#include "ntt.h"
#include "polymodarith.h"

__attribute__((noinline)) void ref_poly_add_mod_inpl(ZZ *p1, const ZZ *p2, size_t n,
                                                     const Modulus *mod)
{
    poly_add_mod_inpl(p1, p2, n, mod);
}

__attribute__((noinline)) void ref_poly_neg_mod_inpl(ZZ *p1, size_t n, const Modulus *mod)
{
    poly_neg_mod_inpl(p1, n, mod);
}

__attribute__((noinline)) void ref_poly_mul_mod_inpl(ZZ *a, const ZZ *b, size_t n,
                                                     const Modulus *mod)
{
    poly_mult_mod_ntt_form_inpl(a, b, n, mod);
}

__attribute__((noinline)) void ref_poly_mul_mod_shoup_inpl(ZZ *w, const ZZ *w_shoup, const ZZ *x,
                                                           size_t n, const Modulus *mod)
{
    const uint32_t q = mod->value;
    for (size_t i = 0; i < n; i++)
    {
        const uint32_t qhat = (uint32_t)(((uint64_t)x[i] * w_shoup[i]) >> 32);
        const uint32_t r    = w[i] * x[i] - qhat * q; /* in [0, 2q) */
        w[i]                = (r >= q) ? r - q : r;
    }
}

__attribute__((noinline)) void ref_ntt_shoup_table(const ZZ *roots, ZZ *shoup, size_t n,
                                                   const Modulus *mod)
{
    const uint64_t q = mod->value;
    for (size_t i = 0; i < n; i++) shoup[i] = (ZZ)((((uint64_t)roots[i]) << 32) / q);
}

/* ---------------------------------------------------------------------------
 * SEAL-Embedded fast NTT mode. ntt_lazy_inpl() below is copied unchanged from
 * sw/SEAL_embedded/lib/ntt.c (#ifdef SE_NTT_FAST); the final loop is the
 * reduction ntt_inpl() applies after it in that mode.
 * ------------------------------------------------------------------------- */
static void ntt_lazy_inpl(const Parms *parms, const MUMO *ntt_fast_roots, ZZ *vec)
{
    se_assert(parms && ntt_fast_roots && vec);
    size_t n     = parms->coeff_count;
    Modulus *mod = parms->curr_modulus;
    ZZ two_q     = mod->value << 1;

    size_t h  = 1;
    size_t tt = n / 2;

    for (int i = 0; i < parms->logn; i++, h *= 2, tt /= 2)  // Rounds
    {
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // Groups
        {
            const MUMO *s = &(ntt_fast_roots[h + j]);

            for (size_t k = kstart; k < (kstart + tt); k++)  // Pairs
            {
                ZZ val1 = vec[k];
                ZZ val2 = vec[k + tt];

                ZZ u = val1 - (two_q & (ZZ)(-(ZZsign)(val1 >= two_q)));
                ZZ v = mul_mod_mumo_lazy(val2, s, mod);

                // -- We know these will not generate carries/overflows
                vec[k]      = u + v;
                vec[k + tt] = u + two_q - v;
            }
        }
    }
}

__attribute__((noinline)) void ref_ntt_fast_inpl(const Parms *parms, const MUMO *ntt_fast_roots,
                                                 ZZ *vec)
{
    ntt_lazy_inpl(parms, ntt_fast_roots, vec);

    // -- As in ntt_inpl() with SE_NTT_FAST: coefficients are in [0, 4q)
    ZZ q     = parms->curr_modulus->value;
    ZZ two_q = q << 1;
    for (size_t i = 0; i < parms->coeff_count; i++)
    {
        if (vec[i] >= two_q) vec[i] -= two_q;
        if (vec[i] >= q) vec[i] -= q;
    }
}

void ref_ntt_fast_table(const ZZ *roots, const ZZ *shoup, MUMO *fast_roots, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        fast_roots[i].operand  = roots[i];
        fast_roots[i].quotient = shoup[i];
    }
}

/* ---------------------------------------------------------------------------
 * Encoding (ckks_encode_base, ckks_common.c) split into its steps, for the
 * scalar profile (bench_profile.c). Each function is the corresponding part of
 * ckks_encode_base() copied unchanged (the library keeps them inside that
 * function); the IFFT and the root-table copy are the library's own
 * ifft_inpl() and load_ifft_roots().
 * ------------------------------------------------------------------------- */
static const double MAX_INT_64_DOUBLE = (double)(0x7FFFFFFFFFFFFFFFULL); /* as ckks_common.c */

__attribute__((noinline)) void ref_encode_place(const flpt *values, size_t values_len,
                                                const uint16_t *index_map, size_t n,
                                                double complex *conj_vals)
{
    size_t slot_count = n / 2;
    for (size_t i = 0; i < values_len; i++)
    {
        uint16_t index1_rev   = index_map[i];
        uint16_t index2_rev   = index_map[i + slot_count];
        double complex val    = (double complex)_complex((double)values[i], (double)0);
        conj_vals[index1_rev] = val;
        conj_vals[index2_rev] = val;
    }
}

__attribute__((noinline)) bool ref_encode_scale_round(const Parms *parms, double complex *conj_vals)
{
    size_t n                = parms->coeff_count;
    double n_inv            = parms->scale / (double)n;
    int64_t *conj_vals_int  = (int64_t *)conj_vals;
    for (size_t i = 0; i < n; i++)
    {
        double coeff = round(se_creal(conj_vals[i]) * n_inv);
        if (fabs(coeff) > MAX_INT_64_DOUBLE) return false;
        conj_vals_int[i] = (int64_t)(coeff);
    }
    return true;
}
