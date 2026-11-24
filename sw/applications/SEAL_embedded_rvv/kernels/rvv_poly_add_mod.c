/**
 * @file rvv_poly_add_mod.c
 * @brief p1 = p1 + p2 mod q.  RVV version of poly_add_mod_inpl().
 */
#include "rvv.h"

void rvv_poly_add_mod_inpl(ZZ *p1, const ZZ *p2, size_t n, const Modulus *mod)
{
    const uint32_t q = mod->value;
    size_t vl;

    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli   %[vl], %[n], " RVV_E32 "\n"
            "vle32.v   v8,  (%[a])\n"            /* v8  = a                       */
            "vle32.v   v16, (%[b])\n"            /* v16 = b                       */
            "vadd.vv   v8,  v8, v16\n"           /* s   = a + b         (< 2q)    */
            "vsub.vx   v16, v8, %[q]\n"          /* s - q (wraps if s < q)        */
            "vminu.vv  v8,  v8, v16\n"           /* min(s, s - q) = s mod q       */
            "vse32.v   v8,  (%[a])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [a] "r"(p1), [b] "r"(p2), [q] "r"(q)
            : RVV_CLOBBER_ALL, "memory");
        p1 += vl;
        p2 += vl;
        n -= vl;
    }
}
