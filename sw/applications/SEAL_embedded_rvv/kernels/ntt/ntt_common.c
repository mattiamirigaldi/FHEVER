/**
 * @file ntt_common.c
 * @brief Helpers shared by the KL NTT variants: Shoup table, vector copy.
 */
#include "rvv.h"

void rvv_ntt_shoup_table(const ZZ *roots, ZZ *shoup, size_t n, const Modulus *mod)
{
    /* shoup = floor(w * 2^32 / q) without a division:
     *   e = floor(w * const_ratio / 2^32) = hi(w*cr0) + w*cr1  (exact, fits in 32 bit)
     *   e is floor(w*2^32/q) or one less; r = w*2^32 - e*q = -(e*q) mod 2^32 tells
     *   which: if r >= q, add one. With r < 2q < 2^32 and q < 2^31, the top bit of
     *   r - q is 1 exactly when r < q, so e += 1 - ((r - q) >> 31). */
    const uint32_t q   = mod->value;
    const uint32_t cr0 = mod->const_ratio[0];
    const uint32_t cr1 = mod->const_ratio[1];
    size_t vl;

    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli   %[vl], %[n], " RVV_E32 "\n"
            "vle32.v   v4,  (%[w])\n"
            "vmulhu.vx v8,  v4, %[cr0]\n"
            "vmul.vx   v12, v4, %[cr1]\n"
            "vadd.vv   v8,  v8, v12\n"           /* e                         */
            "vmul.vx   v12, v8, %[q]\n"          /* e*q mod 2^32              */
            "vrsub.vx  v12, v12, zero\n"         /* r = -(e*q) mod 2^32       */
            "vsub.vx   v12, v12, %[q]\n"         /* r - q                     */
            "vsrl.vi   v12, v12, 31\n"           /* 1 if r < q, else 0        */
            "vrsub.vi  v12, v12, 1\n"            /* 1 if r >= q, else 0       */
            "vadd.vv   v8,  v8, v12\n"
            "vse32.v   v8,  (%[s])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [w] "r"(roots), [s] "r"(shoup), [q] "r"(q), [cr0] "r"(cr0),
              [cr1] "r"(cr1)
            : RVV_CLOBBER_ALL, "memory");
        roots += vl;
        shoup += vl;
        n -= vl;
    }
}

void rvv_ntt_copy(ZZ *dst, const ZZ *src, size_t n)
{
    size_t vl;
    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli %[vl], %[n], " RVV_E32 "\n"
            "vle32.v v8, (%[s])\n"
            "vse32.v v8, (%[d])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [s] "r"(src), [d] "r"(dst)
            : RVV_CLOBBER_ALL, "memory");
        src += vl;
        dst += vl;
        n -= vl;
    }
}
