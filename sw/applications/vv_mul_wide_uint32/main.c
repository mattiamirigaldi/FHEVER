#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "csr.h"
#include "../../SEAL_embedded/lib/uint_arith.h" 

#include "kernels.h"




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



// SPIEGAZIONE VETTORE a_ref:
// i=0: a_ref[0] = 32 LSB  -  i=1: a_ref[2] = 32 LSB  -  i=2: a_ref[4] = 32 LSB
// i=0: a_ref[1] = 32 MSB  -  i=1: a_ref[3] = 32 LSB  -  i=2: a_ref[5] = 32 LSB
void compare_vecs_mul_wide(uint32_t *a_high, uint32_t *a_low, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a_low[i] != a_ref[2*i]) {
            printf("Errore (LOW) alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a_low[i], a_ref[2*i]);
            return;
        }
        if (a_high[i] != a_ref[2*i +1]) {
            printf("Errore (HIGH) alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a_high[i], a_ref[2*i+1]);
            return;
        }
    }
    printf("Test superato!\n");
}





int main(int argc, char *argv[])
{
    /*
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a          = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b          = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_high  = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_low   = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_seal  = (uint32_t *) malloc(N * sizeof(uint32_t) * 2); 
    // *2 perchè prod_seal ha la seguente struttura (determinata da mul_uint32_wide()): 
    // - prod_seal[2*i]   = 32 LSB 
    // - prod_seal[2*i+1] = 32 MSB
    */
    
    
    // ALLOCAZIONE VARIABILI PER CYCLES:
    uint32_t cycles_seal_before, cycles_seal_after;
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_cve2_4mul_before, cycles_cve2_4mul_after;
    

    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || prod_high == NULL || prod_low == NULL || prod_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    

    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    for (int testnum = 0; testnum < 8; testnum ++){ 
        printf("---------- Test %d, N = %d----------\n", testnum, N);

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b, n_runtime, testnum);


        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        profile_SEAL_mul_uint32_wide(a, b, prod_seal, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR


        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_mul_wide_uint32(prod_high, prod_low, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);          // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs_mul_wide(prod_high, prod_low, prod_seal, n_runtime);

        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_mul_wide_uint32_4mul(prod_high, prod_low, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);          // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs_mul_wide(prod_high, prod_low, prod_seal, n_runtime);
        

        printf("TEST:%d - SEAL        CYCLES:%d\n", testnum, cycles_seal_after - cycles_seal_before);
        printf("TEST:%d - CVE2 (1mul) CYCLES:%d\n", testnum, cycles_cve2_after - cycles_cve2_before);
        printf("TEST:%d - CVE2 (4mul) CYCLES:%d\n", testnum, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
    }
    */
    


    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *a          = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *b          = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *prod_high  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *prod_low   = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *prod_seal  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t) * 2); 
        generate_vecs(a, b, n_sym_runtime, 7);

        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_mul_uint32_wide(a, b, prod_seal, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        cve2_mul_wide_uint32(prod_high, prod_low, a, b, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);          // LETTURA CSR
        compare_vecs_mul_wide(prod_high, prod_low, prod_seal, n_sym_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);          // LETTURA CSR
        cve2_mul_wide_uint32_4mul(prod_high, prod_low, a, b, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);          // LETTURA CSR
        compare_vecs_mul_wide(prod_high, prod_low, prod_seal, n_sym_runtime);

        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_cve2_after - cycles_cve2_before, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
        free(a);
        free(b);            
        free(prod_high);
        free(prod_low);
        free(prod_seal);
    }

    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(prod_high);
    free(prod_low);
    free(prod_seal);
    */

    
    return EXIT_SUCCESS;
}