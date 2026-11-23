/**
 * @file rvv_poly_mul_mod.c
 * @brief a = a * b mod q.  RVV version of poly_mult_mod_ntt_form_inpl().
 *
 * Same Barrett reduction as SEAL-Embedded's barrett_reduce_wide() with
 * const_ratio = floor(2^64 / q) = (cr1 : cr0):
 *
 *   x      = a * b                       (64 bit: hi : lo)
 *   qhat   = floor(x * const_ratio / 2^64)   (approximate quotient)
 *   r      = lo - qhat * q   (mod 2^32)  in [0, 2q)
 *   r      = r >= q ? r - q : r
 *
 * The 128-bit product x * const_ratio is built from 32x32 multiplications
 * (vmul = low half, vmulhu = high half) with explicit carry propagation, as
 * in the scalar code.
 */
#include "rvv.h"

void rvv_poly_mul_mod_inpl(ZZ *a, const ZZ *b, size_t n, const Modulus *mod)
{
    const uint32_t q   = mod->value;
    const uint32_t qm1 = q - 1;
    const uint32_t cr0 = mod->const_ratio[0];
    const uint32_t cr1 = mod->const_ratio[1];
    size_t vl;

    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli   %[vl], %[n], " RVV_E32 "\n"
            "vle32.v   v12, (%[a])\n"
            "vle32.v   v16, (%[b])\n"
            /* x = a * b */
            "vmul.vv   v4,  v12, v16\n"          /* v4  = lo                          */
            "vmulhu.vv v8,  v12, v16\n"          /* v8  = hi                          */
            /* lo * const_ratio */
            "vmulhu.vx v12, v4, %[cr0]\n"        /* v12 = hi(lo*cr0)       (right_hw) */
            "vmul.vx   v16, v4, %[cr1]\n"        /* v16 = lo(lo*cr1)                  */
            "vmulhu.vx v20, v4, %[cr1]\n"        /* v20 = hi(lo*cr1)                  */
            "vadd.vv   v24, v12, v16\n"          /* v24 = middle_low                  */
            "vmsgtu.vv v0,  v12, v24\n"          /* carry                             */
            "vadd.vi   v20, v20, 1, v0.t\n"      /* v20 = middle_hw                   */
            /* hi * const_ratio */
            "vmul.vx   v16, v8, %[cr0]\n"        /* v16 = lo(hi*cr0)                  */
            "vmulhu.vx v12, v8, %[cr0]\n"        /* v12 = hi(hi*cr0)                  */
            "vadd.vv   v28, v24, v16\n"          /* v28 = middle_2_low                */
            "vmsgtu.vv v0,  v24, v28\n"          /* carry                             */
            "vadd.vi   v12, v12, 1, v0.t\n"
            /* qhat = lo(hi*cr1) + middle_hw + hi(hi*cr0) + carries */
            "vmul.vx   v28, v8, %[cr1]\n"
            "vadd.vv   v28, v28, v20\n"
            "vadd.vv   v28, v28, v12\n"
            /* r = lo - qhat*q, then one conditional subtraction */
            "vmul.vx   v28, v28, %[q]\n"
            "vsub.vv   v28, v4, v28\n"
            "vmsgtu.vx v0,  v28, %[qm1]\n"
            "vsub.vx   v28, v28, %[q], v0.t\n"
            "vse32.v   v28, (%[a])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [a] "r"(a), [b] "r"(b), [q] "r"(q), [qm1] "r"(qm1), [cr0] "r"(cr0),
              [cr1] "r"(cr1)
            : RVV_CLOBBER_ALL, "memory");
        a += vl;
        b += vl;
        n -= vl;
    }
}
