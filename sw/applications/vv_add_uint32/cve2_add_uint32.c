#include "kernels.h"
#include "../../SEAL_embedded/lib/uint_arith.h"

// SCALARE:
__attribute__((noinline))  void profile_SEAL_add_uint32(uint32_t *a, uint32_t *b, uint32_t *sum_seal, uint32_t *carry_seal, int n) {
    for(int i = 0; i < n; i++) {
            carry_seal[i] = (uint32_t) add_uint32(a[i], b[i], &sum_seal[i]);
    }
    return;
}



// ATTENZIONE: la funzione della libreria SEAL corrispondente a "cve2_add_uint32()" ovvero la "add_uint32()" (file uint_arith.h)
//             restituiva il carry su 8 bit (uint8_t) e non su 32 bit.
// dal momnto che non posso cambiare vsetvli e dal momento che nelle funzioni successive di alto livello quel carry
// dovrà sommarsi ad altri numeri su 32 bit (dato che la vadd..vv vuole entrambi gli addendi con stesso // quindi entrambi su 32 bit) 
// allora ho deciso di restituire il carry su 32 bit e non su 8 bit.        

void cve2_add_uint32(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
    uint32_t *carry_ptr = carry;                // puntatore alla RAM del vettore carry (riporto)
   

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
            

            // LOAD VECTORS FROM RAM TO VRF:
            "vle32.v v1, 0(%[a_ptr])\n"                         // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
            "vle32.v v2, 0(%[b_ptr])\n"                         // carica il vettore b nel registro v2 (dalla memoria puntata da a2)


            // ALGORITHM:
            "vadd.vv v3, v1, v2\n"          // v3 = v1 + v2 (pointwise addition senza carry)
            "vmsgtu.vv v0, v1, v3\n"        // ATTENZIONE DEST DELLA "vmsgtu.vv" DEVE ESSERE V0       
                                            // se v1[i] >  v3[i] -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v1[i] <= v3[i] -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
            

            // STORE VECTORS FROM VRF TO RAM:
            "vse32.v v3, 0(%[sum_ptr])\n"                        // salva il vettore v3 nella RAM puntata da sum_ptr (*sum)
            "vse32.v v0, 0(%[carry_ptr])\n"


            : [vl] "+r"(vl)                                                     // list output operands 
            : [a_ptr] "r"(a_ptr), [b_ptr] "r"(b_ptr), [sum_ptr] "r"(sum_ptr), [carry_ptr] "r"(carry_ptr)    // list input operands 
            : "t0", "v0", "v1", "v2", "v3", "memory"                                  // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        b_ptr = b_ptr + vl;
        sum_ptr = sum_ptr + vl;       
        carry_ptr = carry_ptr + vl;                                                         
    }
    return;
}




void cve2_add_uint32_subvx_asm_vset(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n)
{
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
    uint32_t *carry_ptr = carry;                // puntatore alla RAM del vettore carry (riporto)

    asm volatile(
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)

        // ALGORTIHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
        "vle32.v v1, 0(%[a_ptr])\n"                     // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
        "vle32.v v2, 0(%[b_ptr])\n"                     // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
        "vadd.vv v3, v1, v2\n"                          // v3 = v1 + v2 (pointwise addition senza carry)
        "vmsgtu.vv v0, v1, v3\n"                        // ATTENZIONE DEST DELLA "vmsgtu.vv" DEVE ESSERE V0       
                                                        // se v1[i] >  v3[i] -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                                        // se v1[i] <= v3[i] -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        "vse32.v v3, 0(%[sum_ptr])\n"                   // salva il vettore v3 nella RAM puntata da sum_ptr (*sum)
        "vse32.v v0, 0(%[carry_ptr])\n"
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim     = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1        = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr     = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte
        "add %[b_ptr], %[b_ptr], t1\n"              // b_ptr     = b_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte  
        "add %[sum_ptr], %[sum_ptr], t1\n"          // sum_ptr   = sum_ptr + vl
        "add %[carry_ptr], %[carry_ptr], t1\n"      // carry_ptr = carry_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [sum_ptr] "+r"(sum_ptr), [carry_ptr] "+r"(carry_ptr)
        : [n] "r"(n)
        : "t0", "t1", "v0", "v1", "v2", "v3", "memory"
    );
    return;
}



