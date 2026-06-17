#include "kernels.h"
#include "csr.h"
#include "../../SEAL_embedded/lib/parameters.h"     // per Parms
#include "../../SEAL_embedded/lib/ntt.h"            // per ntt_inpl()
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per mul_mod()
#include <stdint.h>
#include <stddef.h>

#define VRF_BASE_ADDR   0x00070000u
#define VLEN_BYTES      512u
#define VREG_WORDS      128u

#define VRF_REG_ADDR(vreg) ((volatile uint32_t *)(VRF_BASE_ADDR + ((vreg) * VLEN_BYTES)))


/////////////// ROOT SHOUP
/*
static inline uint32_t shoup_precompute_u32(uint32_t w, uint32_t q) {
    return (uint32_t)((((uint64_t)w) << 32) / q);
}
void generate_omegaTable_shoup_u32(const uint32_t *omegaTable, uint32_t *omegaTableShoup, size_t n, const Parms *parms) {
    uint32_t q = parms->curr_modulus->value;

    for (size_t i = 0; i < n; i++) {
        omegaTableShoup[i] = shoup_precompute_u32(omegaTable[i], q);
    }
}
*/





///////////////////////////////////////////////////////////////////////////////////////////////////////
////                                                                                               ////
////                                   SCALARE SEAL                                                ////
////                                                                                               ////
///////////////////////////////////////////////////////////////////////////////////////////////////////
// SEAL NTT COOLEY TUKEY (golden model):
__attribute__((noinline)) void profile_SEAL_ntt_inpl(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec)
{
    ntt_inpl(parms, ntt_roots, vec);
    return;
}





///////////////////////////////////////////////////////////////////////////////////////////////////////
////                                                                                               ////
////                                   SCALARE                                                     ////
////                                                                                               ////
///////////////////////////////////////////////////////////////////////////////////////////////////////
static inline uint32_t add_mod_u32(uint32_t a, uint32_t b, uint32_t q) {
    uint32_t r = a + b;
    if (r >= q || r < a) {
        r -= q;
    }
    return r;
}
static inline uint32_t sub_mod_u32(uint32_t a, uint32_t b, uint32_t q) {
    return (a >= b) ? (a - b) : (a + q - b);
}
static inline uint32_t mul_mod_u32(uint32_t a, uint32_t b, uint32_t q) {
    return (uint32_t)(((uint64_t)a * (uint64_t)b) % q);
}
static inline uint32_t mul_mod_shoup_scalare(uint32_t x, uint32_t w, uint32_t w_shoup, uint32_t q) {
    uint32_t x0 = x & 0xFFFFu;
    uint32_t x1 = x >> 16;
    uint32_t s0 = w_shoup & 0xFFFFu;
    uint32_t s1 = w_shoup >> 16;
    uint32_t p0 = x0 * s0;
    uint32_t p1 = x0 * s1;
    uint32_t p2 = x1 * s0;
    uint32_t p3 = x1 * s1;
    uint32_t carry = (p0 >> 16) + (p1 & 0xFFFFu) + (p2 & 0xFFFFu);
    uint32_t qhat = p3 + (p1 >> 16) + (p2 >> 16) + (carry >> 16);
    uint32_t y1 = x * w;
    uint32_t y2 = qhat * q;
    uint32_t z = y1 - y2;
    if (z >= q) {
        z -= q;
    }
    return z;
    /* SCRITTA COME SUL PAPER MA PRODUCE VALORI MAGGIORI DI MOD_Q 
    // PERCHè' SE FACCIO * e poi >> 32 (nel calcolare qhat) ottengo un risultato sbagliato (anche se non dovrei perchè è l'operazione giusta)
    uint32_t qhat = (uint32_t)(((uint64_t)x * (uint64_t)w_shoup) >> 32);
    uint32_t y1 = (uint32_t)((uint64_t)x * (uint64_t)w);
    uint32_t y2 = (uint32_t)((uint64_t)qhat * (uint64_t)q);
    uint32_t z = y1 - y2;   // sottrazione modulo 2^32
    if (z >= q) {
        z -= q;
    }
    return z;
    */
}

// BUTTERFLY KORN-LAMBIOTTE:
static inline void butterfly_kl(uint32_t u, uint32_t v, uint32_t w, uint32_t q, uint32_t *r1, uint32_t *r2) {
    uint32_t t = mul_mod_u32(v, w, q);
    *r1 = add_mod_u32(u, t, q);
    *r2 = sub_mod_u32(u, t, q);  
}
// BUTTERFLY KORN-LAMBIOTTE CON SOTTOFUNZIONI SEAL:
static inline void butterfly_kl_seal(uint32_t u, uint32_t v, uint32_t w, const Modulus *q, uint32_t *r1, uint32_t *r2) {
    uint32_t t = mul_mod(v, w, q);
    *r1 = add_mod(u, t, q);
    *r2 = sub_mod(u, t, q);   
}

// BUTTERFLY KORN-LAMBIOTTE CON MUL SHOUP:
static inline void butterfly_kl_shoup(uint32_t u, uint32_t v, uint32_t w, uint32_t w_shoup, const Modulus *mod, uint32_t *r1, uint32_t *r2) {
    uint32_t q = mod->value;
    uint32_t t = mul_mod_shoup_scalare(v, w, w_shoup, q);
    // IF PER DEBUG PER CAPIRE SE MUL MOD SHOUP PRODUCE VALORI NEL RANGE [0; q)
    if (t >= q) {
        uint32_t qhat = (uint32_t)(((uint64_t)v * (uint64_t)w_shoup) >> 32);
        uint32_t y1 = (uint32_t)((uint64_t)v * (uint64_t)w);
        uint32_t y2 = (uint32_t)((uint64_t)qhat * (uint64_t)q);
        uint32_t z  = y1 - y2;
        printf("ERRORE T\n");
        printf("v=%u w=%u w_shoup=%u q=%u\n", v, w, w_shoup, q);
        printf("qhat=%u y1=%u y2=%u z=%u t=%u\n", qhat, y1, y2, z, t);
        while (1);
    }
    *r1 = add_mod(u, t, mod);
    *r2 = sub_mod(u, t, mod);    
}

// SWAP X AND Y:
static inline void swap_ptr_u32(uint32_t **a, uint32_t **b) {
    uint32_t *tmp = *a;
    *a = *b;
    *b = tmp;
}


