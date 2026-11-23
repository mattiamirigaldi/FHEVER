/**
 * @file rvv_poly_add_mod.c
 * @brief p1 = p1 + p2 mod q.  RVV version of poly_add_mod_inpl().
 */
#include "rvv.h"

void rvv_poly_add_mod_inpl(ZZ *p1, const ZZ *p2, size_t n, const Modulus *mod)
{
    const uint32_t q   = mod->value;
    const uint32_t qm1 = q - 1;
    size_t vl;

    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli   %[vl], %[n], " RVV_E32 "\n"
            "vle32.v   v8,  (%[a])\n"            /* v8  = a                       */
            "vle32.v   v16, (%[b])\n"            /* v16 = b                       */
            "vadd.vv   v8,  v8, v16\n"           /* v8  = a + b         (< 2q)    */
            "vmsgtu.vx v0,  v8, %[qm1]\n"        /* v0  = (a + b >= q)            */
            "vsub.vx   v8,  v8, %[q], v0.t\n"    /* v8 -= q where v0              */
            "vse32.v   v8,  (%[a])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [a] "r"(p1), [b] "r"(p2), [q] "r"(q), [qm1] "r"(qm1)
            : RVV_CLOBBER_ALL, "memory");
        p1 += vl;
        p2 += vl;
        n -= vl;
    }
}
