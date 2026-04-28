#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "../../SEAL_embedded/lib/uint_arith.h"
#include "csr.h"

#include "kernels.h"


#define N 1024


void generate_vecs(uint32_t *a, uint32_t *b_ref, int n, int testnum) {
    switch (testnum) {
        case 0: // strided = 1      // b_ref lungo n/2
            for(int i = 0; i < n; i++) {
                a[i] = i;
                if( (i%2) == 0){
                    b_ref[i/2] = i;
                }                                     
            }
            break;
        case 1: // stride d = 2     // b_ref lungo n/4
            for(int i = 0; i < n; i++) {
                a[i] = i;
                if( (i%4) == 0){
                    b_ref[i/4] = i;
                }
            }
            break;
        case 2: // stride d = 4     // b_ref lungo n/8
            for(int i = 0; i < n; i++) {
                a[i] = i;
                if( (i%8) == 0){
                    b_ref[i/8] = i;
                }
            }
            break;
        default: break; 
    }    
}


void compare_vecs(uint32_t *b, uint32_t *b_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (b[i] != b_ref[i]) {
            printf("Errore (1) alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, b[i], b_ref[i]);
            return;
        }
    }
    printf("Test superato!\n");
}


void cve2_strided_load(uint32_t *a, uint32_t *b, uint32_t stride, int n, int n_strided){
    int n_rimanenti = n;
    int n_rimanenti_strided = n_strided;
    uint32_t stride_byte = stride;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti_strided], 2f\n"     // se n_rimanenti_strided  > 0  continua 
                                                // se n_rimanenti_strided <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti_strided], e32, m1\n"
        
        // LOAD:
        //"vle32.v v1, 0(%[a_ptr])\n"                     // v1[i] = a
        "vlse32.v v2, 0(%[a_ptr]), %[stride_byte]\n"    // v2[i] = a con stride

        // STORE:
        "vse32.v v2, 0(%[b_ptr])\n"     
        

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti_strided], %[n_rimanenti_strided], t0\n"
        // a_ptr avanza di:  vl * stride_byte
        "mul t1, t0, %[stride_byte]\n"
        "add %[a_ptr], %[a_ptr], t1\n"
        // b_ptr avanza di: vl * sizeof(elemento)
        "slli t1, t0, 2\n"
        "add %[b_ptr], %[b_ptr], t1\n"

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [n_rimanenti_strided] "+r"(n_rimanenti_strided), [a_ptr] "+r" (a_ptr), [b_ptr] "+r" (b_ptr)        // list output operands 
        : [stride_byte] "r" (stride_byte)
        : "t0", "t1", "v2", "memory"
    );
}



int main(int argc, char *argv[])
{

    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a          = (uint32_t *) malloc(N * sizeof(uint32_t)); 
    
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria (addendi e/o somme)\n");
        return EXIT_FAILURE;
    }
    


    // TEST
    volatile int n_runtime = N;
    int n_strided;
    uint32_t stride; // stride = k * sizeof(elemento) -> prendo ogni k (es: uno si e uno no -> k=2)
    for (int testnum = 0; testnum < 3; testnum++){

        
        switch(testnum) {
            case 0: 
                printf("Test 0: strided = 1\n");
                n_strided = n_runtime/2;
                stride = 8;
                break;
            case 1: 
                printf("Test 1: strided = 2\n");
                n_strided = n_runtime/4;
                stride = 16;
                break;
            case 2: 
                printf("Test 2: strided = 4\n");
                n_strided = n_runtime/8;
                stride = 32;
                break;
            default:
                printf("Test %d: strided = ?\n", testnum);
                break;
        }
        uint32_t *b_ref      = (uint32_t *) malloc(n_strided * sizeof(uint32_t));     
        uint32_t *b          = (uint32_t *) malloc(n_strided * sizeof(uint32_t));
        if (b_ref == NULL || b == NULL) {
            fprintf(stderr, "Errore nell'allocazione della memoria (addendi e/o somme)\n");
        return EXIT_FAILURE;
        }
        
    
        

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b_ref, n_runtime, testnum);

        // Chiamo la funzione da testare:
        //CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);      // LETTURA CSR
        cve2_strided_load(a, b, stride, n_runtime, n_strided); 
        //CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);      // LETTURA CSR 
        compare_vecs(b, b_ref, n_strided); // Verifico che il risultato sia corretto    
       
        printf("Test %d: strided = %d\n", testnum, stride);
        for(int i = 0; i < n_strided; i++) {
            if(i < 20){
                printf("b[%d] = %" PRIu32 "\n", i, b[i]);
            }
            
        }
        

        // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
        free(b_ref);
        free(b);   
    }

    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    
    return EXIT_SUCCESS;
}