// NTT KORN LAMBIOTTE: fedele alla vettoriale
void ntt_korn_lambiotte(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, uint32_t q) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;

    for (size_t i = 0; i < n; i++) {
        x[i] = input[i];
    }

    size_t m = 1;

    /*
     * ============================================================
     * A) Stage: m = 1
     * KL_STANDARD_LOOP(x, broadcast(omegaTable[1]))
     * ============================================================
     */
    {
        uint32_t w = omegaTable[1];

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {

                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;

                if (in_v >= p || out_r + 1 >= p) {
                    break;
                }

                uint32_t u = x[in_u];
                uint32_t v = x[in_v];

                uint32_t r1, r2;
                butterfly_kl(u, v, w, q, &r1, &r2);

                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }

    /*
     * ============================================================
     * B) Stages: 1 < m < vector_length
     *
     * while m < vector_length:
     *     W <- omegaTable[m]
     *     KL_STANDARD_LOOP(x, W)
     *     m = 2m
     * ============================================================
     */
    while (m < vector_length && m < p) {

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {

                size_t root_idx = m + (lane % m);

                uint32_t w = omegaTable[root_idx];

                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;
                if (in_v >= p  || out_r + 1 >= p) {
                    break;
                }

                uint32_t u = x[in_u];
                uint32_t v = x[in_v];

                uint32_t r1, r2;
                butterfly_kl(u, v, w, q, &r1, &r2);

                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }

    /*
     * ============================================================
     * C) Stages: vector_length <= m < p
     *
     * while m < p:
     *     for i = 0 to m/vector_length - 1:
     *         index = i * vector_length
     *         W <- omegaTable[index + m]
     *         for j = 0 to p/(2m) - 1:
     *             U <- x[index + j*m]
     *             V <- x[index + j*m + p/2]
     *             y[(index + j*m)<<1 :: 2]     <- R1
     *             y[((index + j*m)<<1)+1 :: 2] <- R2
     *     SWAP ARRAYS(x,y)
     *     m = 2m
     * ============================================================
     */
    while (m < p) {

        for (size_t i = 0; i < m / vector_length; i++) {

            size_t index = i * vector_length;

            for (size_t j = 0; j < p / (2 * m); j++) {

                for (size_t lane = 0; lane < vector_length; lane++) {

                    size_t root_idx = m + index + lane;

                    uint32_t w = omegaTable[root_idx];

                    size_t in_u = index + lane + j * m;
                    size_t in_v = index + lane + j * m + (p >> 1);

                    size_t out_r = (index + lane + j * m) << 1;

                    if (in_v >= p  || out_r + 1 >= p) {
                        break;
                    }

                    uint32_t u = x[in_u];
                    uint32_t v = x[in_v];

                    uint32_t r1, r2;
                    butterfly_kl(u, v, w, q, &r1, &r2);

                    y[out_r]     = r1;
                    y[out_r + 1] = r2;
                }
            }
        }
        swap_ptr_u32(&x, &y);
        m <<= 1;
    }

    /*
     * Se il risultato finale è in tmp, lo ricopio in output.
     */
    if (x != output) {
        for (size_t i = 0; i < n; i++) {
            output[i] = x[i];
        }
    }
}
// NTT KORN LAMBIOTTE CON SOTTOFUNZIONI SEAL: fedele alla vettoriale 
void ntt_korn_lambiotte_seal(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Modulus *q) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;

    for (size_t i = 0; i < n; i++) {
        x[i] = input[i];
    }

    size_t m = 1;

    /*
     * ============================================================
     * A) Stage: m = 1
     * KL_STANDARD_LOOP(x, broadcast(omegaTable[1]))
     * ============================================================
     */
    {
        uint32_t w = omegaTable[1];

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {

                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;

                if (in_v >= p || out_r + 1 >= p) {
                    break;
                }

                uint32_t u = x[in_u];
                uint32_t v = x[in_v];

                uint32_t r1, r2;
                butterfly_kl_seal(u, v, w, q, &r1, &r2);

                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }

    /*
     * ============================================================
     * B) Stages: 1 < m < vector_length
     *
     * while m < vector_length:
     *     W <- omegaTable[m]
     *     KL_STANDARD_LOOP(x, W)
     *     m = 2m
     * ============================================================
     */
    while (m < vector_length && m < p) {

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {

                size_t root_idx = m + (lane % m);

                uint32_t w = omegaTable[root_idx];

                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;
                if (in_v >= p  || out_r + 1 >= p) {
                    break;
                }

                uint32_t u = x[in_u];
                uint32_t v = x[in_v];

                uint32_t r1, r2;
                butterfly_kl_seal(u, v, w, q, &r1, &r2);

                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }

    /*
     * ============================================================
     * C) Stages: vector_length <= m < p
     *
     * while m < p:
     *     for i = 0 to m/vector_length - 1:
     *         index = i * vector_length
     *         W <- omegaTable[index + m]
     *         for j = 0 to p/(2m) - 1:
     *             U <- x[index + j*m]
     *             V <- x[index + j*m + p/2]
     *             y[(index + j*m)<<1 :: 2]     <- R1
     *             y[((index + j*m)<<1)+1 :: 2] <- R2
     *     SWAP ARRAYS(x,y)
     *     m = 2m
     * ============================================================
     */
    while (m < p) {

        for (size_t i = 0; i < m / vector_length; i++) {

            size_t index = i * vector_length;

            for (size_t j = 0; j < p / (2 * m); j++) {

                for (size_t lane = 0; lane < vector_length; lane++) {

                    size_t root_idx = m + index + lane;

                    uint32_t w = omegaTable[root_idx];

                    size_t in_u = index + lane + j * m;
                    size_t in_v = index + lane + j * m + (p >> 1);

                    size_t out_r = (index + lane + j * m) << 1;

                    if (in_v >= p  || out_r + 1 >= p) {
                        break;
                    }

                    uint32_t u = x[in_u];
                    uint32_t v = x[in_v];

                    uint32_t r1, r2;
                    butterfly_kl_seal(u, v, w, q, &r1, &r2);

                    y[out_r]     = r1;
                    y[out_r + 1] = r2;
                }
            }
        }
        swap_ptr_u32(&x, &y);
        m <<= 1;
    }

    /*
     * Se il risultato finale è in tmp, lo ricopio in output.
     */
    if (x != output) {
        for (size_t i = 0; i < n; i++) {
            output[i] = x[i];
        }
    }
}





///////////////////////////////////////////////////////////////////////////////////////////////////////
////                                                                                               ////
////                                 VETTORIALE                                                    ////
////                                                                                               ////
///////////////////////////////////////////////////////////////////////////////////////////////////////
// NTT KL VETTORIALE: fedele al paper
void cve2_ntt_korn_lambiotte(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;
    int m = 1;

    uint32_t w;
    uint32_t q = parms->curr_modulus->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;


    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"                     // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m1\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;

   

    
    // STAGE A:
    w = omegaTable[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {
        size_t n_remaining = vector_length;

        asm volatile(
            "vsetvli t3, %[n_remaining], e32, m1\n"
            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v2, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2+1, i/2+p/2+2, ..., i/2+p/2+127]
            
            // BROADCAST w: non lo faccio così uso istruz vx

            // BUTTERFLY:
            // 1) MUL MOD:      T = V * W   mod q
            // 1.1) MUL WIDE:
            "vmul.vx v1, v2, %[w]\n"      // v1 = 32LSB( a*b )   diventa input_0 nella barett
            "vmulhu.vx v2, v2, %[w]\n"    // v2 = 32MSB( a*b )   diventa input_1 nella barrett
            // 1.2) BARRETT:
            // ROUND 1:
            "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
            "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
            "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
            "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
            "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
            "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
            // ROUND 2:
            "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
            "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
            "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
            "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
            "vadd.vv v6, v3, v0\n"                  // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
            "vmul.vx v7, v2, %[const_ratio_1]\n"    // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
            "vadd.vv v7, v7, v5\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
            "vadd.vv v7, v7, v6\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
            // BARRETT SUBTRACTION:
            "vmul.vx v7, v7, %[q]\n"                // v11 = tmp = 32LSB( tmp * q )
            "vsub.vv v7, v7, v1\n"                  // v11 = tmp = input_0 - tmp
            // SHIFT RESULT ( su tmp = v11 ):
            "vmsgtu.vx v0, v7, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                    // v0[i] = 0                             se v11[i] <= q-1                                      
            "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                    // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
            "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                    // v2[i] = q & v1 = q & 0x00000000 = 0                                  
            "vsub.vv v3, v2, v7\n"                  // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                    // v3[i] = v11 - v2 =  a[i]-0 = a[i]
                                                    
            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v1, (t4)\n"            // v1 = U = x[i/2, i/2+1, i/2+2, ..., i/2+127]
                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U

            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v5, v0, x0\n"
            "vand.vx v2, v5, %[q]\n" 
            "vsub.vv v2, v2, v4\n"          // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q          

            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v3, v1\n"      // mask = T > U
            "vsub.vv  v4, v3, v1\n"       // v4 = U - T
            "vsub.vx  v5, v0, x0\n"       // v5 = 0 - mask
            "vand.vx  v5, v5, %[q]\n"     // v5 = q se T > U, altrimenti 0
            "vadd.vv  v4, v4, v5\n"       // v4 = R2
            // 3) SUB MOD:         r2 = u - t mod q
            // 3.1) NEG MOD di T rispetto a q:
            //"vmsgtu.vx v0, v3, x0\n"
            //"vsub.vx v4, v0, x0\n"
            //"vsub.vx v5, v1, %[q]\n"
            //"vand.vv v4, v4, v5\n"           // v4 = -T
            // 3.2) ADD MOD tra U e neg(T):
            //"vadd.vv v4, v1, v4\n"
            //"vmsgtu.vx v0, v4, %[q_meno1]\n"
            //"vsub.vx v5, v0, x0\n"
            //"vand.vx v5, v5, %[q]\n" 
            //"vsub.vv v4, v1, v5\n"        // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
        
            
            // STRIDED STORE (stride = 2)
            "slli t6, %[i], 2\n"                    // t6      = i * 4 byte
            "add  t6, %[y], t6\n"                   // t6      = & y[i]
            "vsse32.v v2, (t6), %[stride]\n"        // y[i + 2k] = R1
            "addi t6, t6, 4\n"
            "vsse32.v v4, (t6), %[stride]\n"        // y[i + 1 + 2k] = R2
            
            :
            : [x] "r"(x), [y] "r"(y), [i] "r"(i), [n_remaining] "r"(n_remaining), [w] "r"(w), 
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1), 
              [stride] "r"(8)   // stride 2 * 4 byte
            : "t3","t4","t5","t6","v0","v1","v2","v3","v4","v5","v6","v7","memory"
        );
    }
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;





    // STAGE "B":
    m = 2;
    while (m < vector_length) {

        uint32_t w_vec[vector_length];
        for (size_t k = 0; k < vector_length; k++) {
            w_vec[k] = omegaTable[m + (k % m)];
        }

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            size_t remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;

            while (remaining > 0) {

                asm volatile(
                    "vsetvli t0, %[rem], e32, m1\n"
                    // LOAD V, W:
                    "vle32.v v3, (%[v])\n"          // v3[i] = V
                    "vle32.v v4, (%[w])\n"          // v4[i] = W

                    // BUTTERFLY:
                    // 1) MUL MOD:      T = V * W   mod q
                    // 1.1) MUL WIDE:
                    "vmul.vv v1, v3, v4\n"      // v1 = 32LSB( a*b )   diventa input_0 nella barett
                    "vmulhu.vv v2, v3, v4\n"    // v2 = 32MSB( a*b )   diventa input_1 nella barrett
                    // 1.2) BARRETT:
                    // ROUND 1:
                    "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
                    "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
                    "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
                    "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
                    "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
                    "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
                    // ROUND 2:
                    "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                    "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                    "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
                    "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
                    "vadd.vv v6, v3, v0\n"                  // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                    "vmul.vx v7, v2, %[const_ratio_1]\n"    // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
                    "vadd.vv v7, v7, v5\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                    "vadd.vv v7, v7, v6\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                    // BARRETT SUBTRACTION:
                    "vmul.vx v7, v7, %[q]\n"                // v11 = tmp = 32LSB( tmp * q )
                    "vsub.vv v7, v7, v1\n"                  // v11 = tmp = input_0 - tmp
                    // SHIFT RESULT ( su tmp = v11 ):
                    "vmsgtu.vx v0, v7, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                            // v0[i] = 0                             se v11[i] <= q-1                                      
                    "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                            // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                    "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                            // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                    "vsub.vv v3, v2, v7\n"                  // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                            // v3[i] = v11 - v2 =  a[i]-0 = a[i]


                    // LOAD U
                    "vle32.v v1, (%[u])\n"                  // FIN QUI:
                                                            // v3[i] = T  = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    "vsub.vx v5, v0, x0\n"
                    "vand.vx v2, v5, %[q]\n" 
                    "vsub.vv v2, v2, v4\n"                  // FIN QUI:
                                                            // v3[i] = T  = V * W   mod q
                                                            // v1[i] = U
                                                            // v2[i] = R1 = U + T mod q
                                                   
                    // BUTTERFLY:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"      // mask = T > U
                    "vsub.vv  v4, v3, v1\n"       // v4 = U - T
                    "vsub.vx  v5, v0, x0\n"       // v5 = 0 - mask
                    "vand.vx  v5, v5, %[q]\n"     // v5 = q se T > U, altrimenti 0
                    "vadd.vv  v4, v4, v5\n"       // v4 = R2
                    // 3) SUB MOD:         r2 = u - t mod q
                    // 3.1) NEG MOD di T rispetto a q:
                    //"vmsgtu.vx v0, v3, x0\n"
                    //"vsub.vx v4, v0, x0\n"
                    //"vsub.vx v5, v1, %[q]\n"
                    //"vand.vv v4, v4, v5\n"           // v4 = -T
                    // 3.2) ADD MOD tra U e neg(T):
                    //"vadd.vv v4, v1, v4\n"
                    //"vmsgtu.vx v0, v4, %[q_meno1]\n"
                    //"vsub.vx v5, v0, x0\n"
                    //"vand.vx v5, v5, %[q]\n" 
                    //"vsub.vv v4, v1, v5\n"            // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U
                                                        // v2[i] = R1 = U + T mod q
                                                        // v4[i] = R2 = U - T mod q

                    // STORE:
                    "vsse32.v v2, (%[y]), %[stride]\n"
                    "addi t2, %[y], 4\n"
                    "vsse32.v v4, (t2), %[stride]\n"
                    

                    // AGGIORNAMENTO PUNTATORI:
                    "slli t2, t0, 3\n"        // vl * 8 byte
                    "slli t1, t0, 2\n"
                    "add %[u], %[u], t1\n"
                    "add %[v], %[v], t1\n"
                    "add %[w], %[w], t1\n"
                    "add %[y], %[y], t2\n"
                    "sub %[rem], %[rem], t0\n"

                    : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [y] "+r"(y_ptr), [rem] "+r"(remaining)
                    : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1),
                      [stride] "r"(8)   // stride 2 * 4 byte
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7","memory"
                );
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }




    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];

            for (size_t j = 0; j < n / (2 * m); j++) {
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vl], e32, m1\n"
                    // LOAD V, W:
                    "vle32.v v2, (%[v])\n"
                    "vle32.v v4, (%[w])\n"
  

                    // BUTTERFLY:
                    // 1) MUL MOD:      T = V * W   mod q
                    // 1.1) MUL WIDE:
                    "vmul.vv v1, v2, v4\n"      // v1 = 32LSB( a*b )   diventa input_0 nella barett
                    "vmulhu.vv v2, v2, v4\n"    // v2 = 32MSB( a*b )   diventa input_1 nella barrett
                    // 1.2) BARRETT:
                    // ROUND 1:
                    "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
                    "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
                    "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
                    "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
                    "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
                    "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
                    // ROUND 2:
                    "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                    "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                    "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
                    "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
                    "vadd.vv v6, v3, v0\n"                  // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                    "vmul.vx v7, v2, %[const_ratio_1]\n"    // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
                    "vadd.vv v7, v7, v5\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                    "vadd.vv v7, v7, v6\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                    // BARRETT SUBTRACTION:
                    "vmul.vx v7, v7, %[q]\n"                // v11 = tmp = 32LSB( tmp * q )
                    "vsub.vv v7, v7, v1\n"                  // v11 = tmp = input_0 - tmp
                    // SHIFT RESULT ( su tmp = v11 ):
                    "vmsgtu.vx v0, v7, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                            // v0[i] = 0                             se v11[i] <= q-1                                      
                    "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                            // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                    "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                            // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                    "vsub.vv v3, v2, v7\n"                  // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                            // v3[i] = v11 - v2 =  a[i]-0 = a[i]

                    // LOAD U:
                    "vle32.v v1, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    "vsub.vx v5, v0, x0\n"
                    "vand.vx v2, v5, %[q]\n" 
                    "vsub.vv v2, v2, v4\n"                  // FIN QUI:
                                                            // v3[i] = T  = V * W   mod q
                                                            // v1[i] = U
                                                            // v2[i] = R1 = U + T mod q
                                                    

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"      // mask = T > U
                    "vsub.vv  v4, v3, v1\n"       // v4 = U - T
                    "vsub.vx  v5, v0, x0\n"       // v5 = 0 - mask
                    "vand.vx  v5, v5, %[q]\n"     // v5 = q se T > U, altrimenti 0
                    "vadd.vv  v4, v4, v5\n"       // v4 = R2
                    // 3) SUB MOD:         r2 = u - t mod q
                    // 3.1) NEG MOD di T rispetto a q:
                    //"vmsgtu.vx v0, v3, x0\n"
                    //"vsub.vx v4, v0, x0\n"
                    //"vsub.vx v5, v1, %[q]\n"
                    //"vand.vv v4, v4, v5\n"           // v4 = -T
                    // 3.2) ADD MOD tra U e neg(T):
                    //"vadd.vv v4, v1, v4\n"
                    //"vmsgtu.vx v0, v4, %[q_meno1]\n"
                    //"vsub.vx v5, v0, x0\n"
                    //"vand.vx v5, v5, %[q]\n" 
                    //"vsub.vv v4, v1, v5\n"            // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U
                                                        // v2[i] = R1 = U + T mod q
                                                        // v4[i] = R2 = U - T mod q

                    
                    // STRIDED STORE (stride 2)
                    "li t1, 8\n"                    // stride = 2 * 4 byte
                    "vsse32.v v2, (%[y]), t1\n"     // y[2k]   = R1
                    "addi t2, %[y], 4\n"
                    "vsse32.v v4, (t2), t1\n"       // y[2k+i] = R2

                    :
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [q] "r"(q), [vl] "r"(vector_length),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );
            }
        }

        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }

    
    // Se il risultato finale è in tmp, lo ricopio in output
    if (x != output) {
        for (size_t i = 0; i < n; i++) {
            output[i] = x[i];
        }
    }
}




///////////////////////////////////////////////////////////////////////////////////////////////////////
////                                                                                               ////
////                                    IBRIDA                                                     ////
////                                                                                               ////
///////////////////////////////////////////////////////////////////////////////////////////////////////
__attribute__((noinline)) static void mul_mod_vx_to_v3(uint32_t w, const Modulus *q, size_t vl) {
    volatile uint32_t *v2 = VRF_REG_ADDR(2);  // registro vettoriale v2
    volatile uint32_t *v3 = VRF_REG_ADDR(3);  // registro vettoriale v3
    for (size_t k = 0; k < vl; k++) {
        v3[k] = mul_mod(v2[k], w, q);
    }
}

__attribute__((noinline)) static void mul_mod_v3v4_to_v3(const Modulus * q, size_t vl) {
    volatile uint32_t *v3 = VRF_REG_ADDR(3);  // registro vettoriale v3
    volatile uint32_t *v4 = VRF_REG_ADDR(4);  // registro vettoriale v4
    for (size_t k = 0; k < vl; k++) {
        v3[k] = mul_mod(v3[k], v4[k], q);
    }
}

__attribute__((noinline)) static void mul_mod_v2v4_to_v3(const Modulus * q, size_t vl) {
    volatile uint32_t *v2 = VRF_REG_ADDR(2);  // registro vettoriale v2
    volatile uint32_t *v3 = VRF_REG_ADDR(3);  // registro vettoriale v3
    volatile uint32_t *v4 = VRF_REG_ADDR(4);  // registro vettoriale v4
    for (size_t k = 0; k < vl; k++) {
        v3[k] = mul_mod(v2[k], v4[k], q);
    }
}

