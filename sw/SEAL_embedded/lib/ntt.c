// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT license.

/**
@file ntt.c
*/

#include "ntt.h"

#include <stdio.h>

#include "defines.h"
#include "fft.h"
#include "fileops.h"
#include "parameters.h"
#include "polymodarith.h"
#include "uintmodarith.h"
#include "util_print.h"

#if defined(SE_NTT_OTF) || defined(SE_NTT_ONE_SHOT)
ZZ get_ntt_root(size_t n, ZZ q);  // defined below
#endif

void ntt_roots_initialize(const Parms *parms, ZZ *ntt_roots)
{
#ifdef SE_REVERSE_CT_GEN_ENABLED
    SE_UNUSED(parms);
    SE_UNUSED(ntt_roots);
    if (parms->skip_ntt_load) return;
#endif

#ifdef SE_NTT_OTF
    SE_UNUSED(parms);
    SE_UNUSED(ntt_roots);
    return;
#endif

    se_assert(parms && parms->curr_modulus && ntt_roots);

#ifdef SE_NTT_ONE_SHOT
    size_t n     = parms->coeff_count;
    size_t logn  = parms->logn;
    Modulus *mod = parms->curr_modulus;

    ZZ root      = get_ntt_root(n, mod->value);
    ZZ power     = root;
    ntt_roots[0] = 1;  // Not necessary but set anyway
    for (size_t i = 1; i < n; i++)
    {
        ntt_roots[bitrev(i, logn)] = power;
        power                      = mul_mod(power, root, mod);
    }
#elif defined(SE_NTT_FAST)
    load_ntt_fast_roots(parms, (MUMO *)ntt_roots);
#elif defined(SE_NTT_REG)
    load_ntt_roots(parms, ntt_roots);
#else
    se_assert(0);
#endif
}

