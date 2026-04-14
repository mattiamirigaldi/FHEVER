#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "csr.h"


//#define N 1   // FUNZIONA IN SIMULAZ - FUNZIONA SU FPGA 
//#define N 2   // FUNZIONA IN SIMULAZ - NON FUNZIONA SU FPGA TEST: 6-7
#define N 3   //                       - NON FUNZIONA SU FPGA TEST: 6-7
//#define N 5
//#define N 10
//#define N 20
//#define N 32
//#define N 64
//#define N 128                         //- NON FUNZIONA SU FPGA TEST: 4-5-6-7
//#define N 1024
//#define N 2048
//#define N 4096
                  


/*
void generate_vecs(uint32_t *a, uint32_t *b, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;
                b[i] = 0;
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = 1;
                b[i] = 0;
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = 10;
                b[i] = 10;
            }
            break;
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000001;                  
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000002;                
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                a[i] = 0x0000FFFF;
                b[i] = 0xFFFF0000;                    
            }
            break;
        case 6: 
            for(int i = 0; i < n; i++) {
                a[i] = 0x5000FFFF;
                b[i] = 0xFFFFFFFF;
            }
            break;
        case 7: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0xFFFFFFFF;
            }
            break;
        default: break;
    }    
}
*/

/*
void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            printf("Errore alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            return;
        }
    }
    printf("Test superato!\n");
}
*/






void cve2_mul_high_vv(uint32_t *prod_high, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (fattore 1)
    const uint32_t *b_ptr   = b;                      // puntatore alla RAM del vettore b   (fattore 2)
    uint32_t *prod_high_ptr = prod_high;              // puntatore alla RAM del vettore prod_high (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        "vle32.v v1, 0(%[a_ptr])\n"                         
        "vle32.v v2, 0(%[b_ptr])\n"                         
        "vmulhu.vv v3, v1, v2\n"
        "vse32.v v3, 0(%[prod_high_ptr])\n"             
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"
        "add %[prod_high_ptr], %[prod_high_ptr], t1\n"  // prod_high_ptr = prod_high_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [prod_high_ptr] "+r"(prod_high_ptr)                                                     // list output operands 
        :  
        : "t0", "t1", "v1", "v2", "v3", "memory"
    );

    return;
}




void cve2_mul_high_vx(uint32_t *prod_high, const uint32_t *a, const uint32_t b_x, int n)
{  
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (fattore 1)
    uint32_t *prod_high_ptr = prod_high;              // puntatore alla RAM del vettore prod_high (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        "vle32.v v1, 0(%[a_ptr])\n"                         
        "vmulhu.vx v3, v1, %[b_x]\n"
        "vse32.v v3, 0(%[prod_high_ptr])\n"             
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[prod_high_ptr], %[prod_high_ptr], t1\n"  // prod_high_ptr = prod_high_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [prod_high_ptr] "+r"(prod_high_ptr)                                                     // list output operands 
        : [b_x] "r" (b_x)
        : "t0", "t1", "v1", "v2", "v3", "memory"
    );

    return;
}





/*
void cve2_mul_low_vv(uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (fattore 1)
    const uint32_t *b_ptr   = b;                      // puntatore alla RAM del vettore b   (fattore 2)
    uint32_t *prod_low_ptr = prod_low;              // puntatore alla RAM del vettore prod_high (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        "vle32.v v1, 0(%[a_ptr])\n"                         
        "vle32.v v2, 0(%[b_ptr])\n"                         
        "vmul.vv v3, v1, v2\n"
        "vse32.v v3, 0(%[prod_low_ptr])\n"             
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"
        "add %[prod_low_ptr], %[prod_low_ptr], t1\n"  // prod_high_ptr = prod_high_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [prod_low_ptr] "+r"(prod_low_ptr)                                                     // list output operands 
        :  
        : "t0", "t1", "v1", "v2", "v3", "memory"
    );

    return;
}
void cve2_mul_low_vx(uint32_t *prod_low, const uint32_t *a, const uint32_t b_x, int n)
{  
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (fattore 1)
    uint32_t *prod_low_ptr = prod_low;              // puntatore alla RAM del vettore prod_high (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        "vle32.v v1, 0(%[a_ptr])\n"                         
        "vmul.vx v3, v1, %[b_x]\n"
        "vse32.v v3, 0(%[prod_low_ptr])\n"             
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[prod_low_ptr], %[prod_low_ptr], t1\n"  // prod_high_ptr = prod_high_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [prod_low_ptr] "+r"(prod_low_ptr)                                                     // list output operands 
        : [b_x] "r" (b_x)
        : "t0", "t1", "v1", "v2", "v3", "memory"
    );

    return;
}
*/