__attribute__((noinline)) static void strided_store_r1_r2_to_ram(uint32_t *y, size_t vl) {
    volatile uint32_t *r1 = VRF_REG_ADDR(2);  // R1
    volatile uint32_t *r2 = VRF_REG_ADDR(4);  // R2
    for (size_t k = 0; k < vl; k++) {
        y[2 * k]     = r1[k];  // R1
        y[2 * k + 1] = r2[k];  // R2
    }
}

void cve2_ntt_korn_lambiotte_mul_mod(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;
    int m = 1;
    uint32_t w;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;
    

    
    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"              // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m1\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;

    

    
    // STAGE "A":
    w = omegaTable[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {

        asm volatile(
            "vsetvli t0, %[vector_lenght], e32, m1\n"
            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v2, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2 +1, i/2+p/2 +2, ..., i/2+p/2 +127]
            
            :
            :  [x] "r"(x), [i] "r"(i), [vector_lenght] "r"(vector_length), [p_half] "r"(p >> 1)
            : "t0", "t5","v2","memory"
        );

        // BUTTERFLY:
        // 1) MUL MOD:      T = V * W   mod q
        mul_mod_vx_to_v3(w, mod, vector_length);              
    
        // BUTTERFLY:
        asm volatile (
            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v1, (t4)\n"            // v1 = U = x[i/2, i/2 +1, i/2 +2, ..., i/2 +127]
                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U
            
            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v5, v0, x0\n"
            "vand.vx v2, v5, %[q]\n" 
            "vsub.vv v2, v2, v4\n"          // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            
            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
            "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
            "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            "vadd.vv  v4, v4, v5\n"         // v4[i] = U - T (mod q)
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            :
            : [x] "r"(x), [y] "r"(y), [i] "r"(i), [w] "r"(w), 
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
            : "t4","v0","v1","v2","v3","v4","v5","memory"
        );
        strided_store_r1_r2_to_ram(&y[i], vector_length);          
    }
    
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;    
                                          


    
    // STAGE "B":
    m = 2;
    while (m < vector_length) {
        uint32_t w_vec[vector_length];

        for (size_t k = 0; k < vector_length; k++) {
            w_vec[k] = omegaTable[m + (k % m)];
        }

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            int n_remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;

            asm volatile(
                "vsetvli t0, %[vector_length], e32, m1\n"
                // LOAD V, W:
                "vle32.v v3, (%[v])\n"          // v3[i] = V
                "vle32.v v4, (%[w])\n"          // v4[i] = W
                
                : [v] "+r"(v_ptr), [w] "+r"(w_ptr)
                : [vector_length] "r"(vector_length)
                : "t0", "v3","v4","memory"
            );

            // BUTTERFLY:
            mul_mod_v3v4_to_v3(mod, vector_length);
            
            // BUTTERFLY:
            asm volatile(
                // LOAD U
                "vle32.v v1, (%[u])\n"                  // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U

                // BUTTERFLY:
                // 2) ADD MOD:      r1 = u + t mod Q
                "vadd.vv v4, v1, v3\n"
                "vmsgtu.vx v0, v4, %[q_meno1]\n"
                "vsub.vx v5, v0, x0\n"
                "vand.vx v2, v5, %[q]\n" 
                "vsub.vv v2, v2, v4\n"          // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                
                // BUTTERFLY:
                // 3) SUB MOD:
                "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q

                : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [y] "+r"(y_ptr)
                : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1),
                    [stride] "r"(8)   // stride 2 * 4 byte
                : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7","memory"
            );

            // STORE:
            strided_store_r1_r2_to_ram(y_ptr, vector_length);        
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    
 
    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];
 
            for (size_t j = 0; j < n / (2 * m); j++) {
                size_t n_remaining = vector_length;
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vector_length], e32, m1\n"     
                    // LOAD V, W:
                    "vle32.v v2, (%[v])\n"
                    "vle32.v v4, (%[w])\n"
                    :
                    : [v] "r"(v_ptr), [w] "r"(w_ptr), [vector_length] "r"(vector_length)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );

                // BUTTERFLY:
                mul_mod_v2v4_to_v3(mod, vector_length);                                 
                
                // BUTTERFLY:
                asm volatile(
                    // LOAD U:
                    "vle32.v v1, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    "vsub.vx v5, v0, x0\n"
                    "vand.vx v2, v5, %[q]\n" 
                    "vsub.vv v2, v2, v4\n"          // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                    "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q
                    :
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [q] "r"(q), [vl] "r"(vector_length),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );
                    
                    // STRIDED STORE (stride 2)
                    strided_store_r1_r2_to_ram(y_ptr, vector_length);    
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }

    
    // Se il risultato finale è in tmp, lo ricopio in output:
    if (x != output) {
        asm volatile(
            "mv t0, %[n]\n"                     // t0 = elementi rimanenti

            "1:\n"
            "vsetvli t1, t0, e32, m1\n"         // t1 = vl
            "vle32.v v0, (%[x])\n"              // v0     = x
            "vse32.v v0, (%[output])\n"         // output = x 

            "slli t2, t1, 2\n"                  // byte = vl * 4
            "add %[x], %[x], t2\n"      // input += vl*4
            "add %[output], %[output], t2\n"    // x += vl*4
            "sub t0, t0, t1\n"                  // n -= vl

            "bnez t0, 1b\n"                     // loop
            : [x] "+r" (x), [output] "+r" (output)
            : [n] "r" (n)
            : "t0", "t1", "t2", "v0", "memory"
        );    
    }                                                                   
}



void cve2_ntt_korn_lambiotte_store(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms) {
    uint32_t *x = output;
    uint32_t *y = tmp;

    const size_t p = n;
    int m = 1;

    uint32_t w;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;
    

    
    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"              // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m1\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;


    
    // STAGE "A":
    w = omegaTable[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {

        asm volatile(
            "vsetvli t0, %[vector_lenght], e32, m1\n"

            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v2, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2 +1, i/2+p/2 +2, ..., i/2+p/2 +127]
            

            // BUTTERFLY:
            // 1) MUL MOD:      T = V * W   mod q           
            // 1.1) MUL WIDE:
            "vmul.vx v1, v2, %[w]\n"      // v1 = 32LSB( a*b )   diventa input_0 nella barett
            "vmulhu.vx v2, v2, %[w]\n"    // v2 = 32MSB( a*b )   diventa input_1 nella barrett
            // 1.2) BARRETT:
            // ROUND 1:
            "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
            "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
            "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
            "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
            "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
            "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
            // ROUND 2:
            "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
            "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
            "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
            "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
            "vadd.vv v6, v3, v0\n"                  // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
            "vmul.vx v7, v2, %[const_ratio_1]\n"    // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
            "vadd.vv v7, v7, v5\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
            "vadd.vv v7, v7, v6\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
            // BARRETT SUBTRACTION:
            "vmul.vx v7, v7, %[q]\n"                // v11 = tmp = 32LSB( tmp * q )
            "vsub.vv v7, v7, v1\n"                  // v11 = tmp = input_0 - tmp
            // SHIFT RESULT ( su tmp = v11 ):
            "vmsgtu.vx v0, v7, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                    // v0[i] = 0                             se v11[i] <= q-1                                      
            "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                    // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
            "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                    // v2[i] = q & v1 = q & 0x00000000 = 0                                  
            "vsub.vv v3, v2, v7\n"                  // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                    // v3[i] = v11 - v2 =  a[i]-0 = a[i]
            
            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v1, (t4)\n"            // v1 = U = x[i/2, i/2+1, i/2+2, ..., i/2+127]

                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U
            
            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v5, v0, x0\n"
            "vand.vx v2, v5, %[q]\n" 
            "vsub.vv v2, v2, v4\n"
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q

            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
            "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T, perché vsub è invertita
            "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            :
            : [x] "r"(x), [y] "r"(y), [i] "r"(i), [w] "r"(w), [vector_lenght] "r"(vector_length),
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
            : "t0", "t4", "t5", "v0","v1","v2","v3","v4","v5","v6", "v7", "memory"
        );
        strided_store_r1_r2_to_ram(&y[i], vector_length);                            
    }
    
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;    
                                          


    
    // STAGE "B":
    m = 2;
    while (m < vector_length) {

        uint32_t w_vec[vector_length];
        for (size_t k = 0; k < vector_length; k++) {
            w_vec[k] = omegaTable[m + (k % m)];
        }

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            int n_remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;

            asm volatile(
                "vsetvli t0, %[vector_length], e32, m1\n"
                // LOAD V, W:
                "vle32.v v3, (%[v])\n"          // v3[i] = V
                "vle32.v v4, (%[w])\n"          // v4[i]m= W


                // BUTTERFLY:
                // 1) MUL MOD:      T = V * W   mod q
                // 1.1) MUL WIDE:
                "vmul.vv v1, v3, v4\n"      // v1 = 32LSB( a*b )   diventa input_0 nella barett
                "vmulhu.vv v2, v3, v4\n"    // v2 = 32MSB( a*b )   diventa input_1 nella barrett
                // 1.2) BARRETT:
                // ROUND 1:
                "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
                "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
                "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
                "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
                "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
                "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
                // ROUND 2:
                "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
                "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
                "vadd.vv v6, v3, v0\n"                  // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                "vmul.vx v7, v2, %[const_ratio_1]\n"    // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
                "vadd.vv v7, v7, v5\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                "vadd.vv v7, v7, v6\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                // BARRETT SUBTRACTION:
                "vmul.vx v7, v7, %[q]\n"                // v11 = tmp = 32LSB( tmp * q )
                "vsub.vv v7, v7, v1\n"                  // v11 = tmp = input_0 - tmp
                // SHIFT RESULT ( su tmp = v11 ):
                "vmsgtu.vx v0, v7, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                        // v0[i] = 0                             se v11[i] <= q-1                                      
                "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v3, v2, v7\n"                  // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                        // v3[i] = v11 - v2 =  a[i]-0 = a[i]
                
                // LOAD U
                "vle32.v v1, (%[u])\n"                  // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U

                // BUTTERFLY:
                // 2) ADD MOD:      r1 = u + t mod Q
                "vadd.vv v4, v1, v3\n"
                "vmsgtu.vx v0, v4, %[q_meno1]\n"
                "vsub.vx v5, v0, x0\n"
                "vand.vx v2, v5, %[q]\n" 
                "vsub.vv v2, v2, v4\n"
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q

                // BUTTERFLY:
                // 3) SUB MOD:
                "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q

                : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [y] "+r"(y_ptr)
                : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1), [vector_length] "r"(vector_length), 
                  [stride] "r"(8)   // stride 2 * 4 byte
                : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7","memory"
            );
            // STORE:
            strided_store_r1_r2_to_ram(y_ptr, vector_length);          
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    


    
    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];

            
            for (size_t j = 0; j < n / (2 * m); j++) {
                size_t n_remaining = vector_length;
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vl], e32, m1\n"   
                    // LOAD V, W:
                    "vle32.v v2, (%[v])\n"
                    "vle32.v v4, (%[w])\n"
                

                    // BUTTERFLY:
                    // 1) MUL MOD:      T = V * W   mod q
                    // 1.1) MUL WIDE:
                    "vmul.vv v1, v2, v4\n"      // v1 = 32LSB( a*b )   diventa input_0 nella barett
                    "vmulhu.vv v2, v2, v4\n"    // v2 = 32MSB( a*b )   diventa input_1 nella barrett
                    // 1.2) BARRETT:
                    // ROUND 1:
                    "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
                    "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
                    "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
                    "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
                    "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
                    "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
                    // ROUND 2:
                    "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                    "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                    "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
                    "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
                    "vadd.vv v6, v3, v0\n"                  // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                    "vmul.vx v7, v2, %[const_ratio_1]\n"    // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
                    "vadd.vv v7, v7, v5\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                    "vadd.vv v7, v7, v6\n"                  // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                    // BARRETT SUBTRACTION:
                    "vmul.vx v7, v7, %[q]\n"                // v11 = tmp = 32LSB( tmp * q )
                    "vsub.vv v7, v7, v1\n"                  // v11 = tmp = input_0 - tmp
                    // SHIFT RESULT ( su tmp = v11 ):
                    "vmsgtu.vx v0, v7, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                            // v0[i] = 0                             se v11[i] <= q-1                                      
                    "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                            // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                    "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                            // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                    "vsub.vv v3, v2, v7\n"                  // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                            // v3[i] = v11 - v2 =  a[i]-0 = a[i]
                
                    // LOAD U:
                    "vle32.v v1, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    "vsub.vx v5, v0, x0\n"
                    "vand.vx v2, v5, %[q]\n" 
                    "vsub.vv v2, v2, v4\n"
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                    "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q
                    :
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [q] "r"(q), [vl] "r"(vector_length),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );
                // STRIDED STORE (stride 2)
                strided_store_r1_r2_to_ram(y_ptr, vector_length);                      
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
 
    // Se il risultato finale è in tmp, lo ricopio in output:
    if (x != output) {
        asm volatile(
            "mv t0, %[n]\n"                     // t0 = elementi rimanenti

            "1:\n"
            "vsetvli t1, t0, e32, m1\n"         // t1 = vl
            "vle32.v v0, (%[x])\n"              // v0     = x
            "vse32.v v0, (%[output])\n"         // output = x 

            "slli t2, t1, 2\n"                  // byte = vl * 4
            "add %[x], %[x], t2\n"      // input += vl*4
            "add %[output], %[output], t2\n"    // x += vl*4
            "sub t0, t0, t1\n"                  // n -= vl

            "bnez t0, 1b\n"                     // loop
            : [x] "+r" (x), [output] "+r" (output)
            : [n] "r" (n)
            : "t0", "t1", "t2", "v0", "memory"
        );    
    }                                                                 
}







