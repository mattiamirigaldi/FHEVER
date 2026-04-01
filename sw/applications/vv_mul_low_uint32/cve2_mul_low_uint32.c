#include "kernels.h"

//////////////////////
// FUNZIONE SCALARE //
//////////////////////
__attribute__((noinline)) void profile_SEAL_mul_operator(uint32_t *a, uint32_t *b, uint32_t *prod_seal, int n) {
    for(int i = 0; i < n; i++) {
            prod_seal[i] = a[i] * b[i];
    }
    return;
}




//////////////////////////
// FUNZIONI VETTORIALI  //
//////////////////////////

/** 
 * 
 * @brief Vectorized product (32-LSB) of 2 uint32_t vectors of size n (n can be > VLMAX)
 * 
 * @details
 * Performs element-wise multiplication:
 *      prod_low[i] = 32-LSB( a[i] * b[i] )        for i in [0, n-1]
 * 
 * @param[out] prod_low Pointer to output vector prod_low in memory RAM (size n)
 * @param[in]  a        Pointer to input  vector a   in memory RAM (size n)
 * @param[in]  b        Pointer to input  vector b   in memory RAM (size n)
 * @param[in]  n        Size of the input and output vectors (number of elements)
 * 
 * Internal variables:
 * - n_rimanenti: number of remaining elements to process               (initially n,   decremented by vl in each iteration)
 * - vl             : number of processed elements in each iteration
 * - a_ptr          : pointer in memory RAM to current chunk of vector a        (initially a,   incremented by vl in each iteration)
 * - b_ptr          : pointer in memory RAM to current chunk of vector b        (initially b,   incremented by vl in each iteration)
 * - prod_low_ptr   : pointer in memory RAM to current chunk of vector prod_low (initially prod_low, incremented by vl in each iteration)
 * 
 * Internal registers used:
 * - t0 : contains VL (vector length)
 * - v0 : contains vl elements of vector a 
 * - v1 : contains vl elements of vector b
 * - v2 : contains vl elements of vector prod_low 
*/

void cve2_mul_low_uint32(uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    const uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (fattore 1)
    const uint32_t *b_ptr   = b;                      // puntatore alla RAM del vettore b   (fattore 2)
    uint32_t *prod_low_ptr = prod_low;                    // puntatore alla RAM del vettore prod_low (risultato)
   

    while (n_rimanenti > 0)                     // uso while e non for per evitare di conoscere # iterazioni che dipende da n (cambia) e VLMAX (fisso)
    {
        if (n_rimanenti < VLMAX){                                     
            vl = n_rimanenti;                                 
        }
        else{
            vl = VLMAX;                                 
        }

        asm volatile(                                           // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
            // SET VL:
            "vsetvli t0, %[vl], e32, m1\n"                      // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno

            
            // LOAD:
            "vle32.v v0, 0(%[a_ptr])\n"                         // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
            "vle32.v v1, 0(%[b_ptr])\n"                         // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
            
       
            // ALGORITHM:
            "vmul.vv v2, v0, v1\n"
               
            
            // STORE:
            "vse32.v v2, 0(%[prod_low_ptr])\n"                        // salva il vettore v2 nella RAM puntata da prod_low_ptr (*prod_low)

            
            : [vl] "+r"(vl) 
            : [a_ptr] "r"(a_ptr), [b_ptr] "r"(b_ptr), [prod_low_ptr] "r"(prod_low_ptr) 
            : "t0", "v0", "v1", "v2", "memory"
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        b_ptr = b_ptr + vl;
        prod_low_ptr = prod_low_ptr + vl;                                
    }
    return;
}



void cve2_mul_low_uint32_asm_vset(uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n){
    int n_rimanenti = n;
    const uint32_t *a_ptr = a;
    const uint32_t *b_ptr = b;
    uint32_t *prod_low_ptr = prod_low;

    asm volatile(                                           // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)        

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"            // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
        "vle32.v v0, 0(%[a_ptr])\n"                        // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
        "vle32.v v1, 0(%[b_ptr])\n"                        // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
        "vmul.vv v2, v0, v1\n"                             // v2 = v0 + v1 (pointwise addition senza carry)
        "vse32.v v2, 0(%[prod_low_ptr])\n"                      // salva il vettore v2 nella RAM puntata da sum_ptr (*sum)
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"
        "add %[prod_low_ptr], %[prod_low_ptr], t1\n"          // sum_ptr = sum_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [prod_low_ptr] "+r"(prod_low_ptr)                                                     // list output operands 
        :      // list input operands 
        : "t0", "t1", "v0", "v1", "v2", "memory"                                  // clobbered registers (quelli che vengono modificati all'interno dell'asm ()    
    );
}




void cve2_mul_low_uint32_4mul(uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n){
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *prod_low_ptr = prod_low;                    // puntatore alla RAM del vettore sum (risultato)
   

    asm volatile(                                           // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)        

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"            // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
        "vle32.v v0, 0(%[a_ptr])\n"                        // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
        "vle32.v v4, 0(%[b_ptr])\n"                        // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
        "vmul.vv v8, v0, v4\n"                             // v2 = v0 + v1 (pointwise addition senza carry)
        "vse32.v v8, 0(%[prod_low_ptr])\n"                      // salva il vettore v2 nella RAM puntata da sum_ptr (*sum)
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"
        "add %[prod_low_ptr], %[prod_low_ptr], t1\n"          // sum_ptr = sum_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [prod_low_ptr] "+r"(prod_low_ptr)                                                     // list output operands 
        :      // list input operands 
        : "t0", "t1", "v0", "v4", "v8", "memory"                                  // clobbered registers (quelli che vengono modificati all'interno dell'asm ()    
    );
  
    return;
}
