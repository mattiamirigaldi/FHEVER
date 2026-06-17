#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "../../SEAL_embedded/lib/uint_arith.h"
#include "csr.h"

#include "kernels.h"





void generate_vecs(uint32_t *a, uint32_t *b, uint32_t *sum_ref, uint32_t *carry_ref, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;                       // ADDENDO 1  + ADDENDO 2  =   CARRY   -   SOMMA
                b[i] = 0;                       //    |            |             |           |
                sum_ref[i] = 0;                 //    V            V             V           V
                carry_ref[i] = 0;               // 0x00000000 + 0x00000000 = 0x00000000-0x00000000
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = 1;
                b[i] = 0;
                sum_ref[i] = 1;
                carry_ref[i] = 0;               // 0x00000001 + 0x00000000 = 0x00000000-0x00000001
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = 10;
                b[i] = 10;
                sum_ref[i] = 20;
                carry_ref[i] = 0;               // 0x0000000A + 0x0000000A = 0x00000000-0x00000014
            }
            break;
        
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000001;
                sum_ref[i] = 0x00000000;        // CASO 1: overflow
                carry_ref[i] = 1;               // 0xFFFFFFFF + 0x00000001 = 0x00000001-0x00000000
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000002;
                sum_ref[i] = 0x00000001;        // CASO 2: overflow
                carry_ref[i] = 1;               // 0xFFFFFFFF + 0x00000002 = 0x00000001-0x00000001
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0xFFFFFFFF;
                sum_ref[i] = 0xFFFFFFFE;        // CASO 3: overflow
                carry_ref[i] = 1;               // 0xFFFFFFFF + 0xFFFFFFFF = 0x00000001-0xFFFFFFFE
            }
            break;
        
        default: break;
        
    }    
}


void compare_4vecs(uint32_t *a, uint32_t *a_ref, uint32_t *b, uint32_t *b_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            //printf("Errore (1) alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            printf("1 %d: %"PRIu32" %" PRIu32" ", i, a[i], a_ref[i]);
            return;
        }
        if (b[i] != b_ref[i]) {
            //printf("Errore (2) alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, b[i], b_ref[i]);
            printf("2 %d: %"PRIu32" %" PRIu32" ", i, b[i], b_ref[i]);
            return;
        }
    }
    //printf("Test superato!\n");
    printf("Y\n");
}





int main(int argc, char *argv[])
{
    /*
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a          = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b          = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *sum        = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *sum_ref    = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *sum_seal   = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *carry      = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *carry_ref  = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *carry_seal = (uint32_t *) malloc(N * sizeof(uint32_t));
    */

    uint32_t cycles_cve2_before,             cycles_cve2_after;
    uint32_t cycles_cve2_subvx_asm_before,   cycles_cve2_subvx_asm_after;
    uint32_t cycles_cve2_subvx_4lmul_before, cycles_cve2_subvx_4lmul_after;
    uint32_t cycles_seal_before,             cycles_seal_after;
    uint32_t cycles_vicuna_before,           cycles_vicuna_after;
    uint32_t cycles_vicuna_4mul_before,      cycles_vicuna_4mul_after;
    
    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || sum == NULL || sum_ref == NULL || sum_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria (addendi e/o somme)\n");
        return EXIT_FAILURE;
    }
    if (carry == NULL || carry_ref == NULL || carry_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria (carry)\n");
        return EXIT_FAILURE;
    }
    */
    
    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    for (int testnum = 0; testnum < 6; testnum++){ 
        //printf("---------- Test %d - N=%d---------\n", testnum, N);

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b, sum_ref, carry_ref, n_runtime, testnum);
        
        // Chiamo la funzione da testare:
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);      // LETTURA CSR
        cve2_add_uint32(sum, carry, a, b, n_runtime); 
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);      // LETTURA CSR 
        //compare_4vecs(sum, sum_ref, carry, carry_ref, n_runtime); // Verifico che il risultato sia corretto

        // Chiamo la funzione da testare:
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_subvx_asm_before);      // LETTURA CSR
        cve2_add_uint32_subvx_asm_vset(sum, carry, a, b, n_runtime);  
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_subvx_asm_after);      // LETTURA CSR   
        //compare_4vecs(sum, sum_ref, carry, carry_ref, n_runtime); // Verifico che il risultato sia corretto


        // Chiamo la funzione da testare:
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_subvx_4lmul_before);      // LETTURA CSR
        cve2_add_uint32_subvx_4lmul(sum, carry, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_subvx_4lmul_after);      // LETTURA CSR 
        //compare_4vecs(sum, sum_ref, carry, carry_ref, n_runtime); // Verifico che il risultato sia corretto
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);      // LETTURA CSR
        vicuna_add_uint32(sum, carry, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);      // LETTURA CSR 
        //compare_4vecs(sum, sum_ref, carry, carry_ref, n_runtime); // Verifico che il risultato sia corretto

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_before);      // LETTURA CSR
        vicuna_add_uint32_4mul(sum, carry, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_after);      // LETTURA CSR 
        //compare_4vecs(sum, sum_ref, carry, carry_ref, n_runtime); // Verifico che il risultato sia corretto

        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);      // LETTURA CSR
        profile_SEAL_add_uint32(a, b, sum_seal, carry_seal, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);      // LETTURA CSR
        //compare_4vecs(sum, sum_seal, carry, carry_seal, n_runtime);
       

        //printf("TEST:%d - SEAL            CYCLES:%d\n", testnum, cycles_seal_after - cycles_seal_before);
        //printf("TEST:%d - CVE2            CYCLES:%d\n", testnum, cycles_cve2_after - cycles_cve2_before);
        //printf("TEST:%d - CVE2 (vsubvx)   CYCLES:%d\n", testnum, cycles_cve2_subvx_asm_after - cycles_cve2_subvx_asm_before);
        //printf("TEST:%d - CVE2 (asm-vset) CYCLES:%d\n", testnum, cycles_cve2_subvx_4lmul_after - cycles_cve2_subvx_4lmul_before);
    }
    */
    
    

    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *a          = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *b          = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *sum        = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *sum_ref    = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *sum_seal   = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *carry      = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *carry_ref  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *carry_seal = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        generate_vecs(a, b, sum_ref, carry_ref, n_sym_runtime, 5);

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);      // LETTURA CSR
        vicuna_add_uint32(sum, carry, a, b, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);      // LETTURA CSR 
        //compare_4vecs(sum, sum_ref, carry, carry_ref, n_sym_runtime); // Verifico che il risultato sia corretto

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_before);      // LETTURA CSR
        vicuna_add_uint32_4mul(sum, carry, a, b, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_after);      // LETTURA CSR 
        //compare_4vecs(sum, sum_ref, carry, carry_ref, n_sym_runtime); // Verifico che il risultato sia corretto

        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);      // LETTURA CSR
        profile_SEAL_add_uint32(a, b, sum_seal, carry_seal, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);      // LETTURA CSR
       
        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_vicuna_after - cycles_vicuna_before, cycles_vicuna_4mul_after - cycles_vicuna_4mul_before);
        free(a);
        free(b);            
        free(sum);
        free(sum_ref);
        free(sum_seal);
        free(carry);
        free(carry_ref);
        free(carry_seal);
    }
    
    



    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(sum);
    free(sum_ref);
    free(sum_seal);
    free(carry);
    free(carry_ref);
    free(carry_seal);
    */

    

    return EXIT_SUCCESS;
}