void cve2_ntt_korn_lambiotte_shoup(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms) {
    uint32_t *x = output;
    uint32_t *y = tmp;

    const size_t p = n;
    int m = 1;

    uint32_t w;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;
    

    
    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"              // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m1\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;


    
    // STAGE "A":
    w = omegaTable[1];
    uint32_t w_shoup = omegaTableShoup[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {

        asm volatile(
            "vsetvli t0, %[vector_lenght], e32, m1\n"

            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v2, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2 +1, i/2+p/2 +2, ..., i/2+p/2 +127]
            

            // BUTTERFLY:
            // 1) MUL MOD SHOUP:      T = V * W   mod q             
            "vmulhu.vx v1, v2, %[w_shoup]\n"    // v1[i] = 32MSB(V*Wshoup)
            "vmul.vx v3, v2, %[w]\n"            // v3[i] = 32LSB(V*W)
            "vmul.vx v4, v1, %[q]\n"            // v4[i] = 32LSB( 32MSB(V*Wshoup) * q )
            "vsub.vv v3, v4, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
            "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
            "vsub.vx v5, v0, x0\n"              // v5[i] = 0/F 
            "vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
            "vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
            

            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v1, (t4)\n"            // v1 = U = x[i/2, i/2+1, i/2+2, ..., i/2+127]

                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U
            
            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v5, v0, x0\n"
            "vand.vx v2, v5, %[q]\n" 
            "vsub.vv v2, v2, v4\n"
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q

            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
            "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T, perché vsub è invertita
            "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            :
            : [x] "r"(x), [y] "r"(y), [i] "r"(i), [w] "r"(w), [w_shoup] "r"(w_shoup), [vector_lenght] "r"(vector_length),
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
            : "t0", "t4", "t5", "v0","v1","v2","v3","v4","v5","v6","memory"
        );
        strided_store_r1_r2_to_ram(&y[i], vector_length);                            
    }
    
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;    
                                          


    
    // STAGE "B":
    m = 2;
    while (m < vector_length) {

        uint32_t w_vec[vector_length];                                  // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        uint32_t w_shoup_vec[vector_length];                            // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        for (size_t k = 0; k < vector_length; k++) {
            size_t index = m + (k % m);
            w_vec[k]       = omegaTable[index];
            w_shoup_vec[k] = omegaTableShoup[index];
        }

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            int n_remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;
            const uint32_t *w_shoup_ptr = w_shoup_vec;

            asm volatile(
                "vsetvli t0, %[vector_length], e32, m1\n"
                // LOAD V, W:
                "vle32.v v2, (%[v])\n"          // v2[i] = V
                "vle32.v v4, (%[w])\n"          // v4[i]m= W
                "vle32.v v6, (%[w_shoup])\n"    // v6[i]m= W_SHOUP


                // BUTTERFLY:
                // 1) MUL MOD SHOUP:      T = V * W   mod q
                "vmulhu.vv v1, v2, v6\n"            // v1[i] = 32MSB(V*Wshoup)
                "vmul.vv v3, v2, v4\n"              // v3[i] = 32LSB(V*W)
                "vmul.vx v5, v1, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q )
                "vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
                "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
                "vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                "vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                "vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
                
                
                // LOAD U
                "vle32.v v1, (%[u])\n"                  // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U

                // BUTTERFLY:
                // 2) ADD MOD:      r1 = u + t mod Q
                "vadd.vv v4, v1, v3\n"
                "vmsgtu.vx v0, v4, %[q_meno1]\n"
                "vsub.vx v5, v0, x0\n"
                "vand.vx v2, v5, %[q]\n" 
                "vsub.vv v2, v2, v4\n"
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q

                // BUTTERFLY:
                // 3) SUB MOD:
                "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q

                : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [w_shoup] "+r"(w_shoup_ptr), [y] "+r"(y_ptr)
                : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1), [vector_length] "r"(vector_length), 
                  [stride] "r"(8)   // stride 2 * 4 byte
                : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7","memory"
            );
            // STORE:
            strided_store_r1_r2_to_ram(y_ptr, vector_length);          
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    


    
    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];
            const uint32_t *w_shoup_ptr = &omegaTableShoup[index + m];

            
            for (size_t j = 0; j < n / (2 * m); j++) {
                size_t n_remaining = vector_length;
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vl], e32, m1\n"   
                    // LOAD V, W:
                    "vle32.v v2, (%[v])\n"
                    "vle32.v v4, (%[w])\n"
                    "vle32.v v6, (%[w_shoup])\n"
                

                    // BUTTERFLY:
                    // 1) MUL MOD SHOUP:      T = V * W   mod q
                    //    mul_mod_v2v4_to_v3(mod, vector_length);                                 
                    "vmulhu.vv v1, v2, v6\n"            // v1[i] = 32MSB(V*Wshoup)
                    "vmul.vv v3, v2, v4\n"              // v3[i] = 32LSB(V*W)
                    "vmul.vx v5, v1, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q)
                    "vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q)
                    "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
                    "vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                    "vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                    "vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q) - 0/q
                    
                
                    // LOAD U:
                    "vle32.v v1, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    "vsub.vx v5, v0, x0\n"
                    "vand.vx v2, v5, %[q]\n" 
                    "vsub.vv v2, v2, v4\n"
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                    "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q
                    :
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [w_shoup] "r"(w_shoup_ptr), [q] "r"(q), [vl] "r"(vector_length),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );
                // STRIDED STORE (stride 2)
                strided_store_r1_r2_to_ram(y_ptr, vector_length);                      
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
 
    // Se il risultato finale è in tmp, lo ricopio in output:
    if (x != output) {
        asm volatile(
            "mv t0, %[n]\n"                     // t0 = elementi rimanenti

            "1:\n"
            "vsetvli t1, t0, e32, m1\n"         // t1 = vl
            "vle32.v v0, (%[x])\n"              // v0     = x
            "vse32.v v0, (%[output])\n"         // output = x 

            "slli t2, t1, 2\n"                  // byte = vl * 4
            "add %[x], %[x], t2\n"      // input += vl*4
            "add %[output], %[output], t2\n"    // x += vl*4
            "sub t0, t0, t1\n"                  // n -= vl

            "bnez t0, 1b\n"                     // loop
            : [x] "+r" (x), [output] "+r" (output)
            : [n] "r" (n)
            : "t0", "t1", "t2", "v0", "memory"
        );    
    }                                                                 
}



/*
void vicuna_ntt_korn_lambiotte_shoup(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms) {
    uint32_t *x = output;
    uint32_t *y = tmp;

    const size_t p = n;
    int m = 1;

    uint32_t w;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;
    

    
    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"              // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m1\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;


    
    // STAGE "A":
    w = omegaTable[1];
    uint32_t w_shoup = omegaTableShoup[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {
        uint32_t *y_ptr = &y[i];
        asm volatile(
            "vsetvli t0, %[vector_lenght], e32, m1\n"

            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v2, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2 +1, i/2+p/2 +2, ..., i/2+p/2 +127]
            

            // BUTTERFLY:
            // 1) MUL MOD SHOUP:      T = V * W   mod q             
            "vmulhu.vx v1, v2, %[w_shoup]\n"    // v1[i] = 32MSB(V*Wshoup)
            "vmul.vx v3, v2, %[w]\n"            // v3[i] = 32LSB(V*W)
            "vmul.vx v4, v1, %[q]\n"            // v4[i] = 32LSB( 32MSB(V*Wshoup) * q )
            
            "vsub.vv v3, v3, v4\n"
            //"vsub.vv v3, v4, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
            
            "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
            
            "vsub.vx v3, v3, %[q], v0.t\n" //TRUCCO MATTIA
            //"vsub.vx v5, v0, x0\n"              // v5[i] = 0/F 
            //"vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
            //"vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
            

            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v1, (t4)\n"            // v1 = U = x[i/2, i/2+1, i/2+2, ..., i/2+127]

                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U
            
            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            
            "vsub.vx v4, v4, %[q], v0.t\n" //TRUCCO MATTIA
            //"vsub.vx v5, v0, x0\n"
            //"vand.vx v2, v5, %[q]\n" 
            //"vsub.vv v2, v2, v4\n"
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q

            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
            
            "vsub.vv  v5, v1, v3\n"
            ////"vsub.vv  v4, v1, v3\n"
            //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T, 
            
            "vadd.vx v5, v5, %[q], v0.t\n" //TRUCCO MATTIA
            //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            
            // STRIDED STORE:                                
            //"slli t2, %[i], 2\n"        // t2 = i * 4 byte
            //"add  t2, %[y], t2\n"       // t2 = &y[i]
            "mv t2, %[y]\n"             // t2 = &y[0]
            "li   t3, 8\n"              // stride = 2 * sizeof(uint32_t) = 8 byte
            "vsse32.v v4, (t2), t3\n"   // y[i + 2k  ] = R1 = v2[k]
            "addi t2, t2, 4\n"          // t2 = &y[i+1]
            "vsse32.v v5, (t2), t3\n"
            ////"vsse32.v v4, (t2), t3\n"   // y[i + 2k+1] = R2 = v4[k]
            
            :
            : [x] "r"(x), [y] "r"(y_ptr), [i] "r"(i), [w] "r"(w), [w_shoup] "r"(w_shoup), [vector_lenght] "r"(vector_length),
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
            : "t0", "t2", "t3", "t4", "t5", "v0","v1","v2","v3","v4","v5","v6","memory"
        );
        //strided_store_r1_r2_to_ram(&y[i], vector_length);                            
    }
    
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;    
                                          


    
    // STAGE "B":
    m = 2;
    while (m < vector_length) {

        uint32_t w_vec[vector_length];                                  // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        uint32_t w_shoup_vec[vector_length];                            // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        for (size_t k = 0; k < vector_length; k++) {
            size_t index = m + (k % m);
            w_vec[k]       = omegaTable[index];
            w_shoup_vec[k] = omegaTableShoup[index];
        }

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            int n_remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;
            const uint32_t *w_shoup_ptr = w_shoup_vec;

            asm volatile(
                "vsetvli t0, %[vector_length], e32, m1\n"
                // LOAD V, W:
                "vle32.v v2, (%[v])\n"          // v2[i] = V
                "vle32.v v4, (%[w])\n"          // v4[i]m= W
                "vle32.v v6, (%[w_shoup])\n"    // v6[i]m= W_SHOUP


                // BUTTERFLY:
                // 1) MUL MOD SHOUP:      T = V * W   mod q
                "vmulhu.vv v1, v2, v6\n"            // v1[i] = 32MSB(V*Wshoup)
                "vmul.vv v3, v2, v4\n"              // v3[i] = 32LSB(V*W)
                "vmul.vx v5, v1, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q )
                
                "vsub.vv v3, v3, v5\n"
                //"vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
                
                "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
                
                "vsub.vx v3, v3, %[q], v0.t\n" //TRUCCO MATTIA
                //"vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                //"vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                //"vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
                
                
                // LOAD U
                "vle32.v v1, (%[u])\n"                  // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U

                // BUTTERFLY:
                // 2) ADD MOD:      r1 = u + t mod Q
                "vadd.vv v4, v1, v3\n"
                "vmsgtu.vx v0, v4, %[q_meno1]\n"
                
                "vsub.vx v4, v4, %[q], v0.t\n" //TRUCCO MATTIA
                //"vsub.vx v5, v0, x0\n"
                //"vand.vx v2, v5, %[q]\n" 
                //"vsub.vv v2, v2, v4\n"
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q

                // BUTTERFLY:
                // 3) SUB MOD:
                "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                
                "vsub.vv  v5, v1, v3\n"
                ////"vsub.vv  v4, v1, v3\n"
                //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                
                "vadd.vx v5, v5, %[q], v0.t\n" //TRUCCO MATTIA
                //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q
                // STRIDED STORE:                                
                //"slli t2, %[i], 2\n"        // t2 = i * 4 byte
                //"add  t2, %[y], t2\n"       // t2 = &y[i]
                "mv t2, %[y]\n"              // t2 = &y[0]
                "li   t3, 8\n"              // stride = 2 * sizeof(uint32_t) = 8 byte
                "vsse32.v v4, (t2), t3\n" 
                ////"vsse32.v v2, (t2), t3\n"   // y[i + 2k  ] = R1 = v2[k]
                "addi t2, t2, 4\n"          // t2 = &y[i+1]
                "vsse32.v v5, (t2), t3\n"
                ////"vsse32.v v4, (t2), t3\n"   // y[i + 2k+1] = R2 = v4[k]

                : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [w_shoup] "+r"(w_shoup_ptr), [y] "+r"(y_ptr)
                : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1), [vector_length] "r"(vector_length), 
                  [stride] "r"(8), [i] "r"(i)   // stride 2 * 4 byte
                : "t0", "t1", "t2", "t3", "v0","v1","v2","v3","v4","v5","v6","v7","memory"
            );
            // STORE:
            //strided_store_r1_r2_to_ram(y_ptr, vector_length);          
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    


    
    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];
            const uint32_t *w_shoup_ptr = &omegaTableShoup[index + m];

            
            for (size_t j = 0; j < n / (2 * m); j++) {
                size_t n_remaining = vector_length;
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vl], e32, m1\n"   
                    // LOAD V, W:
                    "vle32.v v2, (%[v])\n"
                    "vle32.v v4, (%[w])\n"
                    "vle32.v v6, (%[w_shoup])\n"
                

                    // BUTTERFLY:
                    // 1) MUL MOD SHOUP:      T = V * W   mod q
                    //    mul_mod_v2v4_to_v3(mod, vector_length);                                 
                    "vmulhu.vv v1, v2, v6\n"            // v1[i] = 32MSB(V*Wshoup)
                    "vmul.vv v3, v2, v4\n"              // v3[i] = 32LSB(V*W)
                    "vmul.vx v5, v1, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q)
                    
                    "vsub.vv v3, v3, v5\n"
                    //"vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q)
                    
                    "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
                    
                    "vsub.vx v3, v3, %[q], v0.t\n" //TRUCCO MATTIA
                    //"vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                    //"vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                    //"vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q) - 0/q
                    
                
                    // LOAD U:
                    "vle32.v v1, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    
                    "vsub.vx v4, v4, %[q], v0.t\n"
                    ////"vsub.vx v2, v4, %[q], v0.t\n" //TRUCCO MATTIA
                    //"vsub.vx v5, v0, x0\n"
                    //"vand.vx v2, v5, %[q]\n" 
                    //"vsub.vv v2, v2, v4\n"
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                    
                    "vsub.vv  v5, v1, v3\n"
                    ////"vsub.vv  v4, v1, v3\n"
                    //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    
                    "vadd.vx v5, v5, %[q], v0.t\n"
                    ////"vadd.vx v4, v4, %[q], v0.t\n" //TRUCCO MATTIA
                    //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q

                    // STRIDED STORE:                               
                    //"slli t2, %[i], 2\n"        // t2 = i * 4 byte
                    //"add  t2, %[y], t2\n"       // t2 = &y[i]
                    "mv t2, %[y]\n"              // t2 = &y[0]
                    "li   t3, 8\n"              // stride = 2 * sizeof(uint32_t) = 8 byte
                    "vsse32.v v4, (t2), t3\n"
                    ////"vsse32.v v2, (t2), t3\n"   // y[i + 2k  ] = R1 = v2[k]
                    "addi t2, t2, 4\n"          // t2 = &y[i+1]
                    "vsse32.v v5, (t2), t3\n"
                    ////"vsse32.v v4, (t2), t3\n"   // y[i + 2k+1] = R2 = v4[k]                                
                    
                    : 
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [w_shoup] "r"(w_shoup_ptr), [q] "r"(q), [vl] "r"(vector_length), [i] "r"(i),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "t3", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );
                // STRIDED STORE (stride 2)
                //strided_store_r1_r2_to_ram(y_ptr, vector_length);                      
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
 
    // Se il risultato finale è in tmp, lo ricopio in output:
    if (x != output) {
        asm volatile(
            "mv t0, %[n]\n"                     // t0 = elementi rimanenti

            "1:\n"
            "vsetvli t1, t0, e32, m1\n"         // t1 = vl
            "vle32.v v0, (%[x])\n"              // v0     = x
            "vse32.v v0, (%[output])\n"         // output = x 

            "slli t2, t1, 2\n"                  // byte = vl * 4
            "add %[x], %[x], t2\n"      // input += vl*4
            "add %[output], %[output], t2\n"    // x += vl*4
            "sub t0, t0, t1\n"                  // n -= vl

            "bnez t0, 1b\n"                     // loop
            : [x] "+r" (x), [output] "+r" (output)
            : [n] "r" (n)
            : "t0", "t1", "t2", "v0", "memory"
        );    
    }                                                                 
}
*/




