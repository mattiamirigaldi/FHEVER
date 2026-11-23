/**
 * @file scalar_ref.c
 * @brief Scalar reference functions (see scalar_ref.h). Compiled with the
 *        project's default -O2: do NOT add an optimize pragma here.
 */
#include "scalar_ref.h"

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

__attribute__((noinline)) void ref_ntt_shoup_table(const ZZ *roots, ZZ *shoup, size_t n,
                                                   const Modulus *mod)
{
    const uint64_t q = mod->value;
    for (size_t i = 0; i < n; i++) shoup[i] = (ZZ)((((uint64_t)roots[i]) << 32) / q);
}
