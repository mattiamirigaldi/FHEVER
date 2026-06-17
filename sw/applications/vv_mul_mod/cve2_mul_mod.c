#include "kernels.h"
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per mul_mod()
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus


__attribute__((noinline)) void profile_SEAL_mul_mod(const uint32_t *a, const uint32_t *b, uint32_t *prod_mod_seal, const Modulus *modulus, int n) {
    for(int i = 0; i < n; i++) {
            prod_mod_seal[i] = mul_mod(a[i], b[i], modulus);
    }
    return;
}




// BARRETT CON TEMPO DI VITA OTTIMIZZATO
void cve2_mul_mod(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n)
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
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v4, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v3, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v7, v6, v4\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v7\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v6, v3, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v7, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v7, v7, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v7, v7, v6\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v7, v7, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v7, v7, v1\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v7, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v3, v2, v7\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v3, 0(%[prod_mod_ptr])\n"     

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




// BARRETT CON TEMPO DI VITA OTTIMIZZATO
void cve2_mul_mod_4mul(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n)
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
        "vsetvli t0, %[n_rimanenti], e32, m4\n"

        // LOAD:
        "vle32.v v12, 0(%[a_ptr])\n"           // v3 = a                        
        "vle32.v v16, 0(%[b_ptr])\n"           // v4 = b

        // ALGORITHM:
        // MUL WIDE:
        "vmul.vv v4, v12, v16\n"                  // v1 = 32LSB( a*b )   diventa input_0 nella barett
        "vmulhu.vv v8, v12, v16\n"                // v2 = 32MSB( a*b )   diventa input_1 nella barrett
 
        // BARRETT:
        // ROUND 1:
        "vmulhu.vx v12, v4, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v16, v4, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v20, v4, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v24, v12, v16\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v12, v24\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v20, v20, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v16, v8, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v12, v8, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v28, v24, v16\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v24, v28\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v24, v12, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v28, v8, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v28, v28, v20\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v28, v28, v24\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v28, v28, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v28, v28, v4\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v28, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v4, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v8, v4, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v12, v8, v28\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v12, 0(%[prod_mod_ptr])\n"     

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
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "v20", "v24", "v28", "memory"
    );
    return;
}





void cve2_mul_mod_vmv(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n)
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
        "vsetvli t0, %[n_rimanenti], e32, m1\n"
        "vmv.v.x v12, %[const_ratio_0]\n"       // v12 = const_ratio_0
        "vmv.v.x v13, %[const_ratio_1]\n"       // v13 = const_ratio_1

        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[a_ptr])\n"           // v1 = a                        
        "vle32.v v2, 0(%[b_ptr])\n"           // v2 = b

        // ALGORITHM:
        // MUL WIDE:
        "vmul.vv v14, v1, v2\n"                  // v14 = 32LSB( a*b )   diventa input_0 nella barett
        "vmulhu.vv v15, v1, v2\n"                // v15 = 32MSB( a*b )   diventa input_1 nella barrett

        // BARRETT:
        // ROUND 1:
        "vmulhu.vv v3, v14, v12\n"              // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v14, %[const_ratio_1]\n"   // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vv v5, v14, v13\n"              // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v7, v15, %[const_ratio_0]\n"   // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vv v8, v15, v12\n"              // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v11, v15, %[const_ratio_1]\n"  // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v11, v11, v14\n"               // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v3, 0(%[prod_mod_ptr])\n"     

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
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", "memory"
    );
    return;
}



// BARRETT CON TEMPO DI VITA OTTIMIZZATO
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



// BARRETT CON TEMPO DI VITA OTTIMIZZATO
void vicuna_mul_mod_4mul(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n)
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
        "vsetvli t0, %[n_rimanenti], e32, m4\n"

        // LOAD:
        "vle32.v v12, 0(%[a_ptr])\n"           // v3 = a                        
        "vle32.v v16, 0(%[b_ptr])\n"           // v4 = b

        // ALGORITHM:
        // MUL WIDE:
        "vmul.vv v4, v12, v16\n"                  // v1 = 32LSB( a*b )   diventa input_0 nella barett
        "vmulhu.vv v8, v12, v16\n"                // v2 = 32MSB( a*b )   diventa input_1 nella barrett
 
        // BARRETT:
        // ROUND 1:
        "vmulhu.vx v12, v4, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v16, v4, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v20, v4, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v24, v12, v16\n"                  // v6 = middle_low    = right_hw + middle_temp_0 
        "vmsgtu.vv v0, v12, v24\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        
        "li t5, 1\n"                                                
        "vadd.vx v20, v20, t5, v0.t\n"
        //"vadd.vv v20, v20, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v16, v8, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v12, v8, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v28, v24, v16\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v24, v28\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        
        "vadd.vx v12, v12, t5, v0.t\n"
        ////"vmv.v.v v24, v12\n"
        ////"vadd.vx v24, v24, t5, v0.t\n"
        //"vadd.vv v24, v12, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        
        "vmul.vx v28, v8, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v28, v28, v20\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        
        "vadd.vv v28, v28, v12\n"
        ////"vadd.vv v28, v28, v24\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v28, v28, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        
        "vsub.vv v28, v4, v28\n"
        //"vsub.vv v28, v28, v4\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v28, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        
        ////"vmv.v.i v4, 0\n"
        ////"vmerge.vim v4, v4, -1, v0\n" 
        //"vsub.vx v4, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        ////"vand.vx v8, v4, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v28, v28, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
        ////"vsub.vv v12, v28, v8\n"
        //"vsub.vv v12, v8, v28\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v28, 0(%[prod_mod_ptr])\n"     
        ////"vse32.v v12, 0(%[prod_mod_ptr])\n"     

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
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "v20", "v24", "v28", "memory"
    );

    return;
}