void vicuna_ntt_korn_lambiotte_shoup_4mul(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms) {
    uint32_t *x = output;
    uint32_t *y = tmp;

    const size_t p = n;
    int m = 1;

    uint32_t w;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;
    

    
    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"              // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m4\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;


    
    // STAGE "A":
    w = omegaTable[1];
    uint32_t w_shoup = omegaTableShoup[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {
        uint32_t *y_ptr = &y[i];
        asm volatile(
            "vsetvli t0, %[vector_lenght], e32, m4\n"

            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v8, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2 +1, i/2+p/2 +2, ..., i/2+p/2 +127]
            

            // BUTTERFLY:
            // 1) MUL MOD SHOUP:      T = V * W   mod q             
            "vmulhu.vx v4, v8, %[w_shoup]\n"    // v1[i] = 32MSB(V*Wshoup)
            "vmul.vx v12, v8, %[w]\n"            // v3[i] = 32LSB(V*W)
            "vmul.vx v16, v4, %[q]\n"            // v4[i] = 32LSB( 32MSB(V*Wshoup) * q )
            
            "vsub.vv v12, v12, v16\n"
            //"vsub.vv v3, v4, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
            
            "vmsgtu.vx v0, v12, %[q_meno1]\n"    // v0[i] = 0/1
            
            "vsub.vx v12, v12, %[q], v0.t\n" //TRUCCO MATTIA
            //"vsub.vx v5, v0, x0\n"              // v5[i] = 0/F 
            //"vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
            //"vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
            

            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v4, (t4)\n"            // v1 = U = x[i/2, i/2+1, i/2+2, ..., i/2+127]

                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U
            
            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v16, v4, v12\n"
            "vmsgtu.vx v0, v16, %[q_meno1]\n"
            
            "vsub.vx v16, v16, %[q], v0.t\n" //TRUCCO MATTIA
            //"vsub.vx v5, v0, x0\n"
            //"vand.vx v2, v5, %[q]\n" 
            //"vsub.vv v2, v2, v4\n"
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q

            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v12, v4\n"        // mask = T > U
            
            "vsub.vv  v20, v4, v12\n"
            ////"vsub.vv  v4, v1, v3\n"
            //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T, 
            
            "vadd.vx v20, v20, %[q], v0.t\n" //TRUCCO MATTIA
            //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            
            // STRIDED STORE:                                
            //"slli t2, %[i], 2\n"        // t2 = i * 4 byte
            //"add  t2, %[y], t2\n"       // t2 = &y[i]
            "mv t2, %[y]\n"             // t2 = &y[0]
            "li   t3, 8\n"              // stride = 2 * sizeof(uint32_t) = 8 byte
            "vsse32.v v16, (t2), t3\n"   // y[i + 2k  ] = R1 = v2[k]
            "addi t2, t2, 4\n"          // t2 = &y[i+1]
            "vsse32.v v20, (t2), t3\n"
            ////"vsse32.v v4, (t2), t3\n"   // y[i + 2k+1] = R2 = v4[k]
            
            :
            : [x] "r"(x), [y] "r"(y_ptr), [i] "r"(i), [w] "r"(w), [w_shoup] "r"(w_shoup), [vector_lenght] "r"(vector_length),
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
            : "t0", "t2", "t3", "t4", "t5", "v0","v4","v8","v12","v16","v20","v24","memory"
        );
        //strided_store_r1_r2_to_ram(&y[i], vector_length);                            
    }
    
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;    
                                          


    
    // STAGE "B":
    m = 2;
    while (m < vector_length) {

        uint32_t w_vec[vector_length];                                  // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        uint32_t w_shoup_vec[vector_length];                            // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        for (size_t k = 0; k < vector_length; k++) {
            size_t index = m + (k % m);
            w_vec[k]       = omegaTable[index];
            w_shoup_vec[k] = omegaTableShoup[index];
        }

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            int n_remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;
            const uint32_t *w_shoup_ptr = w_shoup_vec;

            asm volatile(
                "vsetvli t0, %[vector_length], e32, m4\n"
                // LOAD V, W:
                "vle32.v v8, (%[v])\n"          // v2[i] = V
                "vle32.v v16, (%[w])\n"          // v4[i]m= W
                "vle32.v v24, (%[w_shoup])\n"    // v6[i]m= W_SHOUP


                // BUTTERFLY:
                // 1) MUL MOD SHOUP:      T = V * W   mod q
                "vmulhu.vv v4, v8, v24\n"            // v1[i] = 32MSB(V*Wshoup)
                "vmul.vv v12, v8, v16\n"              // v3[i] = 32LSB(V*W)
                "vmul.vx v20, v4, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q )
                
                "vsub.vv v12, v12, v20\n"
                //"vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
                
                "vmsgtu.vx v0, v12, %[q_meno1]\n"    // v0[i] = 0/1
                
                "vsub.vx v12, v12, %[q], v0.t\n" //TRUCCO MATTIA
                //"vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                //"vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                //"vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
                
                
                // LOAD U
                "vle32.v v4, (%[u])\n"                  // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U

                // BUTTERFLY:
                // 2) ADD MOD:      r1 = u + t mod Q
                "vadd.vv v16, v4, v12\n"
                "vmsgtu.vx v0, v16, %[q_meno1]\n"
                
                "vsub.vx v16, v16, %[q], v0.t\n" //TRUCCO MATTIA
                //"vsub.vx v5, v0, x0\n"
                //"vand.vx v2, v5, %[q]\n" 
                //"vsub.vv v2, v2, v4\n"
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q

                // BUTTERFLY:
                // 3) SUB MOD:
                "vmsgtu.vv v0, v12, v4\n"        // mask = T > U
                
                "vsub.vv  v20, v4, v12\n"
                ////"vsub.vv  v4, v1, v3\n"
                //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                
                "vadd.vx v20, v20, %[q], v0.t\n" //TRUCCO MATTIA
                //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q
                // STRIDED STORE:                                
                //"slli t2, %[i], 2\n"        // t2 = i * 4 byte
                //"add  t2, %[y], t2\n"       // t2 = &y[i]
                "mv t2, %[y]\n"              // t2 = &y[0]
                "li   t3, 8\n"              // stride = 2 * sizeof(uint32_t) = 8 byte
                "vsse32.v v16, (t2), t3\n" 
                ////"vsse32.v v2, (t2), t3\n"   // y[i + 2k  ] = R1 = v2[k]
                "addi t2, t2, 4\n"          // t2 = &y[i+1]
                "vsse32.v v20, (t2), t3\n"
                ////"vsse32.v v4, (t2), t3\n"   // y[i + 2k+1] = R2 = v4[k]

                : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [w_shoup] "+r"(w_shoup_ptr), [y] "+r"(y_ptr)
                : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1), [vector_length] "r"(vector_length), 
                  [stride] "r"(8), [i] "r"(i)   // stride 2 * 4 byte
                : "t0", "t1", "t2", "t3", "v0","v4","v8","v12","v16","v20","v24","memory"
            );
            // STORE:
            //strided_store_r1_r2_to_ram(y_ptr, vector_length);          
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    


    
    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];
            const uint32_t *w_shoup_ptr = &omegaTableShoup[index + m];

            
            for (size_t j = 0; j < n / (2 * m); j++) {
                size_t n_remaining = vector_length;
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vl], e32, m4\n"   
                    // LOAD V, W:
                    "vle32.v v8, (%[v])\n"
                    "vle32.v v16, (%[w])\n"
                    "vle32.v v24, (%[w_shoup])\n"
                

                    // BUTTERFLY:
                    // 1) MUL MOD SHOUP:      T = V * W   mod q
                    //    mul_mod_v2v4_to_v3(mod, vector_length);                                 
                    "vmulhu.vv v4, v8, v24\n"            // v1[i] = 32MSB(V*Wshoup)
                    "vmul.vv v12, v8, v16\n"              // v3[i] = 32LSB(V*W)
                    "vmul.vx v20, v4, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q)
                    
                    "vsub.vv v12, v12, v20\n"
                    //"vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q)
                    
                    "vmsgtu.vx v0, v12, %[q_meno1]\n"    // v0[i] = 0/1
                    
                    "vsub.vx v12, v12, %[q], v0.t\n" //TRUCCO MATTIA
                    //"vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                    //"vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                    //"vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q) - 0/q
                    
                
                    // LOAD U:
                    "vle32.v v4, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v16, v4, v12\n"
                    "vmsgtu.vx v0, v16, %[q_meno1]\n"
                    
                    "vsub.vx v16, v16, %[q], v0.t\n"
                    ////"vsub.vx v2, v4, %[q], v0.t\n" //TRUCCO MATTIA
                    //"vsub.vx v5, v0, x0\n"
                    //"vand.vx v2, v5, %[q]\n" 
                    //"vsub.vv v2, v2, v4\n"
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v12, v4\n"        // mask = T > U
                    
                    "vsub.vv  v20, v4, v12\n"
                    ////"vsub.vv  v4, v1, v3\n"
                    //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    
                    "vadd.vx v20, v20, %[q], v0.t\n"
                    ////"vadd.vx v4, v4, %[q], v0.t\n" //TRUCCO MATTIA
                    //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q

                    // STRIDED STORE:                               
                    //"slli t2, %[i], 2\n"        // t2 = i * 4 byte
                    //"add  t2, %[y], t2\n"       // t2 = &y[i]
                    "mv t2, %[y]\n"              // t2 = &y[0]
                    "li   t3, 8\n"              // stride = 2 * sizeof(uint32_t) = 8 byte
                    "vsse32.v v16, (t2), t3\n"
                    ////"vsse32.v v2, (t2), t3\n"   // y[i + 2k  ] = R1 = v2[k]
                    "addi t2, t2, 4\n"          // t2 = &y[i+1]
                    "vsse32.v v20, (t2), t3\n"
                    ////"vsse32.v v4, (t2), t3\n"   // y[i + 2k+1] = R2 = v4[k]                                
                    
                    : 
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [w_shoup] "r"(w_shoup_ptr), [q] "r"(q), [vl] "r"(vector_length), [i] "r"(i),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "t3", "v0","v4","v8","v12","v16","v20","v24","memory"
                );
                // STRIDED STORE (stride 2)
                //strided_store_r1_r2_to_ram(y_ptr, vector_length);                      
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
 
    // Se il risultato finale è in tmp, lo ricopio in output:
    if (x != output) {
        asm volatile(
            "mv t0, %[n]\n"                     // t0 = elementi rimanenti

            "1:\n"
            "vsetvli t1, t0, e32, m4\n"         // t1 = vl
            "vle32.v v0, (%[x])\n"              // v0     = x
            "vse32.v v0, (%[output])\n"         // output = x 

            "slli t2, t1, 2\n"                  // byte = vl * 4
            "add %[x], %[x], t2\n"      // input += vl*4
            "add %[output], %[output], t2\n"    // x += vl*4
            "sub t0, t0, t1\n"                  // n -= vl

            "bnez t0, 1b\n"                     // loop
            : [x] "+r" (x), [output] "+r" (output)
            : [n] "r" (n)
            : "t0", "t1", "t2", "v0", "memory"
        );    
    }                                                                 
}





