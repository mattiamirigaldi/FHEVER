#include "kernels.h"
#include "../../SEAL_embedded/lib/uint_arith.h" 


__attribute__((noinline)) void profile_SEAL_mul_uint32_wide(const uint32_t *a, const uint32_t *b, uint32_t *prod_seal, int n) {
    for(int i = 0; i < n; i++) {
            mul_uint32_wide(a[i], b[i], &prod_seal[2*i]);
    }
    return;
}




void cve2_mul_wide_uint32(uint32_t *prod_high, uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (fattore 1)
    const uint32_t *b_ptr   = b;                      // puntatore alla RAM del vettore b   (fattore 2)
    uint32_t *prod_high_ptr = prod_high;              // puntatore alla RAM del vettore prod_high (risultato)
    uint32_t *prod_low_ptr = prod_low;                // puntatore alla RAM del vettore prod_low  (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        // LOAD:
        "vle32.v v1, 0(%[a_ptr])\n"                         
        "vle32.v v2, 0(%[b_ptr])\n"                         
        // ALGORITHM:
        "vmulhu.vv v4, v1, v2\n"
        "vmul.vv v3, v1, v2\n"
        // STORE:
        "vse32.v v4, 0(%[prod_high_ptr])\n"
        "vse32.v v3, 0(%[prod_low_ptr])\n"                          
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"
        "add %[prod_high_ptr], %[prod_high_ptr], t1\n"  // prod_high_ptr = prod_high_ptr + vl
        "add %[prod_low_ptr], %[prod_low_ptr], t1\n"    // prod_low_ptr  = prod_low_ptr  + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [prod_high_ptr] "+r"(prod_high_ptr), [prod_low_ptr] "+r"(prod_low_ptr) // list output operands 
        :  
        : "t0", "t1", "v1", "v2", "v3", "v4", "memory"
    );

    return;
}



void cve2_mul_wide_uint32_4mul(uint32_t *prod_high, uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (fattore 1)
    const uint32_t *b_ptr   = b;                      // puntatore alla RAM del vettore b   (fattore 2)
    uint32_t *prod_high_ptr = prod_high;              // puntatore alla RAM del vettore prod_high (risultato)
    uint32_t *prod_low_ptr = prod_low;                // puntatore alla RAM del vettore prod_low  (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"         
        // LOAD:
        "vle32.v v4, 0(%[a_ptr])\n"                         
        "vle32.v v8, 0(%[b_ptr])\n"                         
        // ALGORITHM:
        "vmulhu.vv v12, v4, v8\n"
        "vmul.vv v16, v4, v8\n"
        // STORE:
        "vse32.v v12, 0(%[prod_high_ptr])\n"
        "vse32.v v16, 0(%[prod_low_ptr])\n"                          
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"
        "add %[prod_high_ptr], %[prod_high_ptr], t1\n"  // prod_high_ptr = prod_high_ptr + vl
        "add %[prod_low_ptr], %[prod_low_ptr], t1\n"    // prod_low_ptr  = prod_low_ptr  + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [prod_high_ptr] "+r"(prod_high_ptr), [prod_low_ptr] "+r"(prod_low_ptr) // list output operands 
        :  
        : "t0", "t1", "v4", "v8", "v12", "v16", "memory"
    );

    return;
}