#ifdef SE_NTT_FAST
/**
Performs a "fast" (a.k.a. "lazy") negacyclic in-place NTT using the Harvey butterfly. Only used if
"SE_NTT_FAST" is defined. See SEAL_Embedded paper for a more detailed description. "Lazy"-ness
refers to fact that we here we lazily opt to reduce values only at the very end.

@param[in]     parms           Parameters set by ckks_setup
@param[in]     ntt_fast_roots  NTT roots set by ntt_roots_initialize
@param[in,out] vec             Input/output polynomial of n ZZ elements
*/
void ntt_lazy_inpl(const Parms *parms, const MUMO *ntt_fast_roots, ZZ *vec)
{
    se_assert(parms && ntt_fast_roots && vec);
    size_t n     = parms->coeff_count;
    Modulus *mod = parms->curr_modulus;
    ZZ two_q     = mod->value << 1;

    // -- Return the NTT in scrambled order
    size_t h  = 1;
    size_t tt = n / 2;
    // size_t root_idx = 1;

    for (int i = 0; i < parms->logn; i++, h *= 2, tt /= 2)  // Rounds
    {
        // print_poly_full("s in ntt", vec, n);
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // Groups
        {
            const MUMO *s = &(ntt_fast_roots[h + j]);
            // const MUMO *s = &(ntt_fast_roots[bitrev(h + j, parms->logn)]);
            // const MUMO *s = &(ntt_fast_roots[root_idx++]);

            // -- The Harvey butterfly. Assume val1, val2 in [0, 2p)
            // -- Return vec[k], vec[k+tt] in [0, 4p)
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
#else


///////////////////////////////////////////////////
// RICK: FUNCTION TO GENERATE ROOT FOR MUL SHOUP //
///////////////////////////////////////////////////
static inline uint32_t shoup_precompute_u32(uint32_t w, uint32_t q) {
    return (uint32_t)((((uint64_t)w) << 32) / q);
}
void generate_omegaTable_shoup_u32(const uint32_t *omegaTable, uint32_t *omegaTableShoup, size_t n, const Parms *parms) {
    uint32_t q = parms->curr_modulus->value;

    for (size_t i = 0; i < n; i++) {
        omegaTableShoup[i] = shoup_precompute_u32(omegaTable[i], q);
    }
}




/**
Performs a negacyclic in-place NTT using the Harvey butterfly. Only used if SE_NTT_FAST is not
defined.

If SE_NTT_REG or SE_NTT_ONE_SHOT is defined, will use regular NTT computation.
Else, (SE_NTT_OTF is defined), will use truly "on-the-fly" NTT computation. In this last case,
'ntt_roots' may be null (and will be ignored).

@param[in]     parms      Parameters set by ckks_setup
@param[in]     ntt_roots  NTT roots set by ntt_roots_initialize. Ignored if SE_NTT_OTF is defined.
@param[in,out] vec        Input/output polynomial of n ZZ elements
*/
void ntt_non_lazy_inpl(const Parms *parms, const ZZ *ntt_roots, ZZ *vec)
{
    se_assert(parms && parms->curr_modulus && vec);
    size_t n = parms->coeff_count;
    size_t logn = parms->logn;
    Modulus *mod = parms->curr_modulus;

    // -- Return the NTT in scrambled order
    size_t h = 1;
    size_t tt = n / 2;

#ifdef SE_NTT_OTF
    SE_UNUSED(ntt_roots);
    ZZ root = get_ntt_root(n, mod->value);
#endif

    for (size_t i = 0; i < logn; i++, h *= 2, tt /= 2)  // rounds
    {
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
        {
#ifdef SE_NTT_OTF
            // printf("h+j: %zu\n", h+j);
            // ZZ power = bitrev(h+j, logn);
            // ZZ s     = exponentiate_uint_mod(root, power, mod);
            ZZ power = h + j;
            ZZ s = exponentiate_uint_mod_bitrev(root, power, logn, mod);
#else
            se_assert(ntt_roots);
            ZZ s = ntt_roots[h + j];
#endif
            // -- The Harvey butterfly. Assume val1, val2 in [0, 2p)
            // -- Return vec[k], vec[k+tt] in [0, 4p)
            for (size_t k = kstart; k < (kstart + tt); k++)  // pairs
            {
                ZZ u = vec[k];
                ZZ v = mul_mod(vec[k + tt], s, mod);
                vec[k] = add_mod(u, v, mod);       // vec[k]    = u + v;
                vec[k + tt] = sub_mod(u, v, mod);  // vec[k+tt] = u - v;
            }
        }
    }
}
#endif

void ntt_inpl(const Parms *parms, const ZZ *ntt_roots, ZZ *vec)
{
    se_assert(parms && parms->curr_modulus && vec);
#ifdef SE_NTT_FAST
    se_assert(ntt_roots);
    ntt_lazy_inpl(parms, (MUMO *)ntt_roots, vec);
    // print_poly_full("vec", vec, parms->coeff_count);

    // -- Finally, we might need to reduce coefficients modulo q, but we know each
    //    coefficient is in the range [0, 4q). Since word size is controlled, this
    //    should be fast.
    ZZ q     = parms->curr_modulus->value;
    ZZ two_q = q << 1;
    for (size_t i = 0; i < parms->coeff_count; i++)
    {
        if (vec[i] >= two_q) vec[i] -= two_q;
        if (vec[i] >= q) vec[i] -= q;
    }
#else
    ntt_non_lazy_inpl(parms, ntt_roots, vec);
#endif
}


void vicuna_copy(uint32_t *dest, const uint32_t *source, size_t n){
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
        : [input] "+r" (source), [output] "+r" (dest)
        : [n] "r" (n)
        : "t0", "t1", "t2", "v0", "memory"
    );
}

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


    printf("Stage A: w=%u w_shoup=%u q=%u\n", w, omegaTableShoup, q);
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
            ////"vmsgtu.vv v0, v3, v1\n"        // mask = T > U
            "vmsgtu.vv v0, v3, v1\n"

            ////"vsub.vv  v5, v1, v3\n"
            ////"vsub.vv  v4, v1, v3\n"
            //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T, 
            "vmv.v.v v5, v1\n"
            "vadd.vx v5, v5, %[q], v0.t\n"

            ////"vadd.vx v5, v5, %[q], v0.t\n" //TRUCCO MATTIA
            //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
            //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
            //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                            // FIN QUI:
                                            // v3[i] = T  = V * W   mod q
                                            // v1[i] = U
                                            // v2[i] = R1 = U + T mod q
                                            // v4[i] = R2 = U - T mod q
            "vsub.vv v5, v5, v3\n"
            
            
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
    //print_poly("dopo stage A:", x, n);                                     


    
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
                ////"vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                "vmsgtu.vv v0, v3, v1\n"

                ////"vsub.vv  v5, v1, v3\n"
                ////"vsub.vv  v4, v1, v3\n"
                //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                "vmv.v.v v5, v1\n"
                "vadd.vx v5, v5, %[q], v0.t\n"

                ////"vadd.vx v5, v5, %[q], v0.t\n" //TRUCCO MATTIA
                //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                // FIN QUI:
                                                // v3[i] = T  = V * W   mod q
                                                // v1[i] = U
                                                // v2[i] = R1 = U + T mod q
                                                // v4[i] = R2 = U - T mod q
                "vsub.vv v5, v5, v3\n"
            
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
    //print_poly("dopo stage B:", x, n);                                     


    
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
                    ////"vmsgtu.vv v0, v3, v1\n"        // mask = T > U
                    "vmsgtu.vv v0, v3, v1\n"

                    ////"vsub.vv  v5, v1, v3\n"
                    ////"vsub.vv  v4, v1, v3\n"
                    //"vsub.vv  v4, v3, v1\n"         // v4[i] = U - T
                    "vmv.v.v v5, v1\n"
                    "vadd.vx v5, v5, %[q], v0.t\n"

                    ////"vadd.vx v5, v5, %[q], v0.t\n"
                    ////"vadd.vx v4, v4, %[q], v0.t\n" //TRUCCO MATTIA
                    //"vsub.vx  v5, v0, x0\n"         // v5[i] = 0 - mask
                    //"vand.vx  v5, v5, %[q]\n"       // v5[i] = q se T > U, altrimenti 0
                    //"vadd.vv  v4, v4, v5\n"         // v4[i] = R2
                                                    // FIN QUI:
                                                    // v3[i] = T  = V * W   mod q
                                                    // v1[i] = U
                                                    // v2[i] = R1 = U + T mod q
                                                    // v4[i] = R2 = U - T mod q
                    "vsub.vv v5, v5, v3\n"
                    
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
    //print_poly("dopo stage C:", x, n);                                     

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

void vicuna_mul_mod(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n)
{
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *a_ptr = a;      // puntatore alla RAM del vettore input   
    const uint32_t *b_ptr = b;      // puntatore alla RAM del vettore input   
    uint32_t       *prod_mod_ptr = prod_mod;      // puntatore alla RAM del vettore bar_res (risultato)
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v3, 0(%[a_ptr])\n"           // v3 = a                        
        "vle32.v v4, 0(%[b_ptr])\n"           // v4 = b

        // ALGORITHM:
        // MUL WIDE:
        "vmul.vv v1, v3, v4\n"                  // v1 = 32LSB( a*b )   diventa input_0 nella barett
        "vmulhu.vv v2, v3, v4\n"                // v2 = 32MSB( a*b )   diventa input_1 nella barrett
 
        // BARRETT:
        // ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        
        "li t5, 1\n"                                                
        "vadd.vx v5, v5, t5, v0.t\n"
        //"vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        
        "vadd.vx v3, v3, t5, v0.t\n"
        ////"vmv.v.v v6, v3\n"
        ////"vadd.vx v6, v6, t5, v0.t\n"
        //"vadd.vv v6, v3, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        
        "vmul.vx v7, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v7, v7, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        
        "vadd.vv v7, v7, v3\n"
        ////"vadd.vv v7, v7, v6\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v7, v7, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        
        "vsub.vv v7, v1, v7\n"
        //"vsub.vv v7, v7, v1\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v7, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
                                               
        ////"vmv.v.i v1, 0\n"
        ////"vmerge.vim v1, v1, -1, v0\n"
        //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        
        ////"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v7, v7, %[q], v0.t\n" // TRUCCO MATTIA                                        
        ////"vsub.vv v3, v7, v2\n"
        //"vsub.vv v3, v2, v7\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v7, 0(%[prod_mod_ptr])\n"     
        ////"vse32.v v3, 0(%[prod_mod_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"                  // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[prod_mod_ptr], %[prod_mod_ptr], t1\n"    // prod_mod = prod_mod + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [prod_mod_ptr] "+r"(prod_mod_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "memory"
    );
    return;
}


#if defined(SE_NTT_OTF) || defined(SE_NTT_ONE_SHOT)
/**
Helper function to return root for certain modulus prime values if SE_NTT_OTF or SE_NTT_ONE_SHOT is
used. Implemented as a table lookup.

@param[in] n  Transform size (i.e. polynomial ring degree)
@param[in] q  Modulus value
*/
ZZ get_ntt_root(size_t n, ZZ q)
{
    /**
    For custom primes:
    Add cases for custom primes at the indicated locations.
    Note that this is only required if:
        1) paramaters (specifically, primes) desired are of custom (i.e., non-default) type
        2) NTT type is of compute ("on-the-fly" or "one-shot") type

    If any of the above conditions are false, no modifications to this file are needed.
    Note: wolframalpha is a good tool to use to calculate constants.
    */

    ZZ root;  // i.e. w = first power of NTT root
    switch (n)
    {
        case 1024:
            // -- Add cases for custom primes here
            se_assert(q == 134012929);
            root = 142143;
            break;
        case 2048:
            // -- Add cases for custom primes here
            se_assert(q == 134012929);
            root = 85250;
            break;
        case 4096:
            switch (q)
            {
                // -- Add cases for custom primes here
                case 134012929: root = 7470; break;     // 27 bit
                case 134111233: root = 3856; break;     // 27 bit
                case 134176769: root = 24149; break;    // 27 bit
                case 1053818881: root = 503422; break;  // 30 bit
                case 1054015489: root = 16768; break;   // 30 bit
                case 1054212097: root = 7305; break;    // 30 bit

                default: {
                    printf("Error! Need first power of root for ntt, n = 4K\n");
                    print_zz("Modulus value", q);
                    exit(1);
                }
            }
            break;
        case 8192:
            switch (q)
            {
                // -- Add cases for custom primes here
                case 1053818881: root = 374229; break;
                case 1054015489: root = 123363; break;
                case 1054212097: root = 79941; break;
                case 1055260673: root = 38869; break;
                case 1056178177: root = 162146; break;
                case 1056440321: root = 81884; break;
                default: {
                    printf("Error! Need first power of root for ntt, n = 8K\n");
                    print_zz("Modulus value", q);
                    exit(1);
                }
            }
            break;
        case 16384:  // TODO: ADD A FLAG TO TURN THESE OFF?
            switch (q)
            {
                // -- Add cases for custom primes here
                case 1053818881: root = 13040; break;
                case 1054015489: root = 507; break;
                case 1054212097: root = 1595; break;
                case 1055260673: root = 68507; break;
                case 1056178177: root = 3073; break;
                case 1056440321: root = 6854; break;
                case 1058209793: root = 44467; break;
                case 1060175873: root = 16117; break;
                case 1060700161: root = 27607; break;
                case 1060765697: root = 222391; break;
                case 1061093377: root = 105471; break;
                case 1062469633: root = 310222; break;
                case 1062535169: root = 2005; break;
                default: {
                    printf("Error! Need first power of root for ntt, n = 16K\n");
                    print_zz("Modulus value", q);
                    exit(1);
                }
            }
            break;
        default: {
            printf("Error! Need first power of root for ntt\n");
            print_zz("Modulus value", q);
            exit(1);
        }
    }
    return root;
}
#endif
