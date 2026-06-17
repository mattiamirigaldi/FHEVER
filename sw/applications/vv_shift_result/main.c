#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "../../SEAL_embedded/lib/modulo.h"
#include "csr.h"

#include "kernels.h"


static const uint32_t MOD_Q = 1053818881U; // Q = 1.053.818.881 (modulo primo)



void generate_vec(uint32_t *a, uint32_t *shift_ref, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;
                shift_ref[i] = 0;           // a[i] = 0 < MOD_Q         -> shift_res = a[i] = 0
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = 1;
                shift_ref[i] = 1;           // a[i] = 1 < MOD_Q         -> shift_res = a[i] = 1
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = 10;
                shift_ref[i] = 10;          // a[i] = 10 < MOD_Q        -> shift_res = a[i] = 10
            }
            break;
        
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q;
                shift_ref[i] = 0;           // a[i] = MOD_Q >= MOD_Q    -> shift_res = a[i] - MOD_Q = 0       
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q + 1;
                shift_ref[i] = 1;           // a[i] = MOD_Q + 1 >= MOD_Q    -> shift_res = a[i] - MOD_Q = 1     
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                a[i] = 2*MOD_Q - 1;
                shift_ref[i] = MOD_Q - 1;   // a[i] = 2*MOD_Q - 1 >= MOD_Q  -> shift_res = a[i] - MOD_Q = MOD_Q - 1 
            }
            break;
        
        default: break;
        
    }    
}


void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            //printf("Errore alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            printf("%d: %"PRIu32" %"PRIu32"\n", i, a[i], a_ref[i]);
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
    uint32_t *shift      = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *shift_ref  = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *shift_seal = (uint32_t *) malloc(N * sizeof(uint32_t));
    */
    uint32_t cycles_cve2_before;
    uint32_t cycles_cve2_after;
    uint32_t cycles_cve2_asm_vset_before;
    uint32_t cycles_cve2_asm_vset_after;
    uint32_t cycles_cve2_4mul_before;
    uint32_t cycles_cve2_4mul_after;
    uint32_t cycles_seal_before;
    uint32_t cycles_seal_after;
    uint32_t cycles_vicuna_before, cycles_vicuna_after;
    uint32_t cycles_vicuna_4lmul_before, cycles_vicuna_4lmul_after;
    

    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || shift == NULL || shift_ref == NULL || shift_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    
    

    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    for (int testnum = 0; testnum < 6; testnum++){ 
        //printf("---------- Test %d - VLMAX=%d, N = %d - Q = %d----------\n", testnum, VLMAX, N, MOD_Q);

        // Genero i vettori di input ed il risultato atteso:
        generate_vec(a, shift_ref, n_runtime, testnum);
        
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);      // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_shift_result(shift, a, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);       // LETTURA CSR
        //compare_vecs(shift, shift_ref, n_runtime);                  // Verifico che il risultato sia corretto


        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_asm_vset_before);      // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_shift_result_subvx_asm_vset(shift, a, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_asm_vset_after);       // LETTURA CSR
        //compare_vecs(shift, shift_ref, n_runtime);                          // Verifico che il risultato sia corretto
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);      // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_shift_result_subvx_4lmul(shift, a, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);       // LETTURA CSR
        //compare_vecs(shift, shift_ref, n_runtime);                          // Verifico che il risultato sia corretto
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);      // LETTURA CSR
        // Chiamo la funzione da testare:
        vicuna_shift_result(shift, a, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);       // LETTURA CSR
        compare_vecs(shift, shift_ref, n_runtime);                          // Verifico che il risultato sia corretto

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4lmul_before);      // LETTURA CSR
        // Chiamo la funzione da testare:
        vicuna_shift_result_4lmul(shift, a, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4lmul_after);       // LETTURA CSR
        compare_vecs(shift, shift_ref, n_runtime);                          // Verifico che il risultato sia corretto

        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_shift_result(a, shift_seal, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR
        //compare_vecs(shift, shift_seal, n_runtime);                     // Verifico che shift e shift_seal siano uguali (per sicurezza)

        
    
        //printf("TEST:%d - SEAL                 CYCLES:%d\n", testnum, cycles_seal_after-cycles_seal_before);
        //printf("TEST:%d - CVE2                 CYCLES:%d\n", testnum, cycles_cve2_after-cycles_cve2_before);
        //printf("TEST:%d - CVE2(subvx-asm-vset) CYCLES:%d\n", testnum, cycles_cve2_asm_vset_after-cycles_cve2_asm_vset_before);
        //printf("TEST:%d - CVE2(4lmul)          CYCLES:%d\n", testnum, cycles_cve2_4mul_after-cycles_cve2_4mul_before);
    }
    */
    

    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *a          = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *shift      = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *shift_ref  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *shift_seal = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        generate_vec(a, shift_ref, n_sym_runtime, 5);
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);      // LETTURA CSR
        vicuna_shift_result(shift, a, MOD_Q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);       // LETTURA CSR
        compare_vecs(shift, shift_ref, n_sym_runtime);                          // Verifico che il risultato sia corretto

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4lmul_before);      // LETTURA CSR
        vicuna_shift_result_4lmul(shift, a, MOD_Q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4lmul_after);       // LETTURA CSR
        compare_vecs(shift, shift_ref, n_sym_runtime);                          // Verifico che il risultato sia corretto

        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_shift_result(a, shift_seal, MOD_Q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR

        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_vicuna_after - cycles_vicuna_before, cycles_vicuna_4lmul_after - cycles_vicuna_4lmul_before);
        free(a);
        free(shift);
        free(shift_ref);
        free(shift_seal);
    }
    

    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(shift);
    free(shift_ref);
    free(shift_seal);
    */

    return EXIT_SUCCESS;
}