// MAIN SEMPLIFICATO
int main(int argc, char *argv[])
{
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a           = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b           = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t b_x;
    uint32_t *prod_vx     = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_vv     = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint8_t  *differences = (uint8_t *) malloc(N * sizeof(uint8_t));
    
    
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || prod_vx == NULL || prod_vv == NULL || differences == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    
    
    volatile int n_runtime = N;
    // INIZIALIZZO:
    for(int j=0; j < n_runtime; j++) {
        prod_vv[j]=0;
        prod_vx[j]=0;
        differences[j]=0;           
    }

    // VALORI TEST 7:
    for(int i = 0; i < n_runtime; i++) {
        a[i] = 0xFFFFFFFF;
        b[i] = 0xFFFFFFFF;
    }
    b_x = b[0];

    // FUNZIONI DA TESTARE:
    cve2_mul_high_vv(prod_vv, a, b, n_runtime);
    cve2_mul_high_vx(prod_vx, a, b_x, n_runtime);
    

    // VERIFICA:
    for(int i = 0; i < n_runtime; i++) { 
        if (prod_vv[i] != prod_vx[i]) {
            differences[i]=1;       // se diversi forzo a 1
            printf("Errore alla posizione %d: \n got   =%"PRIu32" \n atteso=%" PRIu32 "\n", i, prod_vx[i], prod_vv[i]);
        }
        else {
            printf("Test superato alla posizione %d\n", i);
        }
    }

    
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(prod_vx);
    free(prod_vv);

    
    return EXIT_SUCCESS;
}






// MAIN COMPLETO
/*
int main(int argc, char *argv[])
{
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a       = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t b_x;
    uint32_t *prod_vx = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_vv = (uint32_t *) malloc(N * sizeof(uint32_t));
    
    
    


    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || prod_vx == NULL || prod_vv == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    
    



    // TEST
    volatile int n_runtime = N;
    for (int testnum = 0; testnum < 8; testnum ++){ 
        printf("---------- Test %d, N = %d----------\n", testnum, N);

        for(int j=0; j < n_runtime; j++) {
            prod_vv[j]=0;
            prod_vx[j]=0;
        }

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b, n_runtime, testnum);
        b_x = b[0];

        printf("-- MUL_HIGH:\n");
        // Chiamo le due funzioni da confrontare
        cve2_mul_high_vv(prod_vv, a, b, n_runtime);
        cve2_mul_high_vx(prod_vx, a, b_x, n_runtime);
        // Verifico che il risultato sia corretto:
        compare_vecs(prod_vx, prod_vv, n_runtime);

        
        //printf("-- MUL_LOW:\n");
        // Chiamo le due funzioni da confrontare
        //cve2_mul_low_vv(prod_vv, a, b, n_runtime);
        //cve2_mul_low_vx(prod_vx, a, b_x, n_runtime);
        // Verifico che il risultato sia corretto:
        //compare_vecs(prod_vx, prod_vv, n_runtime);
        
 
    }
    
    
    
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(prod_vx);
    free(prod_vv);

    
    return EXIT_SUCCESS;
}
*/