///////////////////////////////////////////////////////////////////////////////////////////////////////
////                                                                                               ////
////                                 IBRIDA - 3 ROUND                                              ////
////                                                                                               ////
///////////////////////////////////////////////////////////////////////////////////////////////////////
void ntt_korn_lambiotte_seal_3round(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Modulus *q, uint32_t *vec_cycles) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;

    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[0]);                   // LETTURA CSR
    for (size_t i = 0; i < n; i++) {
        x[i] = input[i];
    }
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[1]);                   // LETTURA CSR
    size_t m = 1;


    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[2]);                   // LETTURA CSR
    /*
     * ============================================================
     * A) Stage: m = 1
     * KL_STANDARD_LOOP(x, broadcast(omegaTable[1]))
     * ============================================================
     */
    {
        uint32_t w = omegaTable[1];

        for (size_t i = 0; i < p; i += 2 * vector_length) {

            
            for (size_t lane = 0; lane < vector_length; lane++) {

                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[10]);                   // LETTURA CSR
                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                uint32_t u = x[in_u];
                uint32_t v = x[in_v];
                uint32_t r1, r2;
                butterfly_kl_seal(u, v, w, q, &r1, &r2);
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[11]);                   // LETTURA CSR

                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[12]);                   // LETTURA CSR
                size_t out_r = i + 2 * lane;
                y[out_r]     = r1;
                y[out_r + 1] = r2;
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[13]);                   // LETTURA CSR
            }
            
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[3]);                   // LETTURA CSR


    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[4]);                   // LETTURA CSR
    /*
     * ============================================================
     * B) Stages: 1 < m < vector_length
     *
     * while m < vector_length:
     *     W <- omegaTable[m]
     *     KL_STANDARD_LOOP(x, W)
     *     m = 2m
     * ============================================================
     */
    while (m < vector_length && m < p) {

        for (size_t i = 0; i < p; i += 2 * vector_length) {

            
            for (size_t lane = 0; lane < vector_length; lane++) {

                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[14]);                   // LETTURA CSR
                size_t root_idx = m + (lane % m);
                uint32_t w = omegaTable[root_idx];
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[15]);                   // LETTURA CSR

                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[16]);                   // LETTURA CSR
                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                uint32_t u = x[in_u];
                uint32_t v = x[in_v];
                uint32_t r1, r2;
                butterfly_kl_seal(u, v, w, q, &r1, &r2);
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[17]);                   // LETTURA CSR

                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[18]);                   // LETTURA CSR
                size_t out_r = i + 2 * lane;
                y[out_r]     = r1;
                y[out_r + 1] = r2;
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[19]);                   // LETTURA CSR
            }
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[5]);                   // LETTURA CSR


    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[6]);                   // LETTURA CSR
    /*
     * ============================================================
     * C) Stages: vector_length <= m < p
     *
     * while m < p:
     *     for i = 0 to m/vector_length - 1:
     *         index = i * vector_length
     *         W <- omegaTable[index + m]
     *         for j = 0 to p/(2m) - 1:
     *             U <- x[index + j*m]
     *             V <- x[index + j*m + p/2]
     *             y[(index + j*m)<<1 :: 2]     <- R1
     *             y[((index + j*m)<<1)+1 :: 2] <- R2
     *     SWAP ARRAYS(x,y)
     *     m = 2m
     * ============================================================
     */
    while (m < p) {

        for (size_t i = 0; i < m / vector_length; i++) {

            size_t index = i * vector_length;

            for (size_t j = 0; j < p / (2 * m); j++) {

                for (size_t lane = 0; lane < vector_length; lane++) {
                    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[20]);                   // LETTURA CSR
                    size_t root_idx = m + index + lane;
                    uint32_t w = omegaTable[root_idx];
                    size_t in_u = index + lane + j * m;
                    size_t in_v = index + lane + j * m + (p >> 1);
                    uint32_t u = x[in_u];
                    uint32_t v = x[in_v];
                    uint32_t r1, r2;
                    butterfly_kl_seal(u, v, w, q, &r1, &r2);
                    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[21]);                   // LETTURA CSR

                    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[22]);                   // LETTURA CSR
                    size_t out_r = (index + lane + j * m) << 1;
                    y[out_r]     = r1;
                    y[out_r + 1] = r2;
                    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[23]);                   // LETTURA CSR
                }
            }
        }
        swap_ptr_u32(&x, &y);
        m <<= 1;
    }
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[7]);                   // LETTURA CSR

    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[8]);                   // LETTURA CSR
    /*
     * Se il risultato finale è in tmp, lo ricopio in output.
     */
    if (x != output) {
        for (size_t i = 0; i < n; i++) {
            output[i] = x[i];
        }
    }
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[9]);                   // LETTURA CSR
}
void cve2_ntt_korn_lambiotte_mul_mod_3round(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms, uint32_t *vec_cycles) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;
    int m = 1;
    uint32_t w;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;
    

    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[0]);           // LETTURA CSR
    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"              // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m1\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[1]);       // LETTURA CSR



    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[2]);       // LETTURA CSR
    // STAGE "A":
    w = omegaTable[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {

        CSR_READ(CSR_REG_MCYCLE, &vec_cycles[10]);       // LETTURA CSR
        asm volatile(
            "vsetvli t0, %[vector_lenght], e32, m1\n"
            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v2, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2 +1, i/2+p/2 +2, ..., i/2+p/2 +127]
            
            :
            :  [x] "r"(x), [i] "r"(i), [vector_lenght] "r"(vector_length), [p_half] "r"(p >> 1)
            : "t0", "t5","v2","memory"
        );
        

        // BUTTERFLY:
        // 1) MUL MOD:      T = V * W   mod q
        mul_mod_vx_to_v3(w, mod, vector_length);              
        
        // BUTTERFLY:
        asm volatile (
            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v1, (t4)\n"            // v1 = U = x[i/2, i/2 +1, i/2 +2, ..., i/2 +127]
                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U
            
            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v5, v0, x0\n"
            "vand.vx v2, v5, %[q]\n" 
            "vsub.vv v2, v2, v4\n"          // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            
            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
            "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
            "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            "vadd.vv  v4, v4, v5\n"         // v4[i] = U - T (mod q)
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            :
            : [x] "r"(x), [y] "r"(y), [i] "r"(i), [w] "r"(w), 
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
            : "t4","v0","v1","v2","v3","v4","v5","memory"
        );
        CSR_READ(CSR_REG_MCYCLE, &vec_cycles[11]);       // LETTURA CSR

        CSR_READ(CSR_REG_MCYCLE, &vec_cycles[12]);       // LETTURA CSR
        strided_store_r1_r2_to_ram(&y[i], vector_length); 
        CSR_READ(CSR_REG_MCYCLE, &vec_cycles[13]);       // LETTURA CSR         
    }
    
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;    
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[3]);       // LETTURA CSR                                    



    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[4]);       // LETTURA CSR
    // STAGE "B":
    m = 2;
    while (m < vector_length) {
        uint32_t w_vec[vector_length];

        CSR_READ(CSR_REG_MCYCLE, &vec_cycles[14]);       // LETTURA CSR         
        for (size_t k = 0; k < vector_length; k++) {
            w_vec[k] = omegaTable[m + (k % m)];
        }
        CSR_READ(CSR_REG_MCYCLE, &vec_cycles[15]);       // LETTURA CSR         


        for (size_t i = 0; i < p; i += 2 * vector_length) {

            CSR_READ(CSR_REG_MCYCLE, &vec_cycles[16]);       // LETTURA CSR         
            int n_remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;

            asm volatile(
                "vsetvli t0, %[vector_length], e32, m1\n"
                // LOAD V, W:
                "vle32.v v3, (%[v])\n"          // v3[i] = V
                "vle32.v v4, (%[w])\n"          // v4[i] = W
                
                : [v] "+r"(v_ptr), [w] "+r"(w_ptr)
                : [vector_length] "r"(vector_length)
                : "t0", "v3","v4","memory"
            );

            // BUTTERFLY:
            mul_mod_v3v4_to_v3(mod, vector_length);
            
            // BUTTERFLY:
            asm volatile(
                // LOAD U
                "vle32.v v1, (%[u])\n"                  // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U

                // BUTTERFLY:
                // 2) ADD MOD:      r1 = u + t mod Q
                "vadd.vv v4, v1, v3\n"
                "vmsgtu.vx v0, v4, %[q_meno1]\n"
                "vsub.vx v5, v0, x0\n"
                "vand.vx v2, v5, %[q]\n" 
                "vsub.vv v2, v2, v4\n"          // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                
                // BUTTERFLY:
                // 3) SUB MOD:
                "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q

                : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [y] "+r"(y_ptr)
                : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1),
                    [stride] "r"(8)   // stride 2 * 4 byte
                : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7","memory"
            );
            CSR_READ(CSR_REG_MCYCLE, &vec_cycles[17]);       // LETTURA CSR 
            
            CSR_READ(CSR_REG_MCYCLE, &vec_cycles[18]);       // LETTURA CSR         
            // STORE:
            strided_store_r1_r2_to_ram(y_ptr, vector_length);    
            CSR_READ(CSR_REG_MCYCLE, &vec_cycles[19]);       // LETTURA CSR             
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[5]);       // LETTURA CSR
 


    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[6]);       // LETTURA CSR
    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];
 
            for (size_t j = 0; j < n / (2 * m); j++) {

                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[20]);       // LETTURA CSR         
                size_t n_remaining = vector_length;
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vector_length], e32, m1\n"     
                    // LOAD V, W:
                    "vle32.v v2, (%[v])\n"
                    "vle32.v v4, (%[w])\n"
                    :
                    : [v] "r"(v_ptr), [w] "r"(w_ptr), [vector_length] "r"(vector_length)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );

                // BUTTERFLY:
                mul_mod_v2v4_to_v3(mod, vector_length);                                 
                
                // BUTTERFLY:
                asm volatile(
                    // LOAD U:
                    "vle32.v v1, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    "vsub.vx v5, v0, x0\n"
                    "vand.vx v2, v5, %[q]\n" 
                    "vsub.vv v2, v2, v4\n"          // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                    "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q
                    :
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [q] "r"(q), [vl] "r"(vector_length),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7", "memory"
                );
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[21]);       // LETTURA CSR
                
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[22]);       // LETTURA CSR         
                // STRIDED STORE (stride 2)
                strided_store_r1_r2_to_ram(y_ptr, vector_length);    
                CSR_READ(CSR_REG_MCYCLE, &vec_cycles[23]);       // LETTURA CSR         
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[7]);       // LETTURA CSR


    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[8]);       // LETTURA CSR
    // Se il risultato finale è in tmp, lo ricopio in output
    if (x != output) {
        asm volatile(
            "mv t0, %[n]\n"                     // t0 = elementi rimanenti

            "1:\n"
            "vsetvli t1, t0, e32, m1\n"         // t1 = vl
            "vle32.v v0, (%[x])\n"              // v0     = x
            "vse32.v v0, (%[output])\n"         // output = x 

            "slli t2, t1, 2\n"                  // byte = vl * 4
            "add %[x], %[x], t2\n"      // input += vl*4
            "add %[output], %[output], t2\n"    // x += vl*4
            "sub t0, t0, t1\n"                  // n -= vl

            "bnez t0, 1b\n"                     // loop
            : [x] "+r" (x), [output] "+r" (output)
            : [n] "r" (n)
            : "t0", "t1", "t2", "v0", "memory"
        );    
    }  
    CSR_READ(CSR_REG_MCYCLE, &vec_cycles[9]);       // LETTURA CSR                                                                 
}


