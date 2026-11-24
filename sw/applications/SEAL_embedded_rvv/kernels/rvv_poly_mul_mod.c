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
 *
 * No masks (see rvv.h): the carry of s = a + b is min(a - min(s, a), 1), and
 * the final conditional subtraction is min(r, r - q).
 */
#include "rvv.h"

void rvv_poly_mul_mod_inpl(ZZ *a, const ZZ *b, size_t n, const Modulus *mod)
{
    const uint32_t q   = mod->value;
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
            "vminu.vv  v28, v24, v12\n"          /* carry = min(v12 - min(v24,v12),1) */
            "vsub.vv   v28, v12, v28\n"
            "vminu.vx  v28, v28, %[one]\n"
            "vadd.vv   v20, v20, v28\n"          /* v20 = middle_hw                   */
            /* hi * const_ratio */
            "vmul.vx   v16, v8, %[cr0]\n"        /* v16 = lo(hi*cr0)                  */
            "vmulhu.vx v12, v8, %[cr0]\n"        /* v12 = hi(hi*cr0)                  */
            "vadd.vv   v28, v24, v16\n"          /* v28 = middle_2_low                */
            "vminu.vv  v16, v28, v24\n"          /* carry = min(v24 - min(v28,v24),1) */
            "vsub.vv   v16, v24, v16\n"
            "vminu.vx  v16, v16, %[one]\n"
            "vadd.vv   v12, v12, v16\n"
            /* qhat = lo(hi*cr1) + middle_hw + hi(hi*cr0) + carries */
            "vmul.vx   v28, v8, %[cr1]\n"
            "vadd.vv   v28, v28, v20\n"
            "vadd.vv   v28, v28, v12\n"
            /* r = lo - qhat*q, then one conditional subtraction */
            "vmul.vx   v28, v28, %[q]\n"
            "vsub.vv   v28, v4, v28\n"           /* r in [0, 2q)                      */
            "vsub.vx   v24, v28, %[q]\n"
            "vminu.vv  v28, v28, v24\n"          /* r mod q                           */
            "vse32.v   v28, (%[a])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [a] "r"(a), [b] "r"(b), [q] "r"(q), [cr0] "r"(cr0), [cr1] "r"(cr1),
              [one] "r"(1u)
            : RVV_CLOBBER_ALL, "memory");
        a += vl;
        b += vl;
        n -= vl;
    }
}
