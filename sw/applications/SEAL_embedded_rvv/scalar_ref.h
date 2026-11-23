/**
 * @file scalar_ref.h
 * @brief Out-of-line wrappers around the scalar SEAL-Embedded primitives that
 *        are defined `static inline` in the library headers.
 *
 * Why: the benchmark harness files are compiled with -Os (code space is
 * limited to 64 KB). If they called the static inline library functions
 * directly, the scalar baseline would be compiled with -Os too. These wrappers
 * live in scalar_ref.c, which uses the project's normal -O2, and are noinline,
 * so the scalar code measured is exactly the library code at -O2. The RVV
 * kernels are separate functions too, so both sides pay the same call cost.
 */
#ifndef SCALAR_REF_H
#define SCALAR_REF_H

#include <stddef.h>
#include <stdint.h>

#include "defines.h"
#include "modulus.h"

void ref_poly_add_mod_inpl(ZZ *p1, const ZZ *p2, size_t n, const Modulus *mod);
void ref_poly_neg_mod_inpl(ZZ *p1, size_t n, const Modulus *mod);
void ref_poly_mul_mod_inpl(ZZ *a, const ZZ *b, size_t n, const Modulus *mod);

/* Shoup table with the straightforward 64-bit division (reference for
   rvv_ntt_shoup_table). */
void ref_ntt_shoup_table(const ZZ *roots, ZZ *shoup, size_t n, const Modulus *mod);

#endif /* SCALAR_REF_H */