///////////////////////////////////////////////
//                3 OUTPUT                   //
///////////////////////////////////////////////
// per vedere errore shoup:
// NTT KORN-LAMBIOTTE CON MUL SHOUP:
void ntt_korn_lambiotte_seal_3output(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Modulus *q, uint32_t *outStageA, uint32_t *outStageB, uint32_t *outStageC) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;

    for (size_t i = 0; i < n; i++) {
        x[i] = input[i];
    }

    size_t m = 1;

    /*
     * ============================================================
     * A) Stage: m = 1
     * KL_STANDARD_LOOP(x, broadcast(omegaTable[1]))
     * ============================================================
     */
    {
        uint32_t w = omegaTable[1];

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {

                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;

                if (in_v >= p || out_r + 1 >= p) {
                    break;
                }

                uint32_t u = x[in_u];
                uint32_t v = x[in_v];

                uint32_t r1, r2;
                butterfly_kl_seal(u, v, w, q, &r1, &r2);

                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }
    for(int i=0; i<n; i++){
        outStageA[i] = x[i];
    }

    /*
     * ============================================================
     * B) Stages: 1 < m < vector_length
     *
     * while m < vector_length:
     *     W <- omegaTable[m]
     *     KL_STANDARD_LOOP(x, W)
     *     m = 2m
     * ============================================================
     */
    while (m < vector_length && m < p) {

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {

                size_t root_idx = m + (lane % m);

                uint32_t w = omegaTable[root_idx];

                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;
                if (in_v >= p  || out_r + 1 >= p) {
                    break;
                }

                uint32_t u = x[in_u];
                uint32_t v = x[in_v];

                uint32_t r1, r2;
                butterfly_kl_seal(u, v, w, q, &r1, &r2);

                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }

        swap_ptr_u32(&x, &y);
        m <<= 1;
    }
    for(int i=0; i<n; i++){
        outStageB[i] = x[i];
    }

    /*
     * ============================================================
     * C) Stages: vector_length <= m < p
     *
     * while m < p:
     *     for i = 0 to m/vector_length - 1:
     *         index = i * vector_length
     *         W <- omegaTable[index + m]
     *         for j = 0 to p/(2m) - 1:
     *             U <- x[index + j*m]
     *             V <- x[index + j*m + p/2]
     *             y[(index + j*m)<<1 :: 2]     <- R1
     *             y[((index + j*m)<<1)+1 :: 2] <- R2
     *     SWAP ARRAYS(x,y)
     *     m = 2m
     * ============================================================
     */
    while (m < p) {

        for (size_t i = 0; i < m / vector_length; i++) {

            size_t index = i * vector_length;

            for (size_t j = 0; j < p / (2 * m); j++) {

                for (size_t lane = 0; lane < vector_length; lane++) {

                    size_t root_idx = m + index + lane;

                    uint32_t w = omegaTable[root_idx];

                    size_t in_u = index + lane + j * m;
                    size_t in_v = index + lane + j * m + (p >> 1);

                    size_t out_r = (index + lane + j * m) << 1;

                    if (in_v >= p  || out_r + 1 >= p) {
                        break;
                    }

                    uint32_t u = x[in_u];
                    uint32_t v = x[in_v];

                    uint32_t r1, r2;
                    butterfly_kl_seal(u, v, w, q, &r1, &r2);

                    y[out_r]     = r1;
                    y[out_r + 1] = r2;
                }
            }
        }
        swap_ptr_u32(&x, &y);
        m <<= 1;
    }
    for(int i=0; i<n; i++){
        outStageC[i] = x[i];
    }

    /*
     * Se il risultato finale è in tmp, lo ricopio in output.
     */
    if (x != output) {
        for (size_t i = 0; i < n; i++) {
            output[i] = x[i];
        }
    }
}


static inline uint32_t mul_mod_shoup_scalare_3output(uint32_t x, uint32_t w, uint32_t w_shoup, uint32_t q,  uint32_t *out_v, uint32_t *out_wshoup, uint32_t *out_qhat, uint32_t *out_y1, uint32_t *out_y2) {
    uint32_t x0 = x & 0xFFFFu;
    uint32_t x1 = x >> 16;
    uint32_t s0 = w_shoup & 0xFFFFu;
    uint32_t s1 = w_shoup >> 16;
    uint32_t p0 = x0 * s0;
    uint32_t p1 = x0 * s1;
    uint32_t p2 = x1 * s0;
    uint32_t p3 = x1 * s1;
    uint32_t carry = (p0 >> 16) + (p1 & 0xFFFFu) + (p2 & 0xFFFFu);
    uint32_t qhat = p3 + (p1 >> 16) + (p2 >> 16) + (carry >> 16);
    //uint32_t qhat = (uint32_t)(((uint64_t)x * (uint64_t)w_shoup) >> 32);

    uint32_t y1 = x * w;
    uint32_t y2 = qhat * q;
    uint32_t z = y1 - y2;
    if (z >= q) {
        z -= q;
    }
    // DEBUG:
    *out_v = x,
    *out_wshoup = w_shoup;
    *out_qhat = qhat;
    *out_y1 = y1;
    *out_y2 = y2;

    return z;
}
static inline void butterfly_kl_shoup_3output(uint32_t u, uint32_t v, uint32_t w, uint32_t w_shoup, const Modulus *mod, uint32_t *r1, uint32_t *r2,  uint32_t *out_v, uint32_t *out_wshoup, uint32_t *out_qhat, uint32_t *out_y1, uint32_t *out_y2) {
    uint32_t q = mod->value;
    uint32_t t = mul_mod_shoup_scalare_3output(v, w, w_shoup, q, out_v, out_wshoup, out_qhat, out_y1, out_y2);
    // IF PER DEBUG PER CAPIRE SE MUL MOD SHOUP PRODUCE VALORI NEL RANGE [0; q)
    /*
    if (t >= q) {
        uint32_t qhat = (uint32_t)(((uint64_t)v * (uint64_t)w_shoup) >> 32);
        uint32_t y1 = (uint32_t)((uint64_t)v * (uint64_t)w);
        uint32_t y2 = (uint32_t)((uint64_t)qhat * (uint64_t)q);
        uint32_t z  = y1 - y2;
        printf("ERRORE T\n");
        printf("v=%u w=%u w_shoup=%u q=%u\n", v, w, w_shoup, q);
        printf("qhat=%u y1=%u y2=%u z=%u t=%u\n", qhat, y1, y2, z, t);
        while (1);
    } */
    *r1 = add_mod(u, t, mod);
    *r2 = sub_mod(u, t, mod);    
}
void ntt_korn_lambiotte_shoup_3output(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Modulus *mod, uint32_t *outStageA, uint32_t *outStageB, uint32_t *outStageC, uint32_t *out_v, uint32_t *out_wshoup, uint32_t *out_qhat, uint32_t *out_y1, uint32_t *out_y2) {
    uint32_t *x = output;
    uint32_t *y = tmp;
    const size_t p = n;
    uint32_t q = mod->value;
    for (size_t i = 0; i < n; i++) {
        x[i] = input[i];
    }
    size_t m = 1;

    // STAGE A
    {
        uint32_t w = omegaTable[1];
        uint32_t ws = omegaTableShoup[1];
        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {
                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;
                if (in_v >= p || out_r + 1 >= p) {
                    break;
                }
                uint32_t r1, r2;
                butterfly_kl_shoup(x[in_u], x[in_v], w, ws, mod, &r1, &r2);
                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;
        m <<= 1;
    }
    for (size_t i = 0; i < n; i++) {
        outStageA[i] = x[i];
    }

    // STAGE B
    // DEBUG:
    uint32_t *v_debug_ptr = out_v;
    uint32_t *wshoup_debug_ptr = out_wshoup;
    uint32_t *qhat_ptr = out_qhat;
    uint32_t *y1_ptr = out_y1;
    uint32_t *y2_ptr = out_y2;
    while (m < vector_length && m < p) {
        for (size_t i = 0; i < p; i += 2 * vector_length) {
            for (size_t lane = 0; lane < vector_length; lane++) {
                size_t root_idx = m + (lane % m);
                uint32_t w  = omegaTable[root_idx];
                uint32_t ws = omegaTableShoup[root_idx];
                size_t in_u  = (i >> 1) + lane;
                size_t in_v  = (i >> 1) + lane + (p >> 1);
                size_t out_r = i + 2 * lane;
                if (in_v >= p || out_r + 1 >= p) {
                    break;
                }


                uint32_t r1, r2;
                butterfly_kl_shoup_3output(x[in_u], x[in_v], w, ws, mod, &r1, &r2, v_debug_ptr, wshoup_debug_ptr, qhat_ptr, y1_ptr, y2_ptr);
                // DEBUG:
                v_debug_ptr++;
                wshoup_debug_ptr++;
                qhat_ptr++;
                y1_ptr++;
                y2_ptr++;   // FINE DEBUG

                y[out_r]     = r1;
                y[out_r + 1] = r2;
            }
        }
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;
        m <<= 1;
    }
    for (size_t i = 0; i < n; i++) {
        outStageB[i] = x[i];
    }

    // STAGE C
    while (m < p) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;

            for (size_t j = 0; j < p / (2 * m); j++) {
                for (size_t lane = 0; lane < vector_length; lane++) {
                    size_t root_idx = m + index + lane;

                    uint32_t w  = omegaTable[root_idx];
                    uint32_t ws = omegaTableShoup[root_idx];

                    size_t in_u  = index + lane + j * m;
                    size_t in_v  = index + lane + j * m + (p >> 1);
                    size_t out_r = (index + lane + j * m) << 1;

                    if (in_v >= p || out_r + 1 >= p) {
                        break;
                    }

                    uint32_t r1, r2;
                    butterfly_kl_shoup(x[in_u], x[in_v], w, ws, mod, &r1, &r2);
                    y[out_r]     = r1;
                    y[out_r + 1] = r2;
                }
            }
        }

        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }

    for (size_t i = 0; i < n; i++) {
        outStageC[i] = x[i];
    }

    if (x != output) {
        for (size_t i = 0; i < n; i++) {
            output[i] = x[i];
        }
    }
}

