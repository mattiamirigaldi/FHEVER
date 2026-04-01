#include "kernels.h"
#include "../../SEAL_embedded/lib/modulo.h"         // per barrett_reduce_64input_32modulus()
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus


__attribute__((noinline)) void profile_SEAL_barrett_reduce_64input(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n) {
    uint32_t input[2];
    for(int i = 0; i < n; i++) {
            input[0] = input_0[i];
            input[1] = input_1[i];
            bar_res_seal[i] = barrett_reduce_64input_32modulus(input, modulus);
    }
    return;
}


// DOMANDA:
// 1) INPUT LO USO COME VETTORE 1 x 2xn: 32msb(i=0), 32lsb(i=0), 32msb(i=1), 32lsb(i=1), ...

//        O LO USO COME MATRICE n x 2  : 32msb(i=0), 32lsb(i=0)
//                                       32msb(i=1), 32lsb(i=1) 
//                                       ...       , ...

//        O LO USO COME MATRICE 2 x n  : 32msb(i=0), 32msb(i=1), 32msb(i=2), ...
//                                       32lsb(i=0), 32lsb(i=1), 32lsb(i=2), ...

//        o RICEVO 2 VETTORI CIASCUNO DA n: input0[i]= 32lsb    input1[i]=3
void cve2_barrett_reduce_64input_32modulus(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n)
{  
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
   
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[input_0_ptr])\n"           // v1 = input_0                        
        "vle32.v v2, 0(%[input_1_ptr])\n"           // v2 = input_1

        // ALGORITHM:
        // ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         // TO DO: VEDI SE FUNZIONA LA vmulhu.vX
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp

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
        "vse32.v v3, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n"         // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n"         // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n"         // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
    );
    

    return;
}






void cve2_barrett_reduce_64input_32modulus_vmv(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n) {
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
   
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "vmv.v.x v12, %[const_ratio_0]\n"       // v12 = const_ratio_0
        "vmv.v.x v13, %[const_ratio_1]\n"       // v13 = const_ratio_1

        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[input_0_ptr])\n"           // v1 = input_0                        
        "vle32.v v2, 0(%[input_1_ptr])\n"           // v2 = input_1

        // ALGORITHM:
        // ROUND 1:
        "vmulhu.vv v3, v1, v12\n"  // v3 = right_hw      = input_0 * const_ratio_0         // TO DO: VEDI SE FUNZIONA LA vmulhu.vX
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vv v5, v1, v13\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vv v8, v2, v12\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp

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
        "vse32.v v3, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n" // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n" // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n" // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "memory"
    );
    return;
}