void cve2_add_uint32_subvx_4lmul(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n){
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
    uint32_t *carry_ptr = carry;                // puntatore alla RAM del vettore carry (riporto)

    asm volatile(
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)

        // ALGORTIHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"         // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
        "vle32.v v4, 0(%[a_ptr])\n"                     // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
        "vle32.v v8, 0(%[b_ptr])\n"                     // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
        "vadd.vv v12, v4, v8\n"                          // v3 = v1 + v2 (pointwise addition senza carry)
        "vmsgtu.vv v0, v4, v12\n"                        // ATTENZIONE DEST DELLA "vmsgtu.vv" DEVE ESSERE V0       
                                                        // se v1[i] >  v3[i] -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                                        // se v1[i] <= v3[i] -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        "vse32.v v12, 0(%[sum_ptr])\n"                   // salva il vettore v3 nella RAM puntata da sum_ptr (*sum)
        "vse32.v v0, 0(%[carry_ptr])\n"
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim     = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1        = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr     = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte
        "add %[b_ptr], %[b_ptr], t1\n"              // b_ptr     = b_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte  
        "add %[sum_ptr], %[sum_ptr], t1\n"          // sum_ptr   = sum_ptr + vl
        "add %[carry_ptr], %[carry_ptr], t1\n"      // carry_ptr = carry_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [sum_ptr] "+r"(sum_ptr), [carry_ptr] "+r"(carry_ptr)
        : [n] "r"(n)
        : "t0", "t1", "v0", "v4", "v8", "v12", "memory"
    );
    return;

}




void vicuna_add_uint32(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n)
{
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
    uint32_t *carry_ptr = carry;                // puntatore alla RAM del vettore carry (riporto)

    asm volatile(
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)

        // ALGORTIHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
        "vle32.v v1, 0(%[a_ptr])\n"                     // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
        "vle32.v v2, 0(%[b_ptr])\n"                     // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
        "vadd.vv v3, v1, v2\n"                          // v3 = v1 + v2 (pointwise addition senza carry)
        "vmsgtu.vv v0, v1, v3\n"                        // ATTENZIONE DEST DELLA "vmsgtu.vv" DEVE ESSERE V0       
                                                        // se v1[i] >  v3[i] -> v0[i]= 1   su 1 bit
                                                        // se v1[i] <= v3[i] -> v0[i]= 0 
        "vmv.v.i v4, 0\n"
        "vmerge.vim v4, v4, 1, v0\n"
        "vse32.v v3, 0(%[sum_ptr])\n"                   // salva il vettore v3 nella RAM puntata da sum_ptr (*sum)
        "vse32.v v4, 0(%[carry_ptr])\n"
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim     = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1        = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr     = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte
        "add %[b_ptr], %[b_ptr], t1\n"              // b_ptr     = b_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte  
        "add %[sum_ptr], %[sum_ptr], t1\n"          // sum_ptr   = sum_ptr + vl
        "add %[carry_ptr], %[carry_ptr], t1\n"      // carry_ptr = carry_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [sum_ptr] "+r"(sum_ptr), [carry_ptr] "+r"(carry_ptr)
        : [n] "r"(n)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "memory"
    );
    return;
}



void vicuna_add_uint32_4mul(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n)
{
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
    uint32_t *carry_ptr = carry;                // puntatore alla RAM del vettore carry (riporto)

    asm volatile(
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)

        // ALGORTIHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"         // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
        "vle32.v v4, 0(%[a_ptr])\n"                     // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
        "vle32.v v8, 0(%[b_ptr])\n"                     // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
        "vadd.vv v12, v4, v8\n"                          // v3 = v1 + v2 (pointwise addition senza carry)
        "vmsgtu.vv v0, v4, v12\n"                        // ATTENZIONE DEST DELLA "vmsgtu.vv" DEVE ESSERE V0       
                                                        // se v1[i] >  v3[i] -> v0[i]= 1   su 1 bit
                                                        // se v1[i] <= v3[i] -> v0[i]= 0 
        "vmv.v.i v16, 0\n"
        "vmerge.vim v16, v16, 1, v0\n"
        "vse32.v v12, 0(%[sum_ptr])\n"                   // salva il vettore v3 nella RAM puntata da sum_ptr (*sum)
        "vse32.v v16, 0(%[carry_ptr])\n"
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim     = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1        = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr     = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte
        "add %[b_ptr], %[b_ptr], t1\n"              // b_ptr     = b_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte  
        "add %[sum_ptr], %[sum_ptr], t1\n"          // sum_ptr   = sum_ptr + vl
        "add %[carry_ptr], %[carry_ptr], t1\n"      // carry_ptr = carry_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [sum_ptr] "+r"(sum_ptr), [carry_ptr] "+r"(carry_ptr)
        : [n] "r"(n)
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "memory"
    );
    return;
}