void cve2_ntt_korn_lambiotte_shoup_3output(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms, uint32_t *outStageA, uint32_t *outStageB, uint32_t *outStageC, uint32_t *out_v, uint32_t *out_wshoup, uint32_t *out_qhat, uint32_t *out_y1, uint32_t *out_y2) {
    uint32_t *x = output;
    uint32_t *y = tmp;

    const size_t p = n;
    int m = 1;

    uint32_t w;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    uint32_t q_meno1 = q-1;
    
    
    // COPIO "INPUT" IN "X":
    asm volatile(
        "mv t0, %[n]\n"              // t0 = elementi rimanenti

        "1:\n"
        "vsetvli t1, t0, e32, m1\n"         // t1 = vl
        "vle32.v v0, (%[input])\n"          // v0     = input
        "vse32.v v0, (%[output])\n"         // output = v0 

        "slli t2, t1, 2\n"                  // byte = vl * 4
        "add %[input], %[input], t2\n"      // input += vl*4
        "add %[output], %[output], t2\n"    // x += vl*4
        "sub t0, t0, t1\n"                  // n -= vl

        "bnez t0, 1b\n"                     // loop
        : [input] "+r" (input), [output] "+r" (x)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
    x = output;
    y = tmp;


    
    // STAGE "A":
    w = omegaTable[1];
    uint32_t w_shoup = omegaTableShoup[1];
    for (size_t i = 0; i < p; i += 2 * vector_length) {

        asm volatile(
            "vsetvli t0, %[vector_lenght], e32, m1\n"

            // LOAD V = x[i/2 + k + p/2]
            "srai t5, %[i], 1\n"            // t5 = i / 2
            "add  t5, t5, %[p_half]\n"      // t5 = p/2 + i/2
            "slli t5, t5, 2\n"              // t5 = p/2 + i/2 * 4 byte
            "add  t5, %[x], t5\n"           // t5 = & x[p/2 + i/2]
            "vle32.v v2, (t5)\n"            // v2 = V = x[i/2+p/2, i/2+p/2 +1, i/2+p/2 +2, ..., i/2+p/2 +127]
            

            // BUTTERFLY:
            // 1) MUL MOD SHOUP:      T = V * W   mod q 
            "vmulhu.vx v7, v2, %[w_shoup]\n"     // v7 = qhat = high32(V * W_shoup)
            "vmul.vx   v3, v2, %[w]\n"           // v3 = y1   = low32(V * W)
            "vmul.vx   v8, v7, %[q]\n"           // v8 = y2   = low32(qhat * q)
            // z = y1 - y2
            "vsub.vv   v3, v8, v3\n"             // v3 = z = y1 - y2
            // if (z >= q) z -= q
            "vmsgtu.vx v0, v3, %[q_meno1]\n"     // mask = z > q-1 cioè z >= q
            "vsub.vx   v5, v0, x0\n"             // v5 = 0xFFFFFFFF se mask=1, altrimenti 0
            "vand.vx   v5, v5, %[q]\n"           // v5 = q oppure 0
            "vsub.vv   v3, v5, v3\n"             // v3 = z - q se necessario
            
            /* VERSIONE VECCHIA:                     
            "vmulhu.vx v1, v2, %[w_shoup]\n"    // v1[i] = 32MSB(V*Wshoup)
            "vmul.vx v3, v2, %[w]\n"            // v3[i] = 32LSB(V*W)
            "vmul.vx v4, v1, %[q]\n"            // v4[i] = 32LSB( 32MSB(V*Wshoup) * q )
            "vsub.vv v3, v4, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
            "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
            "vsub.vx v5, v0, x0\n"              // v5[i] = 0/F 
            "vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
            "vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
            */

            // LOAD U = x[i/2 + k]
            "srai t4, %[i], 1\n"            // t4 = i / 2
            "slli t4, t4, 2\n"              // t4 = (i / 2) * 4 byte
            "add  t4, %[x], t4\n"           // t4 = & x[i / 2]
            "vle32.v v1, (t4)\n"            // v1 = U = x[i/2, i/2+1, i/2+2, ..., i/2+127]

                                            // FIN QUI:
                                            // v3[i] = T = V * W   mod q
                                            // v1[i] = U
            
            // BUTTERFLY:
            // 2) ADD MOD:      r1 = u + t mod Q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v5, v0, x0\n"
            "vand.vx v2, v5, %[q]\n" 
            "vsub.vv v2, v2, v4\n"
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q

            // BUTTERFLY:
            // 3) SUB MOD:
            "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
            "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T, perché vsub è invertita
            "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            :
            : [x] "r"(x), [y] "r"(y), [i] "r"(i), [w] "r"(w), [w_shoup] "r"(w_shoup), [vector_lenght] "r"(vector_length),
              [q] "r"(q), [q_meno1] "r"(q_meno1), [p_half] "r"(p >> 1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
            : "t0", "t4", "t5", "v0","v1","v2","v3","v4","v5","v6","v7","v8","v9","v10","v11","memory"
        );
        strided_store_r1_r2_to_ram(&y[i], vector_length);                            
    }
    
    // SWAP x <-> y
    uint32_t *swap_tmp = x;
    x = y;
    y = swap_tmp;    
                                          
    for(int i=0; i<n; i++){
        outStageA[i] = x[i];
    }

    
    // STAGE "B":
    //DEBUG:
    uint32_t *v_debug_ptr       = out_v;
    uint32_t *wshoup_debug_ptr  = out_wshoup;
    uint32_t *qhat_ptr          = out_qhat;
    uint32_t *y1_ptr            = out_y1;
    uint32_t *y2_ptr            = out_y2;
    m = 2;
    while (m < vector_length) {

        uint32_t w_vec[vector_length];                                  // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        uint32_t w_shoup_vec[vector_length];                            // TO DO: LO POSSO SPOSTARE FUORI DA WHILE (se si fallo anche nelle altre tre funzioni: F_mulmod, F_store)
        for (size_t k = 0; k < vector_length; k++) {
            size_t index = m + (k % m);
            w_vec[k]       = omegaTable[index];
            w_shoup_vec[k] = omegaTableShoup[index];
        }

        for (size_t i = 0; i < p; i += 2 * vector_length) {
            int n_remaining = vector_length;
            uint32_t *u_ptr = &x[i >> 1];
            uint32_t *v_ptr = &x[(i >> 1) + (p >> 1)];
            uint32_t *y_ptr = &y[i];
            const uint32_t *w_ptr = w_vec;
            const uint32_t *w_shoup_ptr = w_shoup_vec;
        

            asm volatile(
                "vsetvli t0, %[vector_length], e32, m1\n"
                // LOAD V, W:
                "vle32.v v2, (%[v])\n"          // v2[i] = V
                "vle32.v v4, (%[w])\n"          // v4[i]m= W
                "vle32.v v6, (%[w_shoup])\n"    // v6[i]m= W_SHOUP


                // BUTTERFLY:
                // 1) MUL MOD SHOUP:      T = V * W   mod q
                "vmulhu.vv v7, v2, v6\n"             // v7 = qhat = high32(V * W_shoup)
                "vmul.vv   v3, v2, v4\n"             // v3 = y1   = low32(V * W)
                "vmul.vx   v8, v7, %[q]\n"           // v8 = y2   = low32(qhat * q)
                // DEBUG salvataggio debug:
                "vse32.v v2, (%[out_v])\n"
                "vse32.v v6, (%[out_wshoup])\n"
                "vse32.v v7, (%[out_qhat])\n"
                "vse32.v v3, (%[out_y1])\n"
                "vse32.v v8, (%[out_y2])\n"
                "slli t2, t0, 2\n"
                "add %[out_v], %[out_v], t2\n"
                "add %[out_wshoup], %[out_wshoup], t2\n"
                "add %[out_qhat], %[out_qhat], t2\n"
                "add %[out_y1], %[out_y1], t2\n"
                "add %[out_y2], %[out_y2], t2\n"
                // z = y1 - y2
                "vsub.vv   v3, v8, v3\n"             // v3 = z = y1 - y2
                // if (z >= q) z -= q
                "vmsgtu.vx v0, v3, %[q_meno1]\n"
                "vsub.vx   v5, v0, x0\n"
                "vand.vx   v5, v5, %[q]\n"
                "vsub.vv   v3, v5, v3\n"
                /* VERSIONE VECCHIA:
                "vmulhu.vv v1, v2, v6\n"            // v1[i] = 32MSB(V*Wshoup)
                "vmul.vv v3, v2, v4\n"              // v3[i] = 32LSB(V*W)
                "vmul.vx v5, v1, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q )
                "vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q )
                "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
                "vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                "vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                "vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q ) - 0/q
                */
            
                
                // LOAD U
                "vle32.v v1, (%[u])\n"                  // FIN QUI:
                                                        // v3[i] = T  = V * W   mod q
                                                        // v1[i] = U

                // BUTTERFLY:
                // 2) ADD MOD:      r1 = u + t mod Q
                "vadd.vv v4, v1, v3\n"
                "vmsgtu.vx v0, v4, %[q_meno1]\n"
                "vsub.vx v5, v0, x0\n"
                "vand.vx v2, v5, %[q]\n" 
                "vsub.vv v2, v2, v4\n"
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q

                // BUTTERFLY:
                // 3) SUB MOD:
                "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q

                : [u] "+r"(u_ptr), [v] "+r"(v_ptr), [w] "+r"(w_ptr), [w_shoup] "+r"(w_shoup_ptr), [y] "+r"(y_ptr), [out_v] "+r"(v_debug_ptr), [out_wshoup] "+r"(wshoup_debug_ptr), [out_qhat] "+r"(qhat_ptr),  [out_y1] "+r"(y1_ptr), [out_y2] "+r"(y2_ptr)
                : [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1), [vector_length] "r"(vector_length), 
                  [stride] "r"(8)   // stride 2 * 4 byte
                : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7","v8","v9","v10","v11","memory"
            );
            // STORE:
            strided_store_r1_r2_to_ram(y_ptr, vector_length);          
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }

    for(int i=0; i<n; i++){
        outStageB[i] = x[i];
    }


    
    // STAGE "C":
    m = vector_length;
    while (m < n) {
        for (size_t i = 0; i < m / vector_length; i++) {
            size_t index = i * vector_length;
            const uint32_t *w_ptr = &omegaTable[index + m];
            const uint32_t *w_shoup_ptr = &omegaTableShoup[index + m];

            
            for (size_t j = 0; j < n / (2 * m); j++) {
                size_t n_remaining = vector_length;
                uint32_t *u_ptr = &x[index + j * m];
                uint32_t *v_ptr = &x[index + j * m + n / 2];
                uint32_t *y_ptr = &y[(index + j * m) << 1];

                asm volatile(
                    "vsetvli t0, %[vl], e32, m1\n"   
                    // LOAD V, W:
                    "vle32.v v2, (%[v])\n"
                    "vle32.v v4, (%[w])\n"
                    "vle32.v v6, (%[w_shoup])\n"
                

                    // BUTTERFLY:
                    // 1) MUL MOD SHOUP:      T = V * W   mod q
                    "vmulhu.vv v7, v2, v6\n"             // v7 = qhat = high32(V * W_shoup)
                    "vmul.vv   v3, v2, v4\n"             // v3 = y1   = low32(V * W)
                    "vmul.vx   v8, v7, %[q]\n"           // v8 = y2   = low32(qhat * q)
                    // z = y1 - y2
                    "vsub.vv   v3, v8, v3\n"             // v3 = z = y1 - y2
                    // if (z >= q) z -= q
                    "vmsgtu.vx v0, v3, %[q_meno1]\n"
                    "vsub.vx   v5, v0, x0\n"
                    "vand.vx   v5, v5, %[q]\n"
                    "vsub.vv   v3, v5, v3\n"
                    
                    /* VERSIONE VECCHIA:
                    "vmul.vv v3, v2, v4\n"              // v3[i] = 32LSB(V*W)
                    "vmul.vx v5, v1, %[q]\n"            // v5[i] = 32LSB( 32MSB(V*Wshoup) * q)
                    "vsub.vv v3, v5, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q)
                    "vmsgtu.vx v0, v3, %[q_meno1]\n"    // v0[i] = 0/1
                    "vsub.vx v5, v0, x0\n"              // v5[i] = 0/F
                    "vand.vx v6, v5, %[q]\n"            // v6[i] = 0/q 
                    "vsub.vv v3, v6, v3\n"              // v3[i] = 32LSB(V*W) - 32LSB( 32MSB(V*Wshoup) * q) - 0/q
                    */
                
                    // LOAD U:
                    "vle32.v v1, (%[u])\n"                  // FIN QUI: 
                                                            // v3[i] = T = V * W   mod q
                                                            // v1[i] = U

                    // BUTTERFLY:
                    // 2) ADD MOD:      r1 = u + t mod Q
                    "vadd.vv v4, v1, v3\n"
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"
                    "vsub.vx v5, v0, x0\n"
                    "vand.vx v2, v5, %[q]\n" 
                    "vsub.vv v2, v2, v4\n"
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q

                    // BUTTERFLY:
                    // SUB MOD:
                    // 3) SUB MOD:
                    "vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                    "vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    "vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    "vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    "vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q
                    :
                    : [u] "r"(u_ptr), [v] "r"(v_ptr), [y] "r"(y_ptr), [w] "r"(w_ptr), [w_shoup] "r"(w_shoup_ptr), [q] "r"(q), [vl] "r"(vector_length),
                      [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
                    : "t0", "t1", "t2", "v0","v1","v2","v3","v4","v5","v6","v7","v8","v9","v10","v11", "memory"
                );
                // STRIDED STORE (stride 2)
                strided_store_r1_r2_to_ram(y_ptr, vector_length);                      
            }
        }
        // SWAP x <-> y
        uint32_t *swap_tmp = x;
        x = y;
        y = swap_tmp;

        m <<= 1;
    }
    for(int i=0; i<n; i++){
        outStageC[i] = x[i];
    }

 
    // Se il risultato finale è in tmp, lo ricopio in output:
    if (x != output) {
        asm volatile(
            "mv t0, %[n]\n"                     // t0 = elementi rimanenti

            "1:\n"
            "vsetvli t1, t0, e32, m1\n"         // t1 = vl
            "vle32.v v0, (%[x])\n"              // v0     = x
            "vse32.v v0, (%[output])\n"         // output = x 

            "slli t2, t1, 2\n"                  // byte = vl * 4
            "add %[x], %[x], t2\n"      // input += vl*4
            "add %[output], %[output], t2\n"    // x += vl*4
            "sub t0, t0, t1\n"                  // n -= vl

            "bnez t0, 1b\n"                     // loop
            : [x] "+r" (x), [output] "+r" (output)
            : [n] "r" (n)
            : "t0", "t1", "t2", "v0", "memory"
        );    
    }                                                                 
}



/*
///////////////////////////////////////////////////////////////////////////////////////////////////////
////                                                                                               ////
////                                      ROOTS                                                    ////
////                                                                                               ////
///////////////////////////////////////////////////////////////////////////////////////////////////////
// GENERAZIONE ROOTS: coerente col paper
static uint32_t modexp_u32(uint32_t base, uint32_t exp, uint32_t mod)
{
    uint64_t result = 1;
    uint64_t b = base;

    while (exp > 0) {
        if (exp & 1) {
            result = (result * b) % mod;
        }
        b = (b * b) % mod;
        exp >>= 1;
    }

    return (uint32_t)result;
}
static int factorize_u32(uint32_t x, uint32_t *factors, int max_factors)
{
    int count = 0;

    if ((x % 2) == 0) {
        factors[count++] = 2;
        while ((x % 2) == 0) {
            x /= 2;
        }
    }

    for (uint32_t p = 3; p * p <= x; p += 2) {
        if ((x % p) == 0) {
            if (count >= max_factors) {
                return -1;
            }

            factors[count++] = p;

            while ((x % p) == 0) {
                x /= p;
            }
        }
    }

    if (x > 1) {
        if (count >= max_factors) {
            return -1;
        }

        factors[count++] = x;
    }

    return count;
}
static uint32_t find_primitive_root_prime(uint32_t q)
{
    uint32_t factors[16];
    int nfactors = factorize_u32(q - 1, factors, 16);

    for (uint32_t g = 2; g < q; g++) {
        int ok = 1;

        for (int i = 0; i < nfactors; i++) {
            if (modexp_u32(g, (q - 1) / factors[i], q) == 1) {
                ok = 0;
                break;
            }
        }

        if (ok) {
            return g;
        }
    }

    return 0;
}
void generate_omegaTable_kl(uint32_t *omegaTable, size_t n, uint32_t q)
{
    //
     // Formato Korn-Lambiotte:
     //
     // stage m = 1, 2, 4, ..., n/2
     // j = 0 ... m-1
     //
     // omegaTable[m + j] = omega^(j * n / (2*m)) mod q
     //
     // dove omega è una radice primitiva n-esima modulo q.
     //

    if (((q - 1) % n) != 0) {
        return;
    }

    uint32_t g = find_primitive_root_prime(q);

    uint32_t omega = modexp_u32(g, (q - 1) / n, q);

    omegaTable[0] = 1;

    for (size_t m = 1; m < n; m <<= 1) {
        size_t step = n / (2 * m);

        for (size_t j = 0; j < m; j++) {
            omegaTable[m + j] = modexp_u32(omega, j * step, q);
        }
    }
}
*/